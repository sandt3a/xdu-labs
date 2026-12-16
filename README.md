# xdu-labs

西安电子科技大学《网络程序设计》课程实验代码。

## 实验目录

### `netprog-tcp/`：基于 TCP 套接字的网络编程

并发 TCP 服务器 + 自定义 FTP 应用层协议（4 字节长度帧），按整数请求下载
学生记录；客户端生成独立格式的本地文件，并在 `:close` 后按 `checkdata.c`
格式输出结果。

```bash
cd netprog-tcp
make
python3 tests/run_tests.py
```

报告草稿：`netprog-tcp/report/report.md`

### `netprog-udp/`：基于 UDP 套接字的网络编程

多客户端 UDP 聊天软件，服务器维护离线消息缓存。当前实现为第一档
「默认传输可靠」的最小 C++23 版本：直接 `send()` / `sendto()`，
不做丢包模拟和 ACK/重传；`make accept` 可生成验收目录。

```bash
cd netprog-udp
make
python3 tests/run_tests.py --rounds 10
```

## 代码原则

两个实验的最小实现遵循 [PRINCIPLES.md](PRINCIPLES.md)：按题目要求实现、信任
合法输入、输出与评分程序逐字节对齐。TCP 实验的各阶段调试信息、单 `student`
实例限制属于验收契约，不按通用简化规则删除。

## 构建产物

仓库不包含 `server/server`、`client/client`、`tests/checkdata` 等编译产物，
运行各目录的 `make` 生成。

## 数据与说明

- 两个实验的 `data/` 均为课程实验数据副本，便于自包含运行测试。
- 实验实现和测试均在 Linux 下完成。
