#include "tcp-conn.h"

#include <stdbool.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>

static int create_ls(uint16_t port) {
    int err, ls;

    // Create basic TCP/IPv4 listening socket
    if ((ls = socket(AF_INET, SOCK_STREAM, 0)) == -1) {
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

int TCP_dispatchConnection(uint16_t port, TCP_DispatchFn dispatch, void *data) {
    int ls, err = 0;
    if ((ls = create_ls(port)) < 0) {
        return ls;
    }

    for (;;) {
        TCPConnection conn = {.s = accept(ls, NULL, NULL)};
        if (conn.s < 0) {
            if (errno == ECONNABORTED) {
                continue;
            } else {
                err = -errno;
                break;
            }
        }
        resolvePeerInfo(&conn);

        bool keep_going = dispatch(&conn, data);
        close(conn.s);
        if (!keep_going) break;
    }
    close(ls);
    return err;
}

int TCP_read(const TCPConnection *conn, void *dest, size_t n) {
    if (!conn) return -EINVAL;

    uint8_t *cursor = dest;
    while (n > 0) {
        ssize_t r = recv(conn->s, cursor, n, MSG_WAITALL);
        if (r == 0) return -ECONNRESET; // peer closed connection
        if (r < 0) return -errno;       // EINTR, EAGAIN (timeout), …
        cursor += r;
        n      -= (size_t) r;
    }
    return 0;
}

int TCP_setReadTimeout(const TCPConnection *conn, uint32_t ms) {
    if (!conn) return -EINVAL;

    struct timeval tv = {.tv_sec = ms / 1000, .tv_usec = (ms % 1000) * 1000};
    return setsockopt(conn->s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) ? -errno
                                                                        : 0;
}
