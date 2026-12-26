#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <time.h>

#define PORT 5000
#define BUFFER_SIZE 4096

void write_log(char *clientIP, char *mode, int msgid, int size)
{
    FILE *fp=fopen("server_log.txt","a");

    if(fp==NULL)
        return;

    time_t now=time(NULL);

    fprintf(fp,"%s,%s,%s,%d,%d,ACK_SENT\n",
            ctime(&now),
            clientIP,
            mode,
            msgid,
            size);

    fclose(fp);
}

int main()
{
    int server_fd,new_socket;

    struct sockaddr_in address;

    int addrlen=sizeof(address);

    char buffer[BUFFER_SIZE];

    server_fd=socket(AF_INET,SOCK_STREAM,0);

    if(server_fd<0)
    {
        perror("socket");
        exit(1);
    }

    int opt=1;

    setsockopt(server_fd,SOL_SOCKET,SO_REUSEADDR,&opt,sizeof(opt));

    address.sin_family=AF_INET;
    address.sin_addr.s_addr=INADDR_ANY;
    address.sin_port=htons(PORT);

    if(bind(server_fd,(struct sockaddr *)&address,sizeof(address))<0)
    {
        perror("bind");
        exit(1);
    }

    if(listen(server_fd,5)<0)
    {
        perror("listen");
        exit(1);
    }

    printf("=====================================\n");
    printf("TCP SERVER STARTED\n");
    printf("Listening on Port %d\n",PORT);
    printf("=====================================\n");

    while(1)
    {
        new_socket=accept(server_fd,
                          (struct sockaddr *)&address,
                          (socklen_t*)&addrlen);

        if(new_socket<0)
        {
            perror("accept");
            continue;
        }

        char clientIP[50];

        strcpy(clientIP,inet_ntoa(address.sin_addr));

        printf("\nClient Connected : %s\n",clientIP);

        while(1)
        {
            memset(buffer,0,sizeof(buffer));

            int bytes=recv(new_socket,
                           buffer,
                           sizeof(buffer),
                           0);

            if(bytes<=0)
            {
                printf("Client Disconnected\n");
                close(new_socket);
                break;
            }

            int msgid;
            int size;

            char data[2048];

            sscanf(buffer,"%d|%d|%[^\n]",
                   &msgid,
                   &size,
                   data);

            printf("-----------------------------------\n");
            printf("Message ID : %d\n",msgid);
            printf("Size       : %d Bytes\n",size);
            printf("-----------------------------------\n");

            char reply[100];

            sprintf(reply,
                    "ACK|%d|%d",
                    msgid,
                    size);

            send(new_socket,
                 reply,
                 strlen(reply),
                 0);

            write_log(clientIP,
                      "persistent/new_connection",
                      msgid,
                      size);
        }
    }

    close(server_fd);

    return 0;
}
