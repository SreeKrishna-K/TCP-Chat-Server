# TCP chat

A small Windows chat program. The server accepts up to 16 clients on port 8080. A line typed in the server window is sent to every connected client. Each client has its own thread, so one client disconnecting does not stop the others.

This uses Winsock (`winsock2.h`) and is meant to be built with MinGW `g++` on Windows.

## Build

```bat
g++ -std=c++23 server.cpp -o server.exe -lws2_32
g++ -std=c++23 client.cpp -o client.exe -lws2_32
```

`-lws2_32` links the Winsock library. The build fails without it.

## Run

Start the server first, then start a client in another terminal. Start more clients the same way.

```bat
server.exe
client.exe
```

The client connects to `127.0.0.1:8080`.

| Where you type | What happens |
|---|---|
| Server window | The line is sent to every connected client |
| Client window | The line is printed on the server as `Client N: ...` |
| `exit` in a client | That client disconnects. The server keeps running |
| `exit` in the server | The server tells clients to exit and shuts down |

If a client is closed abruptly, the server prints `Client N stopped abruptly.` and keeps accepting new connections.
