//服务端（服务器）：提供响应请求

#include<iostream>
#include<stdio.h>
#include<winsock2.h>  // 必须先于 Windows.h：提供 socket/shutdown/SD_BOTH 等 Winsock 声明
#include<Windows.h>
#include<atlimage.h>
#include<ShellScalingApi.h>

#include "Common/Protocol.h"

#pragma comment(lib,"ws2_32.lib")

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

// 工作线程句柄（用于退出时等待线程结束，避免对已关闭 socket 操作的竞态崩溃）
HANDLE g_screen_thread = NULL;
HANDLE g_mouse_thread = NULL;
HANDLE g_keyboard_thread = NULL;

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
	// 防止本机测试时控制台"快速编辑模式"(QuickEdit)被鼠标点击/拖选触发，
	// 导致 printf 阻塞、截屏线程停摆、客户端画面冻结的经典陷阱
	HANDLE hConsoleIn = GetStdHandle(STD_INPUT_HANDLE);
	if (hConsoleIn != INVALID_HANDLE_VALUE)
	{
		DWORD consoleMode = 0;
		if (GetConsoleMode(hConsoleIn, &consoleMode))
		{
			SetConsoleMode(hConsoleIn, consoleMode & ~ENABLE_QUICK_EDIT_MODE);
		}
	}

	// 开启 DPI 动态感知（进程级设置，只需一次），才能拿到屏幕的真实物理宽高
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	// 服务器网络编程的步骤

	if (InitServer() != 0)
	{
		std::cout << "启动服务器失败！\r\n";
		return 0;
	}

	// 为每个命令单独开辟一条线程
	g_screen_thread = CreateThread(NULL,0, HandleScreenThreadFuc,NULL,0,&g_screen_thread_id);
	g_mouse_thread = CreateThread(NULL, 0, HandleMouseThreadFuc, NULL, 0, &g_mouse_thread_id);
	g_keyboard_thread = CreateThread(NULL, 0, HandleKeyBoardThreadFuc, NULL, 0, &g_keyboard_thread_id);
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
	char* buff = (char*)malloc(RECV_BUFF_SIZE);  // 存放接收的数据（接收缓存）

	static int index = 0;

	while (1)
	{
		// 返回接收数据的长度
		int len = recv(g_client_socket, buff + index, RECV_BUFF_SIZE - index, 0);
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
			int consumed = 0;
			Packet* packet = ParsePacket(buff, index, &consumed);
			while (packet != NULL && index > 0)  // 只要解析出来了数据包就继续解析，直到没有数据包为止
			{
				index -= consumed;
				memmove(buff, buff + consumed, index);

				HandleCommand(packet);

				consumed = 0;
				packet = ParsePacket(buff, index, &consumed);
			}

			// 防御：缓冲区被无法解析的数据填满时丢弃重置，避免 recv 长度为 0 被误判为断连
			if (index >= RECV_BUFF_SIZE)
			{
				index = 0;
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
	
	// 优雅关闭：先挂断连接使工作线程中可能阻塞的 send 快速失败，
	// 再通知各工作线程退出并等待其结束，最后才关闭 socket，避免竞态崩溃
	shutdown(g_client_socket, SD_BOTH);
	PostThreadMessage(g_screen_thread_id, WM_QUIT, 0, 0);
	PostThreadMessage(g_mouse_thread_id, WM_QUIT, 0, 0);
	PostThreadMessage(g_keyboard_thread_id, WM_QUIT, 0, 0);
	HANDLE threads[3] = { g_screen_thread, g_mouse_thread, g_keyboard_thread };
	WaitForMultipleObjects(3, threads, TRUE, 3000);
	CloseHandle(g_screen_thread);
	CloseHandle(g_mouse_thread);
	CloseHandle(g_keyboard_thread);

	// 关闭套接字
	closesocket(g_server_socket);
	closesocket(g_client_socket);

	// 清除
	WSACleanup();
	return 0;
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
	server_addr.sin_addr.S_un.S_addr = INADDR_ANY;  // 监听所有网络接口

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
		
	case CMD_TESTCONNECT:  // 测试命令（同步路径，需自行释放）
		ret = HandleTestConnect(packet);
		free(packet);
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

	// 获取屏幕的宽高（以像素味单位）
	int sWidth = GetSystemMetrics(SM_CXSCREEN);
	int sHeight = GetSystemMetrics(SM_CYSCREEN);

	image.Create(sWidth, sHeight, bitWidth);

	// 把屏幕数据复制到image里
	BitBlt(image.GetDC(), 0, 0, sWidth, sHeight, hScreen, 0, 0, SRCCOPY);

	// 释放屏幕的上下文
	ReleaseDC(NULL, hScreen);

	// 遮蔽客户端窗口区域，防止"无限镜厅"效应——仅作兜底：
	// 客户端已通过 SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE) 在 DWM 级排除捕获，
	// 此时其窗口在截屏中显示为背景画面，无需涂黑；仅当窗口无防捕获保护时才涂黑遮蔽。
	// 按窗口类名+标题双重匹配，避免误伤其他同名标题的窗口
	HWND hClientWnd = FindWindowA("MainWindow", "远程控制");
	if (hClientWnd != NULL && IsWindowVisible(hClientWnd))
	{
		DWORD affinity = WDA_NONE;
		BOOL queried = GetWindowDisplayAffinity(hClientWnd, &affinity);
		if (!queried || affinity == WDA_NONE)
		{
			RECT cr;
			GetWindowRect(hClientWnd, &cr);
			HDC hdcImg = image.GetDC();
			HBRUSH blackBrush = (HBRUSH)GetStockObject(BLACK_BRUSH);
			FillRect(hdcImg, &cr, blackBrush);
			image.ReleaseDC();
		}
	}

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
		// 将图像以 JPEG 保存到内存流（同画质下体积约为 PNG 的 1/5~1/10，大幅降低超缓冲/跳帧概率）
		image.Save(pStream, ::Gdiplus::ImageFormatJPEG);
		// 将流指针放到开头
		LARGE_INTEGER lg = { 0 };
		pStream->Seek(lg, STREAM_SEEK_SET, NULL);
		// 接下来获取这个流指针
		char* pdata = (char*)GlobalLock(hMen);
		// 获取流长度
		int len = GlobalSize(hMen);
		// 防止帧过大超出客户端缓冲区；但跳帧必须应答空帧，否则客户端会死等该请求的响应而永久冻结
		if (len > 6 * 1024 * 1024)
		{
			printf("帧过大(%d bytes)，跳过此帧并应答空帧\r\n", len);
			Packet* ack_packet = PackPacket(CMD_SCREEN, NULL, 0);
			send(g_client_socket, (char*)&ack_packet->header.magic, GetPacketLen(ack_packet), 0);
			free(ack_packet);
		}
		else
		{
			// 发送数据（循环发送直到全部发完）
			Packet* send_packet = PackPacket(CMD_SCREEN, pdata, len);
			int total_len = GetPacketLen(send_packet);
			int sent = 0;
			while (sent < total_len)
			{
				int ret = send(g_client_socket, (char*)&send_packet->header.magic + sent, total_len - sent, 0);
				if (ret == SOCKET_ERROR)
				{
					printf("发送失败\r\n");
					break;
				}
				sent += ret;
			}
			printf("发送成功:%d\r\n", sent);
			free(send_packet);
		}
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

int HandleMouse(Packet* packet) // 根据客户端发来的数据包，解析出鼠标的行为和坐标，然后模拟鼠标的操作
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

int HandleKeyBoard(Packet* packet) // 根据客户端发来的数据包，解析出键盘的虚拟码和按键状态，然后模拟键盘的操作
{
	KeyBoard key_board;
	// 将数据包中的内容拷贝到键盘结构体中
	memcpy(&key_board.virtual_code, packet->body, packet->header.body_len);
	INPUT input = { 0 };
	input.type = INPUT_KEYBOARD;
	input.ki.wVk = key_board.virtual_code;
	input.ki.wScan = 0;
	input.ki.time = 0;
	input.ki.dwFlags = (key_board.key_status == 1) ? KEYEVENTF_KEYUP : 0;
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