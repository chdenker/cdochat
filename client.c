// PrimitiveChat client code
#include "common.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

int setup_connecting_socket(char *host, char *port)
{
    int sockfd;
    struct addrinfo hints, *servinfo;

    memset(&hints, 0, sizeof hints);    // make sure struct is empty
    hints.ai_family = AF_UNSPEC;        // don't care IPv4 or IPv6
    hints.ai_socktype = SOCK_STREAM;    // TCP stream sockets

    int status;
    if ((status = getaddrinfo(host, port, &hints, &servinfo)) != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(status));
        return 1;
    }
 
    // loop through all the results and connect to the first we can
    struct addrinfo *p;
    for (p = servinfo; p != NULL; p = p->ai_next) {
        if ((sockfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol)) == -1) {
            perror("client: socket");
            continue;
        }

        if (connect(sockfd, p->ai_addr, p->ai_addrlen) == -1) {
            close(sockfd);
            perror("client: connect");
            continue;
        }

        break;
    }

    if (p == NULL) {
        fprintf(stderr, "client: failed to connect\n");
        return 2;
    }

    char s[INET6_ADDRSTRLEN];
    inet_ntop(p->ai_family, net_get_in_addr((struct sockaddr *) p->ai_addr), s, sizeof s);
    printf("client: connecting to %s\n", s);

    freeaddrinfo(servinfo); // all done with this structure

    return sockfd;
}

int main(int argc, char *argv[])
{
    if (argc != 3) {
        fprintf(stderr, "usage: client HOSTNAME PORT\n");
        exit(1);
    }
    int sockfd = setup_connecting_socket(argv[1], argv[2]);

    Message msg;
    net_recv_msg(sockfd, &msg);
    printf("main: Received message { %d, %s }\n", msg.type, msg.data);

    msg.type = CLIENT_INFO;
    memset(msg.data, 0, MAXMSGLEN);
    strcpy(msg.data, "ClientUser");
    net_send_msg(sockfd, &msg);

    net_recv_msg(sockfd, &msg); // User join message
    printf("%s\n", msg.data);

    while (1) {
        printf("Message: ");
        char buf[MAXMSGLEN];
        fgets(buf, MAXMSGLEN, stdin);
        buf[strcspn(buf, "\n")] = '\0';
        if (strcmp(buf, "/exit") == 0) {
            Message msg;
            memset(&msg, 0, sizeof msg);
            msg.type = CLIENT_QUIT;
            strcpy(msg.target.name, "ClientUser");
            strcpy(msg.data, buf);
            net_send_msg(sockfd, &msg);
            break;
        }

        Message msg;
        memset(&msg, 0, sizeof msg);
        msg.type = CLIENT_MSG;
        strcpy(msg.target.name, "ClientUser");
        strcpy(msg.data, buf);
        net_send_msg(sockfd, &msg);

        net_recv_msg(sockfd, &msg);
        printf("<%s> %s\n", msg.target.name, msg.data);
    }

    close(sockfd);

    return 0;
}