#include <atomic>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#define MAX 80
#define PORT 8080
#define MAX_CLIENTS 16
#define SA struct sockaddr

struct Client {
    SOCKET sock;
    int id;
    bool active;
    HANDLE thread;
};

static Client clients[MAX_CLIENTS];
static CRITICAL_SECTION clients_cs;
static CRITICAL_SECTION print_cs;
static std::atomic<bool> running{true};
static SOCKET listenfd = INVALID_SOCKET;
static int next_id = 0;

static void logf(const char* fmt, ...)
{
    va_list ap;
    EnterCriticalSection(&print_cs);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    fflush(stdout);
    LeaveCriticalSection(&print_cs);
}

static void forget_client(int slot)
{
    SOCKET sock = INVALID_SOCKET;
    EnterCriticalSection(&clients_cs);
    if (clients[slot].active || clients[slot].sock != INVALID_SOCKET) {
        sock = clients[slot].sock;
        clients[slot].sock = INVALID_SOCKET;
        clients[slot].active = false;
    }
    LeaveCriticalSection(&clients_cs);
    if (sock != INVALID_SOCKET)
        closesocket(sock);
}

static DWORD WINAPI client_thread(LPVOID arg)
{
    int slot = (int)(intptr_t)arg;
    int id = clients[slot].id;
    SOCKET sock = clients[slot].sock;
    char buff[MAX];

    while (running.load()) {
        int n = recv(sock, buff, MAX - 1, 0);
        if (n == 0) {
            logf("Client %d disconnected.\n", id);
            break;
        }
        if (n == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err == WSAETIMEDOUT)
                continue;
            if (err == WSAECONNRESET || err == WSAECONNABORTED)
                logf("Client %d stopped abruptly.\n", id);
            else if (err != WSAEINTR && err != WSAENOTSOCK)
                logf("Client %d recv failed (%d).\n", id, err);
            break;
        }

        buff[n] = '\0';
        while (n > 0 && (buff[n - 1] == '\n' || buff[n - 1] == '\r'))
            buff[--n] = '\0';

        if (strcmp(buff, "exit") == 0) {
            logf("Client %d left.\n", id);
            break;
        }

        logf("Client %d: %s\n", id, buff);
    }

    forget_client(slot);
    return 0;
}

static int add_client(SOCKET sock)
{
    EnterCriticalSection(&clients_cs);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active)
            continue;
        if (clients[i].thread) {
            if (WaitForSingleObject(clients[i].thread, 0) != WAIT_OBJECT_0) {
                continue;
            }
            CloseHandle(clients[i].thread);
            clients[i].thread = NULL;
        }

        clients[i].sock = sock;
        clients[i].active = true;
        clients[i].id = ++next_id;
        printf("Adding client: %d\n", clients[i].id);
        HANDLE thread = CreateThread(NULL, 0, client_thread, (LPVOID)(intptr_t)i, CREATE_SUSPENDED, NULL);
        printf("Thread created: %d\n", thread);
        if (!thread) {
            clients[i].active = false;
            clients[i].sock = INVALID_SOCKET;
            printf("Client not added: %d\n", clients[i].id);
            LeaveCriticalSection(&clients_cs);
            return -1;
        }
        clients[i].thread = thread;
        ResumeThread(thread);
        int id = clients[i].id;
        LeaveCriticalSection(&clients_cs);
        printf("Client added: %d\n", id);
        return id;
    }
    LeaveCriticalSection(&clients_cs);
    return -1;
}

static void wake_accept()
{
    EnterCriticalSection(&clients_cs);
    SOCKET sock = listenfd;
    listenfd = INVALID_SOCKET;
    LeaveCriticalSection(&clients_cs);
    if (sock != INVALID_SOCKET)
        closesocket(sock);
}

static void broadcast(const char* text)
{
    char buff[MAX];
    snprintf(buff, sizeof(buff), "%s", text);
    int len = (int)strlen(buff);

    EnterCriticalSection(&clients_cs);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active)
            continue;
        if (send(clients[i].sock, buff, len, 0) == SOCKET_ERROR) {
            clients[i].active = false;
            shutdown(clients[i].sock, SD_BOTH);
        }
    }
    LeaveCriticalSection(&clients_cs);
}

