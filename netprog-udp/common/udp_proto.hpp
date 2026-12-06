#ifndef NETPROG_UDP_PROTO_HPP
#define NETPROG_UDP_PROTO_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string_view>

using namespace std;

enum class MsgType: uint8_t {
    LOGIN = 1,
    DATA = 2,
    FORWARD = 3,
    CACHE_END = 4,
    LOGOUT = 5,
    LOGOUT_OK = 6,
};

inline constexpr uint16_t PORT = 8888;
inline constexpr size_t TEXT_MAX = 64;

struct Msg {
    MsgType type = MsgType::LOGIN;
    char from = 0;
    char to = 0;
    array<char, TEXT_MAX> text{};
};

template <size_t N> void copy_text(array<char, N>& dst, string_view src) {
    auto [out, size] = format_to_n(dst.data(), N - 1, "{}", src);
    *out = '\0';
}

#endif
