#ifndef NETPROG_PROTOCOL_H
#define NETPROG_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#include "student.h"

#define PROTO_MAGIC 0x4E505354u /* ASCII "NPST" */
#define PROTO_VERSION 1u
#define PROTO_HEADER_LEN 16u
#define PROTO_MAX_PAYLOAD (64u * 1024u)
#define PROTO_MAX_NAME (STUDENT_NAME_LEN - 1)
#define PROTO_MAX_IMAGE (STUDENT_IMAGE_LEN - 1)
#define PROTO_MAX_ERROR_TEXT 200u

enum proto_msg_type {
    PROTO_MSG_REQUEST = 1,
    PROTO_MSG_RESPONSE = 2,
    PROTO_MSG_ERROR = 3
};

enum proto_error_code {
    PROTO_ERR_BAD_REQUEST = 1,
    PROTO_ERR_NO_SUCH_STUDENT = 2,
    PROTO_ERR_INTERNAL = 3,
    PROTO_ERR_BAD_MESSAGE = 4
};

struct proto_message {
    uint8_t version;
    uint8_t type;
    uint16_t flags;
    uint32_t seq;
    uint32_t length;
};

/*
 * Send one framed message: 16-byte header followed by the payload.
 * Returns 0 on success, -1 on failure.
 */
int proto_send(int fd, uint8_t type, uint32_t seq, const void *payload,
               uint32_t length);

/*
 * Receive one framed message.
 * Returns 1 when a message was received, 0 on a clean FIN before any header
 * byte, and -1 on a malformed message or an I/O error.
 */
int proto_recv(int fd, struct proto_message *msg, uint8_t *payload,
               size_t payload_cap);

int proto_send_request(int fd, uint32_t seq, int index);
int proto_send_response(int fd, uint32_t seq, const struct student *st);
int proto_send_error(int fd, uint32_t seq, int code, const char *text);

int proto_decode_request(const uint8_t *payload, size_t length, int *index);
int proto_decode_response(const uint8_t *payload, size_t length,
                          struct student *st);
int proto_decode_error(const uint8_t *payload, size_t length, int *code,
                       char *text, size_t text_cap);

/*
 * Student record payload encoding, shared by both ends.
 * Fixed part: index, ID, class, grade bits, name length, image length.
 */
int proto_encode_student(const struct student *st, uint8_t *buf, size_t cap,
                         size_t *out_len);
int proto_decode_student(const uint8_t *buf, size_t len, struct student *st);

#endif
