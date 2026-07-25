//服务端（服务器）：提供响应请求

#include<iostream>
#include<stdio.h>
#include<Windows.h>
#include<atlimage.h>
#include<ShellScalingApi.h>

#pragma comment(lib,"ws2_32.lib")

#define RECVG_BUFF_SIZE 1024 * 1024 * 1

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
	MOUSE_MOVE=1,  // 鼠标移动
	MOUSE_LDOWN=2,  // 鼠标左键按下
	MOUSE_LUP=3,  // 鼠标左键抬起
	MOUSE_RDOWN=4,  // 鼠标右键按下
	MOUSE_RUP=5,  // 鼠标右键抬起
	MOUSE_MDOWN=6,  // 鼠标中键按下
	MOUSE_MUP=7,  // 鼠标中键抬起
	MOUSE_LCLICK=8,  // 鼠标左键单击
	MOUSE_RCLICK=9,  // 鼠标右键单击
	MOUSE_MCLICK=10,  // 鼠标中键单击
	MOUSE_LDCLICK=11,  // 鼠标左键双击
	MOUSE_RDCLICK=12,  // 鼠标右键双击
	MOUSE_MDCLICK=13  // 鼠标中键双击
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
	CMD_TESTCONNECT=2026
};

Packet* ParsePacket(char* buff, int len);
int GetPacketLen(Packet* pck);
Packet* PackPacket(int cmd, char* buff, int buff_len);
int HandleCommand(Packet* packet);
int HandleScreen(Packet* packet);
int HandleMouse(Packet* packet);
int HandleKeyBoard(Packet* packet);
int HandleTestConnect(Packet* packet);
int InitServer();

SOCKET g_server_socket;
SOCKET g_client_socket;

unsigned long g_screen_thread_id = 0;
unsigned long g_mouse_thread_id = 0;
unsigned long g_keyboard_thread_id = 0;

#define WM_HANDLE_SCREEN (WM_USER + 1)
#define WM_HANDLE_MOUSE (WM_USER + 2)
#define WM_HANDLE_KEYBOARD (WM_USER + 3)
#define WM_HANDLE_INVOKE_MSG_LOOP (WM_USER + 4)

DWORD WINAPI HandleScreenThreadFuc(LPVOID lpThreadParameter)
{
	MSG msg;
	while (GetMessage(&msg, 0, 0, 0))
	{
		if (msg.message == WM_HANDLE_SCREEN)
		{
			Packet* packet = (Packet*)msg.lParam;
			HandleScreen(packet);
			free(packet);
		}
	}
	return 0;
}

DWORD WINAPI HandleMouseThreadFuc(LPVOID lpThreadParameter)
{
	MSG msg;
	while (GetMessage(&msg, 0, 0, 0))
	{
		if (msg.message == WM_HANDLE_MOUSE)
		{
			Packet* packet = (Packet*)msg.lParam;
			HandleMouse(packet);
			free(packet);
		}
	}
	return 0;
}

