#include<iostream>
#include<stdio.h>
#include<winsock2.h>  // 必须先于 Windows.h：提供 socket/shutdown/SD_BOTH 等 Winsock 声明
#include<ws2tcpip.h>  // inet_pton 声明（配合 winsock2.h 使用）
#include<Windows.h>
#include<atlimage.h>

#include "Common/Protocol.h"

#pragma comment(lib,"ws2_32.lib")

// WDA_EXCLUDEFROMCAPTURE 需要 Win10 2004+，旧 SDK 头文件可能未定义
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

// Client 端专用缓冲区大小（与 Protocol.h 中 RECV_BUFF_SIZE 等值，保留以便独立调整）
#define RECV_BUFF_LEN RECV_BUFF_SIZE

SOCKET g_client_socket;
SOCKADDR_IN g_client_addr;
HWND g_hwnd;
CImage g_image;
CRITICAL_SECTION g_cri_sec;
int g_remote_height = -1;
int g_remote_width = -1;
volatile bool g_exiting = false;  // 程序主动退出标志（区分正常关闭与意外断线）

// PacketHeader / Packet / ENUM_MOUSE / Mouse / KeyBoard / CMD 详见 Common/Protocol.h

Packet* PackPacket(int cmd, char* buff, int buff_len);
int InitWindow(HINSTANCE hInstance, int nCmdShow);
int InitSocket();

