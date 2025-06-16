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
#define SESSION_CLEANER_INTERVAL 5  // seconds

typedef ListElement SessionListElement;

typedef struct session {
    SessionListElement list;
    User *user;
    int sockfd;
    pthread_t thrd;
    pthread_mutex_t mtx;
    bool active;
} Session;

typedef ListElement UserNodeListElement;

typedef struct {
    UserNodeListElement list;
    User user;
} UserNode;

typedef struct user_session_store {
    UserNodeListElement user_list;
    size_t user_cnt;
    SessionListElement session_list;
} UserSessionStore;

bool session_is_active(Session *s)
{
    pthread_mutex_lock(&s->mtx);
    bool active = s->active;
    pthread_mutex_unlock(&s->mtx);
    return active;
}

void session_activate(Session *s)
{
    pthread_mutex_lock(&s->mtx);
    s->active = true;
    pthread_mutex_unlock(&s->mtx);
    log_debug("s->active == true");
}

void session_deactivate(Session *s)
{
    pthread_mutex_lock(&s->mtx);
    s->active = false;
    pthread_mutex_unlock(&s->mtx);
    log_debug("s->active == false");
}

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
        if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &(int){1}, sizeof (int)) == -1) {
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
    log_debug("entry, sockfd = %d\n", sockfd);
    struct sockaddr_storage their_addr;
    socklen_t sin_size = sizeof their_addr;
    int newfd = accept(sockfd, (struct sockaddr *) &their_addr, &sin_size);
    if (newfd == -1) {
        perror("accept");
        return -1;
    }

    char s[INET6_ADDRSTRLEN];
    inet_ntop(their_addr.ss_family, net_get_in_addr((struct sockaddr *) &their_addr), s, sizeof s);
    log_debug("got connection from %s\n", s);
    log_debug("exit, newfd = %d\n", newfd);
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
    log_debug("entry, user_socket = %d, user_name = '%s'\n", user_socket, user_name);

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

    log_debug("exit, name_valid = %d\n", name_valid);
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

    log_debug("exit, user->name = %s\n", user->name);

    return 0;
}

void deny_user(int user_socket)
{
    Message msg = { .type = SERVER_DENY, .target = { "" }, .data = { 0 } };
    strcpy(msg.data, "Channel is full");
    net_send_msg(user_socket, &msg);
    log_debug("denied user\n");
}

void * handle_user(void *args)
{
    Session *s = (Session *) args;
    log_debug("handle_user: entry, { s->user.name = %s, s->sockfd = %d, s->thrd = %ld, s->active = %d }\n",
                s->user->name, s->sockfd, s->thrd, s->active);
    while (session_is_active(s)) {
        // Check for incoming messages from user
        Message msg;
        if (net_recv_msg(s->sockfd, &msg) <= 0) {
            session_deactivate(s);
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
            session_deactivate(s);
            close(s->sockfd);
            printf("* %s has left the chat.\n", s->user->name);
            break;
        default:
            break;
        }
    }
    return NULL;
}

void start_session(SessionListElement *list, Session *s, User *user, int user_socket)
{
    log_debug("entry, list = %p, s = %p, user->name = %s, user_socket = %d\n", list, s, user->name, user_socket);
    list_element_init(&s->list);
    list_insert_after(&s->list, list);
    pthread_mutex_init(&s->mtx, NULL);
    s->user = user;
    s->sockfd = user_socket;
    session_activate(s);
    pthread_create(&s->thrd, NULL, handle_user, s);
    log_debug("{s->user.name = %s, s->sockfd = %d}\n", s->user->name, s->sockfd);
    log_debug("exit\n");
}

void broadcast(SessionListElement *session_list, const char *s)
{
    Message msg;
    msg.type = SERVER_MSG;
    strncpy(msg.data, s, MSGSIZE);
    msg.data[MSGSIZE - 1] = '\0'; // defensive programming...

    for (SessionListElement *it = session_list->next; it != session_list; it = it->next) {
        Session *session = container_of(it, Session, list);
        if (!session_is_active(session)) {
            continue;
        }
        char *target_name = session->user->name;
        memset(msg.target.name, 0, NAMESIZE);
        strncpy(msg.target.name, target_name, NAMESIZE);
        msg.target.name[NAMESIZE - 1] = '\0';
        if (net_send_msg(session->sockfd, &msg) != 0) {
            log_error("net_send_msg has failed\n");
        }
    }
}

