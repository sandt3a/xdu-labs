# 网络程序设计实验报告（TCP 实验草稿）

- 课程：网络程序设计
- 实验：基于 TCP 套接字的网络编程实验（自定义 FTP 应用层协议）
- 日期：2026-12-16
- 环境：Arch Linux（WSL2），g++ 16.2.1，Python 3.14.10
- 代码目录：`~/repos/xdu-labs/netprog-tcp`

> 说明：本报告中的测试结果来自本机自动化测试，尚未进行教师现场验收；没有
> 伪造验收成绩或录屏。

## 一、实验目的

1. 掌握 TCP 套接字编程：`socket`、`bind`、`listen`、`accept`、`connect`、`fork`、`close`。
2. 理解 TCP 字节流没有消息边界，需要自定义应用层协议完成消息定界。
3. 自行设计一个 FTP 风格的下载协议，按整数请求下载学生记录，而不是把整个数据文件当字节流传输。
4. 使用并发服务器（每个连接一个子进程），支持多个客户端同时请求。
5. 客户端生成与服务端格式不同的本地文件，并在 `:close` 后按评分程序 `checkdata.c` 的格式输出指定排名的学生信息。

## 二、思路

课程数据存放在 `data/0` ~ `data/99`，每个文件一个学生。客户端输入一个整数，
服务器只打开对应的那一个文件，解析成一条学生记录，按自定义协议封装后发送；
客户端解封后立即写一个本地文件。整个过程严格一问一答，不传输整个目录或整个
文件。

关键设计：

1. **消息定界**：TCP 是字节流，因此每条消息使用 4 字节大端长度前缀。接收端先
   `readn` 4 字节，再按长度 `readn` 文本负载。
2. **一次一条记录**：服务器每次收到请求只解析 `data/<index>` 一条记录，子进程内
   只保留一个 `Student` 实例；客户端也只有一个 `Student` 实例，排名信息用辅助
   记录数组保存。
3. **并发**：父进程循环 `accept`，每个连接 `fork` 一个子进程处理；子进程处理完
   或收到 FIN 后 `_exit(0)`。父进程忽略 `SIGCHLD`，由内核自动回收子进程。
4. **顺序收发**：客户端发送请求后阻塞等待响应，收到后才发送下一条；服务器发完
   响应后才读下一条请求。
5. **文件格式不同**：服务端是课程给定的多行 `name:` / `ID:` 格式；客户端生成
   `student_<ID>_<index>.txt`，使用 `student_id=` 等 `key=value` 行。
6. **正确性对齐评分程序**：按学生编号去重，按成绩升序稳定排序，输出
   `checkdata.c` 规定的 6 行；成绩复刻 `printdouble` 的 `grade * 10.0 + 0.5`
   规则，image 输出第 `byte` 个字节的两个字符。
7. **验收契约**：两端各阶段调试信息、服务器收到的整数、单 `Student` 实例限制
   都按实验要求保留；按 PPT 说明不检查输入格式和范围。

## 三、协议设计

完整说明见 `docs/protocol.md`，这里给出摘要。

### 3.1 消息帧

每条消息 = 4 字节大端无符号长度 + 该长度的文本负载。长度协议不作额外限制，
实验数据保证合法。

### 3.2 请求与响应

- 请求负载：学生编号的十进制文本，例如 `5`。
- 响应负载固定 5 行，换行分隔，最后一行不带结尾换行：

| 行 | 内容 | 说明 |
|---:|---|---|
| 1 | name | 学生英文名 |
| 2 | ID | 11 位学号 |
| 3 | class | 42/43/44 |
| 4 | grade | 0.5 的整数倍，已保证互不相同 |
| 5 | image | 竖线分隔的十六进制字节串 |

响应不带 index，客户端用当前请求编号即可。负载只包含字段值，不是服务端文件
原文，客户端需要重新生成不同格式的本地文件。

### 3.3 连接与 FIN

```text
客户端                                  服务器子进程
  | connect ---------------------------> accept + fork
  | REQUEST(index=5) ------------------> readn 4 字节长度 + 负载
  |                                     只读取 data/5 一条记录
  | <---------------- RESPONSE(5 行)    writen 长度 + 负载
  | ... 严格交替 ...
  | close()/FIN -----------------------> readn 返回 0，打印 FIN，关闭
  | 进程继续等待 order/byte            子进程 _exit(0)
```

`:close` 不发送特殊关闭消息，直接 `close` 套接字，由 TCP 发送 FIN；服务器识别
`readn` 返回 0 后关闭连接。

## 四、整体框架

