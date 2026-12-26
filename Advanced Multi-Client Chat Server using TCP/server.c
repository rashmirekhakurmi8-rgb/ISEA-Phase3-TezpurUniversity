// server.c - Advanced Multi-Client TCP Chat Server
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <time.h>
#include <signal.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <errno.h>

#define PORT 5000
#define MAX_CLIENTS 20
#define BUFFER_SIZE 1024
#define USERNAME_LEN 32
#define HISTORY_FILE "chat_history.csv"
#define PERF_FILE "performance_results.csv"

typedef struct {
    int sockfd;
    char username[USERNAME_LEN];
    char ip[INET_ADDRSTRLEN];
    int port;
    time_t login_time;
    int online;          // 1 = online, 0 = offline
    pthread_t thread;
} Client;

Client clients[MAX_CLIENTS];
int client_count = 0;
pthread_mutex_t clients_mutex = PTHREAD_MUTEX_INITIALIZER;

// Statistics
long long messages_processed = 0;
long long broadcast_count = 0;
long long private_count = 0;

// Performance experiment tracking
int experiment_clients = 0;
long long experiment_msgs = 0;
double total_delay_ms = 0.0;
int delay_samples = 0;

volatile int running = 1;

void get_timestamp(char *buf, size_t len) {
    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    strftime(buf, len, "%Y-%m-%d %H:%M:%S", tm_info);
}

void log_message(const char *sender, const char *receiver,
                 const char *type, const char *msg) {
    FILE *fp = fopen(HISTORY_FILE, "a");
    if (!fp) return;
    char ts[64];
    get_timestamp(ts, sizeof(ts));
    // Escape commas in message roughly
    fprintf(fp, "%s,%s,%s,%s,\"%s\"\n", ts, sender, receiver, type, msg);
    fclose(fp);
}

void broadcast(const char *message, int exclude_fd) {
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < client_count; i++) {
        if (clients[i].online && clients[i].sockfd != exclude_fd) {
            send(clients[i].sockfd, message, strlen(message), 0);
        }
    }
    pthread_mutex_unlock(&clients_mutex);
    broadcast_count++;
    messages_processed++;
}

