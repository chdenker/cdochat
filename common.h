#ifndef COMMON_H
#define COMMON_H

#define MAXNAMELEN 15
#define MAXMSGLEN 200
#define MAXPORTLEN 6
#define BACKLOG 10  // how many pending connections queue will hold

#include <sys/socket.h>

typedef enum msg_type {
    SERVER_INFO,
    SERVER_MSG,
    SERVER_QUIT,
    SERVER_DENY,
    CLIENT_INFO,
    CLIENT_MSG,
    CLIENT_QUIT
} MessageType;

typedef struct user {
    int sockfd;
    char name[MAXNAMELEN];
} User;

typedef struct message {
    MessageType type;
    User target;
    char data[MAXMSGLEN];
} Message;

// Networking procedures

void * net_get_in_addr(struct sockaddr *sa);

int net_send_msg(int sockfd, Message *msg);
int net_recv_msg(int sockfd, Message *msg);

#endif