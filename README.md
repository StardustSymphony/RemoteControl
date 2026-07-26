# RemoteControl 远程控制（Win32 C++ 教学项目）

一个基于 Win32 API + Winsock 的最小化远程控制项目，包含被控端（服务端）与主控端（客户端）两个程序，演示屏幕捕获、图像传输、鼠标/键盘事件远程重放的完整链路。


---

## 1. 项目结构

```
RemoteControl/
├── RemoteControl.slnx          # 解决方案（VS2026 新格式）
├── Common/
│   └── Protocol.h              # 公共协议定义（两端共享，必须保持纯 ASCII）
├── RemoteControl/              # 被控端（服务端，Console 程序）
│   ├── RemoteControl.cpp
│   └── RemoteControl.vcxproj
├── Client/                     # 主控端（客户端，Windows 窗口程序）
│   ├── Client.cpp
│   └── Client.vcxproj
└── x64/Debug/                  # 生成输出目录
    ├── RemoteControl.exe       # 运行在被控机器
    └── Client.exe              # 运行在主控机器
```

- **RemoteControl.exe（服务端/被控端）**：监听 TCP 9999，响应截屏请求并回传 JPEG 帧；接收并重放鼠标/键盘事件。
- **Client.exe（客户端/主控端）**：窗口中实时显示远程画面，将本机鼠标/键盘操作转发给服务端执行。

## 2. 通信协议

### 2.1 数据包格式

TCP 流式传输，1 字节对齐（`#pragma pack(1)`），固定 12 字节包头：

| 字段 | 类型 | 说明 |
|---|---|---|
| magic | int (4B) | 固定 `0x55AA77CC`，用于流中对齐找包 |
| cmd | int (4B) | 命令字，见下表 |
| body_len | int (4B) | 数据体长度（可为 0，表示空包） |
| body | byte[] | 数据体，长度由 body_len 指定 |

接收缓冲：`RECV_BUFF_SIZE = 8 MB`（`Common/Protocol.h`）。

### 2.2 命令字

| cmd | 名称 | 方向 | 说明 |
|---|---|---|---|
| 1 | CMD_SCREEN | C→S 请求 / S→C 应答 | 客户端请求一帧；服务端回传 JPEG 图像数据 |
| 2 | CMD_MOUSE | C→S | 鼠标事件（Mouse 结构体） |
| 4 | CMD_KEYBOARD | C→S | 键盘事件（KeyBoard 结构体） |
| 2026 | CMD_TESTCONNECT | C→S | 连通性测试 |

### 2.3 鼠标结构体与动作枚举

```cpp
struct Mouse { int action; POINT ptXY; };   // 12 字节
```

| action | 值 | 说明 | action | 值 | 说明 |
|---|---|---|---|---|---|
| MOUSE_MOVE | 1 | 移动 | MOUSE_MUP | 7 | 中键抬起 |
| MOUSE_LDOWN | 2 | 左键按下 | MOUSE_LCLICK | 8 | 左键单击 |
| MOUSE_LUP | 3 | 左键抬起 | MOUSE_RCLICK | 9 | 右键单击 |
| MOUSE_RDOWN | 4 | 右键按下 | MOUSE_MCLICK | 10 | 中键单击 |
| MOUSE_RUP | 5 | 右键抬起 | MOUSE_LDCLICK | 11 | 左键双击 |
| MOUSE_MDOWN | 6 | 中键按下 | MOUSE_RDCLICK | 12 | 右键双击 |
|  |  |  | MOUSE_MDCLICK | 13 | 中键双击 |

> 注意：协议使用 ENUM_MOUSE 枚举值，**不是** Windows 的 `WM_*` 消息值。

### 2.4 键盘结构体

```cpp
struct KeyBoard { int virtual_code; int key_status; };  // key_status: 0=按下, 1=抬起
```

服务端用 `SendInput` 重放，`key_status=1` 时置 `KEYEVENTF_KEYUP`。

### 2.5 交互时序（锁步请求-应答）

```
客户端                                服务端
   | ---- CMD_SCREEN 请求 -----------> |
   | <--- CMD_SCREEN (JPEG 帧) ------- |   （帧 >6MB 时回传空包应答，保持协议同步）
   | ---- CMD_SCREEN 请求 -----------> |
   |              ...                 |
   | ---- CMD_MOUSE / CMD_KEYBOARD --> |   （随时插入，服务端按类型投递到对应处理线程）
```

- 客户端每处理完一帧才请求下一帧；**接收带 3 秒 `select` 超时**，超时自动重置并重发请求（任何丢帧最多停顿 3 秒自愈）。
- 服务端为屏幕/鼠标/键盘各设一条消息线程，主循环解析后 `PostThreadMessage` 异步分发。

## 3. 构建说明

### 3.1 环境

- Visual Studio 2026（本机安装于 `D:\VS2026`），平台工具集 v145，C++20
- Windows 10 及以上（防镜厅的完整效果需要 Win10 2004+）

