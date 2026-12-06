#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "udp_proto.h"

#define CLIENT_QUEUE_CAP 64

struct pkt_queue {
    struct udp_packet items[CLIENT_QUEUE_CAP];
    int head;
    int count;
};

static char g_self[UDP_NAME_MAX];
static FILE *g_files[3];
static int g_file_index;
static struct pkt_queue g_outq;
static uint32_t g_out_seq;
static uint32_t g_in_seq;
static int g_has_inflight;
static struct udp_packet g_inflight;
static long long g_deadline_ms;
static int g_retries;
static int g_cache_done;
static int g_logout_done;
static int g_gave_up;

static void log_msg(const char *fmt, ...)
{
    va_list ap;

    if (g_self[0] != '\0')
        printf("[client %s] ", g_self);
    else
        printf("[client] ");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
}

static long long now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int pq_push(struct pkt_queue *q, const struct udp_packet *p)
{
    if (q->count >= CLIENT_QUEUE_CAP)
        return -1;
    q->items[(q->head + q->count) % CLIENT_QUEUE_CAP] = *p;
    q->count++;
    return 0;
}

static int pq_pop(struct pkt_queue *q, struct udp_packet *p)
{
    if (q->count <= 0)
        return -1;
    *p = q->items[q->head];
    q->head = (q->head + 1) % CLIENT_QUEUE_CAP;
    q->count--;
    return 0;
}

static void fill_packet(struct udp_packet *p, uint8_t type, char to,
                        const char *data)
{
    memset(p, 0, sizeof(*p));
    p->magic = UDP_CHAT_MAGIC;
    p->type = type;
    snprintf(p->from, sizeof(p->from), "%s", g_self);
    if (to != '\0') {
        p->to[0] = to;
        p->to[1] = '\0';
    }
    if (data != NULL)
        snprintf(p->data, sizeof(p->data), "%s", data);
}

static int enqueue_packet(uint8_t type, char to, const char *data)
{
    struct udp_packet p;

    fill_packet(&p, type, to, data);
    if (pq_push(&g_outq, &p) < 0) {
        log_msg("outq full");
        return -1;
    }
    return 0;
}

static void sim_send(int fd, const struct udp_packet *p)
{
    ssize_t n;

    if ((rand() % 2) == 0) {
        log_msg("drop type=%u seq=%u ack=%u", (unsigned)p->type,
                (unsigned)p->seq, (unsigned)p->ack);
        return;
    }
    n = send(fd, p, sizeof(*p), 0);
    if (n != (ssize_t)sizeof(*p)) {
        log_msg("send failed: %s", strerror(errno));
        return;
    }
    log_msg("send type=%u seq=%u ack=%u", (unsigned)p->type,
            (unsigned)p->seq, (unsigned)p->ack);
}

static void send_ack(int fd, uint32_t ack)
{
    struct udp_packet p;

    fill_packet(&p, UDP_MSG_ACK, '\0', NULL);
    p.ack = ack;
    sim_send(fd, &p);
}

static void pump(int fd)
{
    struct udp_packet p;

    if (g_has_inflight) {
        if (now_ms() < g_deadline_ms)
            return;
        if (g_retries >= UDP_MAX_RETRIES) {
            log_msg("give up type=%u seq=%u", (unsigned)g_inflight.type,
                    (unsigned)g_inflight.seq);
            g_has_inflight = 0;
            g_gave_up = 1;
            return;
        }
        g_retries++;
        g_deadline_ms = now_ms() + UDP_RETRANSMIT_MS;
        log_msg("retry type=%u seq=%u try=%d", (unsigned)g_inflight.type,
                (unsigned)g_inflight.seq, g_retries);
        sim_send(fd, &g_inflight);
        return;
    }

    if (g_outq.count <= 0)
        return;
    pq_pop(&g_outq, &p);
    p.seq = g_out_seq++;
    p.ack = 0;
    p.magic = UDP_CHAT_MAGIC;
    g_inflight = p;
    g_has_inflight = 1;
    g_retries = 0;
    g_deadline_ms = now_ms() + UDP_RETRANSMIT_MS;
    log_msg("start type=%u seq=%u", (unsigned)p.type, (unsigned)p.seq);
    sim_send(fd, &p);
}

static void open_output_files(void)
{
    int i;

    for (i = 0; i < 3; i++) {
        char path[3];
        char peer = (char)('A' + i);

        if (peer == g_self[0])
            continue;
        path[0] = g_self[0];
        path[1] = peer;
        path[2] = '\0';
        g_files[i] = fopen(path, "w");
        if (g_files[i] == NULL) {
            perror(path);
            exit(1);
        }
    }
}

