#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <format>
#include <print>
#include <string>
#include <string_view>
#include <vector>

#include "udp_proto.hpp"

namespace {

using udp_chat::Msg;
using udp_chat::MsgType;

struct Pending {
    char from;
    std::string text;
};

struct Client {
    char name;
    sockaddr_in addr{};
    bool online = false;
    std::deque<Pending> cache;
};

std::vector<Client> clients;

template <class... Args>
void log(std::format_string<Args...> fmt, Args&&... args) {
    std::print("[server] ");
    std::println(fmt, std::forward<Args>(args)...);
}

Client* find_client(char name) {
    auto it = std::ranges::find(clients, name, &Client::name);
    return it != clients.end() ? &*it : nullptr;
}

Client& find_or_create(char name) {
    if (Client* c = find_client(name))
        return *c;
    clients.emplace_back();
    clients.back().name = name;
    return clients.back();
}

void send_msg(int fd, const sockaddr_in& to, MsgType type, char from,
              std::string_view text) {
    Msg m{};
    m.type = type;
    m.from = from;
    udp_chat::copy_text(m.text, text);
    sendto(fd, &m, sizeof(m), 0, reinterpret_cast<const sockaddr*>(&to),
           sizeof(to));
}

void handle_login(int fd, const Msg& m, const sockaddr_in& addr) {
    Client& c = find_or_create(m.from);
    c.addr = addr;
    c.online = true;
    log("login {}:{}", c.name, ntohs(addr.sin_port));

    for (const Pending& p : c.cache) {
        send_msg(fd, addr, MsgType::FORWARD, p.from, p.text);
        log("deliver {} -> {}: {}", p.from, c.name, p.text);
    }
    log("{} drained {} cached message(s)", c.name, c.cache.size());
    c.cache.clear();
    send_msg(fd, addr, MsgType::CACHE_END, 'S', "");
}

void handle_data(int fd, const Msg& m) {
    Client* target = find_client(m.to);
    if (target != nullptr && target->online) {
        send_msg(fd, target->addr, MsgType::FORWARD, m.from, m.text.data());
        log("forward {} -> {}: {}", m.from, m.to, m.text.data());
        return;
    }

    Client& t = find_or_create(m.to);
    t.cache.push_back(Pending{m.from, m.text.data()});
    log("cache {} -> {}: {} ({})", m.from, m.to, m.text.data(), t.cache.size());
}

void handle_logout(int fd, const Msg& m, const sockaddr_in& addr) {
    if (Client* c = find_client(m.from))
        c->online = false;
    send_msg(fd, addr, MsgType::LOGOUT_OK, 'S', "");
    log("logout {}", m.from);
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    int port = argc > 1 ? std::atoi(argv[1]) : udp_chat::PORT;

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        std::perror("socket");
        return 1;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<uint16_t>(port));
    if (bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::perror("bind");
        close(fd);
        return 1;
    }

    log("listening on UDP {}", port);

    for (;;) {
        Msg m{};
        sockaddr_in from{};
        socklen_t len = sizeof(from);
        ssize_t n = recvfrom(fd, &m, sizeof(m), 0,
                             reinterpret_cast<sockaddr*>(&from), &len);
        if (n != static_cast<ssize_t>(sizeof(m)))
            continue;
        m.text.back() = '\0';

        switch (m.type) {
        case MsgType::LOGIN:
            handle_login(fd, m, from);
            break;
        case MsgType::DATA:
            handle_data(fd, m);
            break;
        case MsgType::LOGOUT:
            handle_logout(fd, m, from);
            break;
        default:
            break;
        }
    }
}
