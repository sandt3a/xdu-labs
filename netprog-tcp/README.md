# 网络程序设计 TCP 实验：自定义应用层协议下载

本目录实现课程 TCP 实验：fork 并发服务器按整数请求读取 `data/` 中的一条
学生记录，用自定义 FTP 应用层协议封装后发送；客户端解封后生成与服务端格式
不同的本地文件，并在 `:close` 后按 `checkdata.c` 的格式输出指定排名的学生
信息。

## 目录结构

```text
netprog-tcp/
├── .clang-format
├── Makefile
├── README.md
├── data/                    # 课程提供的 100 个学生数据文件（0..99）
├── common/tcp_proto.hpp     # Student、readn/writen、长度帧、字段编解码
├── server/server.cpp        # fork 并发服务器、单条记录读取
├── client/client.cpp        # 请求循环、本地文件、去重排序、checkdata 输出
├── docs/protocol.md         # 自定义应用层协议说明
├── tests/
│   ├── checkdata.c          # 课程提供的评分程序（原样副本）
│   ├── checkdata_wrapper.c  # 仅补 <stdbool.h> 的编译包装，不改评分逻辑
│   ├── run_tests.py         # 端到端测试
│   └── run_check.sh         # make test 的 shell 入口
└── report/report.md         # 实验报告草稿
```

## 协议摘要

- 帧：4 字节大端长度 + 文本负载。
- 请求：`<index>`，例如 `5`。
- 响应：`<name>\n<id>\n<class>\n<grade>\n<image>`。
- 严格一问一答；`:close` 直接关闭 socket，由 TCP 发送 FIN。
- 完整说明见 `docs/protocol.md`。

## 编译

要求 Linux、g++（C++23）、make；测试额外需要 Python 3。

```bash
cd ~/repos/xdu-labs/netprog-tcp
make
```

生成 `server/server` 和 `client/client`。开发构建默认开启 ASan/UBSan。

## 运行

默认端口 `8888`，服务器默认数据目录 `./data`：

```bash
# 终端 1：server 与 data 同目录
cd ~/repos/xdu-labs/netprog-tcp
./server/server 8888 ./data

# 终端 2/3：客户端在自己的目录运行
mkdir -p /tmp/client1 && cd /tmp/client1
~/repos/xdu-labs/netprog-tcp/client/client 127.0.0.1 8888
```

客户端按空白分隔读取整数（可直接粘贴 checkdata 的整行输出），逐条发送并等待
响应；每收到一条记录立即生成 `student_<ID>_<index>.txt`。输入 `:close` 只关闭
连接，进程不退出；随后输入 `order` 和 `byte`，输出 6 行结果并退出。

调试信息：服务器写 stdout，客户端写 stderr；客户端 stdout 只有最终评分输出，
便于与 checkdata 逐字节比较。

## 验收现场目录布局

PPTX 要求 `server` 和 `data` 同目录、另外两个干净目录各放一个 `client`：

```bash
cd ~/repos/xdu-labs/netprog-tcp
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

两个客户端目录应保持干净（只放 `client`），验收前清空旧的 `student_*.txt`。

## 测试

```bash
make test
# 或
python3 tests/run_tests.py
# 或
tests/run_check.sh
```

测试会：

1. `make` 编译 server/client。
2. 用 `tests/checkdata_wrapper.c` 加上 `<stdbool.h>` 后编译原版
   `tests/checkdata.c`。
3. 在临时目录复制 `data/` 并启动服务器。
4. 运行两次 checkdata 生成请求、`order byte` 和期望输出；checkdata 自身可能
   生成越界 order/byte，测试会等待新随机种子重跑。
5. 两个客户端同时运行，逐字节比较各自的 6 行 stdout，并检查本地文件格式。
6. 另测原始 socket 并发、100 条记录顺序请求、重复请求去重、`:close` 后存活，
   以及服务器 accept/request/response/FIN/子进程结束日志。

## 说明

- 服务器每次请求只打开并解析 `data/<index>` 这一条记录；每个服务器子进程只有
  一个 `Student` 实例。
- 客户端进程同样只有一个 `Student` 实例；去重和排序使用辅助记录数组，最终
  输出前重新读取选中学生的本地文件。
- 按实验要求不检查输入格式和范围；默认用户输入和 `data/` 内容合法。
- 各阶段调试信息是验收评分项，不是可删的冗余日志。
- 所有网络收发都经过 `common/tcp_proto.hpp` 的 `readn()` / `writen()` 和
  4 字节长度帧；不存在整文件字节流传输。
- `data/` 是课程数据的副本，便于自包含编译和测试；正式验收可使用课程原始数据。
- 本仓库没有也不应伪造验收成绩或录屏；`report/report.md` 中的视频位置使用
  `[录屏：...]` 占位。
