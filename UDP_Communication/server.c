// server.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>

#define BUFFER_SIZE 1024
#define MAX_MESSAGES 10

int main(int argc, char *argv[]) {
    int sockfd;
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_len = sizeof(client_addr);

    char buffer[BUFFER_SIZE];
    char ack[BUFFER_SIZE];

    int port = 5000;

    // Optional port from command line
    if (argc >= 2) {
        port = atoi(argv[1]);
    }

    // Create UDP socket
    sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }

    // Prepare server address
    memset(&server_addr, 0, sizeof(server_addr));
    memset(&client_addr, 0, sizeof(client_addr));

    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(port);

    // Bind socket
    if (bind(sockfd, (const struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind failed");
        close(sockfd);
        exit(EXIT_FAILURE);
    }

    printf("==========================================\n");
    printf(" Reliable UDP Server Started\n");
    printf(" Listening on port %d\n", port);
    printf("==========================================\n");

    int received_sequences[MAX_MESSAGES + 1] = {0}; // index 1..10
    int total_unique_messages = 0;
    int total_duplicates = 0;

    while (1) {
        memset(buffer, 0, BUFFER_SIZE);

        int n = recvfrom(sockfd, buffer, BUFFER_SIZE - 1, 0,
                         (struct sockaddr *)&client_addr, &client_len);
        if (n < 0) {
            perror("recvfrom failed");
            continue;
        }

        buffer[n] = '\0';

        // Client sends END after finishing
        if (strcmp(buffer, "END") == 0) {
            printf("\n========== SERVER FINAL OUTPUT ==========\n");
            printf("TOTAL_UNIQUE_MESSAGES_RECEIVED=%d\n", total_unique_messages);
            printf("TOTAL_DUPLICATES_DETECTED=%d\n", total_duplicates);
            printf("STATUS=SUCCESS\n");
            printf("=========================================\n");
            break;
        }

        // Expected format: SEQ|MESSAGE
        char *sep = strchr(buffer, '|');
        if (sep == NULL) {
            printf("[SERVER] Invalid packet received: %s\n", buffer);
            continue;
        }

        *sep = '\0';  // split into seq and message
        int seq = atoi(buffer);
        char *message = sep + 1;

        if (seq < 1 || seq > MAX_MESSAGES) {
            printf("[SERVER] Invalid sequence number: %d\n", seq);
            continue;
        }

        if (received_sequences[seq]) {
            total_duplicates++;
            printf("[SERVER] Duplicate packet received -> SEQ=%d, MSG='%s'\n", seq, message);
        } else {
            received_sequences[seq] = 1;
            total_unique_messages++;
            printf("[SERVER] New packet received -> SEQ=%d, MSG='%s'\n", seq, message);
        }

        // Send ACK for every packet, including duplicates
        snprintf(ack, BUFFER_SIZE, "ACK|%d", seq);

        sendto(sockfd, ack, strlen(ack), 0,
               (struct sockaddr *)&client_addr, client_len);

        printf("[SERVER] Sent %s\n", ack);
    }

    close(sockfd);
    return 0;
}