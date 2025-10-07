// cochat
//
// Client
//
// Author:      Christopher Denker
// License:     See LICENSE.txt
// Date:        October 2025
//
// Run the client using:
//   cochat HOST PORT USERNAME
//

#include "common.h"
#include "gui.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netdb.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

// Used for embedding received message data 
// into a string that shall be displayed.
#define DISPLAY_MSG_SIZE     MSGSIZE * 2

typedef struct client_data {
    int sockfd;
    char name[NAMESIZE];
} ClientData;

static bool cl_running = false;

int cl_setup_connecting_socket(char *host, char *port)
{
    int sockfd;
    struct addrinfo hints, *servinfo;

    memset(&hints, 0, sizeof hints);    // make sure struct is empty
    hints.ai_family = AF_UNSPEC;        // don't care IPv4 or IPv6
    hints.ai_socktype = SOCK_STREAM;    // TCP stream sockets

    int status;
    if ((status = getaddrinfo(host, port, &hints, &servinfo)) != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(status));
        return -1;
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
        return -1;
    }

    char s[INET6_ADDRSTRLEN];
    inet_ntop(p->ai_family, net_get_in_addr((struct sockaddr *) p->ai_addr), s, sizeof s);
    printf("client: connecting to %s\n", s);

    freeaddrinfo(servinfo); // all done with this structure

    return sockfd;
}

void cl_send_quit_msg(ClientData *cld)
{
    Message msg;
    memset(&msg, 0, sizeof msg);
    msg.type = MSGTYPE_CLIENT_QUIT;
    snprintf(msg.target.name, NAMESIZE, "%s", cld->name);
    net_send_msg(cld->sockfd, &msg);
    log_debug("sent MSGTYPE_CLIENT_QUIT message\n");
}

void cl_send_msg(char *msg)
{
    ClientData *cld = (ClientData *) cl_pres.client_data;
    Message m;
    memset(&m, 0, sizeof m);

    printf("send_msg: msg = %s\n", msg);
    m.type = MSGTYPE_CLIENT_MSG;
    snprintf(m.target.name, NAMESIZE, "%s", cld->name);
    snprintf(m.data, MSGSIZE, "%s", msg);
    net_send_msg(cld->sockfd, &m);
    free(msg);
}

ClientPresenter cl_pres = {
    .ui_ops = {
        .display_msg = NULL,            // initialized by gui_init()
        .send_msg = cl_send_msg,
        .add_user = NULL,               // initialized by gui_init()
        .remove_user = NULL,            // initialized by gui_init()
        .notify_connected = NULL,       // initialized by gui_init()
        .notify_disconnected = NULL     // initialized by gui_init()
    },
    .client_data = NULL                 // initialized by main function
};

void * gui_thrd_proc(void *args)
{
    GUI_Startup_Params *params = (GUI_Startup_Params *) args;
    gui_init(params->argc, params->argv, &params->gui_init_sem);
    log_debug("exit\n");
    return NULL;
}

void cl_handle_sv_user_list(char *userlist)
{
    ClientData *cld = (ClientData *) cl_pres.client_data;
    static char *save;
    char *username = strtok_r(userlist, " ", &save);
    while (username != NULL) {
        if (strncmp(username, cld->name, MAXNAMELEN) != 0) {
            cl_pres_add_user(strdup(username));
        }
        username = strtok_r(NULL, " ", &save);
    }
}

