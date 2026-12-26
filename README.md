# ISEA Phase 3 Networking Internship Projects

**Student Name:** Rashmirekha Kurmi  
**Roll Number:** CS-BTC24-30  
**Institute:** Tezpur University

> Some included reports list the roll number as `CS-BTC24-23`; verify the correct roll number before submission.

This repository contains eight networking assignments. Each assignment is kept in its own folder; build and run each program from that folder because the programs write logs, CSV files, and other output files relative to the current directory.

## Student details

The reports identify the student as **Rashmirekha Kurmi**, **Tezpur University**. The roll number is inconsistent across the reports:

| Assignment | Roll number written in the report |
| --- | --- |
| 1. UDP Communication | No report included |
| 2. TCP Connection Performance Analysis | CS-BTC24-30 |
| 3. Raw Socket Packet Analysis | CS-BTC24-23 |
| 4. Multi-Client Chat Server using TCP | CS-BTC24-23 |
| 5. Advanced Multi-Client Chat Server using TCP | CS-BTC24-30 |
| 6. GUI-Based Multi-Client Chat Application Using TCP | CS-BTC24-30 |
| 7. Secure Network Application Development Using TCP | CS-BTC24-30 |
| 8. Application Optimization, Scalability and Reliability | CS-BTC24-23 |

Confirm the correct roll number before using these reports for submission. Assignment 1 asks for the roll number and name as command-line arguments.

## Projects

| No. | Folder | What it demonstrates |
| --- | --- | --- |
| 1 | `UDP_Communication` | Stop-and-wait reliable delivery over UDP, ACKs, retries, duplicate detection, and CSV results |
| 2 | `TCP Connection Performance Analysis` | Persistent TCP versus a new TCP connection per message; response-time and throughput measurements |
| 3 | `Raw Socket Packet Analysis` | Linux raw socket capture of IPv4/ICMP fields |
| 4 | `Multi-Client Chat Server using TCP` | Threaded TCP chat server with usernames, broadcasts, and logs |
| 5 | `Advanced Multi-Client Chat Server using TCP` | Chat history, user list, private messages, server statistics, and graphs |
| 6 | `GUI-Based Multi-Client Chat Application Using TCP` | GTK client for the multi-client TCP chat server |
| 7 | `Secure Network Application Development Using TCP` | GTK chat with sign-up, login, SHA-256 password hashes, lockout, sessions, and security logs |
| 8 | `Application Optimization, Scalability and Reliability` | Configurable client limits, reconnection, heartbeat, cleanup, and performance improvements |

## Requirements

The examples target Ubuntu or another Linux system with GCC and POSIX sockets. Install the common tools and optional assignment dependencies with:

```bash
sudo apt update
sudo apt install build-essential pkg-config libgtk-3-dev libssl-dev \
  mininet xterm gnuplot wireshark python3-pandas python3-matplotlib
```

`libgtk-3-dev` is for the GUI clients, `libssl-dev` is for SHA-256 hashing, `gnuplot` is used by the performance projects, and Mininet/Wireshark are for the network experiments and packet inspection. The terminal chat programs only need GCC and pthread support.

Clone the repository and enter it:

```bash
git clone https://github.com/rashmirekhakurmi8-rgb/ISEA-Phase3-TezpurUniversity.git
cd ISEA-Phase3-TezpurUniversity
```

## Mininet workflow

The chat assignments use TCP port **5000**. Stop a previous server before starting another assignment so the port is available.

1. Compile the assignment from its folder before starting Mininet.
2. Start the topology listed in that assignment below. For example:

   ```bash
   sudo mn --topo single,5
   ```

3. At the Mininet prompt, check the topology and connectivity:

   ```text
   nodes
   net
   pingall
   ```

4. Open host terminals with the Mininet command `xterm h1 h2 h3 ...`. In each terminal, change to the assignment folder, start the server on `h1`, and run one or more clients on the other hosts. The folders are on the shared Linux filesystem.
5. Use `10.0.0.1` as the server address from Mininet clients. Close the server with Ctrl+C when the assignment supports it, then exit Mininet with `exit`.

For a local test without Mininet, use `127.0.0.1` where a client accepts a server IP. GUI clients also have a server-IP field. The performance-analysis client has `10.0.0.1` compiled into its source, so use the documented Mininet topology for that assignment.

## Assignment 1: UDP Communication

Build in `UDP_Communication`:

```bash
cd UDP_Communication
gcc -Wall -Wextra -std=c11 server.c -o server
gcc -Wall -Wextra -std=c11 client.c -o client
```

Start the server first. It listens on UDP port 5000 by default; an optional first argument changes the port:

```bash
./server
# or: ./server 5000
```

For a two-host Mininet run, start `sudo mn --topo single,2`, launch the server on `h1`, and launch the client on `h2`.

Run the client with server IP, loss percentage, student roll number, and name:

```bash
./client 10.0.0.1 0 CS-BTC24-30 "Rashmirekha Kurmi"
```

For a local server, replace `10.0.0.1` with `127.0.0.1`. The client sends ten numbered packets, retries after the timeout selected from the last digit of the roll number, and appends a result row to `result_table.csv`. The server counts unique packets and duplicates, acknowledges each valid packet, and prints its summary when it receives `END`. The `loss` argument is recorded in the result table; it does not itself configure packet loss. Use a Mininet link configured with loss when measuring actual loss.