static void close_output_files(void)
{
    int i;

    for (i = 0; i < 3; i++) {
        if (g_files[i] != NULL) {
            fclose(g_files[i]);
            g_files[i] = NULL;
        }
    }
}

static void write_record(char peer, const char *from, const char *data)
{
    FILE *f;
    int idx;

    if (peer < 'A' || peer > 'C')
        return;
    idx = peer - 'A';
    f = g_files[idx];
    if (f == NULL)
        return;
    fprintf(f, "%c:%s\n", from[0], data);
    fflush(f);
}

static int read_data_file(int file_index)
{
    char path[64];
    char sender;
    char receiver;
    char data[UDP_DATA_MAX];
    FILE *fp;
    int count = 0;

    snprintf(path, sizeof(path), "data/%d", file_index);
    fp = fopen(path, "r");
    if (fp == NULL) {
        log_msg("open %s failed: %s", path, strerror(errno));
        return -1;
    }

    while (fscanf(fp, " %c %c %63s", &sender, &receiver, data) == 3) {
        if (sender != g_self[0])
            continue;
        if (receiver < 'A' || receiver > 'C') {
            log_msg("skip bad receiver %c", receiver);
            continue;
        }
        if (enqueue_packet(UDP_MSG_DATA, receiver, data) < 0) {
            fclose(fp);
            return -1;
        }
        write_record(receiver, g_self, data);
        log_msg("queue %s -> %c", data, receiver);
        count++;
    }

    fclose(fp);
    log_msg("data/%d: %d messages queued", file_index, count);
    return 0;
}

static void app_handle(const struct udp_packet *p)
{
    switch (p->type) {
    case UDP_MSG_LOGIN_OK:
        log_msg("login accepted");
        break;
    case UDP_MSG_FORWARD:
        log_msg("recv %s from %s", p->data, p->from);
        write_record(p->from[0], p->from, p->data);
        break;
    case UDP_MSG_CACHE_END:
        log_msg("cache drained");
        if (!g_cache_done) {
            g_cache_done = 1;
            if (read_data_file(g_file_index) < 0)
                g_gave_up = 1;
        }
        break;
    case UDP_MSG_LOGOUT_OK:
        log_msg("logout complete");
        g_logout_done = 1;
        break;
    default:
        log_msg("ignore app type %u", (unsigned)p->type);
        break;
    }
}

static void handle_packet(int fd, const struct udp_packet *p)
{
    if (p->type == UDP_MSG_ACK) {
        if (g_has_inflight && p->ack == g_inflight.seq) {
            log_msg("ack seq=%u", (unsigned)p->ack);
            g_has_inflight = 0;
        } else {
            log_msg("ack %u ignored", (unsigned)p->ack);
        }
        return;
    }

    if (p->seq == g_in_seq) {
        g_in_seq++;
        app_handle(p);
        send_ack(fd, p->seq);
    } else if (p->seq < g_in_seq) {
        log_msg("dup type=%u seq=%u expected=%u", (unsigned)p->type,
                (unsigned)p->seq, (unsigned)g_in_seq);
        send_ack(fd, p->seq);
    } else {
        log_msg("out-of-order type=%u seq=%u expected=%u", (unsigned)p->type,
                (unsigned)p->seq, (unsigned)g_in_seq);
    }
}

static int recv_packet(int fd, struct udp_packet *p)
{
    ssize_t n = recv(fd, p, sizeof(*p), 0);

    if (n < 0)
        return -1;
    if (n != (ssize_t)sizeof(*p) || p->magic != UDP_CHAT_MAGIC)
        return 0;
    p->from[sizeof(p->from) - 1] = '\0';
    p->to[sizeof(p->to) - 1] = '\0';
    p->data[sizeof(p->data) - 1] = '\0';
    return 1;
}

static int wait_readable(int fd, int timeout_ms)
{
    fd_set rfds;
    struct timeval tv;
    int r;

    FD_ZERO(&rfds);
    FD_SET(fd, &rfds);
    tv.tv_sec = 0;
    tv.tv_usec = timeout_ms * 1000;
    r = select(fd + 1, &rfds, NULL, NULL, &tv);
    if (r < 0)
        return errno == EINTR ? 0 : -1;
    return r > 0 && FD_ISSET(fd, &rfds);
}

