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

#define MAX_CLIENTS 32
#define QUEUE_CAP 128

struct pending_msg {
    char from[UDP_NAME_MAX];
    char data[UDP_DATA_MAX];
};

struct msg_queue {
    struct pending_msg items[QUEUE_CAP];
    int head;
    int count;
};

struct pkt_queue {
    struct udp_packet items[QUEUE_CAP];
    int head;
    int count;
};

struct client {
    char name[UDP_NAME_MAX];
    struct sockaddr_in addr;
    int online;
    int logging_out;
    uint32_t in_seq;
    uint32_t out_seq;
    int has_inflight;
    struct udp_packet inflight;
    long long deadline_ms;
    int retries;
    struct pkt_queue outq;
    struct msg_queue cache;
};

static struct client clients[MAX_CLIENTS];
static int client_count;

static void log_msg(const char *fmt, ...)
{
    va_list ap;

    printf("[server] ");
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
    if (q->count >= QUEUE_CAP)
        return -1;
    q->items[(q->head + q->count) % QUEUE_CAP] = *p;
    q->count++;
    return 0;
}

static int pq_pop(struct pkt_queue *q, struct udp_packet *p)
{
    if (q->count <= 0)
        return -1;
    *p = q->items[q->head];
    q->head = (q->head + 1) % QUEUE_CAP;
    q->count--;
    return 0;
}

static int mq_push(struct msg_queue *q, const struct pending_msg *m)
{
    if (q->count >= QUEUE_CAP)
        return -1;
    q->items[(q->head + q->count) % QUEUE_CAP] = *m;
    q->count++;
    return 0;
}

static int mq_pop(struct msg_queue *q, struct pending_msg *m)
{
    if (q->count <= 0)
        return -1;
    *m = q->items[q->head];
    q->head = (q->head + 1) % QUEUE_CAP;
    q->count--;
    return 0;
}

static struct client *find_client(const char *name)
{
    int i;

    for (i = 0; i < client_count; i++) {
        if (strcmp(clients[i].name, name) == 0)
            return &clients[i];
    }
    return NULL;
}

static struct client *get_client(const char *name)
{
    struct client *c = find_client(name);

    if (c != NULL)
        return c;
    if (client_count >= MAX_CLIENTS) {
        log_msg("client table full, cannot add %s", name);
        return NULL;
    }
    c = &clients[client_count++];
    memset(c, 0, sizeof(*c));
    snprintf(c->name, sizeof(c->name), "%s", name);
    return c;
}

static void fill_packet(struct udp_packet *p, uint8_t type, const char *from,
                        const char *to, const char *data)
{
    memset(p, 0, sizeof(*p));
    p->magic = UDP_CHAT_MAGIC;
    p->type = type;
    snprintf(p->from, sizeof(p->from), "%s", from != NULL ? from : "");
    snprintf(p->to, sizeof(p->to), "%s", to != NULL ? to : "");
    snprintf(p->data, sizeof(p->data), "%s", data != NULL ? data : "");
}

static void sim_sendto(int fd, const struct sockaddr_in *to,
                       const struct udp_packet *p)
{
    ssize_t n;

    if ((rand() % 2) == 0) {
        log_msg("drop type=%u seq=%u ack=%u to=%s", (unsigned)p->type,
                (unsigned)p->seq, (unsigned)p->ack, p->to);
        return;
    }
    n = sendto(fd, p, sizeof(*p), 0, (const struct sockaddr *)to, sizeof(*to));
    if (n != (ssize_t)sizeof(*p)) {
        log_msg("sendto failed: %s", strerror(errno));
        return;
    }
    log_msg("send type=%u seq=%u ack=%u to=%s", (unsigned)p->type,
            (unsigned)p->seq, (unsigned)p->ack, p->to);
}

static void send_ack(int fd, const struct client *c, uint32_t ack)
{
    struct udp_packet p;

    if (c->addr.sin_family != AF_INET) {
        log_msg("no address for ACK to %s", c->name);
        return;
    }
    fill_packet(&p, UDP_MSG_ACK, "server", c->name, "");
    p.ack = ack;
    sim_sendto(fd, &c->addr, &p);
}

