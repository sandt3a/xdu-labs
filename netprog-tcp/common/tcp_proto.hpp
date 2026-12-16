#ifndef NETPROG_TCP_PROTO_HPP
#define NETPROG_TCP_PROTO_HPP

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <format>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <unistd.h>

struct Student {
    int index = 0;
    std::string name;
    long long id = 0;
    int class_id = 0;
    double grade = 0.0;
    std::string image;
};

inline ssize_t readn(int fd, void *buf, std::size_t count) {
    auto *cursor = static_cast<char *>(buf);
    std::size_t done = 0;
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
        done += static_cast<std::size_t>(n);
    }
    return static_cast<ssize_t>(done);
}

inline ssize_t writen(int fd, const void *buf, std::size_t count) {
    auto *cursor = static_cast<const char *>(buf);
    std::size_t done = 0;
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
        done += static_cast<std::size_t>(n);
    }
    return static_cast<ssize_t>(done);
}

inline bool send_frame(int fd, std::string_view payload) {
    auto size = static_cast<std::uint32_t>(payload.size());
    std::array<char, 4> header = {
        static_cast<char>(size >> 24),
        static_cast<char>(size >> 16),
        static_cast<char>(size >> 8),
        static_cast<char>(size),
    };
    return writen(fd, header.data(), header.size()) == static_cast<ssize_t>(header.size()) &&
           writen(fd, payload.data(), payload.size()) == static_cast<ssize_t>(payload.size());
}

// Returns 1 for a frame, 0 for a clean EOF, -1 for a short read or I/O error.
inline int recv_frame(int fd, std::string &payload) {
    std::array<unsigned char, 4> header{};
    ssize_t n = readn(fd, header.data(), header.size());
    if (n == 0) {
        return 0;
    }
    if (n != static_cast<ssize_t>(header.size())) {
        return -1;
    }
    std::uint32_t size = (static_cast<std::uint32_t>(header[0]) << 24) |
                         (static_cast<std::uint32_t>(header[1]) << 16) |
                         (static_cast<std::uint32_t>(header[2]) << 8) |
                         static_cast<std::uint32_t>(header[3]);
    payload.resize(size);
    if (size > 0 && readn(fd, payload.data(), size) != static_cast<ssize_t>(size)) {
        return -1;
    }
    return 1;
}

inline std::string encode_student(const Student &st) {
    return std::format("{}\n{}\n{}\n{}\n{}", st.name, st.id, st.class_id, st.grade, st.image);
}

inline void decode_student(std::string_view payload, int index, Student &st) {
    std::istringstream in{std::string(payload)};
    std::string id_text;
    std::string class_text;
    std::string grade_text;
    std::getline(in, st.name);
    std::getline(in, id_text);
    std::getline(in, class_text);
    std::getline(in, grade_text);
    std::getline(in, st.image);
    st.index = index;
    st.id = std::stoll(id_text);
    st.class_id = std::stoi(class_text);
    st.grade = std::stod(grade_text);
}

#endif