LRESULT CALLBACK winProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	static ULONGLONG mouse_tick = GetTickCount64();  // 获取系统启动时间
	switch (msg)
	{
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC hdc = BeginPaint(hwnd, &ps);

		// 拿到这个image
		if (!g_image.IsNull())
		{
			// 缩放，拿到窗口客户端的大小
			RECT client_rect;
			GetClientRect(hwnd, &client_rect);
			int client_width = client_rect.right - client_rect.left;
			int client_height = client_rect.bottom - client_rect.top;

			// 设置拉升模式,HALFTONE:高清
			int oldMode = SetStretchBltMode(hdc, HALFTONE);
			//设置画刷原点
			SetBrushOrgEx(hdc, 0, 0, NULL);
			EnterCriticalSection(&g_cri_sec);
			// 远程图片的宽高
			int remote_width = g_image.GetWidth();
			int remote_height = g_image.GetHeight();
			g_image.StretchBlt(hdc, 0, 0, client_width, client_height, 0, 0, remote_width, remote_height, SRCCOPY);
			LeaveCriticalSection(&g_cri_sec);
			// 恢复默认的拉伸模式
			SetStretchBltMode(hdc, oldMode);
		}
		EndPaint(hwnd, &ps);
	}
	break;
	case WM_MOUSEMOVE:
	{
		// 拿到鼠标当前的位置（位于客户区的位置）
		int xPos = LOWORD(lParam);  // 低两字节是x坐标
		int yPos = HIWORD(lParam);  // 高两字节是y坐标
		RECT client_rect;
		GetClientRect(hwnd, &client_rect);
		int client_width = client_rect.right - client_rect.left;
		int client_height = client_rect.bottom - client_rect.top;

		if (g_remote_width != -1 && g_remote_height != -1)
		{
			int rxPos = xPos * g_remote_width / client_width;
			int ryPos = yPos * g_remote_height / client_height;

			// 发送数据
			Mouse mouse;
			mouse.action = MOUSE_MOVE;
			mouse.ptXY.x = rxPos;
			mouse.ptXY.y = ryPos;
			if (GetTickCount64() - mouse_tick > 50)  // 50ms 节流（约20次/秒），兼顾流畅与流量
			{
				Packet* packet = PackPacket(CMD_MOUSE, (char*)&mouse.action, sizeof(Mouse));
				send(g_client_socket, (char*)&packet->header.magic, GetPacketLen(packet), 0);
				free(packet);
				mouse_tick = GetTickCount64();
			}
		}
	}
	break;
	case WM_LBUTTONDOWN:
	{
		// 拿到鼠标当前的位置（位于客户区的位置）
		int xPos = LOWORD(lParam);  // 低两字节是x坐标
		int yPos = HIWORD(lParam);  // 高两字节是y坐标
		RECT client_rect;
		GetClientRect(hwnd, &client_rect);
		int client_width = client_rect.right - client_rect.left;
		int client_height = client_rect.bottom - client_rect.top;

		if (g_remote_width != -1 && g_remote_height != -1)
		{
			int rxPos = xPos * g_remote_width / client_width;
			int ryPos = yPos * g_remote_height / client_height;

			// 发送数据
			Mouse mouse;
			mouse.action = MOUSE_LDOWN;
			mouse.ptXY.x = rxPos;
			mouse.ptXY.y = ryPos;
			Packet* packet = PackPacket(CMD_MOUSE, (char*)&mouse.action, sizeof(Mouse));
			send(g_client_socket, (char*)&packet->header.magic, GetPacketLen(packet), 0);
			free(packet);
		}
	}
	break;
	case WM_LBUTTONUP:
	{
		// 拿到鼠标当前的位置（位于客户区的位置）
		int xPos = LOWORD(lParam);  // 低两字节是x坐标
		int yPos = HIWORD(lParam);  // 高两字节是y坐标
		RECT client_rect;
		GetClientRect(hwnd, &client_rect);
		int client_width = client_rect.right - client_rect.left;
		int client_height = client_rect.bottom - client_rect.top;

		if (g_remote_width != -1 && g_remote_height != -1)
		{
			int rxPos = xPos * g_remote_width / client_width;
			int ryPos = yPos * g_remote_height / client_height;

			// 发送数据
			Mouse mouse;
			mouse.action = MOUSE_LUP;
			mouse.ptXY.x = rxPos;
			mouse.ptXY.y = ryPos;
			Packet* packet = PackPacket(CMD_MOUSE, (char*)&mouse.action, sizeof(Mouse));
			send(g_client_socket, (char*)&packet->header.magic, GetPacketLen(packet), 0);
			free(packet);
		}
	}
	break;
	case WM_LBUTTONDBLCLK:
	{
		int xPos = LOWORD(lParam);  // 低两字节是x坐标
		int yPos = HIWORD(lParam);  // 高两字节是y坐标
		RECT client_rect;
		GetClientRect(hwnd, &client_rect);
		int client_width = client_rect.right - client_rect.left;
		int client_height = client_rect.bottom - client_rect.top;

		if (g_remote_width != -1 && g_remote_height != -1)
		{
			int rxPos = xPos * g_remote_width / client_width;
			int ryPos = yPos * g_remote_height / client_height;

			// 发送数据
			Mouse mouse;
			mouse.action = MOUSE_LDCLICK;
			mouse.ptXY.x = rxPos;
			mouse.ptXY.y = ryPos;
			Packet* packet = PackPacket(CMD_MOUSE, (char*)&mouse.action, sizeof(Mouse));
			send(g_client_socket, (char*)&packet->header.magic, GetPacketLen(packet), 0);
			free(packet);
		}
	}
	break;
	case WM_RBUTTONDOWN:
	{
		// 拿到鼠标当前的位置（位于客户区的位置）
		int xPos = LOWORD(lParam);  // 低两字节是x坐标
		int yPos = HIWORD(lParam);  // 高两字节是y坐标
		RECT client_rect;
		GetClientRect(hwnd, &client_rect);
		int client_width = client_rect.right - client_rect.left;
		int client_height = client_rect.bottom - client_rect.top;

		if (g_remote_width != -1 && g_remote_height != -1)
		{
			int rxPos = xPos * g_remote_width / client_width;
			int ryPos = yPos * g_remote_height / client_height;

			// 发送数据
			Mouse mouse;
			mouse.action = MOUSE_RDOWN;
			mouse.ptXY.x = rxPos;
			mouse.ptXY.y = ryPos;
			Packet* packet = PackPacket(CMD_MOUSE, (char*)&mouse.action, sizeof(Mouse));
			send(g_client_socket, (char*)&packet->header.magic, GetPacketLen(packet), 0);
			free(packet);
		}
	}

	break;
	case WM_RBUTTONUP:
	{
		// 拿到鼠标当前的位置（位于客户区的位置）
		int xPos = LOWORD(lParam);  // 低两字节是x坐标
		int yPos = HIWORD(lParam);  // 高两字节是y坐标
		RECT client_rect;
		GetClientRect(hwnd, &client_rect);
		int client_width = client_rect.right - client_rect.left;
		int client_height = client_rect.bottom - client_rect.top;

		if (g_remote_width != -1 && g_remote_height != -1)
		{
			int count = 0;
			int rxPos = xPos * g_remote_width / client_width;
			int ryPos = yPos * g_remote_height / client_height;

			// 发送数据
			Mouse mouse;
			mouse.action = MOUSE_RUP;
			mouse.ptXY.x = rxPos;
			mouse.ptXY.y = ryPos;
			Packet* packet = PackPacket(CMD_MOUSE, (char*)&mouse.action, sizeof(Mouse));
			send(g_client_socket, (char*)&packet->header.magic, GetPacketLen(packet), 0);
			count++;
			char buff[20];
			sprintf_s(buff, "mouse:count%d\r\n", count);
			OutputDebugString(buff);
			free(packet);
		}
	}
	break;

	// 键盘按下
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
	{
		KeyBoard key_board;
		key_board.virtual_code = (int)wParam;
		key_board.key_status = 0;
		Packet* packet = PackPacket(CMD_KEYBOARD, (char*)&key_board.virtual_code, sizeof(KeyBoard));
		send(g_client_socket, (char*)&packet->header.magic, GetPacketLen(packet), 0);
		free(packet);
	}
	break;

	// 键盘抬起
	case WM_KEYUP:
	case WM_SYSKEYUP:
	{
		KeyBoard key_board;
		key_board.virtual_code = (int)wParam;
		key_board.key_status = 1;
		Packet* packet = PackPacket(CMD_KEYBOARD, (char*)&key_board.virtual_code, sizeof(KeyBoard));
		send(g_client_socket, (char*)&packet->header.magic, GetPacketLen(packet), 0);
		free(packet);
	}
	break;

	// 窗口销毁：投递退出消息结束消息循环（否则关闭窗口后进程将成为无界面僵尸进程）
	case WM_DESTROY:
		PostQuitMessage(0);
		break;

	default:
		return DefWindowProc(hwnd, msg, wParam, lParam);
		break;
	}
	return 0;
}