## Assignment 2: TCP Connection Performance Analysis

Build with the included Makefile:

```bash
cd "TCP Connection Performance Analysis"
make
```

The client is configured for Mininet host `10.0.0.1`, TCP port 5000. Start `./server` in the `h1` terminal. From `h2`, run each mode separately:

```bash
./client persistent
./client new_connection
```

The client records response times and results in CSV files and uses gnuplot to create the graphs. The report's Mininet link settings are:

```bash
sudo mn --link tc,bw=5,delay=50ms
```

The experiment compares a persistent connection with a new connection for every message at multiple message sizes.

## Assignment 3: Raw Socket Packet Analysis

Build in `Raw Socket Packet Analysis`:

```bash
cd "Raw Socket Packet Analysis"
gcc -Wall -Wextra raw_capture.c -o raw_capture
```

Raw socket capture requires root privileges. Start the capture, then generate ICMP traffic in a second terminal:

```bash
sudo ./raw_capture > program_output.txt
```

```bash
ping -c 10 8.8.8.8
```

If the machine cannot reach the Internet, use `ping -c 10 127.0.0.1` for local ICMP traffic. The report uses Wireshark filter `icmp` to inspect the packets. Stop the capture with Ctrl+C.

## Assignment 4: Multi-Client Chat Server using TCP

Build in `Multi-Client Chat Server using TCP`:

```bash
cd "Multi-Client Chat Server using TCP"
gcc -Wall -Wextra -pthread server.c -o server
gcc -Wall -Wextra -pthread client.c -o client
```

Start Mininet with four hosts:

```bash
sudo mn --topo single,4
```

Run `./server` on `h1`, then run clients on `h2`, `h3`, and `h4`:

```bash
./client 10.0.0.1
```

Each client prompts for a username. Type a message to broadcast it. The server writes connection and chat activity to `server_log.txt` and `chat_log.txt`.

## Assignment 5: Advanced Multi-Client Chat Server using TCP

Build in `Advanced Multi-Client Chat Server using TCP`:

```bash
cd "Advanced Multi-Client Chat Server using TCP"
gcc -Wall -Wextra -pthread server.c -o server
gcc -Wall -Wextra -pthread client.c -o client
```

Use `sudo mn --topo single,5`, run `./server` on `h1`, and start one or more clients on `h2` through `h5`:

```bash
./client 10.0.0.1
```

After entering a username, use `/list` to list online users, `/msg <username> <message>` for a private message, and `/quit` to leave. The server stores chat history in `chat_history.csv` and writes performance results and graphs when it shuts down.

## Assignment 6: GUI-Based Multi-Client Chat Application Using TCP

Build the server and GTK client in `GUI-Based Multi-Client Chat Application Using TCP`:

```bash
cd "GUI-Based Multi-Client Chat Application Using TCP"
gcc -Wall -Wextra -pthread server.c -o server
gcc -Wall -Wextra -pthread $(pkg-config --cflags gtk+-3.0) \
  client_gui.c -o client_gui $(pkg-config --libs gtk+-3.0)
```

Use `sudo mn --topo single,5`. Run `./server` on `h1`, then run `./client_gui` from the `h2`–`h5` desktop terminals. Enter a username and server address `10.0.0.1`, then connect. The GUI supports broadcasts and the online user list.

## Assignment 7: Secure Network Application Development Using TCP

Build in `Secure Network Application Development Using TCP`:

```bash
cd "Secure Network Application Development Using TCP"
gcc -Wall -Wextra -pthread server.c -o server -lcrypto
gcc -Wall -Wextra -pthread $(pkg-config --cflags gtk+-3.0) \
  client_gui.c -o client_gui $(pkg-config --libs gtk+-3.0)
```

Use `sudo mn --topo single,5`. Run `./server` on `h1`; run `./client_gui` on the client hosts. Create an account in the GUI, then sign in. The server stores SHA-256 password hashes in `users.csv` and security events in `security_log.txt`. The included user file is assignment data; do not reuse its accounts or passwords for real services.

## Assignment 8: Application Optimization, Scalability and Reliability

Build in `Application Optimization, Scalability and Reliability`:

```bash
cd "Application Optimization, Scalability and Reliability"
gcc -Wall -Wextra -pthread server.c -o server -lcrypto
gcc -Wall -Wextra -pthread $(pkg-config --cflags gtk+-3.0) \
  client_gui.c -o client_gui $(pkg-config --libs gtk+-3.0)
```

The report uses `sudo mn --topo single,11`, with the server on `h1` and clients on the other hosts. Start `./server` on `h1`; run `./client_gui` on client hosts, enter the server address `10.0.0.1`, and sign in. The client supports heartbeat and reconnection behavior.

The folder does not currently contain `config.json`; the server uses its built-in defaults when the file is absent. To override them, create `config.json` in this folder with one setting per line:

```json
{
  "port": 5000,
  "max_clients": 20,
  "session_timeout": 0,
  "recv_timeout": 60,
  "max_failed_attempts": 5,
  "lockout_time": 30,
  "heartbeat_interval": 20
}
```

`max_clients` is capped at 30. A `session_timeout` of 0 disables idle disconnects, matching the report's default.

## Output files

Depending on the assignment, running a program can create or update CSV results, chat/security logs, graph images, and user records inside that assignment folder. Keep generated files in the folder where the program was launched. The TCP chat projects use port 5000, so run only one server on a given host/port at a time.
