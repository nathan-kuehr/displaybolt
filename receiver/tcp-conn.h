#ifndef __TCP_CONN_H__
#define __TCP_CONN_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TCP_PEERNAME_BUFSIZE 50
#define TCP_SERVICE_BUFSIZE  10

typedef struct TCPConnection {
    int  s;
    char peer[TCP_PEERNAME_BUFSIZE];
    char service[TCP_SERVICE_BUFSIZE];
} TCPConnection;

/// @brief Called for each connection, passing @p data; the connection is then
/// closed
/// @return true = wait for the next connection, false = terminate the server
typedef bool (*TCP_DispatchFn)(const TCPConnection *, void *data);

/// @brief Accepts connections on port @p and passes each one, plus @p data to
/// @p dispatch
/// @return 0 if dispatch returned false; otherwise -errno (e.g. -EINTR in the
/// event of a signal)
int TCP_dispatchConnection(uint16_t port, TCP_DispatchFn dispatch, void *data);


/// @brief Reads exactly @p n Bytes from open @p conn
/// @return 0, -ECONNRESET if the other end has closed the connection, otherwise
/// -errno
int TCP_read(const TCPConnection *conn, void *dest, size_t n);

/// @brief Causes TCP_read to abort with -ETIMEDOUT after @p ms if no complete
/// data is received
/// @param ms Timeout in milliseconds; 0 = no timeout
/// @return 0 or -errno
int TCP_setReadTimeout(const TCPConnection *conn, uint32_t ms);

#endif // __TCP_CONN_H__
