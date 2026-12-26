#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define PORT 5000
#define BUFFER_SIZE 1024
#define NAME_LEN 32

int sockfd;

void *receive_messages(void *arg) {
    char buffer[BUFFER_SIZE];
    int n;
    while ((n = recv(sockfd, buffer, BUFFER_SIZE - 1, 0)) > 0) {
        buffer[n] = '\0';
        printf("%s", buffer);
        fflush(stdout);
    }
    printf("\n[Disconnected from server]\n");
    exit(0);
    return NULL;
}

int main(int argc, char *argv[]) {
    struct sockaddr_in server_addr;
    char username[NAME_LEN];
    char buffer[BUFFER_SIZE];
    pthread_t recv_thread;

    // Default server IP (change if needed)
    char *server_ip = "10.0.0.1";   // h1 in Mininet single,4 topology
    if (argc > 1) server_ip = argv[1];

    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        exit(1);
    }

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(PORT);
    if (inet_pton(AF_INET, server_ip, &server_addr.sin_addr) <= 0) {
        perror("Invalid address");
        exit(1);
    }

    if (connect(sockfd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        exit(1);
    }

    printf("Enter Username: ");
    fgets(username, NAME_LEN, stdin);
    username[strcspn(username, "\r\n")] = 0;

    // Send username first
    send(sockfd, username, strlen(username), 0);

    // Start receive thread
    pthread_create(&recv_thread, NULL, receive_messages, NULL);
    pthread_detach(recv_thread);

    printf("Connected! Type messages (Ctrl+C to quit)\n");

    while (1) {
        fgets(buffer, BUFFER_SIZE, stdin);
        buffer[strcspn(buffer, "\r\n")] = 0;

        if (strlen(buffer) == 0) continue;

        if (send(sockfd, buffer, strlen(buffer), 0) < 0) {
            perror("send");
            break;
        }
    }

    close(sockfd);
    return 0;
}