void delete_user(char *user_name, UserNodeListElement *user_list)
{
    log_debug("entry, user_name = %s, user_list = %p\n", user_name, user_list);
    // Remove inactive user from user node list
    for (UserNodeListElement *user_it = user_list->next; user_it != user_list; user_it = user_it->next) {
        UserNodeListElement *tmp = user_it->next;
        UserNode *user_node = container_of(user_it, UserNode, list);
        if (strcmp(user_node->user.name, user_name) == 0) {
            log_debug("deleting user \"%s\" from user node list", user_name);
            list_remove(user_it);
            free(user_node);
            user_it = tmp;
        }
    }
    log_debug("exit\n");
}

void cleanup_sessions(UserSessionStore *usstore)
{
    SessionListElement *sess_list = &usstore->session_list;
    UserNodeListElement *user_list = &usstore->user_list;
    size_t *user_cnt = &usstore->user_cnt;

    log_debug("entry, sess_list = %p, user_list = %p, user_cnt = %zu\n", sess_list, user_list, *user_cnt);

    // Cleanup inactive users and sessions
    for (SessionListElement *sess_it = sess_list->next; sess_it != sess_list; sess_it = sess_it->next) {
        SessionListElement *tmp = sess_it->next;
        Session *session = container_of(sess_it, Session, list);
        log_debug("session->active = %d\n", session->active);
        if (!session_is_active(session)) {
            // Remove inactive user from user node list
            delete_user(session->user->name, user_list);
            (*user_cnt)--;

            // Remove inactive session from session list
            log_debug("deleting inactive session");
            pthread_mutex_destroy(&session->mtx);
            list_remove(sess_it);
            free(session);
            sess_it = tmp;
        }
    }
    log_debug("exit\n");
}

void *session_cleaner_proc(void *args)
{
    UserSessionStore *usstore = (UserSessionStore *) args;
    while (true) {
        log_debug("active\n");
        cleanup_sessions(usstore);
        sleep(SESSION_CLEANER_INTERVAL);
    }
    return NULL;
}

int main(int argc, char *argv[])
{
    log_warning("starting server...\n");

    if (argc != 2) {
        fprintf(stderr, "usage: server port\n");
        exit(1);
    }

    int sockfd = setup_listening_socket(argv[1]);

    // TODO: Add SIGTERM handler...
    // setup_signal_handling();

    printf("server: wait for connections...\n");

    UserSessionStore usstore = {
        .user_list = LIST_ELEMENT_INIT(usstore.user_list),
        .user_cnt = 0,
        .session_list = LIST_ELEMENT_INIT(usstore.session_list)
    };

    pthread_t session_cleaner_thrd;
    pthread_create(&session_cleaner_thrd, NULL, session_cleaner_proc, &usstore);

    while (true) {
        int newfd = accept_connection(sockfd);
        if (newfd == -1) { 
            continue;
        }

        if (usstore.user_cnt >= MAXUSERS) {
            log_debug("usstore.user_cnt (%zu) >= MAXUSERS (%d)\n", usstore.user_cnt, MAXUSERS);
            deny_user(newfd);
            log_debug("closing socket newfd = %d\n", newfd);
            close(newfd);
            continue;
        }

        UserNode *new_usr = malloc(sizeof *new_usr);
        list_element_init(&new_usr->list);
        list_insert_after(&new_usr->list, &usstore.user_list);
        request_user_info(newfd, &new_usr->user);
        usstore.user_cnt++;

        Session *new_session = malloc(sizeof *new_session);
        start_session(&usstore.session_list, new_session, &new_usr->user, newfd);
        char user_joined_msg[100];
        sprintf(user_joined_msg, "* %s has joined the chat.", new_usr->user.name);
        printf("%s\n", user_joined_msg);
        broadcast(&usstore.session_list, user_joined_msg);
    }

    close(sockfd);

    return 0;
}
