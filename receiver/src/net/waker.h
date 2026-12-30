#ifndef __WAKER_H__
#define __WAKER_H__

#include <stdbool.h>
#include <stdint.h>

typedef int64_t Milliseconds;

/// @brief Wakes a blocked poll from another thread or a signal handler
typedef struct Waker {
    int  poll;
    int  wake;
    bool init;
} Waker;


/// @brief Monotonic time
Milliseconds nowMs(void);

/// @brief Initializer
/// @return 0 or -errno
int Waker_init(Waker *w);
/// @brief Closes the waker
/// @note Not thread-safe!
void Waker_close(Waker *w);

/// @brief Cancels all current and future waits
/// @note Thread-safe and signal-safe
void Waker_wake(const Waker *w);

/// @brief Waits until @p fd is readable
/// @return 0, -ECANCELED once woken, otherwise -errno
int Waker_wait(const Waker *w, int fd);
/// @brief Like Waker_wait, but -ETIMEDOUT at @p deadline (see nowMs; < 0 =
/// none)
int Waker_waitUntil(const Waker *w, int fd, Milliseconds deadline);
/// @brief Like Waker_wait, but -ETIMEDOUT after @p duration (< 0 = no timeout)
int Waker_waitFor(const Waker *w, int fd, Milliseconds duration);


#endif //__WAKER_H__
