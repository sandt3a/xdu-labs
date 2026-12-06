# 自定义应用层协议说明（NPST/1）

本实验不使用 FTP，也不传输整个 `data/` 文件。客户端每发送一个整数请求，服务器只读取并封装该编号对应的一条学生记录，返回一个自定义协议消息；客户端解封后立即生成一个本地文件。协议名为 NPST（Network Programming Student Transfer），版本 1。

## 1. 设计目标

1. 跑在 TCP 字节流之上，必须自己解决消息边界问题。
2. 严格一问一答：客户端收到上一条响应后才能发送下一条请求。
3. 服务端每次只解析一条学生记录，客户端每个进程只保留一个 `struct student`。
4. 请求、响应、错误都由 `readn()` / `writen()` 完成收发。
5. 服务端 `data/N` 文件格式与客户端生成的本地文件格式不同。

## 2. 消息帧格式

每条消息 = 固定 16 字节消息头 + 可变长负载。所有多字节整数使用网络字节序（大端）。TCP 本身没有消息边界，接收端先 `readn` 16 字节消息头，再按 `payload_len` `readn` 负载，从而恢复边界。

| 偏移 | 长度 | 字段 | 说明 |
|---:|---:|---|---|
| 0 | 4 | magic | 固定 `0x4E505354`，ASCII 为 `NPST` |
| 4 | 1 | version | 固定 `0x01` |
| 5 | 1 | type | 1=REQUEST，2=RESPONSE，3=ERROR |
| 6 | 2 | flags | 保留，当前恒为 0 |
| 8 | 4 | seq | 客户端递增序号，服务器原样回显 |
| 12 | 4 | payload_len | 负载长度，最大 65536 字节 |

`payload_len` 为 0 时没有负载。任何 magic、version 或长度不合法的消息都视为协议错误，接收端关闭连接。

### 2.1 请求 REQUEST（type=1）

负载固定 4 字节：

| 偏移 | 长度 | 字段 | 说明 |
|---:|---:|---|---|
| 0 | 4 | index | 有符号 32 位整数，学生编号 0~99 |

例子：请求编号 5、序号 1：

```text
4E 50 53 54 01 01 00 00 00 00 00 01 00 00 00 04 00 00 00 05
```

### 2.2 响应 RESPONSE（type=2）

负载先放 32 字节固定部分，再放姓名和图像两个变长字段。姓名和图像都不带结尾 `\0`，也不带换行。

| 偏移 | 长度 | 字段 | 编码 |
|---:|---:|---|---|
| 0 | 4 | index | int32，大端 |
| 4 | 8 | ID | int64，大端 |
| 12 | 4 | class | int32，大端 |
| 16 | 8 | grade | IEEE 754 binary64 的 64 位位模式，按大端传输 |
| 24 | 4 | name_len | uint32，`name_len <= 19` |
| 28 | 4 | image_len | uint32，`image_len <= 999` |
| 32 | name_len | name | 学生英文名，不带 `\0` |
| 32+name_len | image_len | image | 形如 `84|5E|BB|...|F6` 的 ASCII 字节串 |

`grade` 直接传 double 的位模式而不是文本，避免十进制格式化造成误差；发送端 `memcpy` 出 64 位无符号整数后按大端写入，接收端反向还原。负载总长为 `32 + name_len + image_len`，本实验数据最大约 1KB，远小于 64KB 上限。

### 2.3 错误 ERROR（type=3）

| 偏移 | 长度 | 字段 | 说明 |
|---:|---:|---|---|
| 0 | 4 | code | 错误码 |
| 4 | 4 | text_len | 错误文本长度 |
| 8 | text_len | text | 可读错误信息，不带 `\0` |

| 错误码 | 名称 | 含义 |
|---:|---|---|
| 1 | BAD_REQUEST | 请求负载长度不是 4 或无法解析 |
| 2 | NO_SUCH_STUDENT | `data/<index>` 打不开或格式错误 |
| 3 | INTERNAL | 服务端内部错误 |
| 4 | BAD_MESSAGE | 收到不支持的消息类型 |