DWORD WINAPI HandleKeyBoardThreadFuc(LPVOID lpThreadParameter)
{
	MSG msg;
	while (GetMessage(&msg, 0, 0, 0))
	{
		if (msg.message == WM_HANDLE_KEYBOARD)
		{
			Packet* packet = (Packet*)msg.lParam;
			HandleKeyBoard(packet);
			free(packet);
		}
	}
	return 0;
}
int main()
{
	// 服务器网络编程的步骤

	if (InitServer() != 0)
	{
		std::cout << "启动服务器失败！\r\n";
		return 0;
	}

	// 为每个命令单独开辟一条线程
	CreateThread(NULL,0, HandleScreenThreadFuc,NULL,0,&g_screen_thread_id);
	CreateThread(NULL, 0, HandleMouseThreadFuc, NULL, 0, &g_mouse_thread_id);
	CreateThread(NULL, 0, HandleKeyBoardThreadFuc, NULL, 0, &g_keyboard_thread_id);
	// 向线程里提前post一个消息用于激活消息队列
	PostThreadMessage(g_screen_thread_id, WM_HANDLE_INVOKE_MSG_LOOP, NULL, NULL);
	PostThreadMessage(g_mouse_thread_id, WM_HANDLE_INVOKE_MSG_LOOP, NULL, NULL);
	PostThreadMessage(g_keyboard_thread_id, WM_HANDLE_INVOKE_MSG_LOOP, NULL, NULL);
	Sleep(500);

	// 5、等待客户端发来连接请求,如果同意连接会返回客户端socket
	SOCKADDR_IN client_addr;
	int client_addr_len = sizeof(SOCKADDR_IN);

	std::cout << "等待客户端发送连接请求\r\n";

	//会阻塞在这里等待客户端的连接,若同意连接则返回这个新创建的客户端套接字socket
	g_client_socket = accept(g_server_socket, (SOCKADDR*)&client_addr, &client_addr_len);

	std::cout << "客户端连接成功！\r\n";
	std::cout << "\n";

	// 6、等待客户端socket发送数据（上面建立连接成功后才会到这里）
	char* buff = (char*)malloc(RECVG_BUFF_SIZE);  // 存放接收的数据（接收缓存）

	static int index = 0;

	while (1)
	{
		// 返回接收数据的长度
		int len = recv(g_client_socket, buff + index, RECVG_BUFF_SIZE - index, 0);
		if (len > 0)
		{
			index += len;
			std::cout << "接受数据成功！\r\n";
		}
		else
		{
			std::cout << "客户端断开连接！\r\n";
			break;
		}
		
		if (index > 0)
		{
			std::cout << "开始解析数据\r\n";
			// 依照协议来解析数据
			Packet* packet = ParsePacket(buff, index);
			while (packet != NULL && index > 0)
			{
				if (packet == nullptr)
				{
					continue;
				}
				if (packet != NULL)
				{
					index = index - GetPacketLen(packet);
					memmove(buff, buff + GetPacketLen(packet), index);

					HandleCommand(packet);
					//free(packet);
				}
				packet = ParsePacket(buff, index);
			}
		}
		

		//std::cout << "Server recv packet->body:" << packet->body << "\n";
		//std::cout << "Server recv packet->header.magic: " << packet->header.magic << "\n";
		//std::cout << "Server recv packet->header.cmd: " << packet->header.cmd << "\n";
		//std::cout << "Server recv packet->header.body_len: " << packet->header.body_len << "\n";
		//if (packet->header.cmd == 1)  // 表示客户端要获取数据
		//{
		//	// 截取本地数据并发送给客户端
		//	Packet* pck = PackPacket(1, packet->body, packet->header.body_len);
		//	free(packet);
		//	send(client_socket, (char*)&pck->header.magic, GetPacketLen(pck), 0);
		//}
		///*fwrite(buff, 1, len, stdout);
		//fwrite("\r\n----\r\n", 1, 8, stdout);*/

		//// 7、发送接收的数据
		//std::cout << "send recv data: " << packet->body << "\r\n";
		//std::cout << "-------------------------------------------------\r\n";

		//Packet* pck = PackPacket(packet->header.cmd, packet->body, packet->header.body_len);
		//free(packet);
		//send(client_socket, (char*)&pck->header.magic, GetPacketLen(pck), 0);
		//free(pck);
		//// 模拟服务器处理命令的时间
		//// Sleep(500);
	}
	
	// 关闭套接字
	closesocket(g_server_socket);
	closesocket(g_client_socket);

	// 清除
	WSACleanup();
}

