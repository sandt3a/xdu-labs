#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iostream>
#include <print>
#include <string>
#include <utility>
#include <vector>

#include "tcp_proto.hpp"

using namespace std;

constexpr int PORT = 8888;

struct Ranked {
    int index;
    long long id;
    double grade;
};

template <class... Args> void log(format_string<Args...> fmt, Args &&...args) {
    print(stderr, "[client] ");
    println(stderr, fmt, forward<Args>(args)...);
}

string local_filename(const Student &st) { return format("student_{}_{}.txt", st.id, st.index); }

bool write_local_file(const Student &st) {
    string path = local_filename(st);
    ofstream out(path);
    if (!out) {
        log("open {} failed", path);
        return false;
    }
    out << format("student_id={}\n", st.id) << format("student_index={}\n", st.index)
        << format("name={}\n", st.name) << format("class={}\n", st.class_id)
        << format("grade={:.1f}\n", st.grade) << format("image={}\n", st.image);
    return true;
}

bool read_local_file(const string &path, Student &st) {
    ifstream in(path);
    if (!in) {
        log("open {} failed", path);
        return false;
    }
    string line;
    while (getline(in, line)) {
        if (line.starts_with("student_id=")) {
            st.id = stoll(line.substr(11));
        } else if (line.starts_with("student_index=")) {
            st.index = stoi(line.substr(14));
        } else if (line.starts_with("name=")) {
            st.name = line.substr(5);
        } else if (line.starts_with("class=")) {
            st.class_id = stoi(line.substr(6));
        } else if (line.starts_with("grade=")) {
            st.grade = stod(line.substr(6));
        } else if (line.starts_with("image=")) {
            st.image = line.substr(6);
        }
    }
    return true;
}

void print_grade(double grade) {
    unsigned rounded = static_cast<unsigned>(grade * 10.0 + 0.5);
    unsigned whole = rounded / 10;
    unsigned frac = rounded % 10;
    if (frac == 0) {
        print("{}", whole);
    } else {
        print("{}.{}", whole, frac);
    }
    println();
}

void print_item(const Student &st, int byte) {
    println("{}", st.index);
    println("{}", st.name);
    println("{}", st.id);
    println("{}", st.class_id);
    print_grade(st.grade);
    println("{}{}", st.image[3 * byte], st.image[3 * byte + 1]);
}

void remember(const Student &st, vector<Ranked> &ranked) {
    if (ranges::any_of(ranked, [&](const Ranked &r) { return r.index == st.index; })) {
        log("duplicate index={} ignored", st.index);
        return;
    }
    ranked.push_back({st.index, st.id, st.grade});
}

bool request(int fd, int index, Student &st, vector<Ranked> &ranked) {
    if (!send_frame(fd, format("{}", index))) {
        log("send request index={} failed", index);
        return false;
    }
    log("sent request index={}", index);
    string payload;
    if (recv_frame(fd, payload) != 1) {
        log("receive response index={} failed", index);
        return false;
    }
    decode_student(payload, index, st);
    log("received response index={} name={} grade={}", st.index, st.name, st.grade);
    if (!write_local_file(st)) {
        return false;
    }
    log("wrote {}", local_filename(st));
    remember(st, ranked);
    return true;
}

int main(int argc, char **argv) {
    const char *host = argc > 1 ? argv[1] : "127.0.0.1";
    int port = argc > 2 ? stoi(argv[2]) : PORT;
    signal(SIGPIPE, SIG_IGN);

    log("connecting to {}:{}", host, port);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return 1;
    }

    sockaddr_in server{};
    server.sin_family = AF_INET;
    server.sin_port = htons(static_cast<uint16_t>(port));
    if (inet_pton(AF_INET, host, &server.sin_addr) != 1) {
        log("invalid server address: {}", host);
        return 1;
    }
    if (connect(fd, reinterpret_cast<const sockaddr *>(&server), sizeof(server)) < 0) {
        perror("connect");
        return 1;
    }
    log("connected to {}:{}", host, port);

    Student student;
    vector<Ranked> ranked;
    string token;
    while (cin >> token) {
        if (token == ":close") {
            break;
        }
        int index = stoi(token);
        if (!request(fd, index, student, ranked)) {
            close(fd);
            return 1;
        }
    }

    log("closing socket (sending FIN)");
    close(fd);

    int order = 0;
    int byte = 0;
    if (!(cin >> order >> byte)) {
        return 1;
    }
    log("read order={} byte={} unique={}", order, byte, ranked.size());

    ranges::stable_sort(ranked, {}, &Ranked::grade);
    const Ranked &selected = ranked[order];
    string path = format("student_{}_{}.txt", selected.id, selected.index);
    if (!read_local_file(path, student)) {
        return 1;
    }
    print_item(student, byte);
    return 0;
}
