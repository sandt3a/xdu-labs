#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iostream>
#include <optional>
#include <print>
#include <sstream>
#include <string>
#include <string_view>

#include "udp_proto.hpp"

char self = 0;
int fd = -1;
array<ofstream, 3> files;

template <class... Args> void log(format_string<Args...> fmt, Args&&... args) {
    print("[client {}] ", self);
    println(fmt, forward<Args>(args)...);
}

void send_msg(MsgType type, char to = 0, string_view text = "") {
    Msg m{};
    m.type = type;
    m.from = self;
    m.to = to;
    copy_text(m.text, text);
    if (send(fd, &m, sizeof(m), 0) < 0)
        perror("send");
}

optional<Msg> recv_msg() {
    Msg m{};
    if (recv(fd, &m, sizeof(m), 0) != static_cast<ssize_t>(sizeof(m)))
        return nullopt;
    m.text.back() = '\0';
    return m;
}

bool open_files() {
    for (char peer = 'A'; peer <= 'C'; ++peer) {
        if (peer == self)
            continue;
        string name = format("{}{}", self, peer);
        ofstream& f = files[peer - 'A'];
        f.open(name);
        if (!f) {
            println(stderr, "open {} failed", name);
            return false;
        }
    }
    return true;
}

void write_record(char other, char sender, string_view text) {
    if (other < 'A' || other > 'C')
        return;
    ofstream& f = files[other - 'A'];
    if (f)
        f << sender << ':' << text << endl;
}

void on_forward(const Msg& m) {
    log("recv {} from {}", m.text.data(), m.from);
    write_record(m.from, m.from, m.text.data());
}

bool drain_cache() {
    for (;;) {
        optional<Msg> m = recv_msg();
        if (!m) {
            log("recv failed: {}", strerror(errno));
            return false;
        }
        if (m->type == MsgType::FORWARD) {
            on_forward(*m);
        } else if (m->type == MsgType::CACHE_END) {
            log("cache end");
            return true;
        }
    }
}

void send_data_file(int index) {
    ifstream in(format("data/{}", index));
    if (!in) {
        log("open data/{} failed", index);
        return;
    }

    char sender = 0;
    char receiver = 0;
    string text;
    int count = 0;
    while (in >> sender >> receiver >> text) {
        if (sender != self || receiver == self || receiver < 'A' ||
            receiver > 'C')
            continue;
        write_record(receiver, self, text);
        send_msg(MsgType::DATA, receiver, text);
        log("send {} -> {}: {}", self, receiver, text);
        ++count;
    }
    log("data/{}: {} message(s) sent", index, count);
}

bool is_logout(const string& line) {
    return line == "logout" || line == format("{} logout", self);
}

int wait_logout_ok() {
    for (;;) {
        optional<Msg> m = recv_msg();
        if (!m)
            continue;
        if (m->type == MsgType::FORWARD)
            on_forward(*m);
        else if (m->type == MsgType::LOGOUT_OK) {
            log("bye");
            return 0;
        }
    }
}

int command_loop() {
    print("command> ");
    for (;;) {
        pollfd fds[2] = {{fd, POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}};
        if (poll(fds, 2, -1) < 0) {
            if (errno == EINTR)
                continue;
            log("poll failed: {}", strerror(errno));
            return 1;
        }

        if ((fds[0].revents & POLLIN) != 0) {
            optional<Msg> m = recv_msg();
            if (m && m->type == MsgType::FORWARD)
                on_forward(*m);
        }

        if ((fds[1].revents & POLLIN) != 0) {
            string line;
            if (!getline(cin, line))
                return 1;
            if (is_logout(line)) {
                send_msg(MsgType::LOGOUT);
                log("logout queued");
                return wait_logout_ok();
            }
            print("command> ");
        }
    }
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const char* host = argc > 1 ? argv[1] : "127.0.0.1";
    int port = argc > 2 ? atoi(argv[2]) : PORT;

    print("login> ");
    string line;
    if (!getline(cin, line))
        return 1;

    istringstream input(line);
    string name;
    string command;
    int index = -1;
    if (!(input >> name >> command >> index) || command != "login" ||
        name.size() != 1 || name[0] < 'A' || name[0] > 'C' || index < 0 ||
        index > 9) {
        println("usage: <A|B|C> login <0-9>");
        return 1;
    }
    self = name[0];

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("socket");
        return 1;
    }

    sockaddr_in server{};
    server.sin_family = AF_INET;
    server.sin_port = htons(static_cast<uint16_t>(port));
    if (inet_pton(AF_INET, host, &server.sin_addr) != 1) {
        println(stderr, "invalid server address: {}", host);
        return 1;
    }
    if (connect(fd, reinterpret_cast<const sockaddr*>(&server),
                sizeof(server)) < 0) {
        perror("connect");
        return 1;
    }

    if (!open_files())
        return 1;

    log("login {} using data/{}", self, index);
    send_msg(MsgType::LOGIN);
    if (!drain_cache())
        return 1;
    send_data_file(index);
    log("login phase complete");

    int rc = command_loop();
    close(fd);
    return rc;
}
