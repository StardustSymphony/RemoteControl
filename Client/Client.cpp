#include<iostream>
#include<stdio.h>
#include<Windows.h>
#include<atlimage.h>

#pragma comment(lib,"ws2_32.lib")

#define RECV_BUFF_LEN 1024 * 1024 * 1

SOCKET g_client_socket;
SOCKADDR_IN g_client_addr;
HWND g_hwnd;
CImage g_image;
CRITICAL_SECTION g_cri_sec;
int g_remote_height = -1;
int g_remote_width = -1;

// 将这个结构体按1字节对齐
#pragma pack(push,1)
struct PacketHeader 
{
	int magic;  // 4字节包头号
	int cmd;  // 4字节命令号
	int body_len;  // 数据长度
};
#pragma pack(pop)

#pragma warning(push)
#pragma warning(disable: 4200)
struct Packet  // 定义一个协议用来区分每一次发送数据的界限,和链表很像
{
	PacketHeader header;  // 包头
	char body[];  // 包数据
};
#pragma warning(pop)

// 枚举鼠标的所有行为
enum ENUM_MOUSE
{
	MOUSE_MOVE = 1,  // 鼠标移动
	MOUSE_LDOWN = 2,  // 鼠标左键按下
	MOUSE_LUP = 3,  // 鼠标左键抬起
	MOUSE_RDOWN = 4,  // 鼠标右键按下
	MOUSE_RUP = 5,  // 鼠标右键抬起
	MOUSE_MDOWN = 6,  // 鼠标中键按下
	MOUSE_MUP = 7,  // 鼠标中键抬起
	MOUSE_LCLICK = 8,  // 鼠标左键单击
	MOUSE_RCLICK = 9,  // 鼠标右键单击
	MOUSE_MCLICK = 10,  // 鼠标中键单击
	MOUSE_LDCLICK = 11,  // 鼠标左键双击
	MOUSE_RDCLICK = 12,  // 鼠标右键双击
	MOUSE_MDCLICK = 13  // 鼠标中键双击
};

// 定义一个鼠标结构体
struct Mouse
{
	int action;// 鼠标行为
	POINT ptXY;  // 鼠标的坐标
};

// 定义一个键盘结构体
struct KeyBoard
{
	int virtual_code;  // 虚拟码
	int key_status;  // 0代表按下，1代表松开
};

enum CMD
{
	CMD_SCREEN = 1,
	CMD_MOUSE = 2,
	CMD_KEYBOARD = 4,
	CMD_TESTCONNECT = 2026
};

