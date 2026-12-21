#include "tcp-conn.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <stdbool.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>

struct TCPServer {
    int         ls;      // SOCK_NONBLOCK
    int         wake_fd; // eventfd, never read, always "ready"
    atomic_bool running;
    atomic_bool stop_requested;
};

typedef struct TCPConnectionImpl {
    TCPConnection public;
    TCPServer    *server;
} TCPConnectionImpl;


static int createListeningSocket(uint16_t port) {
    int err, ls;

    // Create basic TCP/IPv4 listening socket
    if ((ls = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0))
        == -1) {
        err = errno;
        perror("socket");
        return -err;
    }
    // Reuse old address
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &(int){1}, sizeof(int));

    struct sockaddr_in address = {.sin_family      = AF_INET,
                                  .sin_addr.s_addr = INADDR_ANY,
                                  .sin_port = htons((unsigned short) port)};

    if (bind(ls, (void *) &address, sizeof(address)) || listen(ls, 1)) {
        err = errno;
        close(ls);
        perror("bind/listen");
        return -err;
    }

    return ls;
}

static void resolvePeerInfo(TCPConnection *conn) {
    struct sockaddr_in address;
    socklen_t          size = sizeof(address);

    if (!conn) return;
    if (getpeername(conn->s, (void *) &address, &size)) goto fail;
    if (getnameinfo((void *) &address, sizeof(address), conn->peer,
                    sizeof(conn->peer), conn->service, sizeof(conn->service),
                    NI_NUMERICHOST | NI_NUMERICSERV))
        goto fail;

    return;
fail:
    sprintf(conn->peer, "?.?.?.?");
    sprintf(conn->service, "?");
}

static int waitReadable(TCPServer *s, int fd) {
    struct pollfd fds[2] = {{.fd = fd, .events = POLLIN},
                            {.fd = s->wake_fd, .events = POLLIN}};

    while (!atomic_load(&s->stop_requested)) {
        int n = poll(fds, 2, -1);

        if (n < 0) {
            if (errno == EINTR) continue;
            return -errno;
        } else if (n == 0) {
            return -ETIMEDOUT;
        } else {
            // One fd readable
            if (fds[0].revents) return 0;
            break;
        }
    }
    return -ECANCELED;
}
static int awaitPeer(TCPServer *s) {
    int r = waitReadable(s, s->ls);

    if (r == 0) {
        r = accept(s->ls, NULL, NULL);
        return (r < 0) ? -errno : r;
    }
    return r;
}
static ssize_t awaitData(TCPConnectionImpl *c, uint8_t *dest, size_t n) {
    ssize_t r = waitReadable(c->server, c->public.s);

    if (r == 0) {
        r = read(c->public.s, dest, n);
        return (r < 0) ? -errno : r;
    }
    return r;
}

static bool isAcceptRetryError(int err) {
    // https://man7.org/linux/man-pages/man2/accept.2.html
    switch (err) {
    case EAGAIN:
    case ENETDOWN:
    case EPROTO:
    case ENOPROTOOPT:
    case EHOSTDOWN:
    case ENONET:
    case EHOSTUNREACH:
    case EOPNOTSUPP:
    case ENETUNREACH:

    case ECONNABORTED:
    case ECONNRESET:
    case EINTR:
        return true;
    default:
        return false;
    }
}


TCPServer *TCP_open(uint16_t port) {
    TCPServer *s = malloc(sizeof *s);
    if (!s) return NULL;

    atomic_init(&s->running, false);
    atomic_init(&s->stop_requested, false);

    if ((s->wake_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) < 0) {
        perror("eventfd");
        free(s);
        return NULL;
    }
    if ((s->ls = createListeningSocket(port)) < 0) {
        close(s->wake_fd);
        free(s);
        return NULL;
    }
    return s;
}
void TCP_close(TCPServer *server) {
    if (!server) return;
    close(server->ls);
    close(server->wake_fd);
    free(server);
}

int TCP_run(TCPServer *server, TCP_DispatchFn dispatch, void *data) {
    if (!server || !dispatch) return -EINVAL;
    if (atomic_exchange(&server->running, true)) return -EBUSY;

    TCPConnectionImpl conn = {.server = server};

    int err = 0;
    while (!atomic_load(&server->stop_requested)) {
        conn.public = (TCPConnection){.s = awaitPeer(server)};
        if (conn.public.s < 0) {
            if (conn.public.s == -ECANCELED) break;
            if (isAcceptRetryError(-conn.public.s)) continue;
            err = conn.public.s;
            break;
        }
        resolvePeerInfo(&conn.public);

        bool keep_going = dispatch(&conn.public, data);
        close(conn.public.s);
        if (!keep_going) break;
    }
    atomic_store(&server->running, false);
    return err;
}
void TCP_stop(TCPServer *server) {
    if (!server) return;

    int err = errno;

    _Static_assert(ATOMIC_BOOL_LOCK_FREE == 2, "atomic_bool must be lock-free");
    atomic_store(&server->stop_requested, true);
    write(server->wake_fd, &(uint64_t){1}, sizeof(uint64_t));

    errno = err;
}

int TCP_read(const TCPConnection *public, void *dest, size_t n) {
    TCPConnectionImpl *c = (TCPConnectionImpl *) public;
    if (!c || !dest) return -EINVAL;

    uint8_t *cursor = dest;
    while (n > 0) {
        ssize_t r = awaitData(c, cursor, n);
        if (r == 0) return -ECONNRESET; // Peer closed connection
        if (r < 0) return (int) r;

        cursor += r;
        n      -= r;
    }
    return 0;
}

int TCP_setReadTimeout(const TCPConnection *conn, uint32_t ms) {
    if (!conn) return -EINVAL;

    struct timeval tv = {.tv_sec = ms / 1000, .tv_usec = (ms % 1000) * 1000};
    return setsockopt(conn->s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) ? -errno
                                                                        : 0;
}
