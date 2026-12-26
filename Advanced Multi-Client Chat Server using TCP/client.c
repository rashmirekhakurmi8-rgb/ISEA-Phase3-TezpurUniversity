// client.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>

#define PORT 5000
#define BUFFER_SIZE 1024

int sockfd;
volatile int running = 1;

void *receive_thread(void *arg) {
    char buffer[BUFFER_SIZE];
    while (running) {
        int n = recv(sockfd, buffer, sizeof(buffer) - 1, 0);
        if (n <= 0) {
            printf("\nDisconnected from server.\n");
            running = 0;
            break;
        }
        buffer[n] = '\0';
        printf("%s", buffer);
        fflush(stdout);
    }
    return NULL;
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        printf("Usage: %s <server_ip>\n", argv[0]);
        printf("Example: %s 10.0.0.1\n", argv[0]);
        return 1;
    }

    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return 1;
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(PORT);
    if (inet_pton(AF_INET, argv[1], &serv_addr.sin_addr) <= 0) {
        perror("Invalid address");
        return 1;
    }

    if (connect(sockfd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("connect");
        return 1;
    }

    printf("Connected to server. Enter your username: ");
    char username[32];
    fgets(username, sizeof(username), stdin);
    username[strcspn(username, "\n")] = 0;
    send(sockfd, username, strlen(username), 0);

    pthread_t tid;
    pthread_create(&tid, NULL, receive_thread, NULL);
    pthread_detach(tid);

    char buffer[BUFFER_SIZE];
    printf("Commands: /list  /msg <user> <message>  /quit\n");
    while (running) {
        if (!fgets(buffer, sizeof(buffer), stdin)) break;
        buffer[strcspn(buffer, "\n")] = 0;
        if (strlen(buffer) == 0) continue;
        send(sockfd, buffer, strlen(buffer), 0);
        if (strcmp(buffer, "/quit") == 0) {
            running = 0;
            break;
        }
    }

    close(sockfd);
    return 0;
}