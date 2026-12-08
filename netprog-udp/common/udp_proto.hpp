#ifndef NETPROG_UDP_PROTO_HPP
#define NETPROG_UDP_PROTO_HPP

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

enum class MsgType: std::uint8_t {
    LOGIN = 1,
    DATA = 2,
    FORWARD = 3,
    CACHE_END = 4,
    LOGOUT = 5,
    LOGOUT_OK = 6,
};

inline constexpr std::uint16_t PORT = 8888;
inline constexpr std::size_t TEXT_MAX = 64;

struct Msg {
    MsgType type = MsgType::LOGIN;
    char from = 0;
    char to = 0;
    std::array<char, TEXT_MAX> text{};
};

inline void copy_text(std::array<char, TEXT_MAX> &dst, std::string_view src) {
    dst.fill('\0');
    std::ranges::copy(src.substr(0, TEXT_MAX - 1), dst.begin());
}

#endif
