// PrimitiveChat server code
//
// Run the server using:
// ./server PORT
//

#include "common.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdbool.h>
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
    int sockfd;
    pthread_t thrd;
    bool active;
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

int send_err_msg(int user_socket, const char *err_str)
{
    Message err_msg;
    memset(&err_msg, 0, sizeof err_msg);
    err_msg.type = SERVER_DENY;
    strcpy(err_msg.data, err_str);
    if (net_send_msg(user_socket, &err_msg) != 0) {
        log_error("net_send_msg of the error message has failed\n");
        return -1;
    }
    return 0;
}

// Ensure that username is valid (only allowed characters, null-terminated and not too long)
bool username_valid(int user_socket, const char *user_name)
{
    bool name_valid = false;
    for (size_t i = 0; i <= NAMESIZE; i++) {
        int c = user_name[i];
        if (c == '\0') {
            if (i == 0) {
                name_valid = false;
                char err_str[] = "Username must not be empty";
                send_err_msg(user_socket, err_str);
                log_error("username is empty");
                return false;
            }
            name_valid = true;
            break;
        }
        if (!isalnum(c) && c != '-' && c != '_' && c != '@') {
            name_valid = false;
            char err_str[] = "Username invalid. Must contain only alphanumerical characters or the symbols \"-\", \"_\" or \"@\".";
            send_err_msg(user_socket, err_str);
            log_error("username contains invalid characters");
            return false;
        }
        if (i == NAMESIZE) {
            name_valid = false;
            char err_str[100];
            sprintf(err_str, "Username is too long (must be at most %d characters long)", MAXNAMELEN);
            send_err_msg(user_socket, err_str);
            return false;
        }
    }
    return name_valid;
}

int request_user_info(int user_socket, User *user)
{
    Message msg;
    log_debug("{user_socket = %d, user = %p}\n", user_socket, user);
    memset(&msg, 0, sizeof msg);
    msg.type = SERVER_INFO;
    strcpy(msg.data, "Welcome to the server!");
    if (net_send_msg(user_socket, &msg) != 0) {
        log_error("net_send_msg has failed\n");
        return -1;
    }
    Message reply;
    if (net_recv_msg(user_socket, &reply) <= 0) {
        log_error("net_recv_msg has failed\n");
        return -1;
    }

    if (!username_valid(user_socket, reply.data)) {
        log_error("username invalid");
        return -1;
    }
    
    memcpy(user->name, reply.data, NAMESIZE);

    return 0;
}

void deny_user(int user_socket)
{
    Message msg = { .type = SERVER_DENY, .target = { "" }, .data = { 0 } };
    strcpy(msg.data, "Channel is full");
    net_send_msg(user_socket, &msg);
    printf("%s: Denied user\n", __FUNCTION__);
}

void * handle_user(void *args)
{
    Session *s = (Session *) args;
    while (s->active) {
        // Check for incoming messages from user
        Message msg;
        if (net_recv_msg(s->sockfd, &msg) <= 0) {
            s->active = false;
            close(s->sockfd);
            log_debug("net_recv_msg has failed. Session set to inactive.");
            break;
        }
        // Process these messages (and update server data if necessary)
        log_debug("new message {type = %d, user = \"%s\", data = \"%s\"}\n", msg.type, msg.target.name, msg.data);
        switch (msg.type) {
        case CLIENT_MSG:
            printf("<%s> %s\n", msg.target.name, msg.data);
            // Send reply
            net_send_msg(s->sockfd, &msg);
            break;
        case CLIENT_QUIT:
            s->active = false;
            close(s->sockfd);
            printf("* %s has left the chat.\n", s->user->name);
            break;
        default:
            break;
        }
    }
    return NULL;
}

void start_session(Session *s, User *user, int user_socket)
{
    s->user = user;
    s->sockfd = user_socket;
    s->active = true;
    pthread_create(&s->thrd, NULL, handle_user, s);
    log_debug("{s->user.name = %s, s->sockfd = %d}\n", s->user->name, s->sockfd);
}

void broadcast(Session *sessions, size_t session_count, const char *s)
{
    Message msg;
    msg.type = SERVER_MSG;
    strncpy(msg.data, s, MSGSIZE);
    msg.data[MSGSIZE - 1] = '\0'; // defensive programming...
    for (size_t i = 0; i < session_count; i++) {
        char *target_name = sessions[i].user->name;
        memset(msg.target.name, 0, NAMESIZE);
        strncpy(msg.target.name, target_name, NAMESIZE);
        msg.target.name[NAMESIZE - 1] = '\0';
        if (net_send_msg(sessions[i].sockfd, &msg) != 0) {
            log_error("net_send_msg has failed\n");
        }
    }
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "usage: server port\n");
        exit(1);
    }

    int sockfd = setup_listening_socket(argv[1]);

    // TODO: Add SIGTERM handler...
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
        Session *new_session = &sessions[user_cnt];
        start_session(new_session, new_usr, newfd);
        user_cnt++;
        char user_joined_msg[100];
        sprintf(user_joined_msg, "* %s has joined the chat.", new_usr->name);
        printf("%s\n", user_joined_msg);
        broadcast(sessions, user_cnt, user_joined_msg);
    }

    close(sockfd);

    return 0;
}
