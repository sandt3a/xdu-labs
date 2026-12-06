# 网络程序设计实验报告（TCP 实验草稿）

- 课程：网络程序设计
- 实验：基于 TCP 套接字的网络编程实验（自定义应用层协议）
- 日期：2026-12-03
- 环境：Arch Linux（WSL2），gcc 16.2.1，Python 3.13
- 代码目录：`~/repos/labs/netprog-tcp`

> 说明：本报告中的测试结果来自本机自动化测试，尚未进行教师现场验收；没有伪造验收成绩或录屏。

## 一、实验目的

1. 掌握 TCP 套接字编程：`socket`、`bind`、`listen`、`accept`、`connect`、`fork`、`close`。
2. 理解 TCP 字节流没有消息边界，需要自定义应用层协议完成消息定界。
3. 实现一个“按整数请求下载学生记录”的自定义协议，而不是把整个数据文件当字节流传输。
4. 使用并发服务器（每个连接一个子进程），支持多个客户端同时请求。
5. 客户端生成与服务端格式不同的本地文件，并在 `:close` 后按评分程序 `checkdata.c` 的格式输出指定排名的学生信息。

## 二、思路

课程数据存放在 `data/0` ~ `data/99`，每个文件一个学生。客户端输入一个整数，服务器只打开对应的那一个文件，解析成一条学生记录，按自定义协议封装后发送；客户端解封后立即写一个本地文件。整个过程严格一问一答，不使用 FTP，也不传输整个目录或整个文件。

关键设计：

1. **消息定界**：TCP 是字节流，因此自定义 16 字节消息头，包含 magic、版本、类型、序号和负载长度。接收端先 `readn` 消息头，再按长度 `readn` 负载。
2. **一次一条记录**：服务器每次收到请求只解析 `data/<index>` 一条记录，进程内只保留一个 `struct student`；不使用 `struct student list[100]`。
3. **并发**：父进程循环 `accept`，每个连接 `fork` 一个子进程处理；子进程处理完或收到 FIN 后 `_exit(0)`，父进程用 `SIGCHLD` + `waitpid(WNOHANG)` 回收。
4. **顺序收发**：客户端发送 REQUEST 后阻塞等待 RESPONSE，收到后才读下一行输入；服务器发完响应后才读下一个请求头。
5. **文件格式不同**：服务端是课程给定的多行 `name:` / `ID:` 格式；客户端生成 `student_<ID>_<index>.txt`，使用 `student_id=` 等 `key=value` 行，并把学号放在首行。
6. **正确性对齐评分程序**：`order` 是 0-based 的第 `order` 低成绩；去重语义与 `checkdata.c` 的 `ifread[]` 一致（按学生编号去重）；成绩输出复刻 `printdouble` 的 `d * 10.0 + 0.5` 取整规则；image 部分输出 `image[3*byte]` 和 `image[3*byte+1]` 两个字符。

## 三、协议设计

完整字段表、错误码和状态机见 `docs/protocol.md`，这里给出摘要。

### 3.1 消息头（16 字节，大端）

| 偏移 | 长度 | 字段 | 取值 |
|---:|---:|---|---|
| 0 | 4 | magic | `0x4E505354`（`NPST`） |
| 4 | 1 | version | 1 |
| 5 | 1 | type | 1=请求，2=响应，3=错误 |
| 6 | 2 | flags | 0 |
| 8 | 4 | seq | 客户端递增，服务器回显 |
| 12 | 4 | payload_len | 负载长度，最大 64KB |

### 3.2 请求与响应

- 请求负载固定 4 字节：`int32 index`，学生编号。
- 响应负载：`int32 index`、`int64 ID`、`int32 class`、`double grade`（IEEE 754 位模式，大端）、`uint32 name_len`、`uint32 image_len`、姓名、image 字符串。
- 错误负载：`uint32 code`、`uint32 text_len`、错误文本。

### 3.3 连接与 FIN

