# TCP chat

A small Windows chat program. The server accepts up to 16 clients on port 8080. A line typed in the server window is sent to every connected client. Each client has its own thread, so one client disconnecting does not stop the others.

This uses Winsock (`winsock2.h`) and is meant to be built with MinGW `g++` on Windows.
## Overall Architecture

```text
                         TCP SERVER (Port 8080)
                                  |
                           Main Thread
                    Creates socket · bind · listen
                              accept()
                                  |
             +-------------------+-------------------+
             |                   |                   |
        Client Thread 1     Client Thread 2     Client Thread 3
          recv(client 1)      recv(client 2)      recv(client 3)
             |                   |                   |
             +-------------------+-------------------+
                                  |
                            Client Thread 16
                              recv(client 16)

                           Input Thread
                    Reads keyboard input · broadcasts
                                  |
                            All Connected Clients
```

All threads share the client registry and server state.

### Thread Responsibilities

| Thread | Responsibility |
|---|---|
| Main thread | Accept incoming TCP connections |
| Client threads | Receive messages from individual clients |
| Input thread | Read server console input and broadcast messages |

### Thread Count Example

If three clients connect, the process will have approximately **5 application threads**:

- 1 Main thread
- 1 Input thread
- 3 Client threads (one per connected client)

The maximum number of client threads in this implementation is 16, so the maximum application thread count is **18** (1 main + 1 input + 16 client threads). 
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
