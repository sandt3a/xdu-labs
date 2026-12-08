#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <print>
#include <sstream>
#include <string>
#include <string_view>

#include "udp_proto.hpp"

using namespace std;

char self = 0;
int fd = -1;
map<char, ofstream> files;

template <class... Args> void log(format_string<Args...> fmt, Args &&...args) {
    print("[client {}] ", self);
    println(fmt, forward<Args>(args)...);
}

void send_msg(MsgType type, char to = 0, string_view text = "") {
    Msg m{};
    m.type = type;
    m.from = self;
    m.to = to;
    copy_text(m.text, text);
    if (send(fd, &m, sizeof(m), 0) < 0) {
        perror("send");
    }
}

optional<Msg> recv_msg() {
    Msg m{};
    if (recv(fd, &m, sizeof(m), 0) < 0) {
        return nullopt;
    }
    return m;
}

bool open_files() {
    for (char peer = 'A'; peer <= 'C'; ++peer) {
        if (peer == self) {
            continue;
        }
        ofstream &f = files[peer];
        f.open(format("{}{}", self, peer));
        if (!f) {
            println(stderr, "open {}{} failed", self, peer);
            return false;
        }
    }
    return true;
}

void write_record(char other, char sender, string_view text) {
    files[other] << sender << ':' << text << '\n';
}

void on_forward(const Msg &m) {
    log("recv {} from {}", m.text.data(), m.from);
    write_record(m.from, m.from, m.text.data());
}

bool wait_for(MsgType end) {
    for (;;) {
        optional<Msg> m = recv_msg();
        if (!m) {
            log("recv failed: {}", strerror(errno));
            return false;
        }
        if (m->type == MsgType::FORWARD) {
            on_forward(*m);
        } else if (m->type == end) {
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
    while (in >> sender >> receiver >> text) {
        if (sender != self) {
            continue;
        }
        write_record(receiver, self, text);
        send_msg(MsgType::DATA, receiver, text);
        log("send {} -> {}: {}", self, receiver, text);
    }
    log("data/{} sent", index);
}

bool is_logout(string_view line) { return line == "logout" || line == format("{} logout", self); }

int command_loop() {
    print("command> ");
    string line;
    while (getline(cin, line) && !is_logout(line)) {
        print("command> ");
    }
    if (!cin) {
        return 1;
    }
    send_msg(MsgType::LOGOUT);
    if (!wait_for(MsgType::LOGOUT_OK)) {
        return 1;
    }
    log("bye");
    return 0;
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const char *host = argc > 1 ? argv[1] : "127.0.0.1";
    int port = argc > 2 ? stoi(argv[2]) : PORT;

    print("login> ");
    string line;
    if (!getline(cin, line)) {
        return 1;
    }

    istringstream input(line);
    char name = 0;
    string command;
    int index = 0;
    input >> name >> command >> index;
    self = name;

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
    if (connect(fd, reinterpret_cast<const sockaddr *>(&server), sizeof(server)) < 0) {
        perror("connect");
        return 1;
    }

    if (!open_files()) {
        return 1;
    }

    log("login {} using data/{}", self, index);
    send_msg(MsgType::LOGIN);
    if (!wait_for(MsgType::CACHE_END)) {
        return 1;
    }
    log("cache end");
    send_data_file(index);
    log("login phase complete");

    int rc = command_loop();
    close(fd);
    return rc;
}
