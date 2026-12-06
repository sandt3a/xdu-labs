#include <ctype.h>
#include <errno.h>
#include <netdb.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include "protocol.h"

#define DEFAULT_HOST "127.0.0.1"
#define DEFAULT_PORT 8888
#define MAX_UNIQUE_STUDENTS 128

/* Exactly one struct student instance exists in this process. */
static struct student g_student;
static int g_uniq_index[MAX_UNIQUE_STUDENTS];
static long long g_uniq_id[MAX_UNIQUE_STUDENTS];
static double g_uniq_grade[MAX_UNIQUE_STUDENTS];
static int g_uniq_count;

static void log_line(const char *level, const char *fmt, ...)
{
    va_list ap;

    fprintf(stderr, "[client] [%s] ", level);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    fflush(stderr);
}

#define log_info(...) log_line("INFO", __VA_ARGS__)
#define log_error(...) log_line("ERROR", __VA_ARGS__)

static char *trim_line(char *s)
{
    char *end;

    while (*s != '\0' && isspace((unsigned char)*s)) {
        s++;
    }
    end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) {
        *--end = '\0';
    }
    return s;
}

static int connect_to(const char *host, int port)
{
    struct addrinfo hints;
    struct addrinfo *result = NULL;
    struct addrinfo *ai;
    char service[16];
    int fd = -1;
    int rc;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(service, sizeof(service), "%d", port);

    rc = getaddrinfo(host, service, &hints, &result);
    if (rc != 0) {
        log_error("getaddrinfo(%s) failed: %s", host, gai_strerror(rc));
        return -1;
    }

    for (ai = result; ai != NULL; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) {
            continue;
        }
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) {
            break;
        }
        close(fd);
        fd = -1;
    }
    freeaddrinfo(result);

    if (fd < 0) {
        log_error("could not connect to %s:%d", host, port);
        return -1;
    }
    log_info("connected to server %s:%d", host, port);
    return fd;
}

static void remember_student(const struct student *st)
{
    int i;

    for (i = 0; i < g_uniq_count; i++) {
        if (g_uniq_index[i] == st->index) {
            if (g_uniq_id[i] != st->ID) {
                log_error("index %d arrived with conflicting IDs %lld and %lld",
                          st->index, g_uniq_id[i], st->ID);
            }
            log_info("duplicate student index=%d ignored for ranking", st->index);
            return;
        }
    }
    if (g_uniq_count >= MAX_UNIQUE_STUDENTS) {
        log_error("too many unique students, dropping index=%d", st->index);
        return;
    }

    g_uniq_index[g_uniq_count] = st->index;
    g_uniq_id[g_uniq_count] = st->ID;
    g_uniq_grade[g_uniq_count] = st->grade;
    g_uniq_count++;
}

static void sort_unique_by_grade(void)
{
    int i;
    int j;

    /* Same ascending grade order as checkdata.c. */
    for (i = 0; i + 1 < g_uniq_count; i++) {
        for (j = i + 1; j < g_uniq_count; j++) {
            if (g_uniq_grade[i] > g_uniq_grade[j]) {
                double temp_grade = g_uniq_grade[i];
                int temp_index = g_uniq_index[i];
                long long temp_id = g_uniq_id[i];

                g_uniq_grade[i] = g_uniq_grade[j];
                g_uniq_grade[j] = temp_grade;
                g_uniq_index[i] = g_uniq_index[j];
                g_uniq_index[j] = temp_index;
                g_uniq_id[i] = g_uniq_id[j];
                g_uniq_id[j] = temp_id;
            }
        }
    }
}

static int request_student(int fd, uint32_t seq, int index)
{
    struct proto_message msg;
    uint8_t payload[PROTO_MAX_PAYLOAD];
    char path[1024];
    int rc;

    log_info("sending request seq=%u index=%d", (unsigned)seq, index);
    if (proto_send_request(fd, seq, index) < 0) {
        log_error("failed to send request: %s", strerror(errno));
        return -1;
    }

    rc = proto_recv(fd, &msg, payload, sizeof(payload));
    if (rc == 0) {
        log_error("server closed the connection before responding");
        return -1;
    }
    if (rc < 0) {
        log_error("failed to receive response (I/O or protocol error)");
        return -1;
    }
    if (msg.seq != seq) {
        log_error("response seq=%u does not match request seq=%u",
                  (unsigned)msg.seq, (unsigned)seq);
        return -1;
    }
    if (msg.type == PROTO_MSG_ERROR) {
        int code = 0;
        char text[PROTO_MAX_ERROR_TEXT + 1];

        text[0] = '\0';
        proto_decode_error(payload, msg.length, &code, text, sizeof(text));
        log_error("server error code=%d: %s", code, text);
        return 0;
    }
    if (msg.type != PROTO_MSG_RESPONSE) {
        log_error("unexpected message type %u", (unsigned)msg.type);
        return -1;
    }
    if (proto_decode_response(payload, msg.length, &g_student) < 0) {
        log_error("malformed student response");
        return -1;
    }
    if (g_student.index != index) {
        log_error("response index=%d does not match request index=%d",
                  g_student.index, index);
        return -1;
    }

    if (student_write_local_file(".", &g_student, path, sizeof(path)) < 0) {
        log_error("failed to write local file %s", path);
        return -1;
    }
    log_info("received response seq=%u index=%d name=%s grade=%.1f, wrote %s",
             (unsigned)seq, g_student.index, g_student.name, g_student.grade,
             path);
    remember_student(&g_student);
    return 0;
}

