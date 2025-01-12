// PrimitiveChat server code
//
// Run the server using:
// ./server PORT
//

#include "common.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAXUSERS 10

typedef struct session {
    User *user;
    pthread_t thrd;
} Session;

struct addrinfo * create_server_info(char *port)
{
    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;    // use my IP

    struct addrinfo *servinfo;
    int ret;
    if ((ret = getaddrinfo(NULL, port, &hints, &servinfo)) != 0) {
        fprintf(stderr, "%s: getaddrinfo: %s\n", __FUNCTION__, gai_strerror(ret));
        exit(1);
    }
    return servinfo;
}

void destroy_server_info(struct addrinfo *servinfo)
{
    freeaddrinfo(servinfo);
}

int setup_listening_socket(char *port)
{
    int sockfd;
    struct addrinfo *servinfo = create_server_info(port);

    // loop through all the results and bind to the first we can
    struct addrinfo *p;
    for (p = servinfo; p != NULL; p = p->ai_next) {
        if ((sockfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol)) == -1) {
            perror("server: socket");
            continue;
        }

        // loose the "Address already in use" error message
        int yes = 1;
        if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof (int)) == -1) {
            perror("setsockopt");
            exit(-1);
        }

        if (bind(sockfd, p->ai_addr, p->ai_addrlen) == -1) {
            close(sockfd);
            perror("server: bind");
            continue;
        }

        break;
    }

    destroy_server_info(servinfo);

    if (p == NULL) {
        fprintf(stderr, "server: failed to bind\n");
        exit(1);
    }

    if (listen(sockfd, BACKLOG) == -1) {
        perror("listen");
        exit(1);
    }

    return sockfd;
}

// void sigchld_handler(int s)
// {
//     // waitpid() might overwrite errno, so we save it and restore it
//     int saved_errno = errno;

//     while (waitpid(-1, NULL, WNOHANG) > 0);

//     errno = saved_errno;
// }

// void setup_signal_handling()
// {
//     struct sigaction sa;
//     sa.sa_handler = sigchld_handler;    // reap all dead processes
//     sigemptyset(&sa.sa_mask);
//     sa.sa_flags = SA_RESTART;
//     if (sigaction(SIGCHLD, &sa, NULL) == -1) {
//         perror("sigaction");
//         exit(1);
//     }
// }

int accept_connection(int sockfd)
{
    struct sockaddr_storage their_addr;
    socklen_t sin_size = sizeof their_addr;
    int newfd = accept(sockfd, (struct sockaddr *) &their_addr, &sin_size);
    if (newfd == -1) {
        perror("accept");
        return -1;
    }

    char s[INET6_ADDRSTRLEN];
    inet_ntop(their_addr.ss_family, net_get_in_addr((struct sockaddr *) &their_addr), s, sizeof s);
    printf("server: got connection from %s\n", s);
    return newfd;
}

int request_user_info(int user_socket, User *user)
{
    Message msg;
    msg.type = SERVER_INFO;
    memcpy(&msg.target, user, sizeof *user);
    memset(msg.data, 0, sizeof msg.data);
    strcpy(msg.data, "Welcome to the server!");
    if (net_send_msg(user_socket, &msg) != 0) {
        // TODO: Error message
        return -1;
    }
    Message reply;
    if (net_recv_msg(user_socket, &reply) <= 0) {
        fprintf(stderr, "request_user_info: net_recv_msg has failed\n");
        return -1;
    }
    user->sockfd = user_socket;
    // printf("%s: Obtained user info from user \"%s\"\n", __FUNCTION__, user->name);
    printf("%s: Obtained user info from user \"%s\"\n", __FUNCTION__, reply.data);
    return 0;
}

void deny_user(int user_socket)
{
    Message msg = { .type = SERVER_DENY, .target = { user_socket, "" }, .data = { 0 } };
    strcpy(msg.data, "Channel is full");
    net_send_msg(user_socket, &msg);
    printf("%s: Denied user\n", __FUNCTION__);
}

void * handle_user(void *args)
{
    // Check for incoming messages from user
    // Process these messages (and update server data if necessary)
    // Send reply
    printf("%s\n", __FUNCTION__);
}

void start_session(Session *s, User *user)
{
    s->user = user;
    pthread_create(&s->thrd, NULL, handle_user, NULL);
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "usage: server port\n");
        exit(1);
    }

    int sockfd = setup_listening_socket(argv[1]);

    // setup_signal_handling();

    printf("server: wait for connections...\n");

    User users[MAXUSERS];
    size_t user_cnt = 0;
    Session sessions[MAXUSERS];

    while (1) {
        int newfd = accept_connection(sockfd);
        if (newfd == -1) { 
            continue;
        }

        if (user_cnt >= MAXUSERS) {
            deny_user(newfd);
            close(newfd);
        }

        User *new_usr = &users[user_cnt];
        request_user_info(newfd, new_usr);
        // Session *new_session = &sessions[user_cnt];
        // start_session(new_session, new_usr);
        user_cnt++;
    }

    close(sockfd);

    return 0;
}
