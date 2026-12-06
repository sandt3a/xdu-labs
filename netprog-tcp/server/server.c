#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "protocol.h"

#define DEFAULT_PORT 8888
#define DEFAULT_DATA_DIR "./data"

static void log_line(const char *level, const char *fmt, ...)
{
    char stamp[32];
    struct tm tm_now;
    time_t now = time(NULL);
    va_list ap;

    localtime_r(&now, &tm_now);
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tm_now);
    printf("[%s] [%s] [pid %ld] ", stamp, level, (long)getpid());
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

#define log_info(...) log_line("INFO", __VA_ARGS__)
#define log_error(...) log_line("ERROR", __VA_ARGS__)

static void on_sigchld(int signo)
{
    (void)signo;
}

static void install_signal_handlers(void)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigchld;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_NOCLDSTOP; /* no SA_RESTART: poll() must be interrupted */
    sigaction(SIGCHLD, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
}

static void reap_children(void)
{
    pid_t pid;
    int status;

    for (;;) {
        pid = waitpid(-1, &status, WNOHANG);
        if (pid <= 0) {
            return;
        }
        if (WIFEXITED(status)) {
            log_info("child %ld exited with status %d", (long)pid,
                     WEXITSTATUS(status));
        } else if (WIFSIGNALED(status)) {
            log_info("child %ld killed by signal %d", (long)pid,
                     WTERMSIG(status));
        }
    }
}

static int create_listen_socket(int port, int *actual_port)
{
    int fd;
    int one = 1;
    struct sockaddr_in addr;
    socklen_t addr_len = sizeof(addr);

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        log_error("socket failed: %s", strerror(errno));
        return -1;
    }
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) < 0) {
        log_error("setsockopt SO_REUSEADDR failed: %s", strerror(errno));
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        log_error("bind port %d failed: %s", port, strerror(errno));
        close(fd);
        return -1;
    }
    if (listen(fd, 64) < 0) {
        log_error("listen failed: %s", strerror(errno));
        close(fd);
        return -1;
    }
    if (getsockname(fd, (struct sockaddr *)&addr, &addr_len) == 0) {
        *actual_port = ntohs(addr.sin_port);
    } else {
        *actual_port = port;
    }
    return fd;
}

static void handle_client(int fd, const char *ip, unsigned int peer_port,
                          const char *data_dir)
{
    static struct student record; /* exactly one struct student per process */
    uint8_t payload[PROTO_MAX_PAYLOAD];

    log_info("client %s:%u connected", ip, peer_port);

    for (;;) {
        struct proto_message msg;
        int index;
        char path[1024];
        int rc;

        rc = proto_recv(fd, &msg, payload, sizeof(payload));
        if (rc == 0) {
            log_info("client %s:%u sent FIN, closing", ip, peer_port);
            break;
        }
        if (rc < 0) {
            log_error("client %s:%u protocol or read error, closing", ip,
                      peer_port);
            break;
        }

        if (msg.type != PROTO_MSG_REQUEST) {
            log_error("client %s:%u sent unsupported message type %u", ip,
                      peer_port, (unsigned)msg.type);
            proto_send_error(fd, msg.seq, PROTO_ERR_BAD_MESSAGE,
                             "expected request");
            continue;
        }
        if (proto_decode_request(payload, msg.length, &index) < 0) {
            log_error("client %s:%u sent malformed request", ip, peer_port);
            proto_send_error(fd, msg.seq, PROTO_ERR_BAD_REQUEST,
                             "malformed request");
            continue;
        }

        log_info("received request seq=%u index=%d from %s:%u",
                 (unsigned)msg.seq, index, ip, peer_port);

        snprintf(path, sizeof(path), "%s/%d", data_dir, index);
        if (student_load_record(path, index, &record) < 0) {
            log_error("student index %d not found in %s", index, path);
            proto_send_error(fd, msg.seq, PROTO_ERR_NO_SUCH_STUDENT,
                             "student not found");
            continue;
        }

        log_info("loaded one record: index=%d name=%s id=%lld class=%d "
                 "grade=%.1f image_bytes=%zu",
                 record.index, record.name, record.ID, record.class,
                 record.grade, strlen(record.image));

        if (proto_send_response(fd, msg.seq, &record) < 0) {
            log_error("failed to send response for seq=%u index=%d",
                      (unsigned)msg.seq, index);
            break;
        }
        log_info("sent response seq=%u index=%d to %s:%u",
                 (unsigned)msg.seq, index, ip, peer_port);
    }
}

int main(int argc, char **argv)
{
    int port = DEFAULT_PORT;
    int actual_port = DEFAULT_PORT;
    const char *data_dir = DEFAULT_DATA_DIR;
    int listen_fd;

    if (argc > 1) {
        port = atoi(argv[1]);
    }
    if (argc > 2) {
        data_dir = argv[2];
    }
    if (port < 0 || port > 65535) {
        fprintf(stderr, "usage: %s [port] [data_dir]\n", argv[0]);
        return 1;
    }

    install_signal_handlers();

    listen_fd = create_listen_socket(port, &actual_port);
    if (listen_fd < 0) {
        return 1;
    }

    log_info("server listening on 0.0.0.0:%d, data_dir=%s", actual_port,
             data_dir);

    for (;;) {
        struct pollfd pfd;
        struct sockaddr_in peer;
        socklen_t peer_len = sizeof(peer);
        char ip[INET_ADDRSTRLEN] = "?";
        unsigned int peer_port;
        int conn;
        pid_t pid;
        int ready;

        reap_children();

        pfd.fd = listen_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        ready = poll(&pfd, 1, 1000);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            log_error("poll failed: %s", strerror(errno));
            continue;
        }
        if (ready == 0) {
            continue;
        }

        memset(&peer, 0, sizeof(peer));
        conn = accept(listen_fd, (struct sockaddr *)&peer, &peer_len);
        if (conn < 0) {
            if (errno == EINTR) {
                continue;
            }
            log_error("accept failed: %s", strerror(errno));
            continue;
        }

        inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof(ip));
        peer_port = (unsigned int)ntohs(peer.sin_port);
        log_info("accepted connection from %s:%u", ip, peer_port);

        pid = fork();
        if (pid == 0) {
            close(listen_fd);
            signal(SIGCHLD, SIG_DFL);
            log_info("child %ld handling client %s:%u", (long)getpid(), ip,
                     peer_port);
            handle_client(conn, ip, peer_port, data_dir);
            close(conn);
            log_info("child %ld finished and closes the socket", (long)getpid());
            _exit(0);
        }
        if (pid < 0) {
            log_error("fork failed: %s", strerror(errno));
            close(conn);
            continue;
        }

        log_info("forked child %ld for client %s:%u", (long)pid, ip,
                 peer_port);
        close(conn);
    }

    close(listen_fd);
    return 0;
}
