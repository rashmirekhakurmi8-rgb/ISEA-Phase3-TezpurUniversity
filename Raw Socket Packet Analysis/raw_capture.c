#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#include <arpa/inet.h>
#include <sys/socket.h>

#include <netinet/ip.h>
#include <netinet/tcp.h>
#include <netinet/udp.h>
#include <netinet/ip_icmp.h>

#define BUFFER_SIZE 65536
#define MAX_PACKETS 20

char studentName[100];
char rollNumber[30];
char protocolName[20];

int protocolNumber;
/* Packet Statistics */

int minPacketSize = 999999;
int maxPacketSize = 0;

int totalPacketSize = 0;
int totalTTL = 0;

int tcpCount = 0;
int udpCount = 0;
int icmpCount = 0;
FILE *txtFile;
FILE *csvFile;

int main()
{
    int sock_raw;

    unsigned char *buffer;

    struct sockaddr saddr;

    socklen_t saddr_size;

    int packet_count = 0;

    buffer = (unsigned char *)malloc(BUFFER_SIZE);

    saddr_size = sizeof(saddr);

    if(buffer == NULL)
    {
        printf("Memory Allocation Failed\n");
        return 1;
    }

    txtFile = fopen("program_output.txt", "w");

    if(txtFile == NULL)
    {
        printf("Unable to create program_output.txt\n");
        free(buffer);
        return 1;
    }

    csvFile = fopen("packet_data.csv", "w");

    if(csvFile == NULL)
    {
        printf("Unable to create packet_data.csv\n");
        fclose(txtFile);
        free(buffer);
        return 1;
    }
    fprintf(csvFile,
    "PacketNo,SourceIP,DestinationIP,Protocol,ProtocolNo,TTL,PacketSize,SourcePort,DestinationPort\n");
    
    printf("=========================================\n");
    printf("      RAW SOCKET PACKET ANALYZER\n");
    printf("=========================================\n");

    printf("Enter Student Name : ");
    fgets(studentName, sizeof(studentName), stdin);

    /* Remove newline character */
    studentName[strcspn(studentName, "\n")] = '\0';

    printf("Enter Roll Number : ");
    scanf("%s", rollNumber);
    int length = strlen(rollNumber);

    char lastChar = rollNumber[length - 1];

    int lastDigit = lastChar - '0';
    
    if(lastDigit >= 0 && lastDigit <= 3)
    {
        strcpy(protocolName, "ICMP");
        protocolNumber = IPPROTO_ICMP;
    }
    else if(lastDigit >= 4 && lastDigit <= 6)
    {
        strcpy(protocolName, "UDP");
        protocolNumber = IPPROTO_UDP;
    }
    else
    {
        strcpy(protocolName, "TCP");
        protocolNumber = IPPROTO_TCP;
    }
    
    printf("\n");
    printf("=========================================\n");

    printf("STUDENT NAME      : %s\n", studentName);

    printf("ROLL NO           : %s\n", rollNumber);

    printf("ASSIGNED PROTOCOL : %s\n", protocolName);

    printf("=========================================\n");
    
    fprintf(txtFile,
    "=========================================\n");

    fprintf(txtFile,
    "RAW SOCKET PACKET ANALYZER\n");

    fprintf(txtFile,
    "=========================================\n");

    fprintf(txtFile,
    "Student Name : %s\n", studentName);

    fprintf(txtFile,
    "Roll Number : %s\n", rollNumber);

    fprintf(txtFile,
    "Protocol : %s\n\n", protocolName);
  
    printf("\n");
    printf("Generate %s traffic from another terminal.\n", protocolName);
    printf("Examples:\n");

    if(protocolNumber == IPPROTO_ICMP)
    {
        printf("  ping 8.8.8.8\n");
    }
    else if(protocolNumber == IPPROTO_UDP)
    {
        printf("  nc -u localhost 5000\n");
    }
    else
    {
        printf("  curl https://example.com\n");
        printf("  or\n");
        printf("  nc -v localhost 5000\n");
    }
    
    printf("\nPress ENTER to start packet capture...");
    getchar();   /* consume newline left by scanf */
    getchar();   /* wait for user */

    printf("\nPacket Capture Started...\n\n");
    /* Create Raw Socket */

    sock_raw = socket(AF_INET, SOCK_RAW, protocolNumber);
    if(sock_raw < 0)
    {
        perror("Socket Creation Failed");

        free(buffer);

        return 1;
    }
    printf("=========================================\n");

    printf("Raw Socket Created Successfully\n");

    printf("Capturing %s Packets...\n", protocolName);

    printf("Maximum Packets : %d\n", MAX_PACKETS);

    printf("=========================================\n\n");
    while(packet_count < MAX_PACKETS)
    {
        int data_size;

        data_size = recvfrom(
                        sock_raw,
                        buffer,
                        BUFFER_SIZE,
                        0,
                        &saddr,
                        &saddr_size);

        if(data_size < 0)
        {
            perror("Receive Failed");
            break;
        }

        packet_count++;

        struct iphdr *iph;

        iph = (struct iphdr *)buffer;

        struct sockaddr_in src;
        struct sockaddr_in dst;
        int srcPort = 0;
        int dstPort = 0;

        memset(&src,0,sizeof(src));
        memset(&dst,0,sizeof(dst));

        src.sin_addr.s_addr = iph->saddr;
        dst.sin_addr.s_addr = iph->daddr;

        printf("\n=====================================\n");

        printf("PACKET_NO=%d\n", packet_count);

        printf("SRC_IP=%s\n", inet_ntoa(src.sin_addr));

        printf("DST_IP=%s\n", inet_ntoa(dst.sin_addr));

        printf("PROTOCOL=%s\n", protocolName);

        printf("PROTOCOL_NO=%d\n", iph->protocol);

        printf("TTL=%d\n", iph->ttl);

        printf("PACKET_SIZE=%d Bytes\n", data_size);
        
        fprintf(txtFile,
        "=====================================\n");
        /* Packet Size Statistics */

        totalPacketSize += data_size;

        if(data_size < minPacketSize)
            minPacketSize = data_size;

        if(data_size > maxPacketSize)
            maxPacketSize = data_size;

        /* TTL Statistics */

        totalTTL += iph->ttl;
        fprintf(txtFile,
        "PACKET_NO=%d\n", packet_count);

        fprintf(txtFile,
        "SRC_IP=%s\n", inet_ntoa(src.sin_addr));

        fprintf(txtFile,
        "DST_IP=%s\n", inet_ntoa(dst.sin_addr));

        fprintf(txtFile,
        "PROTOCOL=%s\n", protocolName);

        fprintf(txtFile,
        "PROTOCOL_NO=%d\n", iph->protocol);

        fprintf(txtFile,
        "TTL=%d\n", iph->ttl);

        fprintf(txtFile,
        "PACKET_SIZE=%d Bytes\n",
        data_size);
        
        /* ================= ICMP ================= */

        if(protocolNumber == IPPROTO_ICMP)
        {
            icmpCount++;
            struct icmphdr *icmp;

            icmp = (struct icmphdr *)
                   (buffer + (iph->ihl * 4));

            printf("ICMP_TYPE=%d\n", icmp->type);

            printf("ICMP_CODE=%d\n", icmp->code);
            fprintf(txtFile,
            "ICMP_TYPE=%d\n",
            icmp->type);

            fprintf(txtFile,
            "ICMP_CODE=%d\n",
            icmp->code);
        }
        /* ================= UDP ================= */

        else if(protocolNumber == IPPROTO_UDP)
        {
            udpCount++;
            struct udphdr *udp;

            udp = (struct udphdr *)
                  (buffer + (iph->ihl * 4));

            printf("SRC_PORT=%d\n",
                    ntohs(udp->source));

            printf("DST_PORT=%d\n",
                    ntohs(udp->dest));
            srcPort = ntohs(udp->source);
            dstPort = ntohs(udp->dest);
            fprintf(txtFile,
            "SRC_PORT=%d\n",
            ntohs(udp->source));

            fprintf(txtFile,
            "DST_PORT=%d\n",
            ntohs(udp->dest));
        }
        /* ================= TCP ================= */

        else if(protocolNumber == IPPROTO_TCP)
        {
            tcpCount++;
            struct tcphdr *tcp;

            tcp = (struct tcphdr *)
                  (buffer + (iph->ihl * 4));

            fprintf(txtFile,
            "SRC_PORT=%d\n",
            ntohs(tcp->source));

            fprintf(txtFile,
            "DST_PORT=%d\n",
            ntohs(tcp->dest));
            srcPort = ntohs(tcp->source);
            dstPort = ntohs(tcp->dest);

            fprintf(txtFile,
            "TCP_FLAGS=");

            if(tcp->syn)
                fprintf(txtFile,"SYN ");

            if(tcp->ack)
                fprintf(txtFile,"ACK ");

            if(tcp->fin)
                fprintf(txtFile,"FIN ");

            if(tcp->rst)
                fprintf(txtFile,"RST ");

            if(tcp->psh)
                fprintf(txtFile,"PSH ");

            if(tcp->urg)
                fprintf(txtFile,"URG ");

            fprintf(txtFile,"\n");
        }
        char srcIP[INET_ADDRSTRLEN];
        char dstIP[INET_ADDRSTRLEN];

        inet_ntop(AF_INET,&src.sin_addr,srcIP,sizeof(srcIP));
        inet_ntop(AF_INET,&dst.sin_addr,dstIP,sizeof(dstIP));

        fprintf(csvFile,
        "%d,%s,%s,%s,%d,%d,%d,%d,%d\n",
        packet_count,
        srcIP,
        dstIP,
        protocolName,
        iph->protocol,
        iph->ttl,
        data_size,
        srcPort,
        dstPort);
      
        
        printf("----------------------------------------\n");
    }
    system("mkdir -p graph");
    double averagePacketSize = 0;
        double averageTTL = 0;

        if(packet_count > 0)
        {
            averagePacketSize =
                (double)totalPacketSize / packet_count;

            averageTTL =
                (double)totalTTL / packet_count;
        }
    fprintf(txtFile,
    "\n=========================================\n");
    

    fprintf(txtFile,
    "Packet Capture Completed\n");

    fprintf(txtFile,
    "=========================================\n");

    fprintf(txtFile,
    "Student Name : %s\n",
    studentName);

    fprintf(txtFile,
    "Roll Number : %s\n",
    rollNumber);

    fprintf(txtFile,
    "Protocol : %s\n",
    protocolName);

    fprintf(txtFile,
    "Packets Captured : %d\n",
    packet_count);
    
    printf("\n");

    fprintf(txtFile,
    "\nMinimum Packet Size : %d Bytes\n",
    minPacketSize);

    fprintf(txtFile,
    "Maximum Packet Size : %d Bytes\n",
    maxPacketSize);

    fprintf(txtFile,
    "Average Packet Size : %.2f Bytes\n",
    averagePacketSize);

    fprintf(txtFile,
    "Average TTL : %.2f\n",
    averageTTL);

    fprintf(txtFile,
    "\nTCP Packets : %d\n",
    tcpCount);

    fprintf(txtFile,
    "UDP Packets : %d\n",
    udpCount);

    fprintf(txtFile,
    "ICMP Packets : %d\n",
    icmpCount);
    FILE *protocolFile;

    protocolFile = fopen("graph/protocol.dat","w");

    fprintf(protocolFile,"TCP %d\n",tcpCount);
    fprintf(protocolFile,"UDP %d\n",udpCount);
    fprintf(protocolFile,"ICMP %d\n",icmpCount);

    fclose(protocolFile);
    FILE *gp;

    gp = fopen("graph/packet_size.gnu","w");

    fprintf(gp,"set terminal png size 900,600\n");
    fprintf(gp,"set output 'graph/packet_size.png'\n");
    fprintf(gp,"set title 'Packet Size Analysis'\n");
    fprintf(gp,"set xlabel 'Packet Number'\n");
    fprintf(gp,"set ylabel 'Packet Size (Bytes)'\n");
    fprintf(gp,"set grid\n");
    fprintf(gp,"set datafile separator ','\n");
    fprintf(gp,"plot 'packet_data.csv' using 1:7 with linespoints linewidth 2 title 'Packet Size'\n");

    fclose(gp);
    gp = fopen("graph/ttl.gnu","w");

    fprintf(gp,"set terminal png size 900,600\n");
    fprintf(gp,"set output 'graph/ttl.png'\n");
    fprintf(gp,"set title 'TTL Analysis'\n");
    fprintf(gp,"set xlabel 'Packet Number'\n");
    fprintf(gp,"set ylabel 'TTL'\n");
    fprintf(gp,"set grid\n");
    fprintf(gp,"set datafile separator ','\n");
    fprintf(gp,"plot 'packet_data.csv' using 1:6 with linespoints linewidth 2 title 'TTL'\n");

    fclose(gp);
    fclose(csvFile);
    system("gnuplot graph/ttl.gnu");
    gp = fopen("graph/protocol.gnu","w");

    fprintf(gp,"set terminal png size 900,600\n");
    fprintf(gp,"set output 'graph/protocol_distribution.png'\n");

    fprintf(gp,"set title 'Protocol Distribution'\n");

    fprintf(gp,"set style data histograms\n");

    fprintf(gp,"set style fill solid\n");

    fprintf(gp,"set xlabel 'Protocol'\n");

    fprintf(gp,"set ylabel 'Packets'\n");

    fprintf(gp,"plot 'graph/protocol.dat' using 2:xtic(1) title 'Packets'\n");

    fclose(gp);
    system("gnuplot graph/packet_size.gnu");

    system("gnuplot graph/protocol.gnu");
    printf("\n");
    printf("Graphs Generated Successfully\n");
    printf("Location : graph/\n");

    fprintf(txtFile,
    "\nGraphs Generated Successfully\n");
    if(txtFile)
        fclose(txtFile);


    close(sock_raw);

    free(buffer);
    return 0;
}