```text
客户端                                  服务器子进程
  | connect ---------------------------> accept + fork
  | REQUEST(seq=1,index=5) ------------> readn 请求帧
  |                                     只读取 data/5 一条记录
  | <---------------- RESPONSE(seq=1)   编码并 writen
  | ... 严格交替 ...
  | close()/FIN -----------------------> readn 返回 0，打印 FIN，关闭
  | 进程继续等待 order/byte            子进程 _exit(0)
```

`:close` 不发送特殊关闭消息，直接 `close` 套接字，由 TCP 发送 FIN；服务器识别 `readn` 返回 0 后关闭连接。

## 四、整体框架

```text
+---------------------- client 进程 -----------------------+
| main                                                     |
|   connect_to(host, port)                                 |
|   while (fgets(stdin)):                                  |
|     ":close" -> break                                    |
|     proto_send_request(seq, index)                       |
|     proto_recv -> proto_decode_student                   |
|     student_write_local_file()  (磁盘)                    |
|     remember_student()          (按 index 去重)           |
|   close(fd)  -> FIN                                      |
|   scanf(order, byte)                                     |
|   sort_unique_by_grade()                                 |
|   student_read_local_file(选中文件)                       |
|   student_print_item()  -> stdout 6 行                    |
+----------------------------------------------------------+

+---------------------- server 进程 -----------------------+
| main                                                     |
|   create_listen_socket(port)                             |
|   poll(listen_fd, 1000ms)                                |
|   accept -> fork                                         |
|   parent: close(conn), reap_children()                   |
|   child: handle_client(conn, data_dir)                   |
|     loop:                                                |
|       proto_recv                                         |
|       0  -> FIN, break                                   |
|       <0 -> protocol/read error, break                   |
|       >0 -> decode index                                 |
|             student_load_record(data/<index>)            |
|             proto_send_response                          |
|     close(conn); _exit(0)                                |
+----------------------------------------------------------+

common/
  netio       readn / writen
  protocol    16 字节消息头、REQUEST/RESPONSE/ERROR 编解码
  student     struct student、服务端/客户端文件读写、checkdata 兼容输出
```

服务器父进程只负责监听、`fork` 和回收子进程；每个子进程独立处理一个连接，因此多个客户端可以并行得到响应。服务器端和客户端进程各自只有一个 `struct student` 实例。

## 五、模块功能

### 5.1 common/netio

- `readn(fd, buf, n)`：循环 `read`，处理 `EINTR`，返回实际读取字节数；0 表示 EOF，短读表示对端提前关闭。
- `writen(fd, buf, n)`：循环 `write`，处理 `EINTR` 和短写，返回 `n` 或 -1。
- 所有协议收发都只通过这两个函数，没有直接使用 `send`/`recv`。

### 5.2 common/protocol

- `proto_send` / `proto_recv`：消息头编码、magic/version/长度校验、定界读取。
- `proto_send_request` / `proto_decode_request`：4 字节整数请求。
- `proto_encode_student` / `proto_decode_student`：学生记录定长部分 + 变长姓名/图像。
- `proto_send_response`、`proto_send_error`、`proto_decode_error`。
- 数字全部手动按大端写入/读出，不依赖主机字节序。

### 5.3 common/student

- `struct student` 与 `checkdata.c` 字段一致：`index`、`name[20]`、`ID`、`class`、`grade`、`image[1000]`。
- `student_load_record`：顺序读取服务端 `data/N`，每次只填一个传入的 `struct student`。
- `student_write_local_file`：写客户端格式，文件名为 `student_<ID>_<index>.txt`。
- `student_read_local_file`：最终排名后重新读回选中学生的本地文件。
- `student_print_grade` / `student_print_item`：逐字节复刻 `checkdata.c` 的 `printdouble` 和 `printitem`。

### 5.4 server/server.c

- 创建监听套接字，`SO_REUSEADDR`，默认端口 8888。
- `poll` + `accept`，每个连接 `fork`；父进程关闭连接 fd 并继续监听。
- `SIGCHLD` 处理函数只负责打断 `poll`，主循环用 `waitpid(WNOHANG)` 回收并打印子进程退出状态。
- 子进程调用 `handle_client`：解析请求、打开 `data/<index>`、只读一条记录、发送响应；收到 FIN 后关闭并退出。
- 调试日志：监听端口、accept 地址、fork 的 pid、收到的整数、记录字段、发送响应、FIN、子进程退出。

