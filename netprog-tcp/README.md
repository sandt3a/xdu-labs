# 网络程序设计 TCP 实验：自定义应用层协议下载

本目录实现了课程 TCP 实验：并发服务器按整数请求读取 `data/` 中的单条学生记录，用自定义应用层协议封装后发送；客户端解封并生成与服务端格式不同的本地文件，`:close` 后按 `checkdata.c` 的格式输出指定排名的学生信息。

## 目录结构

```text
netprog-tcp/
├── Makefile                 # 编译 server / client，提供 make test
├── README.md
├── data/                    # 课程提供的 100 个学生数据文件（0..99）
├── common/
│   ├── netio.h / netio.c    # readn() / writen()
│   ├── protocol.h/.c        # 消息帧、请求/响应/错误编解码
│   └── student.h/.c         # struct student、两端文件读写、checkdata 兼容输出
├── server/server.c          # TCP 并发服务器（fork per client）
├── client/client.c          # 请求循环、本地文件、去重排序、最终输出
├── docs/protocol.md         # 协议设计说明
├── tests/
│   ├── checkdata.c          # 课程提供的评分程序（原样副本）
│   ├── checkdata_wrapper.c  # 仅补 <stdbool.h> 的编译包装，不改评分逻辑
│   ├── run_tests.py         # 端到端测试
│   └── run_check.sh         # make test 的 shell 入口
└── report/report.md         # 实验报告草稿（中文）
```

## 编译

要求 Linux、gcc、make；测试额外需要 Python 3。

```bash
cd ~/repos/labs/netprog-tcp
make
```

生成 `server/server` 和 `client/client`。

## 运行

默认端口 `8888`，服务器默认数据目录 `./data`。服务器与 `data/` 必须位于同一工作目录：

```bash
# 终端 1：在 server 所在目录运行
cd ~/repos/labs/netprog-tcp
./server/server 8888 ./data

# 终端 2：客户端在自己的目录运行，文件写在客户端当前目录
mkdir -p /tmp/client1 && cd /tmp/client1
~/repos/labs/netprog-tcp/client/client 127.0.0.1 8888
```

客户端逐行输入整数（如 `5`），收到响应后在当前目录生成 `student_<ID>_<index>.txt`。也可以一行输入多个空格分隔的整数（例如直接粘贴 checkdata 输出的请求行），客户端仍会逐个发送并等待每个响应后再发下一个。输入 `:close` 后客户端**不退出**，继续输入 `order byte`（例如 `6 91`，也可写成同一行 `:close 6 91`），随后输出 6 行结果并退出。

参数：

```text
server [port] [data_dir]     # port=0 时由内核分配，日志打印实际端口
client [host] [port]         # 默认 127.0.0.1 8888
```

调试日志：服务器写 stdout；客户端写 stderr；客户端 stdout 只有最终评分输出，便于与 checkdata diff。

## 验收现场目录布局

PPTX 要求 `server` 和 `data` 同目录、另外两个干净目录各放一个 `client`。可按下面准备：

```bash
cd ~/repos/labs/netprog-tcp
rm -rf acceptance
mkdir -p acceptance/server acceptance/client1 acceptance/client2
cp server/server acceptance/server/
cp -r data acceptance/server/data
cp client/client acceptance/client1/
cp client/client acceptance/client2/
```

验收时：

```bash
# server 目录
cd acceptance/server && ./server

# client1 / client2 目录分别运行（默认连 127.0.0.1:8888）
cd acceptance/client1 && ./client
cd acceptance/client2 && ./client
```

两个客户端目录应保持干净（只放 `client`），验收前清空旧的 `student_*.txt`；客户端生成的本地文件会出现在客户端当前目录。

## 测试

```bash
make test
# 或
python3 tests/run_tests.py
# 或
tests/run_check.sh
```

测试流程：

1. `make` 编译 server/client。
2. 用 `tests/checkdata_wrapper.c` 加上 `<stdbool.h>` 后编译原版 `tests/checkdata.c`（评分逻辑未改动）。
3. 在临时目录复制 `data/` 并启动服务器。
4. 运行两次 checkdata 生成请求序列、`order byte` 和期望输出；若 checkdata 随机的 order 超出本次唯一学生数（checkdata 自身未做保护），测试会自动重跑。
5. 两个客户端同时启动，分别喂入两组输入，逐字节比较 6 行输出（含行尾换行）。
6. 另测：两个原始 socket 同时保持连接且都收到响应（验证 fork 并发）、单连接顺序请求全部 100 条记录并逐字段比对、重复请求去重、`:close` 后进程仍存活、客户端文件格式与服务器格式不同、服务器日志覆盖 accept/request/response/FIN/child exit。

## 说明与注意

- 服务端每次请求只打开并顺序解析 `data/<index>` 这一条记录；进程内只有一个 `struct student`。
- 客户端进程内同样只有一个 `struct student`，其余排名信息使用 `int`/`long long`/`double` 辅助数组；最终输出前重新读取选中学生的本地文件。
- 客户端本地文件格式（`student_id=...` 等）与服务端文件格式（`name:` 等）不同，文件名包含学号。
- 所有网络收发都通过 `common/netio.c` 的 `readn()` / `writen()` 和 `common/protocol.c` 的帧编解码完成，不存在整文件字节流传输。
- `data/` 是课程数据的副本，便于本目录自包含编译和测试；正式验收可使用课程原始 `data/`。
- 本仓库没有也不应伪造验收成绩或录屏；`report/report.md` 中的视频位置使用 `[录屏：...]` 占位。
