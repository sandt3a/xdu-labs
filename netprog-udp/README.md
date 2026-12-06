# 网络程序设计 UDP 实验：简易聊天软件（第三档）

课程：网络程序设计（何乐）。实验要求见 `UDP实验.rar` 中的
`UDP套接字编程实验.pptx`。

当前实现是**第三档：两端可靠接收**。

## 可靠性实现

- 客户端和服务器所有 UDP 发送都经过自定义 `Send` / `Sendto`，真实发送前
  50% 概率丢弃
- 每个方向独立 `seq`，停等发送，100ms 超时重传，最多 100 次
- 接收端维护 `expected seq`，按 seq 去重；重复包只补 ACK，不重复写文件
- ACK 本身也会被 50% 丢弃，靠发送方超时重传解决
- 服务器为每个客户端维护发送队列和离线缓存；登录时依次发送
  `LOGIN_OK`、缓存消息、`CACHE_END`
- 客户端收到 `CACHE_END` 后才生成发送指令，保证缓存消息先写入文件
- 退出时服务器把该客户端已排队的消息发完，再发 `LOGOUT_OK`，
  客户端收到后才退出

注意：数据内容本身有重复值（同一文件内甚至同一对用户重复），
所以去重必须按 `seq`，不能按消息内容。

## 目录

```text
netprog-udp/
├── Makefile
├── common/udp_proto.h     # 消息类型和包头（seq/ack）
├── server/server.c        # 循环服务器、每客户端可靠发送队列、离线缓存
├── client/client.c        # 登录、收缓存、可靠发送 data 文件、交互退出
├── data/0..9              # 实验数据
├── tests/checkdata.c      # 课程评分程序
├── tests/run_tests.py     # 50% 丢包下的端到端自动测试
└── README.md
```

## 编译

```bash
cd ~/repos/labs/netprog-udp
make
```

## 运行

默认端口 `8888`。客户端当前目录必须有 `data/`，六个结果文件会写到
客户端当前目录。

```bash
# 终端 1
./server/server

# 终端 2/3/4，同一个目录
./client/client
```

客户端先输入登录指令：

```text
A login 0
```

程序自动登录、收缓存、发送 `data/0` 中自己的消息，全部 ACK 后输出：

```text
[client A] login phase complete
```

看到这一行再操作下一个客户端。输入退出指令：

```text
logout
```

也兼容 `A logout`。服务器把该客户端剩余消息发完后，客户端输出
`[client A] bye` 并退出。

## 验收现场布局

按 PPT 要求，`server`、`client`、`data` 放在同一个干净目录，先清空
`AB AC BA BC CA CB` 六个文件：

```bash
mkdir -p ~/udp-accept
cd ~/udp-accept
cp ~/repos/labs/netprog-udp/server/server .
cp ~/repos/labs/netprog-udp/client/client .
cp -r ~/repos/labs/netprog-udp/data .
```

教师运行 `checkdata` 获取登录/退出顺序，然后按顺序在三个客户端输入
`X login N` 和 `logout`。

**关键操作节奏**（50% 丢包下必须等程序完成，否则会打乱 checkdata 的
期望文件顺序）：

1. 输入 `login` 后，等该客户端输出 `login phase complete`
2. 输入 `logout` 后，等该客户端输出 `bye` 且进程退出
3. 再进行下一条命令

`checkdata` 用追加模式写文件，必须放在独立干净目录运行，不要和客户端
结果文件混在一起。

## 自动测试

```bash
make test
python3 tests/run_tests.py --rounds 10
```

测试会：

1. 在独立空目录运行 `checkdata`，生成期望的六个文件
2. 启动 server 和 A/B/C 三个 client（全程 50% 丢包）
3. 按 `checkdata` 顺序注入 `login` / `logout`，等待
   `login phase complete` 和 `bye`
4. 逐字节比较六个文件

当前已在 50% 丢包下通过 10 轮随机顺序测试。

## 当前限制

- 每个客户端只登录一次；没有实现退出后重新登录时的 seq 重置
- 超时固定 100ms，适用于本机或低延迟环境；如果现场 RTT 较大需要调大
- 不做滑动窗口，符合 PPT「不建议实现滑动窗口」的要求
- 消息量很小（单次会话最多 27 条），停等 ARQ 足够