DWORD WINAPI SendScreenCallBack(LPVOID lpThreadParameter)
{
	char* recv_buff = (char*)malloc(RECV_BUFF_LEN);
	int accumulated = 0;  // 已累积的字节数

	// 发送首次屏幕请求
	Packet* req = PackPacket(CMD_SCREEN, NULL, 0);
	send(g_client_socket, (char*)&req->header.magic, GetPacketLen(req), 0);
	free(req);

	while (1)
	{
		// 带超时等待数据：服务端跳帧/丢帧时自动重发请求，避免画面永久冻结
		fd_set read_fds;
		FD_ZERO(&read_fds);
		FD_SET(g_client_socket, &read_fds);
		TIMEVAL tv = { 3, 0 };  // 3 秒超时
		int ready = select(0, &read_fds, NULL, NULL, &tv);
		if (ready == 0)  // 超时：重置累积缓冲并重新请求一帧
		{
			accumulated = 0;
			Packet* retry = PackPacket(CMD_SCREEN, NULL, 0);
			send(g_client_socket, (char*)&retry->header.magic, GetPacketLen(retry), 0);
			free(retry);
			continue;
		}
		if (ready == SOCKET_ERROR)
		{
			break;
		}

		// 接收数据，累积到缓冲区
		int len = recv(g_client_socket, recv_buff + accumulated, RECV_BUFF_LEN - accumulated, 0);
		if (len <= 0)
		{
			break;  // 连接断开或出错
		}
		accumulated += len;

		// 尝试解析所有完整的数据包
		while (accumulated > 0)
		{
			int consumed = 0;
			Packet* pack = ParsePacket(recv_buff, accumulated, &consumed);
			if (pack == NULL)
			{
				// 缓冲区已满但无法拼出完整包 → 数据过大或损坏，丢弃并重置
				if (accumulated >= RECV_BUFF_LEN)
				{
					OutputDebugString("Buffer full, discarding oversized/corrupt data\n");
					accumulated = 0;
				}
				break;
			}

			// 处理图片数据（跳过服务端的空帧应答，仅处理有效的屏幕帧）
			HGLOBAL hMen = NULL;
			if (pack->header.cmd == CMD_SCREEN && pack->header.body_len > 0)
			{
				hMen = GlobalAlloc(GMEM_MOVEABLE, 0);
			}
			if (hMen != NULL)
			{
				IStream* pStream = NULL;
				HRESULT ret = CreateStreamOnHGlobal(hMen, true, &pStream);
				if (ret == S_OK && pStream != NULL)
				{
					ULONG length = 0;
					pStream->Write(pack->body, pack->header.body_len, &length);
					LARGE_INTEGER lg = { 0 };
					pStream->Seek(lg, STREAM_SEEK_SET, NULL);
					EnterCriticalSection(&g_cri_sec);
					if (!g_image.IsNull())
					{
						g_image.Destroy();
					}
					g_image.Load(pStream);
					if (g_remote_width == -1 && g_remote_height == -1)
					{
						g_remote_width = g_image.GetWidth();
						g_remote_height = g_image.GetHeight();
					}
					LeaveCriticalSection(&g_cri_sec);
					InvalidateRect(g_hwnd, NULL, FALSE);
					UpdateWindow(g_hwnd);
					pStream->Release();  // fDeleteOnRelease=true，自动释放 hMen
				}
				else
				{
					GlobalFree(hMen);  // 流创建失败，手动释放
				}
			}

			free(pack);
			// 移除已处理的数据包（含 magic 前的垃圾字节），保留剩余数据
			accumulated -= consumed;
			memmove(recv_buff, recv_buff + consumed, accumulated);
		}

		// 数据全部处理完毕后，发送下一次屏幕请求
		if (accumulated == 0)
		{
			Packet* req = PackPacket(CMD_SCREEN, NULL, 0);
			send(g_client_socket, (char*)&req->header.magic, GetPacketLen(req), 0);
			free(req);
		}
	}

	free(recv_buff);

	// 意外断线（非用户主动关闭窗口）：弹窗提示并通知主窗口关闭
	if (!g_exiting)
	{
		MessageBox(NULL, "与服务器的连接已断开，程序将退出。", "远程控制", MB_OK | MB_ICONINFORMATION);
		PostMessage(g_hwnd, WM_CLOSE, 0, 0);
	}
	return 0;
}

