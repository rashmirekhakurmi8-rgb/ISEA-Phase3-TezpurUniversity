#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/types.h>

#define SERVER_IP "10.0.0.1"
#define PORT 5000
#define BUFFER_SIZE 4096
#define TOTAL_MESSAGES 10

int message_sizes[3]={128,512,1024};

char rollNo[]="YOUR_ROLLNO";
char studentName[]="YOUR_NAME";

double response_time[TOTAL_MESSAGES];

double time_difference(struct timeval start,struct timeval end);

void createDirectories();

void createCSVFiles();

void saveMessageLog(char mode[],
                    int size,
                    int msg,
                    double response);

void saveResultTable(char mode[],
                     int size,
                     double avg,
                     double throughput);

void create_message(char *buffer,
                    int id,
                    int size);

int connect_server();

void persistent_mode();

void new_connection_mode();

void generateGraphs();

double time_difference(struct timeval start, struct timeval end)
{
    double seconds;

    seconds = (double)(end.tv_sec - start.tv_sec);

    seconds += (double)(end.tv_usec - start.tv_usec) / 1000000.0;

    return seconds;
}
void createDirectories()
{
    mkdir("graphs",0777);
    mkdir("screenshots",0777);
}
void createCSVFiles()
{
    FILE *fp;

    /* Create message_response_log.csv */

    fp = fopen("message_response_log.csv", "w");

    if(fp == NULL)
    {
        printf("Cannot create message_response_log.csv\n");
        exit(1);
    }

    fprintf(fp,
    "roll_no,name,mode,message_size_bytes,message_number,response_time_seconds\n");

    fclose(fp);

    /* Create result_table.csv */

    fp = fopen("result_table.csv", "w");

    if(fp == NULL)
    {
        printf("Cannot create result_table.csv\n");
        exit(1);
    }

    fprintf(fp,
    "roll_no,name,mode,bandwidth_mbps,delay_ms,message_size_bytes,total_messages,average_response_time_seconds,throughput_bytes_per_second,status\n");

    fclose(fp);

    printf("CSV files created successfully.\n");
}
void saveMessageLog(char mode[],
                    int messageSize,
                    int messageNumber,
                    double responseTime)
{
    FILE *fp;

    fp = fopen("message_response_log.csv","a");

    if(fp == NULL)
    {
        printf("Cannot open message_response_log.csv\n");
        return;
    }

    fprintf(fp,
            "%s,%s,%s,%d,%d,%.6lf\n",
            rollNo,
            studentName,
            mode,
            messageSize,
            messageNumber,
            responseTime);

    fclose(fp);
}
void saveResultTable(char mode[],
                     int messageSize,
                     double averageResponseTime,
                     double throughput)
{
    FILE *fp;

    fp = fopen("result_table.csv", "a");

    if(fp == NULL)
    {
        printf("Cannot open result_table.csv\n");
        return;
    }

    fprintf(fp,
            "%s,%s,%s,%d,%d,%d,%d,%.6lf,%.2lf,%s\n",
            rollNo,
            studentName,
            mode,
            5,                  // Bandwidth (Mbps)
            50,                 // Delay (ms)
            messageSize,
            TOTAL_MESSAGES,
            averageResponseTime,
            throughput,
            "SUCCESS");

    fclose(fp);
}
void create_message(char *buffer,
                    int messageID,
                    int messageSize)
{
    int i;
    char data[2048];

    /* Fill payload with alphabet characters */

    for(i = 0; i < messageSize; i++)
    {
        data[i] = 'A' + (i % 26);
    }

    data[messageSize] = '\0';

    /* Create final message */

    sprintf(buffer,
            "%d|%d|%s",
            messageID,
            messageSize,
            data);
}

