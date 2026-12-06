#ifndef NETPROG_UDP_PROTO_H
#define NETPROG_UDP_PROTO_H

#include <stdint.h>

#define UDP_CHAT_MAGIC 0x55445043u
#define UDP_CHAT_PORT 8888
#define UDP_NAME_MAX 16
#define UDP_DATA_MAX 64
#define UDP_RETRANSMIT_MS 100
#define UDP_MAX_RETRIES 100

enum udp_msg_type {
    UDP_MSG_LOGIN = 1,
    UDP_MSG_LOGIN_OK = 2,
    UDP_MSG_DATA = 3,
    UDP_MSG_FORWARD = 4,
    UDP_MSG_CACHE_END = 5,
    UDP_MSG_LOGOUT = 6,
    UDP_MSG_ACK = 7,
    UDP_MSG_LOGOUT_OK = 8
};

struct udp_packet {
    uint32_t magic;
    uint8_t type;
    uint32_t seq;
    uint32_t ack;
    char from[UDP_NAME_MAX];
    char to[UDP_NAME_MAX];
    char data[UDP_DATA_MAX];
};

#endif
