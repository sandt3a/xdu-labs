# 网络程序设计 UDP 实验：简易聊天软件（第一档）

课程：网络程序设计（何乐）。实验要求见 `UDP实验.rar` 中的
`UDP套接字编程实验.pptx`。

当前实现是**第一档：默认传输可靠**的最小 C++23 版本。

## 实现

- 客户端直接 `send()`，服务器直接 `sendto()`，不模拟丢包，不做 ACK/重传
- 报文为 `udp_chat::Msg`：`type` + 单字符 `from`/`to` + 64 字节 `text`
- 服务器循环 `recvfrom()`，用 `std::vector<Client>` 存客户端，线性查找
- 每个客户端维护一个 FIFO 离线缓存（`std::deque`）
- 消息类型：`kLogin`、`kData`、`kForward`、`kCacheEnd`、`kLogout`、`kLogoutOk`
- 客户端登录后先收缓存直到 `kCacheEnd`，再读 `data/N` 发送自己的消息
- 客户端把收到和发出的消息按发生顺序写入 `AB/AC/BA/BC/CA/CB`，格式与
  `tests/checkdata.c` 一致（`%c:%s\n`）

## 目录

```text
netprog-udp/
├── Makefile
├── common/udp_proto.hpp   # 消息结构体和类型
├── server/server.cpp      # 循环服务器、离线缓存、直接转发
├── client/client.cpp      # 登录、收缓存、发送 data、交互退出
├── data/0..9              # 实验数据
├── tests/checkdata.c      # 课程评分程序
├── tests/run_tests.py     # 端到端自动测试
├── accept/                # 验收目录（make accept 生成，已 gitignore）
└── README.md
```

## 编译与验收目录

```bash
cd ~/repos/xdu-labs/netprog-udp
make
make accept
```

`make accept` 重新生成 `accept/`，里面只有 `server`、`client`、`data/`
三项，符合 PPT 对验收现场的要求。

## 运行

默认端口 `8888`。客户端当前目录必须有 `data/`，六个结果文件写到客户端
当前目录。

```bash
cd accept
./server              # 终端 1
./client              # 终端 2/3/4
```

客户端先输入：

```text
A login 0
```

自动登录、收缓存、发送 `data/0` 中自己的消息，完成后输出
`[client A] login phase complete`。看到这一行再操作下一个客户端。

退出输入 `logout`（也兼容 `A logout`），收到服务器确认后输出
`[client A] bye` 并退出。

## 自动测试

```bash
make test
python3 tests/run_tests.py --rounds 10
```

测试会：

1. 在独立空目录运行 `checkdata`，生成期望的六个文件
2. 启动 server 和 A/B/C 三个 client
3. 按 `checkdata` 的随机顺序注入 `login` / `logout`，等待
   `login phase complete` 和 `bye`
4. 每条命令之间停顿 0.2s，模拟人工输入，让服务器处理完上一条命令的 UDP 报文
5. 逐字节比较六个文件

`checkdata` 用追加模式写文件，必须放在独立干净目录运行，不要和客户端
结果文件混在一起。

## 说明

- 第一档不实现 50% 丢包和重传，对应验收的「服务器接收可靠」「两端接收
  可靠」加分项（各 10 分）不拿，验收基础分为 60 + 框架 10 + 正确性 10。
- 旧的两端可靠 C 实现保留在 git 历史中，需要时可用
  `git log -- netprog-udp/server/server.c` 找回。
