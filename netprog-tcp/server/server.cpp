#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <print>
#include <string>
#include <utility>

#include "tcp_proto.hpp"

using namespace std;

constexpr int PORT = 8888;
constexpr const char *DATA_DIR = "./data";

template <class... Args> void log(format_string<Args...> fmt, Args &&...args) {
    println("[server {}] {}", getpid(), format(fmt, forward<Args>(args)...));
}

bool load_record(const char *data_dir, int index, Student &st) {
    ifstream in(format("{}/{}", data_dir, index));
    if (!in) {
        return false;
    }
    string label;
    string id_text;
    string class_text;
    string grade_text;
    getline(in, label);
    getline(in, st.name);
    getline(in, label);
    getline(in, id_text);
    getline(in, label);
    getline(in, class_text);
    getline(in, label);
    getline(in, grade_text);
    getline(in, label);
    getline(in, st.image);
    st.index = index;
    st.id = stoll(id_text);
    st.class_id = stoi(class_text);
    st.grade = stod(grade_text);
    return true;
}

void serve_connection(int fd, const char *data_dir, const string &peer) {
    Student record;
    for (;;) {
        string payload;
        int rc = recv_frame(fd, payload);
        if (rc == 0) {
            log("client {} sent FIN, closing", peer);
            break;
        }
        if (rc < 0) {
            log("read error from client {}, closing", peer);
            break;
        }
        int index = stoi(payload);
        log("received request index={} from {}", index, peer);
        if (!load_record(data_dir, index, record)) {
            log("open data/{} failed", index);
            break;
        }
        log("loaded record index={} name={} id={} class={} grade={}", record.index, record.name,
            record.id, record.class_id, record.grade);
        if (!send_frame(fd, encode_student(record))) {
            log("send response index={} failed", index);
            break;
        }
        log("sent response index={} to {}", index, peer);
    }
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    int port = argc > 1 ? stoi(argv[1]) : PORT;
    const char *data_dir = argc > 2 ? argv[2] : DATA_DIR;

    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);

    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        return 1;
    }

    int one = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<uint16_t>(port));
    if (bind(listen_fd, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr)) < 0) {
        perror("bind");
        return 1;
    }
    if (listen(listen_fd, 64) < 0) {
        perror("listen");
        return 1;
    }
    log("listening on 0.0.0.0:{} data_dir={}", port, data_dir);

    for (;;) {
        sockaddr_in peer_addr{};
        socklen_t peer_len = sizeof(peer_addr);
        int conn = accept(listen_fd, reinterpret_cast<sockaddr *>(&peer_addr), &peer_len);
        if (conn < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("accept");
            continue;
        }

        char ip[INET_ADDRSTRLEN] = "?";
        inet_ntop(AF_INET, &peer_addr.sin_addr, ip, sizeof(ip));
        string peer = format("{}:{}", ip, ntohs(peer_addr.sin_port));
        log("accepted connection from {}", peer);

        pid_t pid = fork();
        if (pid == 0) {
            close(listen_fd);
            log("child {} handling {}", getpid(), peer);
            serve_connection(conn, data_dir, peer);
            close(conn);
            log("child {} finished {}", getpid(), peer);
            _exit(0);
        }
        if (pid < 0) {
            perror("fork");
            close(conn);
            continue;
        }
        log("forked child {} for {}", pid, peer);
        close(conn);
    }
}
