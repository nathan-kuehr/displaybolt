#ifndef __FD_H__
#define __FD_H__

#include <errno.h>
#include <fcntl.h>

/// @brief Sets O_NONBLOCK and FD_CLOEXEC on @p fd
/// @return 0 or -errno
inline static int configureFd(int fd) {
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0
        || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
        return -errno;
    return 0;
}

#endif // __FD_H__
