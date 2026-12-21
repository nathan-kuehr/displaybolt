#ifndef __TCP_CONN_H__
#define __TCP_CONN_H__

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TCP_PEERNAME_BUFSIZE 50
#define TCP_SERVICE_BUFSIZE  10

/// @brief Listening server handle
typedef struct TCPServer TCPServer;

typedef struct TCPConnection {
    int  s;
    char peer[TCP_PEERNAME_BUFSIZE];
    char service[TCP_SERVICE_BUFSIZE];
} TCPConnection;

/// @brief Called for each connection, passing @p data; the connection is then
/// closed
/// @return true = wait for the next connection, false = terminate the server
typedef bool (*TCP_DispatchFn)(const TCPConnection *, void *data);

/// @brief Opens a listening socket on @p port
/// @return Server handle or NULL if an error occurs
TCPServer *TCP_open(uint16_t port);
/// @brief Closes the listening socket and frees the handle
/// @note Not thread-safe!
void TCP_close(TCPServer *s);

/// @brief Accepts connections one after another and passes each one, plus @p
/// data, to @p dispatch
/// @note Blocking, until dispatch returns false, TCP_stop or an error
/// @note Thread-safe
/// @return 0 if dispatch -> false or the server was stopped; otherwise -errno
int TCP_run(TCPServer *server, TCP_DispatchFn dispatch, void *data);
/// @brief Terminates TCP_run, waking up a blocked accept or TCP_read
/// @note Thread-safe and signal-safe
/// @note Final: the server cannot be run again afterwards
/// @note Sets the flag given to TCP_setStopFlag, if any
void TCP_stop(TCPServer *server);
/// @brief Uses @p flag as stop flag instead of the server's own one
/// @param flag Must stay valid until TCP_close or the next call; NULL = back to
/// the server's own flag
void TCP_setStopFlag(TCPServer *server, atomic_bool *flag);
/// @brief Returns the stop flag currently in use
atomic_bool *TCP_getStopFlag(TCPServer *server);


/// @brief Reads exactly @p n Bytes from open @p conn
/// @return 0, -ECONNRESET if the other end has closed the connection,
/// -ECANCELED after TCP_stop, -ETIMEDOUT, otherwise -errno
int TCP_read(const TCPConnection *conn, void *dest, size_t n);
/// @brief Causes TCP_read to abort with -ETIMEDOUT if no data arrives for @p ms
/// @param ms Timeout in milliseconds; 0 = no timeout
/// @return 0 or -errno
int TCP_setReadTimeout(const TCPConnection *conn, uint32_t ms);

#endif // __TCP_CONN_H__
