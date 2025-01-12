#include "common.h"

#include <netinet/in.h>
#include <stdio.h>
#include <sys/socket.h>

void * net_get_in_addr(struct sockaddr *sa)
{
    if (sa->sa_family == AF_INET) {
        return &(((struct sockaddr_in *) sa)->sin_addr);
    }

    return &(((struct sockaddr_in6 *) sa)->sin6_addr);
}

int net_send_msg(int sockfd, Message *msg)
{
    if (send(sockfd, msg, sizeof *msg, 0) == -1) {
        perror("send");
        return -1;
    }
    return 0;
}

int net_recv_msg(int sockfd, Message *msg)
{
    int numbytes = recv(sockfd, msg, sizeof *msg, 0);
    if (numbytes == -1) {
        perror("recv");
        return -1;
    } else if (numbytes == 0) {
        printf("net_recv_msg: connection has been closed\n");
        return 0;
    }
    return numbytes;
}