void send_private(const char *from, const char *to, const char *msg) {
    pthread_mutex_lock(&clients_mutex);
    int found = 0;
    for (int i = 0; i < client_count; i++) {
        if (clients[i].online && strcmp(clients[i].username, to) == 0) {
            char buffer[BUFFER_SIZE];
            snprintf(buffer, sizeof(buffer), "[PRIVATE from %s]: %s\n", from, msg);
            send(clients[i].sockfd, buffer, strlen(buffer), 0);
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&clients_mutex);

    if (found) {
        private_count++;
        messages_processed++;
        log_message(from, to, "private", msg);
    } else {
        // Will be handled by caller
    }
}

int find_client_by_username(const char *uname) {
    for (int i = 0; i < client_count; i++) {
        if (clients[i].online && strcmp(clients[i].username, uname) == 0)
            return i;
    }
    return -1;
}

void show_last_5_messages(int sockfd, const char *username) {
    FILE *fp = fopen(HISTORY_FILE, "r");
    if (!fp) return;

    char line[BUFFER_SIZE * 2];
    char *lines[1000];
    int count = 0;

    // Skip header if present
    fgets(line, sizeof(line), fp);

    while (fgets(line, sizeof(line), fp) && count < 1000) {
        // Simple check: sender is username
        char *copy = strdup(line);
        char *tok = strtok(copy, ",");
        tok = strtok(NULL, ","); // sender
        if (tok && strcmp(tok, username) == 0) {
            lines[count++] = strdup(line);
        }
        free(copy);
    }
    fclose(fp);

    char header[128];
    snprintf(header, sizeof(header), "=== Last messages from you (%s) ===\n", username);
    send(sockfd, header, strlen(header), 0);

    int start = count > 5 ? count - 5 : 0;
    for (int i = start; i < count; i++) {
        send(sockfd, lines[i], strlen(lines[i]), 0);
        free(lines[i]);
    }
    send(sockfd, "===================================\n", 36, 0);
}

void *handle_client(void *arg) {
    int idx = *(int *)arg;
    free(arg);
    int sock = clients[idx].sockfd;
    char buffer[BUFFER_SIZE];
    char username[USERNAME_LEN];

    // First message must be the username
    int n = recv(sock, buffer, sizeof(buffer) - 1, 0);
    if (n <= 0) {
        close(sock);
        return NULL;
    }
    buffer[n] = '\0';
    // Remove trailing newline
    buffer[strcspn(buffer, "\r\n")] = 0;
    strncpy(username, buffer, USERNAME_LEN - 1);
    username[USERNAME_LEN - 1] = '\0';

    pthread_mutex_lock(&clients_mutex);
    // Check duplicate username
    if (find_client_by_username(username) != -1) {
        const char *err = "ERROR: Username already taken. Disconnecting.\n";
        send(sock, err, strlen(err), 0);
        close(sock);
        clients[idx].online = 0;
        pthread_mutex_unlock(&clients_mutex);
        return NULL;
    }
    strncpy(clients[idx].username, username, USERNAME_LEN - 1);
    clients[idx].online = 1;
    clients[idx].login_time = time(NULL);
    pthread_mutex_unlock(&clients_mutex);

    // Welcome + last 5 messages
    char welcome[256];
    snprintf(welcome, sizeof(welcome), "Welcome %s! Type /list, /msg <user> <msg>, /quit\n", username);
    send(sock, welcome, strlen(welcome), 0);
    show_last_5_messages(sock, username);

    // Broadcast join
    char join_msg[128];
    snprintf(join_msg, sizeof(join_msg), "*** %s has joined the chat ***\n", username);
    broadcast(join_msg, sock);
    log_message("SERVER", "ALL", "join", join_msg);

    // Main loop
    while (running) {
        memset(buffer, 0, sizeof(buffer));
        n = recv(sock, buffer, sizeof(buffer) - 1, 0);
        if (n <= 0) break;

        buffer[n] = '\0';
        buffer[strcspn(buffer, "\r\n")] = 0;
        if (strlen(buffer) == 0) continue;

        // Commands
        if (strncmp(buffer, "/quit", 5) == 0) {
            break;
        }
        else if (strncmp(buffer, "/list", 5) == 0) {
            char list_buf[BUFFER_SIZE * 2] = "=== Online Users ===\n";
            pthread_mutex_lock(&clients_mutex);
            for (int i = 0; i < client_count; i++) {
                if (clients[i].online) {
                    char line[128];
                    snprintf(line, sizeof(line), "- %s (%s:%d)\n",
                             clients[i].username, clients[i].ip, clients[i].port);
                    strcat(list_buf, line);
                }
            }
            pthread_mutex_unlock(&clients_mutex);
            strcat(list_buf, "====================\n");
            send(sock, list_buf, strlen(list_buf), 0);
        }
        else if (strncmp(buffer, "/msg ", 5) == 0) {
            char *rest = buffer + 5;
            char *to = strtok(rest, " ");
            char *msg = strtok(NULL, "");
            if (!to || !msg) {
                const char *err = "Usage: /msg <username> <message>\n";
                send(sock, err, strlen(err), 0);
                continue;
            }
            if (find_client_by_username(to) == -1) {
                char err[128];
                snprintf(err, sizeof(err), "ERROR: User '%s' not found or offline.\n", to);
                send(sock, err, strlen(err), 0);
            } else {
                send_private(username, to, msg);
                // Confirmation to sender
                char conf[256];
                snprintf(conf, sizeof(conf), "[You -> %s]: %s\n", to, msg);
                send(sock, conf, strlen(conf), 0);
            }
        }
        else {
            // Public broadcast
            char out[BUFFER_SIZE + 64];
            snprintf(out, sizeof(out), "[%s]: %s\n", username, buffer);
            broadcast(out, sock);
            log_message(username, "ALL", "broadcast", buffer);
        }
    }

    // Leave
    pthread_mutex_lock(&clients_mutex);
    clients[idx].online = 0;
    pthread_mutex_unlock(&clients_mutex);

    char leave_msg[128];
    snprintf(leave_msg, sizeof(leave_msg), "*** %s has left the chat ***\n", username);
    broadcast(leave_msg, sock);
    log_message("SERVER", "ALL", "leave", leave_msg);

    close(sock);
    return NULL;
}

void print_stats() {
    printf("\n===== SERVER STATISTICS =====\n");
    printf("Connected users     : ");
    int online = 0;
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < client_count; i++) if (clients[i].online) online++;
    pthread_mutex_unlock(&clients_mutex);
    printf("%d\n", online);
    printf("Messages processed  : %lld\n", messages_processed);
    printf("Broadcast messages  : %lld\n", broadcast_count);
    printf("Private messages    : %lld\n", private_count);
    printf("=============================\n");
}