### 5.5 client/client.c

- 启动即连接服务器，然后逐行读 stdin；既支持每行一个整数，也支持一行多个空格分隔整数（直接粘贴 checkdata 的请求行时仍逐个发送、逐个等待响应）。
- 每个整数递增 `seq`，发送请求并等待响应；校验 `seq` 和返回的 `index`。
- 收到响应后写本地文件，并按 `index` 记录到辅助数组。
- `:close` 只关闭套接字，不退出进程；随后用 `scanf` 读取 `order` 和 `byte`。
- 按成绩升序排序去重后的辅助数组，取第 `order` 个，重新读取该学生的本地文件并输出。
- 调试日志全部写 stderr，stdout 只保留最终 6 行评分输出。

### 5.6 tests

- `checkdata_wrapper.c` 只增加 `<stdbool.h>`，原样包含 `checkdata.c`，不修改评分逻辑。
- `run_tests.py`：编译、生成随机 checkdata 用例、启动服务器、并发运行两个客户端、逐行 diff、检查本地文件格式、原始 socket 并发测试、单连接顺序请求全部 100 条记录并逐字段比对、重复请求去重测试、`:close` 后存活测试、服务器日志检查。

## 六、代码说明

1. **消息定界**：`proto_recv` 先读 16 字节头，校验 magic 和版本，再按 `payload_len` 读负载。这样即使 TCP 把两次响应合并或拆分，接收端也能正确恢复。
2. **单条记录约束**：`server.c` 中 `handle_client` 内的 `static struct student record;` 是服务器进程唯一的学生实例；`student_load_record` 打开一个 `data/<index>` 文件后顺序调用 `fgets`/`sscanf` 解析字段，不缓存其他学生。
3. **客户端单实例**：`client.c` 只有一个全局 `struct student g_student`；去重和排序使用 `g_uniq_index[]`、`g_uniq_id[]`、`g_uniq_grade[]` 三个基础类型辅助数组，最终输出前再从磁盘读回选中记录。
4. **去重**：`remember_student` 按 `index` 查找，已存在则只记录日志不重复计入排名；重复请求的本地文件同名覆盖，因此磁盘和内存都不会重复。
5. **成绩输出**：`student_print_grade` 使用 `unsigned int rounded = (unsigned int)(grade * 10.0 + 0.5)`，`frac == 0` 时只输出整数部分，否则输出 `whole.frac`，与 `checkdata.c` 完全一致。
6. **image 输出**：`student_print_item` 执行 `printf("%c%c\n", st->image[3 * byte], st->image[3 * byte + 1])`，输出第 `byte` 个十六进制字节的两个字符。
7. **并发与回收**：父进程使用 `poll` 等待新连接；`SIGCHLD` 信号打断 `poll`，主循环回收所有已退出子进程，避免僵尸进程。
8. **顺序收发**：客户端在 `request_student` 内完成“发送-接收”后才返回主循环；服务器在 `handle_client` 内完成“接收-读取-发送”后才读下一个请求。

## 七、测试过程与结果

### 7.1 编译

```bash
cd ~/repos/labs/netprog-tcp
make clean && make
```

结果：server 和 client 均无警告编译通过（`-Wall -Wextra -Wpedantic`）。

### 7.2 自动化端到端测试

```bash
make test
# 实际使用
./tests/run_check.sh
```

一次实际运行的输出（checkdata 使用 `time(0)` 随机种子，每次运行数字会不同）：