### 3.2 关键工程约定（踩坑记录，改动前必读）

1. **Winsock 头文件顺序**：必须先 `#include <winsock2.h>`（客户端还需 `<ws2tcpip.h>`），再 `#include <Windows.h>`，否则 `shutdown`/`SD_BOTH` 等声明缺失导致编译失败。
2. **`Common/Protocol.h` 必须保持纯 ASCII（无 BOM）**：中文注释曾导致 MSVC 解析失败、全文件类型“未声明的标识符”。
3. **Client 的 Debug|x64 配置**：Windows 子系统 + `WinMainCRTStartup` + MultiByte 字符集（入口为 `WinMain`），与其余配置的 Console + Unicode 不一致属有意为之，勿随意统一。
4. 链接库：`ws2_32.lib`（两端 `#pragma comment` 声明），图像使用 ATL `CImage`（`atlimage.h`）。

### 3.3 构建与运行

1. 用 VS2026 打开 `RemoteControl.slnx`，选择 **Debug|x64**，生成解决方案；输出在 `x64\Debug\`。
2. 先启动被控机器上的 `RemoteControl.exe`（控制台打印“等待客户端发送连接请求”）。
3. 再启动主控机器上的 `Client.exe`（窗口标题“远程控制”，初始 600×400）。
4. 目前服务端 IP 硬编码在 `Client.cpp` 的 `InitSocket()`（`192.168.0.105`），跨机运行前需修改并重编。

## 4. 关键实现说明

### 4.1 屏幕捕获与传输

- 服务端启动时设置 `PER_MONITOR_AWARE_V2` DPI 感知（进程级，仅一次），用 `GetDC(NULL)` + `BitBlt` 抓取主屏物理像素。
- 帧编码为 **JPEG**（`Gdiplus::ImageFormatJPEG`）：同画质体积约为 PNG 的 1/5~1/10，显著降低缓冲压力。
- 单帧超过 6 MB 时跳过该帧，但**回传空包应答**保持锁步协议同步（早期版本直接跳过导致客户端永久死等）。

### 4.2 防“无限镜厅”（本机双端测试时）

同一台机器同时运行双端时，截屏会包含客户端窗口自身，产生递归嵌套的“画中画”。双层防护：

1. **客户端主防护**：`SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE)`（Win10 2004+），DWM 级将窗口排除出一切屏幕捕获，画面中该区域显示为背后桌面内容；失败时回退 `WDA_MONITOR`（捕获中显示黑窗）。
2. **服务端兜底**：`GetWindowDisplayAffinity` 跨进程查询客户端窗口，仅当其无防捕获保护时才用黑色 `FillRect` 遮蔽（按窗口类名 `MainWindow` + 标题“远程控制”双匹配）。

### 4.3 鼠标/键盘重放

- 客户端将窗口内坐标按 `远程分辨率 / 客户区尺寸` 等比映射为远程屏幕坐标；鼠标移动有 50ms 节流（约 20 次/秒）。
- 服务端收到后先 `SetCursorPos` 定位，再用 `mouse_event` 重放按键动作（不带 ABSOLUTE 标志，故必须先定位）。
- 键盘经 `SendInput` 重放，按下/抬起由 `KEYEVENTF_KEYUP` 标志区分。

### 4.4 断开与退出

- 客户端：接收线程检测到断开会弹窗提示并关闭主窗口；`WM_DESTROY → PostQuitMessage` 保证进程随窗口关闭退出；退出前 `shutdown → closesocket → WSACleanup → DeleteCriticalSection`。
- 服务端：客户端断开后，先 `shutdown` 使工作线程中阻塞的 `send` 快速失败，再向三条工作线程投递 `WM_QUIT` 并等待退出，最后关闭 socket，避免对已关闭句柄操作的竞态。
- 服务端启动时禁用控制台“快速编辑模式”（QuickEdit），防止鼠标点击/拖选控制台导致 `printf` 阻塞、画面冻结。

## 5. 已知限制

| 限制 | 说明 |
|---|---|
| 无认证/无加密 | 任何能连到 9999 端口的人都可观看并操控，仅限内网教学 |
| 单客户端 | 服务端一次只接受一个连接 |
| 单显示器 | 仅捕获主屏（`GetDC(NULL)` + `SM_CXSCREEN`） |
| IP 硬编码 | 客户端连接地址写死在 `InitSocket()`，需改码重编 |
| 仅主屏鼠标坐标 | 坐标映射基于主屏分辨率 |

## 6. 后续改进方向

- [ ] 服务端 IP 改为命令行参数或配置文件读取（`inet_pton` 返回值可直接做输入校验）
- [ ] 多显示器（虚拟屏）捕获
- [ ] 连接认证与传输加密（如预共享密钥 + XOR/AES 演示）
- [ ] 多客户端广播支持
- [ ] JPEG 质量参数可调（需直接用 GDI+ 编码器参数替代 `CImage::Save`）