错误消息同样回显请求的 `seq`。本实验默认输入合法，正常情况下客户端只会收到 RESPONSE。

## 3. 交互状态机

```text
客户端                                      服务器子进程
  |  connect -------------------------------> | accept + fork
  |  REQUEST(seq=1,index=5) ----------------> | readn 请求帧
  |                                           | 只读取 data/5 一条记录
  |  <---------------- RESPONSE(seq=1)        | 编码并 writen
  |  REQUEST(seq=2,index=9) ----------------> | ...
  |  <---------------- RESPONSE(seq=2)        |
  |  close() / FIN -------------------------> | readn 返回 0，打印 FIN 日志
  |                                           | close，子进程 _exit(0)
  |  进程不退出，继续从 stdin 读 order/byte    |
```

规则：

- 客户端同一时刻最多有一个未完成的请求，收到响应后才读下一行输入并发送。
- 服务器同一时刻只处理当前连接的一条请求，读完一条记录、发完响应后才读下一个请求头。
- `:close` 不发送任何“关闭消息”，客户端直接 `close(socket)`，由 TCP 发送 FIN；服务器用 `readn` 返回 0 识别 FIN。
- 服务器父进程继续 `accept`，每个连接由一个子进程处理，处理完退出。

## 4. 学生记录编码与两端文件格式

### 4.1 服务端文件 `data/N`

由课程资料提供，每个学生一个文本文件，包含 `name:`、`ID:`、`class:`、`grade:`、`image:` 等行。服务器收到请求后只打开 `data/<index>`，顺序读入唯一的 `struct student`，再编码成 RESPONSE。

### 4.2 客户端本地文件

客户端收到 RESPONSE 后写文件，文件名为：

```text
student_<ID>_<index>.txt
```

内容格式与服务端不同（把学号放在第一行，并改用 `key=value`）：

```text
student_id=20246928863
student_index=0
name=Eden
class=44
grade=32.5
image=84|5E|BB|7B|...
```

同一编号被重复请求时，文件名相同，后一次覆盖前一次，因此磁盘上天然不会出现重复学生；客户端内存里还会按 `index` 再去重一次，用于最终排名。

### 4.3 排名与输出

`:close` 后客户端进程保持运行，从 stdin 再读两个整数 `order`、`byte`，然后：

1. 对所有已接收学生按 `index` 去重（与 `checkdata.c` 的 `ifread[]` 语义一致）。
2. 按 `grade` 升序排序。
3. 取 0-based 的第 `order` 个学生，重新读回该学生的本地文件。
4. 按 `checkdata.c` 的 `printitem` 格式输出：index、name、ID、class、grade、`image[3*byte]` 和 `image[3*byte+1]`。
5. 输出完毕后进程正常退出。

`grade` 使用与 `checkdata.c` 完全相同的 `unsigned int rounded = d * 10.0 + 0.5` 规则；image 部分输出的是第 `byte` 个十六进制字节的两个字符，与评分程序的 `%c%c` 行为一致。

## 5. 序号与异常处理

- 客户端 `seq` 从 1 开始，每发一条请求加一；服务器在响应/错误中原样回显。客户端校验 `seq`，不匹配则报错退出。
- 服务器 `proto_recv` 返回 0 表示 FIN；返回 -1 表示协议错误或读写错误，子进程记录日志后关闭连接。
- 客户端收到 ERROR 只记录日志并继续读取用户输入，不写本地文件。
- 所有 socket 读写都经过 `writen()` / `readn()`，正确处理 `EINTR` 和短写/短读。
- 客户端和服务器都忽略 `SIGPIPE`，避免对端提前关闭时进程被信号终止。

## 6. 日志约定

- 服务器调试信息写 stdout：监听端口、accept、fork、收到的整数、读取的记录、发送响应、FIN、子进程退出。
- 客户端调试信息写 stderr：连接、发送请求、收到响应、写文件、去重、关闭、读取 order/byte。
- 客户端 stdout 只保留最终 6 行评分输出，保证与 `checkdata.c` 的 diff 完全一致。