// 创建一个窗口的入口函数
int WINAPI WinMain(
	HINSTANCE hInstance,  // 当前实例的句柄
	HINSTANCE hPreventInstance,  // 前一个实例句柄（一般为NULL）
	PSTR pCmdLine,  // 命令行参数
	int nCmdShow  // 窗口显示方式
)
{
	// 初始化关键代码段
	InitializeCriticalSection(&g_cri_sec);

	InitWindow(hInstance, nCmdShow);  // 初始化窗口

	InitSocket();  // 初始化套接字

	// 连接服务器
	if (connect(g_client_socket, (SOCKADDR*)&g_client_addr, sizeof(SOCKADDR_IN)) == SOCKET_ERROR)
	{
		// Windows 子系统无控制台，std::cout 不可见，必须弹窗提示
		MessageBox(NULL, "连接服务器失败！请确认服务端已启动、IP 与端口配置正确。", "远程控制", MB_OK | MB_ICONERROR);
		return 0;
	}

	// 开一条流水线发送请求屏幕的数据以及解析
	unsigned long send_screen_thread_id = 0;
	// 开辟了一条流水线
	HANDLE handle_send_screen = CreateThread(NULL, 0, SendScreenCallBack, NULL, 0, &send_screen_thread_id);

	// 打印日志
	OutputDebugString("连接服务器成功!\r\n");

	// 创建消息循环队列
	MSG msg = { 0 };
	while (GetMessage(&msg, NULL, 0, 0))  // 获取消息
	{
		// 翻译消息
		TranslateMessage(&msg);  // 翻译消息
		DispatchMessage(&msg);   // 分发消息
	}

	// 消息循环退出后的统一清理
	g_exiting = true;  // 先置退出标志，避免接收线程误报"连接已断开"
	shutdown(g_client_socket, SD_BOTH);  // 唤醒接收线程的 select/recv 使其尽快退出
	closesocket(g_client_socket);
	WSACleanup();
	DeleteCriticalSection(&g_cri_sec);
	return (int)msg.wParam;
}