Packet* PackPacket(int cmd, char* buff, int buff_len);
Packet* ParsePacket(char* buff, int len);
int InitWindow(HINSTANCE hInstance, int nCmdShow);
int InitSocket();
int GetPacketLen(Packet* pck);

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
			if (GetTickCount64() - mouse_tick > 500)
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

	// 键盘信息
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
	{
		// 拿到虚拟键码并发送数据
		KeyBoard key_board;
		key_board.virtual_code = wParam;
		key_board.key_status = 0;
		Packet* packet = PackPacket(CMD_KEYBOARD, (char*)&key_board.virtual_code, sizeof(KeyBoard));
		send(g_client_socket, (char*)&packet->header.magic, GetPacketLen(packet), 0);
		free(packet);
	}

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
			Packet* pack = ParsePacket(recv_buff, accumulated);
			if (pack == NULL)
				break;  // 数据不完整，等待更多数据

			int packet_len = GetPacketLen(pack);

			// 处理图片数据
			HGLOBAL hMen = GlobalAlloc(GMEM_MOVEABLE, 0);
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
			// 移除已处理的数据包，保留剩余数据
			accumulated -= packet_len;
			memmove(recv_buff, recv_buff + packet_len, accumulated);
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
		std::cout << "连接服务器失败！\r\n";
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
		std::cout << "创建客户端套接字socket失败！\r\n";
		return 0;
	}

	// 创建客户端ipv4结构体变量
	SOCKADDR_IN client_addr;
	client_addr.sin_family = AF_INET;
	client_addr.sin_port = htons(9999);
	client_addr.sin_addr.S_un.S_addr = inet_addr("192.168.0.106");

	// 写回全局变量，供 WinMain 中的 connect 使用
	g_client_socket = client_socket;
	g_client_addr = client_addr;

	return 0;
}
// main函数是控制台的入口函数
//int main()
//{
//	getchar();
//
//	// 客户端网络编程的步骤：创建socket并发送请求连接
//
//	// 初始化网络环境
//	WSADATA wsadata;
//	WSAStartup(MAKEWORD(2, 2), &wsadata);
//
//	SOCKET client_socket = socket(AF_INET, SOCK_STREAM, 0);
//	if (client_socket == INVALID_SOCKET)
//	{
//		std::cout << "创建客户端套接字socket失败！\r\n";
//		return 0;
//	}
//
//	// 创建客户端ipv4结构体变量
//	SOCKADDR_IN client_addr;
//	client_addr.sin_family = AF_INET;
//	client_addr.sin_port = htons(9999);
//	client_addr.sin_addr.S_un.S_addr = inet_addr("192.168.0.106");
//
//	// 连接服务器
//	if (connect(client_socket, (SOCKADDR*)&client_addr, sizeof(SOCKADDR_IN)) == SOCKET_ERROR)
//	{
//		std::cout << "连接服务器失败！\r\n";
//		return 0;
//	}
//
//	std::cout << "连接服务器成功！\r\n";
//	std::cout << "\n";
//
//	// 向服务器发送数据
//	char buff[1024] = {0};  // 存储要发送的数据（发送缓存）
//	char* recv_buff = (char*)malloc(RECV_BUFF_LEN);  // 存储要接收的数据（接收缓存）
//	int count = 0;  // 记录发送数据的个数
//	while (1)
//	{
//		// 准备发送数据，sprintf:把一个格式化字符串写入缓冲区
//		count++;
//		// sprintf_s(buff, sizeof(buff), "packet:%d", count);
//
//		// 接收用户输入,stdin:标准输入
//		std::cout << "请输入要发送的数据：";
//		fgets(buff, 1024, stdin);
//		int buff_len = (int)strlen(buff);
//
//		/*Packet* packet = (Packet*)malloc(sizeof(PacketHeader) + 10);
//		packet->header.magic = 0x55AA77CC;
//		packet->header.cmd = 2000;
//		packet->header.body_len = 10;
//		memcpy(packet->body, buff, 10);*/
//
//		// 获取屏幕
//
//		Packet* send_packet = PackPacket(1, buff, buff_len);
//		send(client_socket, (char*) &send_packet->header.magic, send_packet->header.body_len+ sizeof(PacketHeader), 0);
//		std::cout << "Client send data: " << buff << "\n";
//		free(send_packet);
//
//		// 等待接收数据
//		int len = recv(client_socket, recv_buff, 1024, 0);
//		if (len > 0)
//		{
//			Packet* recv_packet = ParsePacket(recv_buff, len);
//			if (recv_packet != nullptr)
//			{
//				std::cout << "Server recv recv_packet->body: " << recv_packet->body << "\n";
//				std::cout << "Server recv recv_packet->header.magic: " << recv_packet->header.magic << "\n";
//				std::cout << "Server recv recv_packet->header.cmd: " << recv_packet->header.cmd << "\n";
//				std::cout << "Server recv recv_packet->header.body_len: " << recv_packet->header.body_len << "\n";
//				std::cout << "-------------------------------------------------\r\n";
//				if (recv_packet->header.cmd == 1)
//				{
//					// 服务器返回了屏幕数据，并解析显示数据
//
//				}
//				free(recv_packet);
//			}
//		}
//
//		// 每一次发送完休眠100毫秒
//		// Sleep(100);
//	}
//	
//
//	closesocket(client_socket);
//
//	WSACleanup();
//}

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

Packet* ParsePacket(char* buff, int len)  // 解析数据包
{
	Packet* ppck = nullptr;

	// 4字节包头  4字节命令号  4字节数据长度  数据
	PacketHeader header = { 0 };
	int index = 0;  // 用来记录当前解析到哪里了
	for (; index < len; index++)
	{
		// 找包头
		if (*(int*)(buff + index) == 0x55AA77CC)
		{
			header.magic = *(int*)(buff + index);
			index += 4;
			break;
		}
	}
	// 检查是否有足够的数据读取 cmd 和 body_len（共8字节）
	if (index + 8 > len)
		return nullptr;
	header.cmd = *(int*)(buff + index); index += 4;
	header.body_len = *(int*)(buff + index); index += 4;
	// 检查是否有完整的 body 数据
	if (index + header.body_len > len)
		return nullptr;

	// 数据部分
	if (header.body_len > 0)
	{
		// 创建缓冲区 (+1 for null terminator)
		ppck = (Packet*)malloc(sizeof(PacketHeader) + header.body_len + 1);
		// 拷贝包头
		memcpy(&ppck->header, &header, sizeof(PacketHeader));
		// 拷贝数据
		memcpy(ppck->body, buff + index, header.body_len);
		ppck->body[header.body_len] = '\0';  // null-terminate
	}

	return ppck;
}

int GetPacketLen(Packet* pck)
{
	if (pck != NULL)
	{
		return pck->header.body_len + sizeof(PacketHeader);
	}
	return 0;
}