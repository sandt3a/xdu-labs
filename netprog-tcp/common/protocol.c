#include "protocol.h"

#include <string.h>

#include "netio.h"

#define STUDENT_FIXED_LEN 32u

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void put_u64(uint8_t *p, uint64_t v)
{
    p[0] = (uint8_t)(v >> 56);
    p[1] = (uint8_t)(v >> 48);
    p[2] = (uint8_t)(v >> 40);
    p[3] = (uint8_t)(v >> 32);
    p[4] = (uint8_t)(v >> 24);
    p[5] = (uint8_t)(v >> 16);
    p[6] = (uint8_t)(v >> 8);
    p[7] = (uint8_t)v;
}

static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t get_u32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint64_t get_u64(const uint8_t *p)
{
    return ((uint64_t)p[0] << 56) | ((uint64_t)p[1] << 48) |
           ((uint64_t)p[2] << 40) | ((uint64_t)p[3] << 32) |
           ((uint64_t)p[4] << 24) | ((uint64_t)p[5] << 16) |
           ((uint64_t)p[6] << 8) | (uint64_t)p[7];
}

static void encode_header(uint8_t *header, uint8_t type, uint16_t flags,
                          uint32_t seq, uint32_t length)
{
    put_u32(header + 0, PROTO_MAGIC);
    header[4] = (uint8_t)PROTO_VERSION;
    header[5] = type;
    put_u16(header + 6, flags);
    put_u32(header + 8, seq);
    put_u32(header + 12, length);
}

int proto_send(int fd, uint8_t type, uint32_t seq, const void *payload,
               uint32_t length)
{
    uint8_t header[PROTO_HEADER_LEN];

    if (length > PROTO_MAX_PAYLOAD) {
        return -1;
    }
    encode_header(header, type, 0, seq, length);
    if (writen(fd, header, sizeof(header)) != (ssize_t)sizeof(header)) {
        return -1;
    }
    if (length > 0 &&
        writen(fd, payload, length) != (ssize_t)length) {
        return -1;
    }
    return 0;
}

int proto_recv(int fd, struct proto_message *msg, uint8_t *payload,
               size_t payload_cap)
{
    uint8_t header[PROTO_HEADER_LEN];
    ssize_t n;

    n = readn(fd, header, sizeof(header));
    if (n == 0) {
        return 0;
    }
    if (n != (ssize_t)sizeof(header)) {
        return -1;
    }
    if (get_u32(header) != PROTO_MAGIC) {
        return -1;
    }
    if (header[4] != PROTO_VERSION) {
        return -1;
    }

    msg->version = header[4];
    msg->type = header[5];
    msg->flags = get_u16(header + 6);
    msg->seq = get_u32(header + 8);
    msg->length = get_u32(header + 12);

    if (msg->length > payload_cap || msg->length > PROTO_MAX_PAYLOAD) {
        return -1;
    }
    if (msg->length > 0) {
        n = readn(fd, payload, msg->length);
        if (n != (ssize_t)msg->length) {
            return -1;
        }
    }
    return 1;
}

int proto_send_request(int fd, uint32_t seq, int index)
{
    uint8_t payload[4];

    put_u32(payload, (uint32_t)index);
    return proto_send(fd, PROTO_MSG_REQUEST, seq, payload, sizeof(payload));
}

int proto_decode_request(const uint8_t *payload, size_t length, int *index)
{
    if (length != 4) {
        return -1;
    }
    *index = (int)(int32_t)get_u32(payload);
    return 0;
}

int proto_encode_student(const struct student *st, uint8_t *buf, size_t cap,
                         size_t *out_len)
{
    size_t name_len = strlen(st->name);
    size_t image_len = strlen(st->image);
    size_t need;
    size_t off = 0;
    uint64_t grade_bits;

    if (name_len > PROTO_MAX_NAME || image_len > PROTO_MAX_IMAGE) {
        return -1;
    }
    need = STUDENT_FIXED_LEN + name_len + image_len;
    if (need > cap) {
        return -1;
    }

    put_u32(buf + off, (uint32_t)st->index);
    off += 4;
    put_u64(buf + off, (uint64_t)st->ID);
    off += 8;
    put_u32(buf + off, (uint32_t)st->class);
    off += 4;
    memcpy(&grade_bits, &st->grade, sizeof(grade_bits));
    put_u64(buf + off, grade_bits);
    off += 8;
    put_u32(buf + off, (uint32_t)name_len);
    off += 4;
    put_u32(buf + off, (uint32_t)image_len);
    off += 4;

    memcpy(buf + off, st->name, name_len);
    off += name_len;
    memcpy(buf + off, st->image, image_len);
    off += image_len;

    *out_len = off;
    return 0;
}

int proto_decode_student(const uint8_t *buf, size_t len, struct student *st)
{
    size_t off = 0;
    uint32_t name_len;
    uint32_t image_len;
    uint64_t grade_bits;

    if (len < STUDENT_FIXED_LEN) {
        return -1;
    }

    st->index = (int)(int32_t)get_u32(buf + off);
    off += 4;
    st->ID = (long long)(int64_t)get_u64(buf + off);
    off += 8;
    st->class = (int)(int32_t)get_u32(buf + off);
    off += 4;
    grade_bits = get_u64(buf + off);
    memcpy(&st->grade, &grade_bits, sizeof(st->grade));
    off += 8;
    name_len = get_u32(buf + off);
    off += 4;
    image_len = get_u32(buf + off);
    off += 4;

    if (name_len > PROTO_MAX_NAME || image_len > PROTO_MAX_IMAGE) {
        return -1;
    }
    if (len - off != (size_t)name_len + (size_t)image_len) {
        return -1;
    }

    memcpy(st->name, buf + off, name_len);
    st->name[name_len] = '\0';
    off += name_len;
    memcpy(st->image, buf + off, image_len);
    st->image[image_len] = '\0';
    return 0;
}

int proto_send_response(int fd, uint32_t seq, const struct student *st)
{
    uint8_t payload[PROTO_MAX_PAYLOAD];
    size_t length = 0;

    if (proto_encode_student(st, payload, sizeof(payload), &length) < 0) {
        return -1;
    }
    return proto_send(fd, PROTO_MSG_RESPONSE, seq, payload, (uint32_t)length);
}

int proto_decode_response(const uint8_t *payload, size_t length,
                          struct student *st)
{
    return proto_decode_student(payload, length, st);
}

int proto_send_error(int fd, uint32_t seq, int code, const char *text)
{
    uint8_t payload[PROTO_HEADER_LEN + PROTO_MAX_ERROR_TEXT];
    size_t text_len = (text == NULL) ? 0 : strlen(text);

    if (text_len > PROTO_MAX_ERROR_TEXT) {
        text_len = PROTO_MAX_ERROR_TEXT;
    }
    put_u32(payload, (uint32_t)code);
    put_u32(payload + 4, (uint32_t)text_len);
    if (text_len > 0) {
        memcpy(payload + 8, text, text_len);
    }
    return proto_send(fd, PROTO_MSG_ERROR, seq, payload,
                      (uint32_t)(8 + text_len));
}

int proto_decode_error(const uint8_t *payload, size_t length, int *code,
                       char *text, size_t text_cap)
{
    uint32_t text_len;

    if (length < 8) {
        return -1;
    }
    *code = (int)(int32_t)get_u32(payload);
    text_len = get_u32(payload + 4);
    if (text_len > length - 8 || text_len >= text_cap) {
        return -1;
    }
    if (text_len > 0) {
        memcpy(text, payload + 8, text_len);
    }
    text[text_len] = '\0';
    return 0;
}