int main(int argc, char **argv)
{
    const char *host = DEFAULT_HOST;
    int port = DEFAULT_PORT;
    int fd;
    uint32_t seq = 0;
    char line[256];
    int got_close = 0;
    int have_order = 0;
    int have_byte = 0;
    int order = 0;
    int byte = 0;
    char base[96];
    char path[1024];
    size_t image_len;

    if (argc > 1) {
        host = argv[1];
    }
    if (argc > 2) {
        port = atoi(argv[2]);
    }

    signal(SIGPIPE, SIG_IGN);
    log_info("client starting, target %s:%d", host, port);
    log_info("connecting to server %s:%d", host, port);

    fd = connect_to(host, port);
    if (fd < 0) {
        return 1;
    }

    while (!got_close && fgets(line, sizeof(line), stdin) != NULL) {
        char *command = trim_line(line);
        char *save = NULL;
        char *token;

        if (command[0] == '\0') {
            continue;
        }

        /*
         * Accept one integer per line as well as a pasted whitespace-separated
         * list (checkdata prints several request numbers per line). Tokens are
         * still sent strictly one at a time, waiting for each response.
         */
        for (token = strtok_r(command, " \t\r\n", &save); token != NULL;
             token = strtok_r(NULL, " \t\r\n", &save)) {
            char *end = NULL;
            long value;

            if (strcmp(token, ":close") == 0) {
                got_close = 1;
                /*
                 * The teacher normally enters :close alone, but accepting
                 * "order byte" on the same line is harmless and avoids losing
                 * tokens that are already in this line buffer.
                 */
                while ((token = strtok_r(NULL, " \t\r\n", &save)) != NULL) {
                    char *extra_end = NULL;
                    long extra;

                    errno = 0;
                    extra = strtol(token, &extra_end, 10);
                    if (extra_end == token || errno != 0 ||
                        *extra_end != '\0') {
                        log_error("ignoring token after :close: %s", token);
                        continue;
                    }
                    if (!have_order) {
                        order = (int)extra;
                        have_order = 1;
                    } else if (!have_byte) {
                        byte = (int)extra;
                        have_byte = 1;
                    } else {
                        log_error("ignoring extra token after :close: %s",
                                  token);
                    }
                }
                break;
            }

            errno = 0;
            value = strtol(token, &end, 10);
            if (end == token || errno != 0 || *end != '\0') {
                log_error("ignoring non-integer input: %s", token);
                continue;
            }

            seq++;
            if (request_student(fd, seq, (int)value) < 0) {
                close(fd);
                return 1;
            }
        }
    }

    if (!got_close) {
        log_info("stdin ended without :close");
    }
    log_info("closing socket (sending FIN)");
    close(fd);

    log_info("socket closed; waiting for order and byte on stdin");
    if (!have_order && scanf("%d", &order) != 1) {
        log_error("failed to read order");
        return 1;
    }
    if (!have_byte && scanf("%d", &byte) != 1) {
        log_error("failed to read byte");
        return 1;
    }
    log_info("read order=%d byte=%d, unique students=%d", order, byte,
             g_uniq_count);

    sort_unique_by_grade();
    if (order < 0 || order >= g_uniq_count) {
        log_error("order=%d is out of range for %d unique students", order,
                  g_uniq_count);
        return 1;
    }

    student_local_filename(base, sizeof(base), g_uniq_id[order],
                           g_uniq_index[order]);
    snprintf(path, sizeof(path), "./%s", base);
    if (student_read_local_file(path, &g_student) < 0) {
        log_error("failed to reload the selected local file %s", path);
        return 1;
    }

    image_len = strlen(g_student.image);
    if (byte < 0 || (size_t)(3 * byte + 1) >= image_len) {
        log_error("byte=%d is out of range for image length %zu", byte,
                  image_len);
        return 1;
    }

    log_info("printing grade rank %d from %s", order, path);
    student_print_item(&g_student, byte);
    return 0;
}
