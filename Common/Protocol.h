#pragma once

// winsock2.h must be included before Windows.h (provides socket/shutdown/SD_BOTH).
// Keep this header pure ASCII (no BOM) - Chinese comments broke MSVC parsing before.
#include <winsock2.h>
#include <Windows.h>

// Protocol constants
#define RECV_BUFF_SIZE (8 * 1024 * 1024)

// 1-byte alignment for packet header
#pragma pack(push, 1)
struct PacketHeader
{
	int magic;      // 4-byte magic number 0x55AA77CC
	int cmd;        // 4-byte command
	int body_len;   // data length
};
#pragma pack(pop)

#pragma warning(push)
#pragma warning(disable: 4200)
struct Packet  // flexible array for variable-length packet
{
	PacketHeader header;
	char body[];
};
#pragma warning(pop)

// Mouse action enumeration
enum ENUM_MOUSE
{
	MOUSE_MOVE    = 1,   // mouse move
	MOUSE_LDOWN   = 2,   // left button down
	MOUSE_LUP     = 3,   // left button up
	MOUSE_RDOWN   = 4,   // right button down
	MOUSE_RUP     = 5,   // right button up
	MOUSE_MDOWN   = 6,   // middle button down
	MOUSE_MUP     = 7,   // middle button up
	MOUSE_LCLICK  = 8,   // left click
	MOUSE_RCLICK  = 9,   // right click
	MOUSE_MCLICK  = 10,  // middle click
	MOUSE_LDCLICK = 11,  // left double click
	MOUSE_RDCLICK = 12,  // right double click
	MOUSE_MDCLICK = 13   // middle double click
};

// Mouse structure
struct Mouse
{
	int   action;
	POINT ptXY;
};

// Keyboard structure
struct KeyBoard
{
	int virtual_code;  // virtual key code
	int key_status;    // 0=down, 1=up
};

// Command enumeration
enum CMD
{
	CMD_SCREEN       = 1,
	CMD_MOUSE        = 2,
	CMD_KEYBOARD     = 4,
	CMD_TESTCONNECT  = 2026
};

// Calculate total packet length (header + payload)
inline int GetPacketLen(Packet* pck)
{
	if (pck != NULL)
		return pck->header.body_len + sizeof(PacketHeader);
	return 0;
}

// Pack / parse - implemented in each .cpp independently
Packet* PackPacket(int cmd, char* buff, int buff_len);

// out_consumed outputs total bytes consumed in buffer (including garbage before magic)
Packet* ParsePacket(char* buff, int len, int* out_consumed);