static DWORD WINAPI input_thread(LPVOID)
{
    char buff[MAX];
    while (running.load()) {
        if (!fgets(buff, MAX, stdin)) {
            running.store(false);
            wake_accept();
            break;
        }
        size_t n = strlen(buff);
        while (n > 0 && (buff[n - 1] == '\n' || buff[n - 1] == '\r'))
            buff[--n] = '\0';
        if (n == 0)
            continue;
        if (strcmp(buff, "exit") == 0) {
            running.store(false);
            broadcast("exit\n");
            wake_accept();
            EnterCriticalSection(&clients_cs);
            for (int i = 0; i < MAX_CLIENTS; i++) {
                if (clients[i].active)
                    shutdown(clients[i].sock, SD_BOTH);
            }
            LeaveCriticalSection(&clients_cs);
            break;
        }
        char line[MAX];
        snprintf(line, sizeof(line), "%s\n", buff);
        broadcast(line);
    }
    return 0;
}

int main()
{
    struct sockaddr_in servaddr;
    WSADATA wsa;

    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].sock = INVALID_SOCKET;
        clients[i].active = false;
        clients[i].thread = NULL;
        clients[i].id = 0;
    }
    InitializeCriticalSection(&clients_cs);
    InitializeCriticalSection(&print_cs);

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        printf("WSAStartup failed...\n");
        return 1;
    }

    listenfd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenfd == INVALID_SOCKET) {
        printf("socket creation failed...\n");
        WSACleanup();
        return 1;
    }
    printf("Socket successfully created..\n");

    BOOL reuse = TRUE;
    setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));

    memset(&servaddr, 0, sizeof(servaddr));
    servaddr.sin_family = AF_INET;
    servaddr.sin_addr.s_addr = htonl(INADDR_ANY);
    servaddr.sin_port = htons(PORT);

    if (bind(listenfd, (SA*)&servaddr, sizeof(servaddr)) == SOCKET_ERROR) {
        printf("socket bind failed...\n");
        closesocket(listenfd);
        WSACleanup();
        return 1;
    }
    printf("Socket successfully binded..\n");

    if (listen(listenfd, MAX_CLIENTS) == SOCKET_ERROR) {
        printf("Listen failed...\n");
        closesocket(listenfd);
        WSACleanup();
        return 1;
    }
    printf("Server listening on port %d..\n", PORT);
    printf("Type a line to send it to every client. Type exit to stop.\n");

    HANDLE typer = CreateThread(NULL, 0, input_thread, NULL, 0, NULL);
    printf("Typer : %d\n", typer);

    while (running.load()) {
        printf("Waiting for client connection...\n");
        
        EnterCriticalSection(&clients_cs);
        printf("Clients cs locked\n");
        SOCKET incoming = listenfd;
        printf("Incoming socket: %d\n", incoming);
        LeaveCriticalSection(&clients_cs);
        

        if (incoming == INVALID_SOCKET)
            break;

        struct sockaddr_in cli;
        int len = sizeof(cli);
        printf("len of cli: %d\n", len);
        SOCKET connfd = accept(incoming, (SA*)&cli, &len);
        if (connfd == INVALID_SOCKET) {
            if (running.load())
                printf("server accept failed...\n");
            break;
        }

        printf("Connection accepted: %d\n", connfd);

        DWORD timeout = 1000;
        setsockopt(connfd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));
        setsockopt(connfd, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeout, sizeof(timeout));

        int id = add_client(connfd);
        if (id < 0) {
            printf("Too many clients; refusing connection.\n");
            closesocket(connfd);
            continue;
        }

        char ip[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &cli.sin_addr, ip, sizeof(ip));
        logf("Client %d connected from %s:%d\n", id, ip, ntohs(cli.sin_port));
    }

    running.store(false);
    if (typer) {
        WaitForSingleObject(typer, 3000);
        CloseHandle(typer);
    }

    EnterCriticalSection(&clients_cs);
    HANDLE leftover[MAX_CLIENTS];
    int nleft = 0;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && clients[i].sock != INVALID_SOCKET)
            shutdown(clients[i].sock, SD_BOTH);
        if (clients[i].thread)
            leftover[nleft++] = clients[i].thread;
    }
    LeaveCriticalSection(&clients_cs);

    for (int i = 0; i < nleft; i++) {
        WaitForSingleObject(leftover[i], 3000);
        CloseHandle(leftover[i]);
    }

    wake_accept();
    DeleteCriticalSection(&clients_cs);
    DeleteCriticalSection(&print_cs);
    WSACleanup();
    printf("Server Exit...\n");
    return 0;
}
