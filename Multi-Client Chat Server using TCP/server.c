#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>

#define PORT 5000
#define MAX_CLIENTS 10
#define BUFFER_SIZE 1024
#define NAME_LEN 32

typedef struct {
    int sockfd;
    char username[NAME_LEN];
    char ip[INET_ADDRSTRLEN];
    int active;
} Client;

Client clients[MAX_CLIENTS];
pthread_mutex_t clients_mutex = PTHREAD_MUTEX_INITIALIZER;
FILE *chat_log;
FILE *server_log;

void get_timestamp(char *buf, size_t len) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    strftime(buf, len, "%H:%M:%S", t);
}

void log_event(const char *event, const char *username, const char *ip) {
    char ts[16];
    get_timestamp(ts, sizeof(ts));
    fprintf(server_log, "%s,%s,%s,%s\n", ts, event, username, ip);
    fflush(server_log);
    printf("[%s] %s %s (%s)\n", ts, event, username, ip);
}

void log_chat(const char *username, const char *message) {
    char ts[16];
    get_timestamp(ts, sizeof(ts));
    fprintf(chat_log, "%s,%s,%s\n", ts, username, message);
    fflush(chat_log);
}

void broadcast(const char *message, int sender_fd) {
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && clients[i].sockfd != sender_fd) {
            send(clients[i].sockfd, message, strlen(message), 0);
        }
    }
    pthread_mutex_unlock(&clients_mutex);
}

void *handle_client(void *arg) {
    int sockfd = *(int *)arg;
    free(arg);

    char buffer[BUFFER_SIZE];
    char username[NAME_LEN] = {0};
    char client_ip[INET_ADDRSTRLEN];
    struct sockaddr_in addr;
    socklen_t addr_len = sizeof(addr);

    getpeername(sockfd, (struct sockaddr *)&addr, &addr_len);
    inet_ntop(AF_INET, &addr.sin_addr, client_ip, sizeof(client_ip));

    // Receive username
    int n = recv(sockfd, username, NAME_LEN - 1, 0);
    if (n <= 0) {
        close(sockfd);
        return NULL;
    }
    username[n] = '\0';
    // Remove trailing newline if present
    username[strcspn(username, "\r\n")] = 0;

    // Register client
    int idx = -1;
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active) {
            clients[i].sockfd = sockfd;
            strncpy(clients[i].username, username, NAME_LEN - 1);
            strncpy(clients[i].ip, client_ip, INET_ADDRSTRLEN - 1);
            clients[i].active = 1;
            idx = i;
            break;
        }
    }
    pthread_mutex_unlock(&clients_mutex);

    if (idx == -1) {
        send(sockfd, "Server full. Try later.\n", 24, 0);
        close(sockfd);
        return NULL;
    }

    log_event("CONNECTED", username, client_ip);

    char join_msg[BUFFER_SIZE];
    snprintf(join_msg, sizeof(join_msg), "[SERVER] %s has joined the chat\n", username);
    broadcast(join_msg, sockfd);

    // Main receive loop
    while ((n = recv(sockfd, buffer, BUFFER_SIZE - 1, 0)) > 0) {
        buffer[n] = '\0';
        buffer[strcspn(buffer, "\r\n")] = 0;   // strip newline

        if (strlen(buffer) == 0) continue;

        char out[BUFFER_SIZE + NAME_LEN + 10];
        snprintf(out, sizeof(out), "[%s] %s\n", username, buffer);

        log_chat(username, buffer);
        broadcast(out, sockfd);

        // Also echo back to sender (optional – many chats do this)
        send(sockfd, out, strlen(out), 0);
    }

    // Client disconnected
    pthread_mutex_lock(&clients_mutex);
    clients[idx].active = 0;
    pthread_mutex_unlock(&clients_mutex);

    log_event("DISCONNECTED", username, client_ip);

    char leave_msg[BUFFER_SIZE];
    snprintf(leave_msg, sizeof(leave_msg), "[SERVER] %s has left the chat\n", username);
    broadcast(leave_msg, sockfd);

    close(sockfd);
    return NULL;
}

int main() {
    int server_fd, *new_sock;
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_len = sizeof(client_addr);
    pthread_t tid;

    // Open logs
    server_log = fopen("server_log.txt", "a");
    chat_log   = fopen("chat_log.txt", "a");
    if (!server_log || !chat_log) {
        perror("Failed to open log files");
        exit(1);
    }

    // Initialize clients
    memset(clients, 0, sizeof(clients));

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        exit(1);
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(PORT);

    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind");
        exit(1);
    }

    if (listen(server_fd, 5) < 0) {
        perror("listen");
        exit(1);
    }

    printf("Chat Server started on port %d\n", PORT);
    printf("Waiting for clients...\n");

    while (1) {
        int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);
        if (client_fd < 0) {
            perror("accept");
            continue;
        }

        new_sock = malloc(sizeof(int));
        *new_sock = client_fd;

        if (pthread_create(&tid, NULL, handle_client, new_sock) != 0) {
            perror("pthread_create");
            free(new_sock);
            close(client_fd);
        }
        pthread_detach(tid);
    }

    fclose(server_log);
    fclose(chat_log);
    close(server_fd);
    return 0;
}