static int enqueue_packet(struct client *c, uint8_t type, const char *from,
                          const char *to, const char *data)
{
    struct udp_packet p;

    fill_packet(&p, type, from, to, data);
    if (pq_push(&c->outq, &p) < 0) {
        log_msg("outq full for %s", c->name);
        return -1;
    }
    return 0;
}

static void pump_client(int fd, struct client *c)
{
    struct udp_packet p;

    if (c->has_inflight) {
        if (now_ms() < c->deadline_ms)
            return;
        if (c->retries >= UDP_MAX_RETRIES) {
            log_msg("give up type=%u seq=%u to=%s", (unsigned)c->inflight.type,
                    (unsigned)c->inflight.seq, c->name);
            c->has_inflight = 0;
            return;
        }
        c->retries++;
        c->deadline_ms = now_ms() + UDP_RETRANSMIT_MS;
        log_msg("retry type=%u seq=%u to=%s try=%d", (unsigned)c->inflight.type,
                (unsigned)c->inflight.seq, c->name, c->retries);
        sim_sendto(fd, &c->addr, &c->inflight);
        return;
    }

    if (c->outq.count == 0)
        return;
    pq_pop(&c->outq, &p);
    p.seq = c->out_seq++;
    p.ack = 0;
    p.magic = UDP_CHAT_MAGIC;
    c->inflight = p;
    c->has_inflight = 1;
    c->retries = 0;
    c->deadline_ms = now_ms() + UDP_RETRANSMIT_MS;
    log_msg("start type=%u seq=%u to=%s", (unsigned)p.type, (unsigned)p.seq,
            c->name);
    sim_sendto(fd, &c->addr, &p);
}

static void handle_ack(struct client *c, uint32_t ack)
{
    if (!c->has_inflight) {
        log_msg("ack %u from %s, idle", (unsigned)ack, c->name);
        return;
    }
    if (c->inflight.seq != ack) {
        log_msg("ack %u from %s, inflight %u", (unsigned)ack, c->name,
                (unsigned)c->inflight.seq);
        return;
    }
    log_msg("ack seq=%u from %s", (unsigned)ack, c->name);
    if (c->inflight.type == UDP_MSG_LOGOUT_OK) {
        c->logging_out = 0;
        log_msg("logout %s complete", c->name);
    }
    c->has_inflight = 0;
}

static void handle_login(int fd, struct client *c,
                         const struct sockaddr_in *from)
{
    struct pending_msg m;
    int moved = 0;

    (void)fd;
    c->addr = *from;
    c->online = 1;
    c->logging_out = 0;
    log_msg("login %s from %s:%u", c->name, inet_ntoa(from->sin_addr),
            (unsigned)ntohs(from->sin_port));

    enqueue_packet(c, UDP_MSG_LOGIN_OK, "server", c->name, "");
    while (mq_pop(&c->cache, &m) == 0) {
        log_msg("cache %s -> %s %s", m.from, c->name, m.data);
        enqueue_packet(c, UDP_MSG_FORWARD, m.from, c->name, m.data);
        moved++;
    }
    enqueue_packet(c, UDP_MSG_CACHE_END, "server", c->name, "");
    log_msg("login %s queued %d cached messages", c->name, moved);
}

static void handle_data(int fd, const struct udp_packet *p)
{
    struct client *dst = get_client(p->to);
    struct pending_msg m;

    (void)fd;
    if (dst == NULL)
        return;

    if (dst->online && !dst->logging_out) {
        log_msg("data %s -> %s %s forward", p->from, p->to, p->data);
        enqueue_packet(dst, UDP_MSG_FORWARD, p->from, p->to, p->data);
        return;
    }

    snprintf(m.from, sizeof(m.from), "%s", p->from);
    snprintf(m.data, sizeof(m.data), "%s", p->data);
    if (mq_push(&dst->cache, &m) < 0) {
        log_msg("cache full for %s", dst->name);
        return;
    }
    log_msg("data %s -> %s %s cache", p->from, p->to, p->data);
}

