#include "netio.h"

#include <errno.h>
#include <unistd.h>

ssize_t readn(int fd, void *buf, size_t count)
{
    size_t done = 0;
    unsigned char *cursor = buf;

    while (done < count) {
        ssize_t n = read(fd, cursor + done, count - done);

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            break;
        }
        done += (size_t)n;
    }
    return (ssize_t)done;
}

ssize_t writen(int fd, const void *buf, size_t count)
{
    size_t done = 0;
    const unsigned char *cursor = buf;

    while (done < count) {
        ssize_t n = write(fd, cursor + done, count - done);

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        done += (size_t)n;
    }
    return (ssize_t)done;
}
