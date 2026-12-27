// Import WSOCK32 like the game, without opening a network connection.
#include <winsock.h>

int main(void) {
    WSADATA data;
    if (WSAStartup(MAKEWORD(1, 1), &data) != 0) return 1;
    return WSACleanup() == 0 ? 0 : 2;
}