void cl_handle_msg(Message *msg)
{
    switch (msg->type) {
    case MSGTYPE_SERVER_INFO: {
        printf("received message (0x%02x): %s\n", msg->type, msg->data);
        cl_pres_display_msg(NULL, strdup(msg->data));
        break;
    }
    case MSGTYPE_SERVER_MSG: {
        printf("received message (0x%02x): %s\n", msg->type, msg->data);
        cl_pres_display_msg(NULL, strdup(msg->data));
        break;
    }
    case MSGTYPE_SERVER_QUIT: {
        printf("received message (0x%02x): %s\n", msg->type, msg->data);
        cl_running = false;
        break;
    }
    case MSGTYPE_SERVER_DENY: {
        printf("received message (0x%02x): %s\n", msg->type, msg->data);
        char *deny_msg = malloc(DISPLAY_MSG_SIZE);
        snprintf(deny_msg, DISPLAY_MSG_SIZE, "* Server denied connection: %s", msg->data);
        cl_pres_display_msg(NULL, deny_msg);
        cl_running = false;
        break;
    }
    case MSGTYPE_SERVER_USER_JOINED: {
        ClientData *cld = (ClientData *) cl_pres.client_data;

        printf("received message (0x%02x): %s\n", msg->type, msg->data);

        if (strncmp(msg->data, cld->name, NAMESIZE) == 0) {
            cl_pres_notify_connected();
        }

        cl_pres_add_user(strdup(msg->data));
        char *join_msg = malloc(DISPLAY_MSG_SIZE);
        snprintf(join_msg, DISPLAY_MSG_SIZE, "* %s has joined the chat.", msg->data);
        cl_pres_display_msg(NULL, join_msg);
        break;
    }
    case MSGTYPE_SERVER_USER_LEFT: {
        printf("received message (0x%02x): %s\n", msg->type, msg->data);
        cl_pres_remove_user(strdup(msg->data));
        char *leave_msg = malloc(DISPLAY_MSG_SIZE);
        snprintf(leave_msg, DISPLAY_MSG_SIZE, "* %s has left the chat.", msg->data);
        cl_pres_display_msg(NULL, leave_msg);
        break;
    }
    case MSGTYPE_SERVER_USER_LIST: {
        printf("received message (0x%02x): %s\n", msg->type, msg->data);
        cl_handle_sv_user_list(msg->data);
        break;
    }
    case MSGTYPE_CLIENT_MSG: {
        printf("received message (0x%02x): <%s> %s\n", msg->type, msg->target.name, msg->data);
        cl_pres_display_msg(strdup(msg->target.name), strdup(msg->data));
        break;
    }
    default: {
        printf("received message of unknown type (0x%02x)\n", msg->type);
        break;
    }
    }
}

void * cl_msg_recv_thrd_proc(void *args)
{
    int sockfd = *((int *) args);
    while (cl_running) {
        Message msg;

        fd_set readfds;
        struct timeval timeout;
        int rv;
        FD_ZERO(&readfds);
        FD_SET(sockfd, &readfds);
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        rv = select(sockfd + 1, &readfds,  NULL, NULL, &timeout);
        if (rv == -1) {
            perror("select");
            break;
        } else if (rv == 0) {
            // timeout
            continue;
        } else {
            if (!FD_ISSET(sockfd, &readfds)) {
                continue;
            }
            net_recv_msg(sockfd, &msg);
            cl_handle_msg(&msg);
        }
    }
    return NULL;
}

int main(int argc, char *argv[])
{
    if (argc != 4) {
        fprintf(stderr, "usage: client HOSTNAME PORT USERNAME\n");
        exit(1);
    }
    int sockfd = cl_setup_connecting_socket(argv[1], argv[2]);
    if (sockfd == -1) {
        printf("main: cl_setup_connecting_socket failed\n");
        exit(1);
    }

    ClientData cld;
    cld.sockfd = sockfd;
    snprintf(cld.name, NAMESIZE, "%s", argv[3]);

    cl_pres.client_data = &cld;

    Message msg_cl_info;
    memset(&msg_cl_info, 0, sizeof msg_cl_info);
    msg_cl_info.type = MSGTYPE_CLIENT_INFO;
    snprintf(msg_cl_info.data, NAMESIZE, "%s", argv[3]);
    net_send_msg(sockfd, &msg_cl_info);

    pthread_t gui_thrd;

    argc = 1;
    GUI_Startup_Params gui_params = {
        .argc = argc,
        .argv = argv,
    };
    sem_init(&gui_params.gui_init_sem, 0, 0);
    pthread_create(&gui_thrd, NULL, gui_thrd_proc, &gui_params);
    sem_wait(&gui_params.gui_init_sem);
    sem_destroy(&gui_params.gui_init_sem);

    pthread_t msg_recv_thrd;

    cl_running = true;
    pthread_create(&msg_recv_thrd, NULL, cl_msg_recv_thrd_proc, &sockfd);

    pthread_join(gui_thrd, NULL);
    cl_running = false;

    pthread_join(msg_recv_thrd, NULL);

    cl_send_quit_msg(&cld);
    close(sockfd);

    return 0;
}