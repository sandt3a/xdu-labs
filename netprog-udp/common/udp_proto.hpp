#ifndef NETPROG_UDP_PROTO_HPP
#define NETPROG_UDP_PROTO_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string_view>

namespace udp_chat {

enum class MsgType : uint8_t {
  kLogin = 1,
  kData = 2,
  kForward = 3,
  kCacheEnd = 4,
  kLogout = 5,
  kLogoutOk = 6,
};

inline constexpr uint16_t kPort = 8888;
inline constexpr std::size_t kTextMax = 64;

struct Msg {
  MsgType type = MsgType::kLogin;
  char from = 0;
  char to = 0;
  std::array<char, kTextMax> text{};
};

template <std::size_t N>
void copy_text(std::array<char, N>& dst, std::string_view src) {
  auto [out, size] = std::format_to_n(dst.data(), N - 1, "{}", src);
  *out = '\0';
}

}  // namespace udp_chat

#endif
