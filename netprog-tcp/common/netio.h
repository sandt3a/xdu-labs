#ifndef NETPROG_NETIO_H
#define NETPROG_NETIO_H

#include <stddef.h>
#include <sys/types.h>

/*
 * Read exactly count bytes unless EOF or an error happens.
 * Returns count on success, a short count on EOF, -1 on error.
 */
ssize_t readn(int fd, void *buf, size_t count);

/*
 * Write exactly count bytes unless an error happens.
 * Returns count on success, -1 on error.
 */
ssize_t writen(int fd, const void *buf, size_t count);

#endif
