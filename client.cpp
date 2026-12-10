#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#define MAX 80
#define PORT 8080
#define SA struct sockaddr

static std::atomic<bool> running{true};
static SOCKET sockfd = INVALID_SOCKET;

static DWORD WINAPI recv_thread(LPVOID)
{
    char buff[MAX];
    while (running.load()) {
        int n = recv(sockfd, buff, MAX - 1, 0);
        if (n == 0) {
            printf("\nServer closed the connection.\n");
            running.store(false);
            break;
        }
        if (n == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err == WSAETIMEDOUT)
                continue;
            if (running.load()) {
                if (err == WSAECONNRESET || err == WSAECONNABORTED)
                    printf("\nServer stopped abruptly.\n");
                else if (err != WSAEINTR && err != WSAENOTSOCK)
                    printf("\nrecv failed (%d).\n", err);
            }
            running.store(false);
            break;
        }

        buff[n] = '\0';
        printf("\nFrom Server : %s", buff);
        fflush(stdout);
        if (strncmp(buff, "exit", 4) == 0) {
            printf("Client Exit...\n");
            running.store(false);
            break;
        }
    }
    return 0;
}

int main()
{
    struct sockaddr_in servaddr;
    WSADATA wsa;

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        printf("WSAStartup failed...\n");
        return 1;
    }

    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd == INVALID_SOCKET) {
        printf("socket creation failed...\n");
        WSACleanup();
        return 1;
    }
    printf("Socket successfully created..\n");
    memset(&servaddr, 0, sizeof(servaddr));

    servaddr.sin_family = AF_INET;
    inet_pton(AF_INET, "127.0.0.1", &servaddr.sin_addr);
    servaddr.sin_port = htons(PORT);

    if (connect(sockfd, (SA*)&servaddr, sizeof(servaddr)) == SOCKET_ERROR) {
        printf("connection with the server failed...\n");
        closesocket(sockfd);
        WSACleanup();
        return 1;
    }
    printf("connected to the server..\n");

    DWORD timeout = 1000;
    setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));

    HANDLE reader = CreateThread(NULL, 0, recv_thread, NULL, 0, NULL);

    while (running.load()) {
        char buff[MAX];
        printf("Enter the string : ");
        fflush(stdout);
        if (!fgets(buff, MAX, stdin))
            break;
        if (!running.load())
            break;

        size_t n = strlen(buff);
        while (n > 0 && (buff[n - 1] == '\n' || buff[n - 1] == '\r'))
            buff[--n] = '\0';
        if (n == 0)
            continue;

        char line[MAX];
        snprintf(line, sizeof(line), "%s\n", buff);
        if (send(sockfd, line, (int)strlen(line), 0) == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err == WSAECONNRESET || err == WSAECONNABORTED)
                printf("Server stopped abruptly.\n");
            else
                printf("send failed (%d).\n", err);
            running.store(false);
            break;
        }

        if (strcmp(buff, "exit") == 0) {
            printf("Client Exit...\n");
            running.store(false);
            break;
        }
    }

    running.store(false);
    shutdown(sockfd, SD_BOTH);
    if (reader) {
        WaitForSingleObject(reader, 3000);
        CloseHandle(reader);
    }
    closesocket(sockfd);
    WSACleanup();
    return 0;
}