int InitWindow(HINSTANCE hInstance, int nCmdShow)
{
	// 1、注册一个窗口类
	WNDCLASS ws = {};
	LPCSTR CLASS_NAME = "MainWindow";
	ws.lpfnWndProc = winProc;  // 窗口消息的处理函数
	ws.hInstance = hInstance;  // 实例句柄
	ws.lpszClassName = CLASS_NAME;
	ws.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
	ws.hCursor = LoadCursor(NULL, IDC_ARROW);  // 光标
	ws.hIcon = LoadIconA(NULL, IDI_APPLICATION);  // 图标
	ws.style = CS_HREDRAW | CS_VREDRAW;  // 窗口大小发送变化时会重绘窗口
	if (!RegisterClass(&ws))
	{
		MessageBox(NULL, "窗口注册失败", "错误", MB_OK | MB_ICONERROR);
		return 0;
	}

	// 2、创建一个窗口
	g_hwnd = CreateWindow(
		CLASS_NAME,  // 窗口类名
		"远程控制",   // 窗口标题
		WS_OVERLAPPEDWINDOW,  // 窗口样式
		CW_USEDEFAULT, CW_USEDEFAULT,  // 窗口坐标（x,y）
		600, 400,  // 窗口宽高
		NULL,   // 父窗口句柄
		NULL,   // 菜单句柄
		hInstance,  // 实例句柄
		NULL  // 附加参数
	);

	if (g_hwnd == NULL)
	{
		MessageBox(NULL, "窗口注册失败", "错误", MB_OK | MB_ICONERROR);
		return 0;
	}

	// 防止本机测试时的"无限镜厅"效应：让 DWM 将本窗口排除在屏幕捕获之外。
	// WDA_EXCLUDEFROMCAPTURE(Win10 2004+) 失败时回退为 WDA_MONITOR(捕获中显示黑窗)。
	if (!SetWindowDisplayAffinity(g_hwnd, WDA_EXCLUDEFROMCAPTURE))
	{
		SetWindowDisplayAffinity(g_hwnd, WDA_MONITOR);
	}

	// 3、显示窗口
	ShowWindow(g_hwnd, nCmdShow);

	// 4、更新窗口
	UpdateWindow(g_hwnd);
}

int InitSocket()
{
	// 初始化网络环境
	WSADATA wsadata;
	WSAStartup(MAKEWORD(2, 2), &wsadata);

	SOCKET client_socket = socket(AF_INET, SOCK_STREAM, 0);
	if (client_socket == INVALID_SOCKET)
	{
		MessageBox(NULL, "创建客户端套接字socket失败！", "远程控制", MB_OK | MB_ICONERROR);
		return 0;
	}

	// 创建客户端ipv4结构体变量
	SOCKADDR_IN client_addr;
	client_addr.sin_family = AF_INET;
	client_addr.sin_port = htons(9999);
	// TODO: 改为命令行参数或配置文件读取
	// inet_pton 替代已废弃的 inet_addr，转换结果直接写入 sin_addr
	inet_pton(AF_INET, "192.168.0.105", &client_addr.sin_addr);

	// 写回全局变量，供 WinMain 中的 connect 使用
	g_client_socket = client_socket;
	g_client_addr = client_addr;

	return 0;
}