int connect_server()
{
    int sockfd;

    struct sockaddr_in serverAddr;

    /* Create TCP socket */

    sockfd = socket(AF_INET, SOCK_STREAM, 0);

    if(sockfd < 0)
    {
        perror("Socket Creation Failed");
        exit(EXIT_FAILURE);
    }

    /* Clear structure */

    memset(&serverAddr, 0, sizeof(serverAddr));

    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(PORT);

    /* Convert IP address */

    if(inet_pton(AF_INET, SERVER_IP, &serverAddr.sin_addr) <= 0)
    {
        perror("Invalid Server Address");
        close(sockfd);
        exit(EXIT_FAILURE);
    }

    /* Connect to server */

    if(connect(sockfd,
               (struct sockaddr *)&serverAddr,
               sizeof(serverAddr)) < 0)
    {
        perror("Connection Failed");
        close(sockfd);
        exit(EXIT_FAILURE);
    }

    printf("Connected to Server %s:%d\n",
           SERVER_IP,
           PORT);

    return sockfd;
}
void persistent_mode()
{
    int sockfd;
    int s, i;
    int bytesReceived;

    char sendBuffer[BUFFER_SIZE];
    char recvBuffer[BUFFER_SIZE];

    struct timeval start, end;

    double totalTime;
    double averageTime;
    double throughput;

    printf("\n====================================\n");
    printf("Persistent Connection Mode\n");
    printf("====================================\n");

    /* Create only ONE TCP connection */

    sockfd = connect_server();

    /* Loop for 128,512,1024 bytes */

    for(s = 0; s < 3; s++)
    {
        totalTime = 0.0;

        printf("\nMessage Size : %d Bytes\n",
                message_sizes[s]);

        printf("-------------------------------------\n");

        /* Send 10 messages */

        for(i = 1; i <= TOTAL_MESSAGES; i++)
        {
            memset(sendBuffer,0,sizeof(sendBuffer));
            memset(recvBuffer,0,sizeof(recvBuffer));

            create_message(sendBuffer,
                           i,
                           message_sizes[s]);

            gettimeofday(&start,NULL);

            send(sockfd,
                 sendBuffer,
                 strlen(sendBuffer),
                 0);

            bytesReceived =
            recv(sockfd,
                 recvBuffer,
                 BUFFER_SIZE,
                 0);

            gettimeofday(&end,NULL);

            if(bytesReceived <= 0)
            {
                printf("Server Closed Connection\n");
                close(sockfd);
                return;
            }

            response_time[i-1] =
            time_difference(start,end);

            totalTime += response_time[i-1];

            printf("Message %2d",
                   i);

            printf("  Response = %.6lf sec\n",
                   response_time[i-1]);

            saveMessageLog("persistent",
                           message_sizes[s],
                           i,
                           response_time[i-1]);
        }

        averageTime =
        totalTime / TOTAL_MESSAGES;

        throughput =
        (message_sizes[s] * TOTAL_MESSAGES) /
        totalTime;

        printf("-------------------------------------\n");

        printf("Average Response : %.6lf sec\n",
                averageTime);

        printf("Throughput       : %.2lf Bytes/sec\n",
                throughput);

        saveResultTable("persistent",
                        message_sizes[s],
                        averageTime,
                        throughput);
    }

    close(sockfd);

    printf("\nPersistent Mode Completed.\n");
}

void new_connection_mode()
{
    int sockfd;
    int s, i;
    int bytesReceived;

    char sendBuffer[BUFFER_SIZE];
    char recvBuffer[BUFFER_SIZE];

    struct timeval start, end;

    double totalTime;
    double averageTime;
    double throughput;

    printf("\n====================================\n");
    printf("New Connection Mode\n");
    printf("====================================\n");

    /* Loop through message sizes */

    for(s = 0; s < 3; s++)
    {
        totalTime = 0.0;

        printf("\nMessage Size : %d Bytes\n",
               message_sizes[s]);

        printf("------------------------------------\n");

        /* Send 10 messages */

        for(i = 1; i <= TOTAL_MESSAGES; i++)
        {
            /* Create NEW connection */

            sockfd = connect_server();

            memset(sendBuffer, 0, sizeof(sendBuffer));
            memset(recvBuffer, 0, sizeof(recvBuffer));

            create_message(sendBuffer,
                           i,
                           message_sizes[s]);

            gettimeofday(&start, NULL);

            send(sockfd,
                 sendBuffer,
                 strlen(sendBuffer),
                 0);

            bytesReceived = recv(sockfd,
                                 recvBuffer,
                                 BUFFER_SIZE,
                                 0);

            gettimeofday(&end, NULL);

            if(bytesReceived <= 0)
            {
                printf("Connection Lost\n");
                close(sockfd);
                continue;
            }

            response_time[i-1] =
                time_difference(start, end);

            totalTime += response_time[i-1];

            printf("Message %2d  Response = %.6lf sec\n",
                   i,
                   response_time[i-1]);

            saveMessageLog("new_connection",
                           message_sizes[s],
                           i,
                           response_time[i-1]);

            /* Close connection after every message */

            close(sockfd);
        }

        averageTime = totalTime / TOTAL_MESSAGES;

        throughput =
            (message_sizes[s] * TOTAL_MESSAGES) /
            totalTime;

        printf("------------------------------------\n");

        printf("Average Response : %.6lf sec\n",
               averageTime);

        printf("Throughput       : %.2lf Bytes/sec\n",
               throughput);

        saveResultTable("new_connection",
                        message_sizes[s],
                        averageTime,
                        throughput);
    }

    printf("\nNew Connection Mode Completed.\n");
}

