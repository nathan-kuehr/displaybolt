#include "waker.h"
#include "fd.h"

#include <errno.h>

#include <stdint.h>
#include <unistd.h>
#include <poll.h>
#include <time.h>
#include <limits.h>

#define NO_DEADLINE ((int64_t) -1)

Milliseconds nowMs(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (Milliseconds) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
static int remainingMs(Milliseconds deadline) {
    if (deadline < 0) return -1;

    int64_t left = deadline - nowMs();
    if (left <= 0) return 0;
    return left > INT_MAX ? INT_MAX : (int) left;
}


int Waker_init(Waker *w) {
    if (!w) return -EINVAL;

    int err, fds[2];
    if (pipe(fds)) return -errno;

    // Configure the fds
    if ((err = configureFd(fds[0])) || (err = configureFd(fds[1]))) {
        goto fail;
    }

    *w = (Waker){.poll = fds[0], .wake = fds[1], .init = true};
    return 0;
fail:
    close(fds[0]);
    close(fds[1]);
    return err;
}

void Waker_close(Waker *w) {
    if (w && w->init) {
        close(w->poll);
        close(w->wake);
        *w = (Waker){0};
    }
}

void Waker_wake(const Waker *w) {
    if (w && w->init) {
        int err = errno;
        write(w->wake, &(uint8_t){0}, 1);
        errno = err;
    }
}

int Waker_wait(const Waker *w, int fd) {
    return Waker_waitUntil(w, fd, NO_DEADLINE);
}

int Waker_waitUntil(const Waker *w, int fd, Milliseconds deadline) {
    if (!w || !w->init || fd < 0) return -EINVAL;

    struct pollfd fds[2] = {{.fd = fd, .events = POLLIN},
                            {.fd = w->poll, .events = POLLIN}};

    for (;;) {
        int r = poll(fds, 2, remainingMs(deadline));

        if (r < 0) {
            if (errno == EINTR) continue;
            return -errno;
        }
        if (r == 0) return -ETIMEDOUT;
        if (fds[1].revents & POLLIN) return -ECANCELED;
        if (fds[0].revents) return 0;
        // ^ Maybe POLLERR is set but we don't know the reason yet -> let next
        // library call fail and check errno there
    }
}
int Waker_waitFor(const Waker *w, int fd, Milliseconds duration) {
    return Waker_waitUntil(w, fd, duration < 0 ? -1 : nowMs() + duration);
}
