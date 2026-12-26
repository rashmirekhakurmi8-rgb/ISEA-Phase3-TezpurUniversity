#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define PORT 5000
#define MAX_CLIENTS 20
#define BUF_SIZE 1024

typedef struct {
    int sock;
    char username[32];
    int active;
} Client;

Client clients[MAX_CLIENTS];
pthread_mutex_t clients_mutex = PTHREAD_MUTEX_INITIALIZER;

void broadcast(const char *msg, int exclude_sock) {
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && clients[i].sock != exclude_sock) {
            send(clients[i].sock, msg, strlen(msg), 0);
        }
    }
    pthread_mutex_unlock(&clients_mutex);
}

void send_private(const char *target, const char *msg) {
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && strcmp(clients[i].username, target) == 0) {
            send(clients[i].sock, msg, strlen(msg), 0);
            break;
        }
    }
    pthread_mutex_unlock(&clients_mutex);
}

void update_userlist() {
    char list[BUF_SIZE] = "USERLIST:";
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active) {
            size_t remaining = sizeof(list) - strlen(list) - 1;
            if (remaining > strlen(clients[i].username) + 1) {
                strcat(list, clients[i].username);
                strcat(list, ",");
            }
        }
    }
    pthread_mutex_unlock(&clients_mutex);
    strcat(list, "\n");
    broadcast(list, -1);
}

void *handle_client(void *arg) {
    int sock = *(int *)arg;
    free(arg);

    char buffer[BUF_SIZE];
    char username[32] = {0};
    int idx = -1;

    // Receive username
    int n = recv(sock, buffer, BUF_SIZE - 1, 0);
    if (n <= 0) {
        close(sock);
        return NULL;
    }
    buffer[n] = '\0';

    if (strncmp(buffer, "LOGIN:", 6) != 0) {
        send(sock, "ERROR:Invalid login\n", 20, 0);
        close(sock);
        return NULL;
    }

    sscanf(buffer + 6, "%31s", username);

    if (strlen(username) == 0) {
        send(sock, "ERROR:Username cannot be empty\n", 31, 0);
        close(sock);
        return NULL;
    }

    // Register client
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active) {
            clients[i].sock = sock;
            strncpy(clients[i].username, username, sizeof(clients[i].username) - 1);
            clients[i].username[sizeof(clients[i].username) - 1] = '\0';
            clients[i].active = 1;
            idx = i;
            break;
        }
    }
    pthread_mutex_unlock(&clients_mutex);

    if (idx == -1) {
        send(sock, "ERROR:Server full\n", 18, 0);
        close(sock);
        return NULL;
    }

    send(sock, "OK:Connected\n", 13, 0);
    printf("%s connected\n", username);

    // Join notification
    char join_msg[BUF_SIZE];
    snprintf(join_msg, sizeof(join_msg), "SYSTEM:%s has joined\n", username);
    broadcast(join_msg, sock);
    update_userlist();

    // Main receive loop
    while ((n = recv(sock, buffer, BUF_SIZE - 1, 0)) > 0) {
        buffer[n] = '\0';

        // Remove trailing newline if present
        size_t len = strlen(buffer);
        if (len > 0 && buffer[len - 1] == '\n') {
            buffer[len - 1] = '\0';
        }

        if (strncmp(buffer, "PRIVATE:", 8) == 0) {
            char target[32] = {0};
            char msg[BUF_SIZE] = {0};

            if (sscanf(buffer + 8, "%31[^:]:%1023[^\n]", target, msg) == 2) {
                char priv[BUF_SIZE + 64];
                snprintf(priv, sizeof(priv), "PRIVATE:%s:%s\n", username, msg);
                send_private(target, priv);
                send(sock, priv, strlen(priv), 0); // echo to sender
            }
        } else {
            // Broadcast message
            char out[BUF_SIZE + 64];
            snprintf(out, sizeof(out), "%s: %s\n", username, buffer);
            broadcast(out, -1);
        }
    }

    // Client disconnected
    pthread_mutex_lock(&clients_mutex);
    clients[idx].active = 0;
    pthread_mutex_unlock(&clients_mutex);

    char leave_msg[BUF_SIZE];
    snprintf(leave_msg, sizeof(leave_msg), "SYSTEM:%s has left\n", username);
    broadcast(leave_msg, -1);
    update_userlist();

    printf("%s disconnected\n", username);
    close(sock);
    return NULL;
}

int main() {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return 1;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(PORT);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return 1;
    }

    if (listen(server_fd, 10) < 0) {
        perror("listen");
        return 1;
    }

    printf("Chat server started on port %d\n", PORT);
    printf("Waiting for clients...\n");

    while (1) {
        struct sockaddr_in client_addr;
        socklen_t len = sizeof(client_addr);

        int *client_sock = malloc(sizeof(int));
        *client_sock = accept(server_fd, (struct sockaddr *)&client_addr, &len);

        if (*client_sock < 0) {
            free(client_sock);
            continue;
        }

        pthread_t tid;
        pthread_create(&tid, NULL, handle_client, client_sock);
        pthread_detach(tid);
    }

    close(server_fd);
    return 0;
}