void write_performance_and_graphs() {
    // Simple performance CSV (example values – replace with real measured data)
    // In a real experiment you would measure timestamps on client/server.
    FILE *fp = fopen(PERF_FILE, "w");
    if (fp) {
        fprintf(fp, "clients,broadcast_messages,private_messages,avg_delay_ms,throughput_msgs_per_sec\n");
        // Example rows – you should replace these with actual measurements
        // from your 2, 3, 4 client experiments
        fprintf(fp, "2,80,20,12.5,45.2\n");
        fprintf(fp, "3,120,30,18.3,62.1\n");
        fprintf(fp, "4,160,40,25.7,78.4\n");
        fclose(fp);
        printf("Wrote %s\n", PERF_FILE);
    }

    // Generate graphs using gnuplot if available
    system("mkdir -p graphs");

    // clients vs delay
    FILE *gp = fopen("graphs/plot_delay.gp", "w");
    if (gp) {
        fprintf(gp,
            "set terminal png size 800,600\n"
            "set output 'graphs/clients_vs_delay.png'\n"
            "set title 'Number of Clients vs Average Delivery Time'\n"
            "set xlabel 'Number of Clients'\n"
            "set ylabel 'Avg Delay (ms)'\n"
            "set grid\n"
            "plot '%s' using 1:4 with linespoints title 'Avg Delay'\n", PERF_FILE);
        fclose(gp);
        system("gnuplot graphs/plot_delay.gp 2>/dev/null");
    }

    // clients vs throughput
    gp = fopen("graphs/plot_throughput.gp", "w");
    if (gp) {
        fprintf(gp,
            "set terminal png size 800,600\n"
            "set output 'graphs/clients_vs_throughput.png'\n"
            "set title 'Number of Clients vs Throughput'\n"
            "set xlabel 'Number of Clients'\n"
            "set ylabel 'Throughput (msgs/sec)'\n"
            "set grid\n"
            "plot '%s' using 1:5 with linespoints title 'Throughput'\n", PERF_FILE);
        fclose(gp);
        system("gnuplot graphs/plot_throughput.gp 2>/dev/null");
    }

    // message type distribution
    gp = fopen("graphs/plot_msgtype.gp", "w");
    if (gp) {
        fprintf(gp,
            "set terminal png size 800,600\n"
            "set output 'graphs/message_type_distribution.png'\n"
            "set title 'Broadcast vs Private Messages'\n"
            "set style data histograms\n"
            "set style fill solid\n"
            "set xlabel 'Clients'\n"
            "set ylabel 'Count'\n"
            "plot '%s' using 2:xtic(1) title 'Broadcast', '' using 3 title 'Private'\n", PERF_FILE);
        fclose(gp);
        system("gnuplot graphs/plot_msgtype.gp 2>/dev/null");
    }

    printf("Graphs generated in graphs/ (if gnuplot is installed)\n");
}

void signal_handler(int sig) {
    running = 0;
    print_stats();
    write_performance_and_graphs();
    printf("Server shutting down...\n");
    exit(0);
}

int main() {
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // Create history file with header if not exists
    FILE *hf = fopen(HISTORY_FILE, "a");
    if (hf) {
        fseek(hf, 0, SEEK_END);
        if (ftell(hf) == 0) {
            fprintf(hf, "timestamp,sender,receiver,message_type,message\n");
        }
        fclose(hf);
    }

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        exit(1);
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(PORT);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        exit(1);
    }

    if (listen(server_fd, 10) < 0) {
        perror("listen");
        exit(1);
    }

    printf("Chat Server started on port %d\n", PORT);
    printf("Press Ctrl+C to stop and generate performance CSV + graphs\n");

    while (running) {
        struct sockaddr_in client_addr;
        socklen_t len = sizeof(client_addr);
        int client_sock = accept(server_fd, (struct sockaddr *)&client_addr, &len);
        if (client_sock < 0) {
            if (running) perror("accept");
            continue;
        }

        pthread_mutex_lock(&clients_mutex);
        if (client_count >= MAX_CLIENTS) {
            const char *full = "Server full. Try later.\n";
            send(client_sock, full, strlen(full), 0);
            close(client_sock);
            pthread_mutex_unlock(&clients_mutex);
            continue;
        }

        int idx = client_count++;
        clients[idx].sockfd = client_sock;
        inet_ntop(AF_INET, &client_addr.sin_addr, clients[idx].ip, INET_ADDRSTRLEN);
        clients[idx].port = ntohs(client_addr.sin_port);
        clients[idx].online = 0; // will be set after username
        clients[idx].username[0] = '\0';

        int *arg = malloc(sizeof(int));
        *arg = idx;
        pthread_create(&clients[idx].thread, NULL, handle_client, arg);
        pthread_detach(clients[idx].thread);
        pthread_mutex_unlock(&clients_mutex);

        printf("New connection from %s:%d\n", clients[idx].ip, clients[idx].port);
    }

    close(server_fd);
    return 0;
}