static void handle_logout(struct client *c)
{
    c->online = 0;
    c->logging_out = 1;
    log_msg("logout %s, queued=%d", c->name, c->outq.count);
    enqueue_packet(c, UDP_MSG_LOGOUT_OK, "server", c->name, "");
}

static void handle_client_packet(int fd, const struct udp_packet *p,
                                 const struct sockaddr_in *from)
{
    struct client *c;

    if (p->type == UDP_MSG_ACK) {
        c = find_client(p->from);
        if (c != NULL)
            handle_ack(c, p->ack);
        else
            log_msg("ack from unknown user %s", p->from);
        return;
    }

    c = find_client(p->from);
    if (c == NULL) {
        if (p->type != UDP_MSG_LOGIN) {
            log_msg("unknown sender %s", p->from);
            return;
        }
        c = get_client(p->from);
        if (c == NULL)
            return;
    }

    if (p->seq == c->in_seq) {
        c->in_seq++;
        switch (p->type) {
        case UDP_MSG_LOGIN:
            handle_login(fd, c, from);
            break;
        case UDP_MSG_DATA:
            handle_data(fd, p);
            break;
        case UDP_MSG_LOGOUT:
            handle_logout(c);
            break;
        default:
            log_msg("unexpected type %u from %s", (unsigned)p->type, c->name);
            break;
        }
        send_ack(fd, c, p->seq);
    } else if (p->seq < c->in_seq) {
        log_msg("dup type=%u seq=%u from=%s expected=%u", (unsigned)p->type,
                (unsigned)p->seq, c->name, (unsigned)c->in_seq);
        send_ack(fd, c, p->seq);
    } else {
        log_msg("out-of-order type=%u seq=%u from=%s expected=%u",
                (unsigned)p->type, (unsigned)p->seq, c->name,
                (unsigned)c->in_seq);
    }
}

int main(int argc, char **argv)
{
    int port = UDP_CHAT_PORT;
    int fd;
    struct sockaddr_in addr;
    struct sockaddr_in actual;
    socklen_t actual_len = sizeof(actual);

    if (argc > 1) {
        port = atoi(argv[1]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "invalid port: %s\n", argv[1]);
            return 1;
        }
    }

    srand((unsigned)time(NULL) ^ (unsigned)getpid());

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("socket");
        return 1;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        return 1;
    }
    if (getsockname(fd, (struct sockaddr *)&actual, &actual_len) == 0)
        port = (int)ntohs(actual.sin_port);

    log_msg("listening on port %d", port);

    for (;;) {
        fd_set rfds;
        struct timeval tv;
        int r;
        int i;

        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);
        tv.tv_sec = 0;
        tv.tv_usec = 10000;
        r = select(fd + 1, &rfds, NULL, NULL, &tv);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            log_msg("select failed: %s", strerror(errno));
            break;
        }

        if (r > 0 && FD_ISSET(fd, &rfds)) {
            struct udp_packet p;
            struct sockaddr_in from;
            socklen_t from_len = sizeof(from);
            ssize_t n = recvfrom(fd, &p, sizeof(p), 0,
                                 (struct sockaddr *)&from, &from_len);

            if (n < 0) {
                if (errno == EINTR)
                    continue;
                log_msg("recvfrom failed: %s", strerror(errno));
                break;
            }
            if (n != (ssize_t)sizeof(p) || p.magic != UDP_CHAT_MAGIC) {
                log_msg("ignore malformed packet (%zd bytes)", n);
            } else {
                p.from[sizeof(p.from) - 1] = '\0';
                p.to[sizeof(p.to) - 1] = '\0';
                p.data[sizeof(p.data) - 1] = '\0';
                handle_client_packet(fd, &p, &from);
            }
        }

        for (i = 0; i < client_count; i++)
            pump_client(fd, &clients[i]);
    }

    close(fd);
    return 0;
}
