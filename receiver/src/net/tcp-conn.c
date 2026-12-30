#include "tcp-conn.h"
#include "waker.h"
#include "fd.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <poll.h>
#include <stdbool.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>

// TCP_stop may run in a signal handler, which is only safe with lock-free
// atomics
_Static_assert(ATOMIC_BOOL_LOCK_FREE == 2, "atomic_bool must be lock-free");

struct TCPServer {
    int         ls;
    Waker       waker;
    atomic_bool running;   // TCP_run is active
    atomic_bool stop_flag; // set by TCP_stop
};

/// @brief Returns true if a stop has been requested on server @p s
static bool stopRequested(TCPServer *s) {
    return atomic_load(&s->stop_flag);
}

typedef struct TCPConnectionImpl {
    TCPConnection public;
    TCPServer    *server;
    Milliseconds  timeout;
} TCPConnectionImpl;


static int createListeningSocket(uint16_t port) {
    int err, ls;

    // Create basic TCP/IPv4 listening socket
    if ((ls = socket(AF_INET, SOCK_STREAM, 0)) == -1) {
        err = errno;
        perror("socket");
        return -err;
    }
    if ((err = configureFd(ls))) {
        close(ls);
        return err;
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

static int awaitPeer(TCPServer *s) {
    int r = Waker_wait(&(s->waker), s->ls);

    if (r == 0) {
        if ((r = accept(s->ls, NULL, NULL)) < 0) return -errno;

        // Linux does not let r inherit from ls, so set fd options
        int err = configureFd(r);
        if (err) {
            close(r);
            return err;
        }
    }
    return r;
}
static ssize_t awaitData(TCPConnectionImpl *c, uint8_t *dest, size_t n,
                         Milliseconds deadline) {
    ssize_t r =
        (ssize_t) Waker_waitUntil(&(c->server->waker), c->public.s, deadline);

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
#ifdef ENONET // Linux only
    case ENONET:
#endif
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
    atomic_init(&s->stop_flag, false);

    int err;
    if ((err = Waker_init(&(s->waker))) < 0) {
        errno = -err;
        perror("Wake_init");
        free(s);
        return NULL;
    }
    if ((s->ls = createListeningSocket(port)) < 0) {
        Waker_close(&(s->waker));
        free(s);
        return NULL;
    }
    return s;
}
void TCP_close(TCPServer *server) {
    if (!server) return;
    close(server->ls);
    Waker_close(&(server->waker));
    free(server);
}

int TCP_run(TCPServer *server, TCP_DispatchFn dispatch, void *data) {
    if (!server || !dispatch) return -EINVAL;
    if (atomic_exchange(&server->running, true)) return -EBUSY;

    int err = 0;
    while (!stopRequested(server)) {
        TCPConnectionImpl conn = {.server = server, .timeout = -1};

        conn.public.s = awaitPeer(server);
        if (conn.public.s < 0) {
            // User abortion: break now so err stays 0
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

    atomic_store(&server->stop_flag, true);
    Waker_wake(&(server->waker));

    errno = err;
}

int TCP_read(const TCPConnection *public, void *dest, size_t n) {
    TCPConnectionImpl *c = (TCPConnectionImpl *) public;
    if (!c || !dest) return -EINVAL;

    // One deadline for the whole read, not per poll
    Milliseconds deadline = (c->timeout < 0) ? -1 : nowMs() + c->timeout;

    uint8_t *cursor = dest;
    while (n > 0) {
        ssize_t r = awaitData(c, cursor, n, deadline);
        if (r == -EAGAIN || r == -EWOULDBLOCK || r == -EINTR) continue;
        if (r == 0) return -ECONNRESET; // Peer closed connection
        if (r < 0) return (int) r;

        cursor += r;
        n      -= r;
    }
    return 0;
}

int TCP_setReadTimeout(const TCPConnection *public, Milliseconds timeout) {
    TCPConnectionImpl *c = (TCPConnectionImpl *) public;
    if (!c) return -EINVAL;

    c->timeout = timeout > 0 ? timeout : -1;
    return 0;
}