```text
+---------------------- client 进程 -----------------------+
| main                                                     |
|   connect(host, port)                                    |
|   while (cin >> token):                                  |
|     ":close" -> break                                    |
|     send_frame(index)                                    |
|     recv_frame -> decode_student                         |
|     write_local_file()          (磁盘)                    |
|     remember()                  (按 index 去重)           |
|   close(fd)  -> FIN                                      |
|   cin >> order >> byte                                   |
|   按 grade 稳定排序辅助记录                                |
|   read_local_file(选中文件)                               |
|   print_item()  -> stdout 6 行                            |
+----------------------------------------------------------+

+---------------------- server 进程 -----------------------+
| main                                                     |
|   socket / bind / listen                                 |
|   signal(SIGCHLD, SIG_IGN)                               |
|   loop: accept -> fork                                   |
|     parent: close(conn), continue                        |
|     child: serve_connection(conn)                        |
|       loop:                                              |
|         recv_frame                                       |
|         0  -> FIN, break                                 |
|         <0 -> read error, break                          |
|         >0 -> stoi(index)                                |
|               load_record(data/<index>)                  |
|               send_frame(encode_student(record))         |
|       close(conn); _exit(0)                              |
+----------------------------------------------------------+

common/tcp_proto.hpp
  Student 结构体、readn / writen、send_frame / recv_frame、
  encode_student / decode_student
```

服务器父进程只负责监听和 `fork`；每个子进程只有自己的一个 `Student` 实例，
独立处理一个连接，因此多个客户端可以并行得到响应。

## 五、模块功能

### 5.1 common/tcp_proto.hpp

- `Student`：`index`、`name`、`id`、`class_id`、`grade`、`image`，用 `std::string`
  保存文本字段。
- `readn(fd, buf, n)`：循环 `read`，处理 `EINTR`，返回实际读取字节数；0 表示
  EOF，短读表示对端提前关闭。
- `writen(fd, buf, n)`：循环 `write`，处理 `EINTR` 和短写，返回 `n` 或 -1。
- `send_frame` / `recv_frame`：4 字节大端长度帧的编码与定界读取；
  `recv_frame` 返回 1 表示收到完整帧，0 表示干净 FIN，-1 表示短线或 I/O 错误。
- `encode_student` / `decode_student`：5 行文本负载的编解码；
  `decode_student` 用当前请求编号填充 `st.index`。

### 5.2 server/server.cpp

- 创建监听套接字，`SO_REUSEADDR`，默认端口 8888、数据目录 `./data`。
- `accept` 每个连接后 `fork`；父进程关闭连接 fd 继续监听，子进程调用
  `serve_connection()`。
- `serve_connection()`：循环 `recv_frame`，解析请求整数，调用 `load_record()`
  只打开并解析 `data/<index>` 这一条记录，再 `send_frame(encode_student())`；
  收到 FIN 或错误时关闭连接退出。
- 调试日志写 stdout：监听端口、accept 地址、fork 的子进程、子进程开始/结束、
  收到的整数、读取的记录、发送响应、收到 FIN。

### 5.3 client/client.cpp

- 连接服务器后按空白分隔读取 stdin，既支持每行一个整数，也支持直接粘贴
  checkdata 的整行请求；每读一个整数发送一次请求并阻塞等待响应。
- 收到响应后立即写 `student_<ID>_<index>.txt`，并记录 index/ID/grade 用于去重
  和排名；进程内只有一个 `Student` 实例。
- `:close` 只关闭套接字发送 FIN，进程不退出；随后从 stdin 读取 `order` 和
  `byte`（支持写在 `:close` 同一行）。
- 按成绩升序稳定排序去重后的记录，重新读取选中学生的本地文件，按
  `checkdata.c` 格式输出 6 行到 stdout。
- 调试日志全部写 stderr，stdout 只保留最终评分输出。

### 5.4 tests

- `checkdata_wrapper.c` 只增加 `<stdbool.h>`，原样包含 `checkdata.c`，不修改
  评分逻辑。
- `run_tests.py`：编译、生成随机 checkdata 用例、启动服务器、并发运行两个
  客户端、逐字节比较输出、检查本地文件格式、原始 socket 并发、单连接请求
  全部 100 条记录、重复请求去重、`:close` 后存活、服务器日志检查。

## 六、代码说明

1. **消息定界**：`recv_frame` 先读 4 字节头，再按长度读负载。即使 TCP 把两次
   响应合并或拆分，接收端也能正确恢复边界。
2. **单条记录约束**：`serve_connection` 内的局部 `Student record` 是服务器子
   进程唯一的学生实例；`load_record` 打开一个 `data/<index>` 文件后顺序读取
   各字段，不缓存其他学生。
3. **客户端单实例**：`main` 中只有一个局部 `Student student`；去重和排序使用
   `vector<Ranked>` 辅助记录，最终输出前再从磁盘读回选中记录。
4. **去重**：`remember` 按 `index` 查找，已存在则只记录日志不重复计入排名；
   重复请求的本地文件同名覆盖，因此磁盘和内存都不会重复。