static int login_loop(int fd)
{
    long long deadline = now_ms() + 30000;

    while (!g_gave_up) {
        int r;

        pump(fd);
        if (g_cache_done && g_outq.count == 0 && !g_has_inflight)
            return 0;
        if (now_ms() > deadline) {
            log_msg("login timeout");
            return -1;
        }

        r = wait_readable(fd, 10);
        if (r < 0) {
            log_msg("select failed: %s", strerror(errno));
            return -1;
        }
        if (r > 0) {
            struct udp_packet p;
            int rr = recv_packet(fd, &p);

            if (rr < 0) {
                log_msg("recv failed: %s", strerror(errno));
                return -1;
            }
            if (rr == 1)
                handle_packet(fd, &p);
        }
    }
    return -1;
}

static int command_loop(int fd)
{
    char line[256];
    int logout_requested = 0;
    long long logout_deadline = 0;

    printf("command> ");
    fflush(stdout);

    while (!g_logout_done && !g_gave_up) {
        fd_set rfds;
        struct timeval tv;
        int maxfd;
        int r;

        pump(fd);
        if (logout_requested && now_ms() > logout_deadline) {
            log_msg("logout timeout");
            return -1;
        }

        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);
        if (!logout_requested)
            FD_SET(STDIN_FILENO, &rfds);
        maxfd = fd > STDIN_FILENO ? fd : STDIN_FILENO;
        tv.tv_sec = 0;
        tv.tv_usec = 10000;
        r = select(maxfd + 1, &rfds, NULL, NULL, &tv);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            log_msg("select failed: %s", strerror(errno));
            return -1;
        }
        if (r == 0)
            continue;

        if (FD_ISSET(fd, &rfds)) {
            struct udp_packet p;
            int rr = recv_packet(fd, &p);

            if (rr < 0) {
                log_msg("recv failed: %s", strerror(errno));
                return -1;
            }
            if (rr == 1)
                handle_packet(fd, &p);
        }

        if (!logout_requested && FD_ISSET(STDIN_FILENO, &rfds)) {
            if (fgets(line, sizeof(line), stdin) == NULL)
                return -1;
            if (strstr(line, "logout") != NULL) {
                if (enqueue_packet(UDP_MSG_LOGOUT, '\0', NULL) < 0)
                    return -1;
                logout_requested = 1;
                logout_deadline = now_ms() + 30000;
                log_msg("logout queued");
            } else {
                log_msg("unknown command");
                printf("command> ");
                fflush(stdout);
            }
        }
    }

    if (g_gave_up)
        return -1;

    {
        long long end = now_ms() + 300;

        while (now_ms() < end && !g_gave_up) {
            int r = wait_readable(fd, 10);

            pump(fd);
            if (r < 0)
                break;
            if (r > 0) {
                struct udp_packet p;
                int rr = recv_packet(fd, &p);

                if (rr == 1)
                    handle_packet(fd, &p);
                else if (rr < 0)
                    break;
            }
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *host = argc > 1 ? argv[1] : "127.0.0.1";
    int port = argc > 2 ? atoi(argv[2]) : UDP_CHAT_PORT;
    struct sockaddr_in server;
    char line[256];
    char cmd[16];
    int fd;
    int rc = 1;

    srand((unsigned)time(NULL) ^ (unsigned)getpid());
    setvbuf(stdin, NULL, _IONBF, 0);

    printf("login> ");
    fflush(stdout);
    if (fgets(line, sizeof(line), stdin) == NULL)
        return 1;
    if (sscanf(line, "%15s %15s %d", g_self, cmd, &g_file_index) != 3 ||
        strcmp(cmd, "login") != 0) {
        printf("usage: <A|B|C> login <0-9>\n");
        return 1;
    }
    if (strlen(g_self) != 1 || g_self[0] < 'A' || g_self[0] > 'C' ||
        g_file_index < 0 || g_file_index > 9) {
        printf("invalid login: %s\n", line);
        return 1;
    }

    open_output_files();

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("socket");
        close_output_files();
        return 1;
    }

    memset(&server, 0, sizeof(server));
    server.sin_family = AF_INET;
    server.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &server.sin_addr) != 1) {
        fprintf(stderr, "invalid server address: %s\n", host);
        close(fd);
        close_output_files();
        return 1;
    }
    if (connect(fd, (struct sockaddr *)&server, sizeof(server)) < 0) {
        perror("connect");
        close(fd);
        close_output_files();
        return 1;
    }

    if (enqueue_packet(UDP_MSG_LOGIN, '\0', NULL) < 0)
        goto out;
    log_msg("login queued");

    if (login_loop(fd) < 0)
        goto out;
    log_msg("login phase complete");

    if (command_loop(fd) < 0)
        goto out;
    log_msg("bye");
    rc = 0;

out:
    close(fd);
    close_output_files();
    return rc;
}