void generateGraphs()
{
    FILE *gp;

    gp = fopen("graph_script.gp","w");

    if(gp == NULL)
    {
        printf("Cannot create graph script.\n");
        return;
    }

    /* Common Settings */

    fprintf(gp,"set terminal png size 900,600\n");
    fprintf(gp,"set datafile separator ','\n");
    fprintf(gp,"set grid\n");
    fprintf(gp,"set key outside\n");

    /* ================= GRAPH 1 ================= */

    fprintf(gp,"\n");
    fprintf(gp,"set output 'graphs/mode_vs_response_time.png'\n");
    fprintf(gp,"set title 'Mode vs Average Response Time'\n");
    fprintf(gp,"set xlabel 'Message Size (Bytes)'\n");
    fprintf(gp,"set ylabel 'Average Response Time (Seconds)'\n");

    fprintf(gp,
    "plot 'result_table.csv' using 6:8 every ::1::3 with linespoints lw 2 title 'Persistent',\\\n");

    fprintf(gp,
    "'result_table.csv' using 6:8 every ::4::6 with linespoints lw 2 title 'New Connection'\n");


    /* ================= GRAPH 2 ================= */

    fprintf(gp,"\n");
    fprintf(gp,"set output 'graphs/message_size_vs_throughput.png'\n");
    fprintf(gp,"set title 'Message Size vs Throughput'\n");
    fprintf(gp,"set xlabel 'Message Size (Bytes)'\n");
    fprintf(gp,"set ylabel 'Throughput (Bytes/sec)'\n");

    fprintf(gp,
    "plot 'result_table.csv' using 6:9 every ::1::3 with linespoints lw 2 title 'Persistent',\\\n");

    fprintf(gp,
    "'result_table.csv' using 6:9 every ::4::6 with linespoints lw 2 title 'New Connection'\n");


    /* ================= GRAPH 3 ================= */

    fprintf(gp,"\n");
    fprintf(gp,"set output 'graphs/message_response_time.png'\n");
    fprintf(gp,"set title 'Response Time for Every Message'\n");
    fprintf(gp,"set xlabel 'Message Number'\n");
    fprintf(gp,"set ylabel 'Response Time (Seconds)'\n");

    fprintf(gp,
    "plot 'message_response_log.csv' using 5:6 every ::1::30 with linespoints lw 2 title 'Persistent',\\\n");

    fprintf(gp,
    "'message_response_log.csv' using 5:6 every ::31::60 with linespoints lw 2 title 'New Connection'\n");

    fclose(gp);

    printf("\nGenerating Graphs...\n");

    system("gnuplot graph_script.gp");

    printf("Graphs Generated Successfully.\n");
}
int main(int argc, char *argv[])
{
    /* Check command line arguments */

    if(argc != 2)
    {
        printf("\nUsage:\n");
        printf("./client persistent\n");
        printf("./client new_connection\n");
        return 1;
    }

    /* Create required directories */

    createDirectories();

    /* Create CSV files with headers */

    createCSVFiles();

    printf("\n=========================================\n");
    printf("TCP CLIENT PERFORMANCE ANALYSIS\n");
    printf("=========================================\n");

    /* Run selected mode */

    if(strcmp(argv[1], "persistent") == 0)
    {
        persistent_mode();
    }
    else if(strcmp(argv[1], "new_connection") == 0)
    {
        new_connection_mode();
    }
    else
    {
        printf("Invalid Mode!\n");
        printf("Use:\n");
        printf("./client persistent\n");
        printf("./client new_connection\n");
        return 1;
    }

    /* Generate graphs automatically */

    generateGraphs();

    printf("\n=========================================\n");
    printf("Experiment Completed Successfully\n");
    printf("=========================================\n");

    printf("Generated Files:\n");
    printf("1. message_response_log.csv\n");
    printf("2. result_table.csv\n");
    printf("3. graphs/mode_vs_response_time.png\n");
    printf("4. graphs/message_size_vs_throughput.png\n");
    printf("5. graphs/message_response_time.png\n");

    return 0;
}