int InitServer()
{
	// 1、初始化网络环境
	WSADATA wsadata;
	WSAStartup(MAKEWORD(2, 2), &wsadata);

	// 2、创建服务器套接字(socket)
	SOCKET server_socket = socket(AF_INET, SOCK_STREAM, 0);
	// AF_INET:ipv4协议，SOCK_STREAM:使用tcp协议,SOCK_DGRAM:udp协议

	if (server_socket == INVALID_SOCKET)
	{
		std::cout << "创建服务器socket失败！\r\n";
		return -1;
	}

	// 3、绑定服务器地址
	//初始化一个网络地址
	SOCKADDR_IN server_addr;  //创建一个ipv4类型的结构体变量
	server_addr.sin_family = AF_INET;
	server_addr.sin_port = htons(9999);  //监听的端口号
	// inet_addr把地址转化为网络字节序
	server_addr.sin_addr.S_un.S_addr = inet_addr("192.168.0.106");  // 192.168.0.106 表示监听所有特定ip主机

	if (bind(server_socket, (SOCKADDR*)&server_addr, sizeof(SOCKADDR_IN)) == SOCKET_ERROR)
	{
		std::cout << "绑定服务器socket失败！\r\n";
		return -2;
	}

	// 4、开启服务器监听状态
	if (listen(server_socket, 20) == SOCKET_ERROR)
	{   //第二个参数指允许监听的客户端数量
		std::cout << "开启服务器监听失败！\r\n";
		return -3;
	}

	// 将创建成功的监听套接字写回全局变量，供 main 中的 accept 使用
	g_server_socket = server_socket;

	return 0;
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

	if (header.body_len == 0)
	{
		// +1 for null terminator，避免 body[0] 越界写入
		ppck = (Packet*)malloc(sizeof(PacketHeader) + 1);
		memcpy(&ppck->header, &header, sizeof(PacketHeader));
		ppck->body[0] = '\0';
	}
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

int HandleCommand(Packet* packet)
{
	printf("Handle cmd:%d\r\n", packet->header.cmd);
	int ret = 0;
	switch (packet->header.cmd)
	{
	case CMD_SCREEN:  // 发送屏幕命令
		// 向线程投递消息是异步的，瞬间执行不阻塞的
		PostThreadMessage(g_screen_thread_id, WM_HANDLE_SCREEN, NULL, (LPARAM)packet);
		//ret = HandleScreen(packet);
		break;
		
	case CMD_MOUSE:  // 鼠标命令
		PostThreadMessage(g_mouse_thread_id, WM_HANDLE_MOUSE, NULL, (LPARAM)packet);
		//ret = HandleMouse(packet);
		break;

	case CMD_KEYBOARD:  // 键盘命令
		PostThreadMessage(g_keyboard_thread_id, WM_HANDLE_KEYBOARD, NULL, (LPARAM)packet);
		//ret = HandleKeyBoard(packet);
		break;
		
	case CMD_TESTCONNECT:  // 测试命令
		ret = HandleTestConnect(packet);
		break;

	default:
		break;
	}
	return ret;
}

int HandleScreen(Packet* packet)
{
	// 获取本地屏幕
	CImage image;

	// 获取屏幕的上下文
	HDC hScreen = GetDC(NULL);

	// 获取屏幕像素位宽
	int bitWidth = GetDeviceCaps(hScreen, BITSPIXEL);
	std::cout << "bitWidth: " << bitWidth << "\r\n";
	// 开启Dpi的动态感知才能拿到屏幕的真实宽高
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	// 获取屏幕的宽高（以像素味单位）
	int sWidth = GetSystemMetrics(SM_CXSCREEN);
	int sHeight = GetSystemMetrics(SM_CYSCREEN);

	image.Create(sWidth, sHeight, bitWidth);

	// 把屏幕数据复制到image里
	BitBlt(image.GetDC(), 0, 0, sWidth, sHeight, hScreen, 0, 0, SRCCOPY);

	// 释放屏幕的上下文
	ReleaseDC(NULL, hScreen);

	// 从堆上申请一块可移动的内存空间
	HGLOBAL hMen = GlobalAlloc(GMEM_MOVEABLE, 0);
	if (hMen == NULL)
	{
		// 申请空间失败
		return -1;
	}

	// 创建一个内存流
	IStream* pStream = NULL;
	HRESULT ret = CreateStreamOnHGlobal(hMen, 0, &pStream);
	if (ret == S_OK)
	{
		// 将文件保存到内存流里
		image.Save(pStream, ::Gdiplus::ImageFormatPNG);
		// 将流指针放到开头
		LARGE_INTEGER lg = { 0 };
		pStream->Seek(lg, STREAM_SEEK_SET, NULL);
		// 接下来获取这个流指针
		char* pdata = (char*)GlobalLock(hMen);
		// 获取流长度
		int len = GlobalSize(hMen);
		// 发送数据（循环发送直到全部发完）
		Packet* packet = PackPacket(CMD_SCREEN, pdata, len);
		int total_len = GetPacketLen(packet);
		int sent = 0;
		while (sent < total_len)
		{
			int ret = send(g_client_socket, (char*)&packet->header.magic + sent, total_len - sent, 0);
			if (ret == SOCKET_ERROR)
			{
				printf("发送失败\r\n");
				break;
			}
			sent += ret;
		}
		printf("发送成功:%d\r\n", sent);
		free(packet);
		// 解锁内存
		GlobalUnlock(hMen);
	}

	// 释放流指针
	if (pStream != NULL)
	{
		pStream->Release();
	}
	// 释放全局内存
	GlobalFree(hMen);
	// 释放图像DC
	image.ReleaseDC();

	// 通过网络发送信息
	return 0;
}

int HandleMouse(Packet* packet)
{
	// 先从结构体中提取出鼠标的信息
	Mouse mouse;
	memcpy(&mouse.action, packet->body, packet->header.body_len); // 先将数据拷贝到创建的变量中
	printf("x = %d y = %d\r\n", mouse.ptXY.x, mouse.ptXY.y);
	// 模拟执行鼠标的事件
	SetCursorPos(mouse.ptXY.x, mouse.ptXY.y);

	switch (mouse.action)
	{
	case MOUSE_MOVE:
		SetCursorPos(mouse.ptXY.x, mouse.ptXY.y);
		break;
	case MOUSE_LDOWN:
		mouse_event(MOUSEEVENTF_LEFTDOWN,0,0,0,GetMessageExtraInfo());
		break;
	case MOUSE_LUP:
		mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, GetMessageExtraInfo());
		break;
	case MOUSE_RDOWN:
		mouse_event(MOUSEEVENTF_RIGHTDOWN, 0, 0, 0, GetMessageExtraInfo());
		break;
	case MOUSE_RUP:
		mouse_event(MOUSEEVENTF_RIGHTUP, 0, 0, 0, GetMessageExtraInfo());
		break;
	case MOUSE_MDOWN:
		mouse_event(MOUSEEVENTF_MIDDLEDOWN, 0, 0, 0, GetMessageExtraInfo());
		break;
	case MOUSE_MUP:
		mouse_event(MOUSEEVENTF_MIDDLEUP, 0, 0, 0, GetMessageExtraInfo());
		break;
	case MOUSE_LCLICK:
		mouse_event(MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_LEFTUP, 0, 0, 0, GetMessageExtraInfo());
		break;
	case MOUSE_RCLICK:
		mouse_event(MOUSEEVENTF_RIGHTDOWN | MOUSEEVENTF_RIGHTUP, 0, 0, 0, GetMessageExtraInfo());
		break;
	case MOUSE_MCLICK:
		mouse_event(MOUSEEVENTF_MIDDLEDOWN | MOUSEEVENTF_MIDDLEUP, 0, 0, 0, GetMessageExtraInfo());
		break;
	case MOUSE_LDCLICK:
		mouse_event(MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_LEFTUP, 0, 0, 0, GetMessageExtraInfo());
		mouse_event(MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_LEFTUP, 0, 0, 0, GetMessageExtraInfo());
		break;
	case MOUSE_RDCLICK:
		mouse_event(MOUSEEVENTF_RIGHTDOWN | MOUSEEVENTF_RIGHTUP, 0, 0, 0, GetMessageExtraInfo());
		mouse_event(MOUSEEVENTF_RIGHTDOWN | MOUSEEVENTF_RIGHTUP, 0, 0, 0, GetMessageExtraInfo());
		break;
	case MOUSE_MDCLICK:
		mouse_event(MOUSEEVENTF_MIDDLEDOWN | MOUSEEVENTF_MIDDLEUP, 0, 0, 0, GetMessageExtraInfo());
		mouse_event(MOUSEEVENTF_MIDDLEDOWN | MOUSEEVENTF_MIDDLEUP, 0, 0, 0, GetMessageExtraInfo());
		break;

	default:
		printf("未知鼠标操作：%d\r\n", mouse.action);
		break;
	}
	return 0;
}

int HandleKeyBoard(Packet* packet)
{
	KeyBoard key_board;
	memcpy(&key_board.virtual_code, packet->body, packet->header.body_len);
	INPUT input = { 0 };
	input.type = INPUT_KEYBOARD;
	input.ki.wVk = key_board.virtual_code;
	input.ki.wScan = 0;
	input.ki.time = 0;
	input.ki.dwFlags = key_board.key_status;// 按钮状态
	input.ki.dwExtraInfo = 0;
	
	int ret = SendInput(1, &input, sizeof(INPUT));
	if (ret > 0)
	{
		printf("成功执行键盘事件：%d\r\n", key_board.virtual_code);
	}
	return 0;
}

int HandleTestConnect(Packet* packet)
{
	return 0;
}