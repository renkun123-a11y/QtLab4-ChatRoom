# 实验四：多线程程序设计 —— 多用户聊天室

- 开发者：张梓鸿　2024414300227　24软卓2班
- 开发环境：Qt 6.7.2（MinGW 13.1 64-bit）、Git、Windows 11
- 项目类型：qmake `subdirs`，包含 `server`、`client`、`tests` 三个子工程

## 功能

- 基于 `QTcpServer` / `QTcpSocket` 的客户机-服务器聊天室；
- 所有在线成员广播消息，也可以在下拉框中选择成员发送私聊，私聊由服务器转发；
- JSON 行协议（每条消息一行紧凑 JSON，以 `\n` 结束）；
- `QThreadPool + QRunnable` 解析与校验消息，线程池上限 4 线程；
- `QSemaphore` 限制同时在途的任务数，预算用尽时挂起调度、稍后重试，不丢消息；
- 每个会话内部按序号重排线程池返回结果，保证 `join`、`chat`、`leave` 的语义顺序；
- 独立的 `LogWriter`（继承 `QThread`）异步写文件日志，界面线程只负责展示；
- 服务器启动/停止状态、连接失败、服务器关闭、异常断开、昵称重复等情况都有明确提示；
- 用户列表在加入、主动退出、异常断开、服务器停止后始终保持一致；
- 未加入聊天室的连接不进入用户列表，单条消息最大 500 字符，单帧最大 64 KB，最多 64 个连接。

## 目录结构

```
lab4-chat/
├── QtLab4Chat.pro            subdirs 总工程
├── build.bat / run-*.bat     Windows 构建、运行、测试脚本
├── common/
│   ├── protocol.h/.cpp       JSON 行协议、消息校验、用户名校验
│   ├── appinfo.h/.cpp        程序名、学号、姓名、窗口标题
│   ├── userlistwidget.h/.cpp 在线成员列表控件
│   ├── chat.qss              客户端/服务器统一界面样式
│   ├── resources.qrc         样式和图标资源
│   └── icons/
├── server/
│   ├── main.cpp
│   ├── serverwindow.h/.cpp   服务器页面、日志面板、状态展示
│   ├── chatserver.h/.cpp     会话管理、线程池、信号量、广播/私聊路由
│   └── logwriter.h/.cpp      QThread 文件日志线程
├── client/
│   ├── main.cpp
│   ├── clientwindow.h/.cpp   连接、用户列表、收发消息、状态机
│   └── chatview.h/.cpp       聊天气泡视图
└── tests/
    └── tst_chat.cpp          QtTest 集成测试
```

## 协议

客户端与服务器之间使用 UTF-8 编码的 JSON 行协议：

| 方向 | type | 关键字段 | 说明 |
|---|---|---|---|
| C → S | `join` | `name` | 加入聊天室，昵称 2–16 位中文/字母/数字/下划线 |
| S → C | `welcome` | `name`、`users`、`count` | 加入成功，携带初始在线成员快照 |
| S → C | `userlist` | `users`、`count` | 成员变化后的完整列表 |
| C → S | `chat` | `text` | 广播消息 |
| S → C | `chat` | `from`、`text`、`ts`、`seq` | 广播给所有在线成员，发送者也收到一份 |
| C → S | `private` | `to`、`text` | 私聊请求 |
| S → C | `private` | `from`、`to`、`text`、`ts`、`seq` | 只发给发送者和收件人 |
| C → S | `leave` | — | 主动退出 |
| S → C | `left` | — | 退出确认，随后服务器关闭该连接 |
| S → C | `system` | `text`、`ts`、`seq`、`kind` | 加入/离开等系统消息 |
| S → C | `error` | `text`、`code` | 非法 JSON、重名、收件人不在线等错误 |
| S → C | `server_stop` | `text`、`ts` | 服务器停止前通知所有连接 |

## 线程模型

1. **界面线程**：所有 `QTcpSocket`、`QTcpServer`、成员列表和界面控件都在此线程创建和访问，网络写入使用异步 `write()`，不做阻塞等待。
2. **解析线程池**：`QTcpServer` 接收连接后，主线程把完整 JSON 行交给 `QThreadPool`（4 个线程）中的 `ParseTask`。任务只做无共享状态的 JSON 解析、类型校验和字段整理，再把结果通过 queued invocation 送回主线程。
3. **线程池次序**：一个会话的多条消息可以同时在池中解析，但每个结果带会话内序号；回到主线程后按序号依次应用，避免广播、退出、用户列表更新乱序。
4. **信号量**：`QSemaphore m_taskBudget{128}` 限制在途解析任务数量，获取不到许可证时保留消息队列并稍后重试。
5. **日志线程**：`LogWriter` 继承 `QThread`，与主线程通过互斥量和条件变量队列交换日志，磁盘写入不阻塞界面。

共享状态（用户列表、会话表、序号）只由界面线程修改；工作线程不直接触碰 socket 和界面控件。

## 构建与运行

```bat
build.bat          :: qmake + mingw32-make + windeployqt
run-server.bat     :: 启动服务器
run-client.bat     :: 启动客户端（可重复运行多次）
run-tests.bat      :: 运行集成测试
```

默认监听 `127.0.0.1:6000`。客户端输入服务器地址、端口和昵称后点击“连接并加入”；成功后可发送广播或在“发送给”下拉框选择成员发送私聊。

## 测试

`tests/tst_chat.cpp` 使用 QtTest 在进程内启动真实 `ChatServer` 和多个 `QTcpSocket` 客户端，覆盖：

1. 协议字段、昵称和消息长度校验；
2. 非法 JSON 返回错误且连接继续可用；
3. 三个客户端加入、广播只送达一次；
4. 私聊只到达发送者与收件人，不在线/给自己发私聊会报错；
5. 主动退出后其余客户端收到一致的用户列表；
6. 直接 `abort()` 模拟异常断开，服务器不崩溃且可继续加入新客户端；
7. 昵称重复被拒绝，用户列表不变；
8. 三个客户端连续快速发送 120 条消息，不丢失、不重复、每个发送者内部顺序保持不变；
9. 服务器停止通知所有客户端，关闭后拒绝连接，重启后可重新加入；
10. 线程池与信号量指标处于有界状态。