Packet* PackPacket(int cmd, char* buff, int buff_len)
{
	Packet* pck = (Packet*)malloc(buff_len + sizeof(PacketHeader) + 1);  // +1 for null terminator
	pck->header.magic = 0x55AA77CC;
	pck->header.cmd = cmd;
	pck->header.body_len = buff_len;
	if (buff_len > 0 && buff != NULL)
	{
		memcpy(pck->body, buff, buff_len);
	}
	pck->body[buff_len] = '\0';  // null-terminate for safe C-string usage

	return pck;
}

Packet* ParsePacket(char* buff, int len, int* out_consumed)  // 解析数据包，len:缓冲区的有效长度，out_consumed:输出实际消耗的字节数（含前方垃圾）
{
	if (out_consumed != NULL) *out_consumed = 0;

	Packet* ppck = nullptr;

	// 4字节包头  4字节命令号  4字节数据长度  数据
	PacketHeader header = { 0 };
	int index = 0;  // 用来记录当前解析到哪里了

	while (true)  // 扫描并跳过误同步的假包头（图像压缩数据中可能恰好出现 magic 值）
	{
		// 找包头（读到 len-4 为止，避免在缓冲区末尾越界读取）
		bool found = false;
		for (; index + 4 <= len; index++)
		{
			if (*(int*)(buff + index) == 0x55AA77CC)
			{
				header.magic = *(int*)(buff + index);
				index += 4;
				found = true;
				break;
			}
		}
		if (!found)
			return nullptr;
		// 检查是否有足够的数据读取 cmd 和 body_len（共8字节），不足则说明这两个字段还没收全，数据包不完整，直接返回空指针
		if (index + 8 > len)
			return nullptr;
		header.cmd = *(int*)(buff + index); index += 4;
		header.body_len = *(int*)(buff + index); index += 4;
		// body_len 合法性校验：负值或超过接收缓冲区上限 → 判定为误同步的假包头，跳过并继续扫描下一个 magic
		if (header.body_len < 0 || header.body_len > RECV_BUFF_SIZE)
			continue;
		// 检查是否有完整的 body 数据，如果超出，说明数据体还没收全，数据包不完整，返回空指针
		if (index + header.body_len > len)
			return nullptr;
		break;  // 找到合法完整的数据包
	}

	if (header.body_len == 0)  // 如果数据体长度为0，说明没有数据体，直接创建一个空的 Packet 结构体
	{
		// +1 for null terminator，避免 body[0] 越界写入
		ppck = (Packet*)malloc(sizeof(PacketHeader) + 1);  // // `sizeof(PacketHeader)` 是包头大小，`+1` 是为了存一个字符串结束符 `\0`
		memcpy(&ppck->header, &header, sizeof(PacketHeader));
		ppck->body[0] = '\0';
	}
	// 有效数据部分
	if (header.body_len > 0)
	{
		// 创建缓冲区 (+1 for null terminator)
		ppck = (Packet*)malloc(sizeof(PacketHeader) + header.body_len + 1); //包头大小 + 数据体长度 + 1 字节（字符串结束符）
		// 拷贝包头
		memcpy(&ppck->header, &header, sizeof(PacketHeader)); //拷贝包头到新结构体
		// 拷贝数据
		memcpy(ppck->body, buff + index, header.body_len); //从缓冲区的游标位置开始，拷贝 `body_len` 字节到 `body` 数组中
		ppck->body[header.body_len] = '\0';  // null-terminate
	}

	// 记录实际消耗的缓冲区字节数（magic 前的垃圾字节 + 协议包全长）
	if (out_consumed != NULL)
		*out_consumed = index + header.body_len;

	return ppck;
}

// GetPacketLen 已移至 Common/Protocol.h（内联函数）