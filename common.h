#ifndef COMMON_H
#define COMMON_H

#define MAXNAMELEN  15
#define NAMESIZE    (MAXNAMELEN + 1)

#define MAXMSGLEN   255
#define MSGSIZE     (MAXMSGLEN + 1)

#define MAXPORTLEN 6
#define BACKLOG 10  // how many pending connections queue will hold

#include <sys/socket.h>
#include <syslog.h>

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
    char name[NAMESIZE];
} User;

typedef struct message {
    MessageType type;
    User target;
    char data[MSGSIZE];
} Message;

// Networking procedures

void * net_get_in_addr(struct sockaddr *sa);

int net_send_msg(int sockfd, Message *msg);
int net_recv_msg(int sockfd, Message *msg);

// Logging utilities

#define log_error(fmt, ...)                                             \
    do {                                                                \
        syslog(LOG_ERR, "%s: " fmt, __FUNCTION__, ##__VA_ARGS__);       \
    } while (0)

#define log_warning(fmt, ...)                                           \
    do {                                                                \
        syslog(LOG_WARNING, "%s: " fmt, __FUNCTION__, ##__VA_ARGS__);   \
    } while (0)

#define log_debug(fmt, ...)                                             \
    do {                                                                \
        syslog(LOG_DEBUG, "%s: " fmt, __FUNCTION__, ##__VA_ARGS__);     \
    } while (0)

#endif