```text
[build] compiling unmodified checkdata.c via stdbool wrapper
[checkdata] case1: order=7 byte=7 unique=12 requests=12
[checkdata] case2: order=8 byte=35 unique=12 requests=12
[server] listening on port 45335 (attempt 1)
[test] two simultaneous clients, output diff against checkdata
[pass] client1 wrote 12 differently formatted files
[pass] client2 wrote 12 differently formatted files
[pass] client1 matched checkdata output
[pass] client2 matched checkdata output
[test] two open raw connections both answered before either closes
[pass] both concurrent sockets received their records
[test] all 100 records over one sequential connection
[pass] all 100 record payloads decoded exactly
[test] :close stays alive, duplicate requests are deduplicated
[pass] client is still alive after :close
[pass] dedup client wrote 4 differently formatted files
[pass] 7 requests with duplicates produced 4 deduplicated files
[test] server debug log covers accept/request/FIN/child exit
[pass] server log: 6 accepts, 133 requests, 133 responses, 6 FINs, 6 child exits

ALL TESTS PASSED
```

该结果验证：

1. 两个客户端同时连接、同时运行，各自输出与对应 `checkdata` 期望的 6 行逐字节完全一致（含行尾换行）。
2. 两个原始 socket 在都不关闭的情况下同时发送请求，双方都能在超时前收到正确记录，说明服务器是并发处理而不是串行等待一个连接结束。
3. 单个连接按顺序请求 0~99 全部 100 条记录，返回的 index、姓名、学号、班级、成绩、image 与 `data/` 逐字段一致。
4. `:close` 后客户端进程保持存活，直到输入 `order` 和 `byte` 才输出并退出。
5. 7 次请求中包含重复编号，最终只生成 4 个去重文件，排名结果正确。
6. 客户端本地文件首行为 `student_id=...`，与服务端 `name:` 格式不同。
7. 服务器日志覆盖 accept、收到请求整数、发送响应、FIN 和子进程退出。

### 7.3 未进行的项目

- 尚未进行教师现场验收，因此没有验收分数。
- 尚未录制演示视频，报告中的录屏位置均为占位符。

## 八、录屏演示脚本（占位）

- [录屏：在 server 目录运行 `./server`，展示监听端口调试信息]
- [录屏：在 client1、client2 目录分别运行 `./client`，展示两个客户端建立连接、服务器 accept 和 fork 日志]
- [录屏：按 checkdata1 输入请求整数，展示客户端生成 `student_<ID>_<index>.txt` 文件，打开文件展示格式与 `data/` 不同]
- [录屏：输入 `:close`，展示客户端不退出，再输入 order 和 byte，对比 checkdata1 输出]
- [录屏：对 client2 重复 checkdata2 的请求、文件和输出对比]
- [录屏：切回服务器界面展示请求、响应、FIN、子进程退出日志]

## 九、问题与风险

1. `checkdata.c` 的 `order = rand() % 7 + 4` 可能大于等于本次唯一学生数，此时评分程序自身会访问未初始化的 `order_index[order]`，结果不确定。测试脚本因此会检查 `order < 唯一学生数`，不满足时等待新的随机种子重跑；现场验收时应以教师实际运行结果为准。
2. 客户端对 `order` 越界会打印错误日志并以非 0 退出；这是防御性行为，正常 checkdata 输入不会触发。
3. 客户端调试日志写在 stderr，stdout 只有最终 6 行，避免日志破坏与 checkdata 的逐行比较；现场演示时两个流都会显示在终端。
4. 服务器默认只监听 IPv4 `0.0.0.0`；跨机器验收时需要用实际服务器 IP 启动客户端，并确保防火墙放行端口。
5. 测试和 `data/` 使用仓库内副本，正式验收应确认使用课程提供的最新 `data/` 目录。
6. 代码未使用 TCP 半关闭以外的额外关闭握手；`:close` 通过 `close()` 发 FIN，服务器以 `readn` 返回 0 识别，符合实验要求。

## 十、结论

本实现完成了题目要求：自定义应用层协议、readn/writen 定界收发、fork 并发服务器、单条学生记录读取、客户端本地文件格式转换、`:close` 后不退出并按 checkdata 格式输出排名结果。自动化测试覆盖了双客户端并发、原始 socket 并发、100 条记录全量校验、重复请求去重和输出逐字节比对，当前全部通过。现场验收和视频演示仍需人工完成。