5. **成绩输出**：`print_grade` 使用 `unsigned rounded = grade * 10.0 + 0.5`，
   `frac == 0` 时只输出整数部分，否则输出 `whole.frac`，与 `checkdata.c` 一致。
6. **image 输出**：`print_item` 输出 `st.image[3 * byte]` 和
   `st.image[3 * byte + 1]` 两个字符。
7. **并发与回收**：父进程忽略 `SIGCHLD`，子进程退出后由内核自动回收，避免僵尸
   进程；每个连接独立子进程并发服务。
8. **顺序收发**：客户端在 `request` 内完成“发送-接收-写文件”后才读下一个输入；
   服务器在 `serve_connection` 内完成“接收-读取-发送”后才读下一个请求。

## 七、测试过程与结果

### 7.1 编译

```bash
cd ~/repos/xdu-labs/netprog-tcp
make clean && make
```

结果：server 和 client 均无警告编译通过（`-Wall -Wextra -Wpedantic`），开发
构建开启 `-D_GLIBCXX_DEBUG -fsanitize=address,undefined`。

### 7.2 自动化端到端测试

```bash
make test
```

一次实际运行的输出（checkdata 使用 `time(0)` 随机种子，每次运行数字会不同）：

```text
[build] make
[build] compiling unmodified checkdata.c via stdbool wrapper
[checkdata] case1: order=7 byte=54 unique=12 requests=13
[checkdata] case2: order=5 byte=56 unique=12 requests=12
[server] listening on port 47115 (attempt 1)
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
[test] server debug log covers accept/request/FIN/child finish
[pass] server log: 6 accepts, 134 requests, 134 responses, 6 FINs, 6 child finishes

ALL TESTS PASSED
```

该结果验证：

1. 两个客户端同时连接、同时运行，各自输出与对应 `checkdata` 期望的 6 行逐字节
   完全一致（含行尾换行）。
2. 两个原始 socket 在都不关闭的情况下同时发送请求，双方都能在超时前收到正确
   记录，说明服务器是并发处理而不是串行等待一个连接结束。
3. 单个连接按顺序请求 0~99 全部 100 条记录，返回的 index、姓名、学号、班级、
   成绩、image 与 `data/` 逐字段一致。
4. `:close` 后客户端进程保持存活，直到输入 `order` 和 `byte` 才输出并退出。
5. 7 次请求中包含重复编号，最终只生成 4 个去重文件，排名结果正确。
6. 客户端本地文件首行为 `student_id=...`，与服务端 `name:` 格式不同。
7. 服务器日志覆盖 accept、收到请求整数、发送响应、FIN 和子进程结束。

### 7.3 未进行的项目

- 尚未进行教师现场验收，因此没有验收分数。
- 尚未录制演示视频，报告中的录屏位置均为占位符。

## 八、录屏演示脚本（占位）

- [录屏：在 server 目录运行 `./server`，展示监听端口调试信息]
- [录屏：在 client1、client2 目录分别运行 `./client`，展示两个客户端建立连接、服务器 accept 和 fork 日志]
- [录屏：按 checkdata1 输入请求整数，展示客户端生成 `student_<ID>_<index>.txt` 文件，打开文件展示格式与 `data/` 不同]
- [录屏：输入 `:close`，展示客户端不退出，再输入 order 和 byte，对比 checkdata1 输出]
- [录屏：对 client2 重复 checkdata2 的请求、文件和输出对比]
- [录屏：切回服务器界面展示请求、响应、FIN、子进程结束日志]

## 九、问题与风险

1. `checkdata.c` 的 `order = rand() % 7 + 4` 可能大于等于本次唯一学生数，此时
   评分程序自身会访问未初始化的 `order_index[order]`，结果不确定。测试脚本因此
   会检查 `order < 唯一学生数`，不满足时等待新的随机种子重跑；现场验收时应以
   教师实际运行结果为准。
2. 客户端调试日志写在 stderr，stdout 只有最终 6 行，避免日志破坏与 checkdata
   的逐字节比较；现场演示时两个流都会显示在终端。
3. 服务器默认只监听 IPv4 `0.0.0.0`；跨机器验收时需要用实际服务器 IP 启动客户
   端，并确保防火墙放行端口。
4. 测试和 `data/` 使用仓库内副本，正式验收应确认使用课程提供的最新 `data/`
   目录。
5. 协议按实验默认输入合法设计，不做输入范围校验；`:close` 通过 `close()` 发
   FIN，服务器以 `readn` 返回 0 识别，符合实验要求。

## 十、结论

本实现完成了题目要求：自定义应用层协议、readn/writen 定界收发、fork 并发
服务器、单条学生记录读取、客户端本地文件格式转换、`:close` 后不退出并按
checkdata 格式输出排名结果。自动化测试覆盖了双客户端并发、原始 socket 并发、
100 条记录全量校验、重复请求去重和输出逐字节比对，当前全部通过。现场验收
和视频演示仍需人工完成。
