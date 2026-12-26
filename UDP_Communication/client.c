// client.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/time.h>

#define BUFFER_SIZE 1024
#define TOTAL_MESSAGES 10

double get_timeout_from_roll(const char *roll) {
    int len = strlen(roll);
    int last_digit = roll[len - 1] - '0';

    if (last_digit == 0 || last_digit == 1) return 0.5;
    if (last_digit == 2 || last_digit == 3) return 0.7;
    if (last_digit == 4 || last_digit == 5) return 1.0;
    if (last_digit == 6 || last_digit == 7) return 1.2;
    return 1.5;
}

void initialize_csv(const char *csv_file) {
    FILE *fp = fopen(csv_file, "r");
    if (fp == NULL) {
        fp = fopen(csv_file, "w");
        if (fp == NULL) {
            perror("Could not create CSV file");
            exit(EXIT_FAILURE);
        }
        fprintf(fp, "roll_no,name,loss_percent,timeout,total_messages,total_packets_sent,total_retransmissions,transfer_time_seconds,status\n");
    }
    if (fp) fclose(fp);
}

void append_csv_row(const char *csv_file,
                    const char *roll_no,
                    const char *name,
                    int loss_percent,
                    double timeout,
                    int total_messages,
                    int total_packets_sent,
                    int total_retransmissions,
                    double transfer_time_seconds,
                    const char *status) {
    FILE *fp = fopen(csv_file, "a");
    if (fp == NULL) {
        perror("Could not open CSV file for appending");
        exit(EXIT_FAILURE);
    }

    fprintf(fp, "%s,%s,%d,%.1f,%d,%d,%d,%.4f,%s\n",
            roll_no, name, loss_percent, timeout, total_messages,
            total_packets_sent, total_retransmissions,
            transfer_time_seconds, status);

    fclose(fp);
}

int main(int argc, char *argv[]) {
    if (argc < 5) {
        printf("Usage: %s <server_ip> <loss_percent> <roll_no> <name>\n", argv[0]);
        printf("Example: %s 10.0.0.1 0 22BCS104 Name\n", argv[0]);
        return 1;
    }

    char *server_ip = argv[1];
    int loss_percent = atoi(argv[2]);
    char *roll_no = argv[3];
    char *name = argv[4];

    const char *csv_file = "result_table.csv";
    int port = 5000;

    double timeout = get_timeout_from_roll(roll_no);

    int sockfd;
    struct sockaddr_in server_addr;
    socklen_t addr_len = sizeof(server_addr);

    char packet[BUFFER_SIZE];
    char ack[BUFFER_SIZE];

    int total_packets_sent = 0;
    int total_retransmissions = 0;

    struct timeval start, end;
    struct timeval tv;

    // Create UDP socket
    sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }

    // Set timeout for receiving ACK
    tv.tv_sec = (int)timeout;
    tv.tv_usec = (timeout - tv.tv_sec) * 1000000;
    setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    // Prepare server address
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);

    if (inet_pton(AF_INET, server_ip, &server_addr.sin_addr) <= 0) {
        perror("Invalid server IP");
        close(sockfd);
        exit(EXIT_FAILURE);
    }

    initialize_csv(csv_file);

    printf("==========================================\n");
    printf(" Reliable UDP Client Started\n");
    printf(" Server IP: %s\n", server_ip);
    printf(" Server Port: %d\n", port);
    printf(" Roll Number: %s\n", roll_no);
    printf(" Name: %s\n", name);
    printf(" Timeout selected automatically: %.1f seconds\n", timeout);
    printf(" Loss percentage: %d%%\n", loss_percent);
    printf("==========================================\n");

    gettimeofday(&start, NULL);

    for (int seq = 1; seq <= TOTAL_MESSAGES; seq++) {
        int ack_received = 0;

        while (!ack_received) {
            snprintf(packet, BUFFER_SIZE, "%d|Message %d from h2", seq, seq);

            sendto(sockfd, packet, strlen(packet), 0,
                   (struct sockaddr *)&server_addr, addr_len);

            total_packets_sent++;
            printf("[CLIENT] Sent packet -> %s\n", packet);

            memset(ack, 0, BUFFER_SIZE);
            int n = recvfrom(sockfd, ack, BUFFER_SIZE - 1, 0, NULL, NULL);

            if (n < 0) {
                // timeout or recv error
                printf("[CLIENT] Timeout for SEQ=%d. Retransmitting...\n\n", seq);
                total_retransmissions++;
                continue;
            }

            ack[n] = '\0';
            printf("[CLIENT] Received -> %s\n", ack);

            char expected_ack[BUFFER_SIZE];
            snprintf(expected_ack, BUFFER_SIZE, "ACK|%d", seq);

            if (strcmp(ack, expected_ack) == 0) {
                ack_received = 1;
                printf("[CLIENT] Correct ACK received for SEQ=%d\n\n", seq);
            } else {
                printf("[CLIENT] Incorrect ACK received. Expected %s, got %s\n",
                       expected_ack, ack);
                total_retransmissions++;
            }
        }
    }

    gettimeofday(&end, NULL);

    double transfer_time =
        (end.tv_sec - start.tv_sec) +
        (end.tv_usec - start.tv_usec) / 1000000.0;

    // Tell server to stop and print summary
    sendto(sockfd, "END", strlen("END"), 0,
           (struct sockaddr *)&server_addr, addr_len);

    printf("\n========== CLIENT FINAL OUTPUT ==========\n");
    printf("TOTAL_MESSAGES=%d\n", TOTAL_MESSAGES);
    printf("LOSS_PERCENT=%d\n", loss_percent);
    printf("TIMEOUT=%.1f\n", timeout);
    printf("TOTAL_PACKETS_SENT=%d\n", total_packets_sent);
    printf("TOTAL_RETRANSMISSIONS=%d\n", total_retransmissions);
    printf("TRANSFER_TIME_SECONDS=%.4f\n", transfer_time);
    printf("STATUS=SUCCESS\n");
    printf("=========================================\n");

    append_csv_row(csv_file, roll_no, name, loss_percent, timeout,
                   TOTAL_MESSAGES, total_packets_sent, total_retransmissions,
                   transfer_time, "SUCCESS");

    close(sockfd);
    return 0;
}