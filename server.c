// cdochat
//
// Server daemon
//
// Author:      Christopher Denker
// License:     See LICENSE.txt
// Date:        October 2025
//
// Run the server using:
//   cdochatd PORT
//

#include "common.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAXUSERS 10
#define SESSION_CLEANER_INTERVAL 2  // seconds

// Macro hack used to silence snprintf truncation compiler warnings
// that we would get if we use "%.15s" directly in snprintf.
#define FMTSTR_USERNAME    "%." STRINGIFY(MAXNAMELEN) "s"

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

typedef struct server_data {
    UserNodeListElement user_list;
    size_t user_cnt;
    SessionListElement sess_list;
    size_t sess_cnt;
    bool active;
    pthread_mutex_t mtx;
} ServerData;

typedef struct user_handler_params {
    ServerData *svd;
    Session *session;
} UserHandlerParams;

static pthread_t session_cleaner_thrd;

static bool terminated = false;

bool sv_session_is_active(Session *s)
{
    pthread_mutex_lock(&s->mtx);
    bool active = s->active;
    pthread_mutex_unlock(&s->mtx);
    return active;
}

void sv_session_activate(Session *s)
{
    pthread_mutex_lock(&s->mtx);
    s->active = true;
    pthread_mutex_unlock(&s->mtx);
    log_debug("s->active == true");
}

void sv_session_deactivate(Session *s)
{
    pthread_mutex_lock(&s->mtx);
    s->active = false;
    pthread_mutex_unlock(&s->mtx);
    log_debug("s->active == false");
}

size_t sv_get_user_count(ServerData *svd)
{
    pthread_mutex_lock(&svd->mtx);
    size_t cnt = svd->user_cnt;
    pthread_mutex_unlock(&svd->mtx);
    return cnt;
}

void sv_inc_user_count(ServerData *svd)
{
    pthread_mutex_lock(&svd->mtx);
    svd->user_cnt++;
    pthread_mutex_unlock(&svd->mtx);
}

void sv_dec_user_count(ServerData *svd)
{
    pthread_mutex_lock(&svd->mtx);
    svd->user_cnt--;
    pthread_mutex_unlock(&svd->mtx);
}

bool sv_is_active(ServerData *svd)
{
    bool active;
    pthread_mutex_lock(&svd->mtx);
    active = svd->active;
    pthread_mutex_unlock(&svd->mtx);
    return active;
}

void sv_deactivate(ServerData *svd)
{
    pthread_mutex_lock(&svd->mtx);
    svd->active = false;
    pthread_mutex_unlock(&svd->mtx);
    log_debug("svd->active == false");
}

struct addrinfo * sv_create_server_info(char *port)
{
    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;    // use my IP

    struct addrinfo *servinfo;
    int ret;
    if ((ret = getaddrinfo(NULL, port, &hints, &servinfo)) != 0) {
        log_error("getaddrinfo: %s", gai_strerror(ret));
        exit(1);
    }
    return servinfo;
}

void sv_destroy_server_info(struct addrinfo *servinfo)
{
    freeaddrinfo(servinfo);
}

int sv_setup_listening_socket(char *port)
{
    int sockfd;
    struct addrinfo *servinfo = sv_create_server_info(port);

    // loop through all the results and bind to the first we can
    struct addrinfo *p;
    for (p = servinfo; p != NULL; p = p->ai_next) {
        if ((sockfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol)) == -1) {
            log_error("server: socket");
            continue;
        }

        // loose the "Address already in use" error message
        if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &(int){1}, sizeof (int)) == -1) {
            log_error("setsockopt SO_REUSEADDR");
            close(sockfd);
            exit(-1);
        }

        if (bind(sockfd, p->ai_addr, p->ai_addrlen) == -1) {
            log_error("server: bind");
            log_error("errno = %d", errno);
            close(sockfd);
            continue;
        }

        break;
    }

    sv_destroy_server_info(servinfo);

    if (p == NULL) {
        log_error("server: failed to bind\n");
        close(sockfd);
        exit(1);
    }

    if (listen(sockfd, BACKLOG) == -1) {
        log_error("listen");
        close(sockfd);
        exit(1);
    }
    return sockfd;
}

int sv_accept_connection(int sockfd)
{
    // log_debug("entry, sockfd = %d\n", sockfd);
    struct sockaddr_storage their_addr;
    socklen_t sin_size = sizeof their_addr;
    int newfd = accept(sockfd, (struct sockaddr *) &their_addr, &sin_size);
    if (newfd == -1) {
        // log_error("accept() failed");
        return -1;
    }

    char s[INET6_ADDRSTRLEN];
    inet_ntop(their_addr.ss_family, net_get_in_addr((struct sockaddr *) &their_addr), s, sizeof s);
    log_debug("got connection from %s\n", s);
    // log_debug("exit, newfd = %d\n", newfd);
    return newfd;
}

int sv_send_err_msg(int user_socket, const char *err_str)
{
    Message err_msg;
    memset(&err_msg, 0, sizeof err_msg);
    err_msg.type = MSGTYPE_SERVER_DENY;
    snprintf(err_msg.data, MSGSIZE, "%s", err_str);
    if (net_send_msg(user_socket, &err_msg) != 0) {
        log_error("net_send_msg of the error message has failed\n");
        return -1;
    }
    return 0;
}

// Ensure that username is valid (only allowed characters, null-terminated and not too long)
bool sv_username_valid(int user_socket, const char *user_name)
{
    log_debug("entry, user_socket = %d, user_name = '%s'\n", user_socket, user_name);

    for (size_t i = 0; i <= NAMESIZE; i++) {
        int c = user_name[i];
        if (c == '\0') {
            if (i == 0) {
                char err_str[] = "Username must not be empty";
                sv_send_err_msg(user_socket, err_str);
                log_error("username is empty");
                return false;
            }
            log_debug("exit\n");
            return true;
        }
        if (!isalnum(c) && c != '-' && c != '_' && c != '@') {
            char err_str[] = "Username invalid. Must contain only alphanumerical characters or the symbols \"-\", \"_\" or \"@\".";
            sv_send_err_msg(user_socket, err_str);
            log_error("username contains invalid characters");
            return false;
        }
        if (i == NAMESIZE) {
            char err_str[100];
            sprintf(err_str, "Username is too long (must be at most %d characters long)", MAXNAMELEN);
            sv_send_err_msg(user_socket, err_str);
            return false;
        }
    }

    log_debug("exit\n");
    return true;
}

int sv_request_user_info(int user_socket, char user_name[NAMESIZE])
{
    Message msg;
    log_debug("{user_socket = %d}\n", user_socket);
    memset(&msg, 0, sizeof msg);
    msg.type = MSGTYPE_SERVER_INFO;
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

    if (!sv_username_valid(user_socket, reply.data)) {
        log_error("username invalid");
        return -1;
    }

    snprintf(user_name, NAMESIZE, FMTSTR_USERNAME, reply.data);

    log_debug("exit, user_name = %s\n", user_name);

    return 0;
}

void sv_deny_user(int user_socket)
{
    Message msg = { .type = MSGTYPE_SERVER_DENY, .target = { "" }, .data = { 0 } };
    strcpy(msg.data, "Channel is full");
    net_send_msg(user_socket, &msg);
    log_debug("denied user\n");
}

void sv_send_user_list(ServerData *svd, Session *s)
{
    UserNodeListElement *user_list = &svd->user_list;
    Message msg;
    memset(&msg, 0, sizeof msg);
    msg.type = MSGTYPE_SERVER_USER_LIST;
    snprintf(msg.target.name, NAMESIZE, "%s", s->user->name);
    size_t msg_offset = 0;
    for (UserNodeListElement *it = user_list->next; it != user_list; it = it->next) {
        UserNode *user_node = container_of(it, UserNode, list);
        size_t name_len = strlen(user_node->user.name);
        if (msg_offset + name_len + 1 < MSGSIZE) {
            strncpy(&msg.data[msg_offset], user_node->user.name, name_len);
            msg_offset += name_len;
            msg.data[msg_offset] = ' ';
            msg_offset++;
        } else {
            if (net_send_msg(s->sockfd, &msg) != 0) {
                log_error("net_send_msg has failed\n");
            }
            memset(msg.data, 0, MSGSIZE);
            msg_offset = 0;
            continue;
        }
    }
    if (net_send_msg(s->sockfd, &msg) != 0) {
        log_error("net_send_msg has failed\n");
    }
}

void sv_broadcast(SessionListElement *session_list, Message *msg)
{
    for (SessionListElement *it = session_list->next; it != session_list; it = it->next) {
        Session *session = container_of(it, Session, list);
        if (!sv_session_is_active(session)) {
            continue;
        }
        if (net_send_msg(session->sockfd, msg) != 0) {
            log_error("net_send_msg has failed\n");
        }
    }
}

void * sv_handle_user(void *args)
{
    UserHandlerParams *params = (UserHandlerParams *) args;
    ServerData *svd = params->svd;
    Session *s = params->session;

    free(params);

    log_debug("handle_user: entry, { s->user.name = %s, s->sockfd = %d, s->thrd = %ld, s->active = %d }\n",
                s->user->name, s->sockfd, s->thrd, s->active);
    if (sv_session_is_active(s)) {
        // New user connected - send list of users connected to the chat
        sv_send_user_list(svd, s);
    }

    while (sv_session_is_active(s)) {
        // Check for incoming messages from user
        Message msg;
        if (net_recv_msg(s->sockfd, &msg) <= 0) {
            sv_session_deactivate(s);
            close(s->sockfd);
            log_debug("net_recv_msg has failed. Session set to inactive.");
            break;
        }
        // Process these messages (and update server data if necessary)
        log_debug("new message {type = 0x%02x}\n", msg.type);
        switch (msg.type) {
        case MSGTYPE_CLIENT_MSG:
            log_debug("<%s> %s\n", msg.target.name, msg.data);
            sv_broadcast(&svd->sess_list, &msg);
            break;
        case MSGTYPE_CLIENT_QUIT:
            log_info("user \"%s\" has left the chat\n", s->user->name);
            msg.type = MSGTYPE_SERVER_USER_LEFT;
            snprintf(msg.data, NAMESIZE, "%s", s->user->name);
            sv_session_deactivate(s);
            sv_broadcast(&svd->sess_list, &msg);
            close(s->sockfd);
            break;
        default:
            break;
        }
    }
    return NULL;
}

void sv_start_session(ServerData *svd, Session *s, User *user, int user_socket)
{
    SessionListElement *sess_list = &svd->sess_list;
    log_debug("entry, list = %p, s = %p, user->name = %s, user_socket = %d\n", sess_list, s, user->name, user_socket);
    list_element_init(&s->list);
    list_insert_after(&s->list, sess_list);
    pthread_mutex_init(&s->mtx, NULL);
    s->user = user;
    s->sockfd = user_socket;
    sv_session_activate(s);
    UserHandlerParams *params = malloc(sizeof *params); // free'd in handle_user()
    params->svd = svd;
    params->session = s;
    pthread_create(&s->thrd, NULL, sv_handle_user, params);
    log_debug("{s->user.name = %s, s->sockfd = %d}\n", s->user->name, s->sockfd);
    log_debug("exit\n");
}

User * sv_add_user(ServerData *svd, const char *user_name)
{
    UserNodeListElement *user_list = &svd->user_list;
    log_debug("entry, user_name = %s, user_list = %p\n", user_name, user_list);
    UserNode *new_usr = malloc(sizeof *new_usr);
    list_element_init(&new_usr->list);
    list_insert_after(&new_usr->list, user_list);
    snprintf(new_usr->user.name, NAMESIZE, "%s", user_name);
    sv_inc_user_count(svd);
    log_debug("added user \"%s\" to user node list", new_usr->user.name);
    log_debug("exit\n");
    return &new_usr->user;
}

void sv_delete_user(ServerData *svd, char *user_name)
{
    UserNodeListElement *user_list = &svd->user_list;
    log_debug("entry, user_name = %s, user_list = %p\n", user_name, user_list);
    // Remove inactive user from user node list
    for (UserNodeListElement *user_it = user_list->next; user_it != user_list; user_it = user_it->next) {
        UserNodeListElement *tmp = user_it->next;
        UserNode *user_node = container_of(user_it, UserNode, list);
        if (strcmp(user_node->user.name, user_name) == 0) {
            log_debug("deleting user \"%s\" from user node list", user_name);
            list_remove(user_it);
            free(user_node);
            sv_dec_user_count(svd);
            user_it = tmp;
        }
    }
    log_debug("exit\n");
}

void sv_cleanup_sessions(ServerData *svd)
{
    SessionListElement *sess_list = &svd->sess_list;
    // UserNodeListElement *user_list = &svd->user_list;

    // log_debug("entry, sess_list = %p, user_list = %p, svd->user_cnt = %zu\n", sess_list, user_list, sv_get_user_count(svd));

    // Cleanup inactive users and sessions
    for (SessionListElement *sess_it = sess_list->next; sess_it != sess_list; sess_it = sess_it->next) {
        SessionListElement *tmp = sess_it->next;
        Session *session = container_of(sess_it, Session, list);
        // log_debug("session->active = %d\n", session->active);
        if (!sv_session_is_active(session)) {
            // Remove inactive user from user node list
            sv_delete_user(svd, session->user->name);

            // Remove inactive session from session list
            log_debug("deleting inactive session");
            shutdown(session->sockfd, SHUT_RDWR);
            close(session->sockfd);
            pthread_join(session->thrd, NULL);
            pthread_mutex_destroy(&session->mtx);
            list_remove(sess_it);

            free(session);
            sess_it = tmp;
        }
    }
    // log_debug("exit\n");
}

void *sv_session_cleaner_proc(void *args)
{
    ServerData *svd = (ServerData *) args;
    while (sv_is_active(svd) || svd->sess_cnt > 0) {
        // log_debug("active\n");
        sleep(SESSION_CLEANER_INTERVAL);
        sv_cleanup_sessions(svd);
    }
    return NULL;
}

void sv_stop_server(ServerData *svd)
{
    SessionListElement *sess_list = &svd->sess_list;
    log_debug("sess_list = %p\n", sess_list);
    Message msg;
    memset(&msg, 0, sizeof msg);
    msg.type = MSGTYPE_SERVER_QUIT;
    strcpy(msg.data, "Server is shutting down.");
    sv_broadcast(sess_list, &msg);

    sv_deactivate(svd);

    for (SessionListElement *it = sess_list->next; it != sess_list; it = it->next) {
        Session *s = container_of(it, Session, list);
        sv_session_deactivate(s);
    }

    log_debug("deactivated all sessions\n");

    pthread_join(session_cleaner_thrd, NULL);

    log_debug("session_cleaner_thrd has stopped\n");
    log_debug("exit\n");
}

void sv_terminate(int signo)
{
    log_debug("sv_terminate called\n");
    log_debug("Received signo(%d)\n", signo);
    terminated = true;
}

void sv_setup_signal_handling(void)
{
    struct sigaction sa;
    sa.sa_handler = sv_terminate;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    if (sigaction(SIGTERM, &sa, NULL) == -1) {
        perror("sigaction");
        exit(1);
    }
    if (sigaction(SIGINT, &sa, NULL) == -1) {
        perror("sigaction");
        exit(1);
    }
}

void sv_daemonize(const char *cmd)
{
    umask(0);

    pid_t pid;
    if ((pid = fork()) < 0) {
        fprintf(stderr, "cannot fork");
        exit(1);
    } else if (pid != 0) {
        // parent
        exit(0);
    }
    setsid();

    struct sigaction sa;
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    if (sigaction(SIGHUP, &sa, NULL) < 0) {
        fprintf(stderr, "cannot ignore SIGHUP");
        exit(1);
    }
    if ((pid = fork()) < 0) {
        fprintf(stderr, "cannot fork");
        exit(1);
    } else if (pid != 0) {
        // parent
        exit(0);
    }

    if (chdir("/") < 0) {
        fprintf(stderr, "cannot change directory to /");
        exit(1);
    }

    // close all open file descriptors
    long maxfd = sysconf(_SC_OPEN_MAX);
    if (maxfd == -1) {
        fprintf(stderr, "sysconf(_SC_OPEN_MAX) failed, errno = %d", errno);
        exit(1);
    }
    for (int i = 0; i < maxfd; i++) {
        close(i);
    }

    // Attach file descriptors 0, 1 and 2 to /dev/null
    int fd0 = open("/dev/null", O_RDWR);
    int fd1 = dup(0);
    int fd2 = dup(0);

    openlog(cmd, LOG_CONS, LOG_DAEMON);

    if (fd0 != 0 || fd1 != 1 || fd2 != 2) {
        log_error("unexpected file descriptors %d %d %d", fd0, fd1, fd2);
        exit(1);
    }
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "usage: server port\n");
        exit(1);
    }

    sv_daemonize(argv[0]);

    // Note to self: Do not use syslog() before all file descriptors have been closed
    // (and before the subsequent openlog() call) inside sv_daemonize(). 
    // This leads to annoying bugs with the accept() call on the socket file descriptor later...
    log_info("starting server...\n");

    int sockfd = sv_setup_listening_socket(argv[1]);

    ServerData svd = {
        .user_list = LIST_ELEMENT_INIT(svd.user_list),
        .user_cnt = 0,
        .sess_list = LIST_ELEMENT_INIT(svd.sess_list),
        .sess_cnt = 0,
        .active = true,
        .mtx = PTHREAD_MUTEX_INITIALIZER
    };

    log_info("server: wait for connections...\n");

    pthread_create(&session_cleaner_thrd, NULL, sv_session_cleaner_proc, &svd);

    sv_setup_signal_handling();

    while (true) {
        if (terminated) {
            break;
        }

        int newfd = sv_accept_connection(sockfd);
        if (newfd == -1) { 
            continue;
        }

        if (sv_get_user_count(&svd) >= MAXUSERS) {
            log_debug("svd.user_cnt (%zu) >= MAXUSERS (%d)\n", sv_get_user_count(&svd), MAXUSERS);
            sv_deny_user(newfd);
            log_debug("closing socket newfd = %d\n", newfd);
            close(newfd);
            continue;
        }

        char user_name[NAMESIZE] = { 0 };
        int result = 0;
        result = sv_request_user_info(newfd, user_name);
        if (result != 0) {
            sv_deny_user(newfd);
            log_debug("closing socket newfd = %d\n", newfd);
            close(newfd);
            continue;
        }
        User *new_usr = sv_add_user(&svd, user_name);

        Session *new_session = malloc(sizeof *new_session);
        sv_start_session(&svd, new_session, new_usr, newfd);

        Message msg_user_joined;
        memset(&msg_user_joined, 0, sizeof msg_user_joined);
        msg_user_joined.type = MSGTYPE_SERVER_USER_JOINED;
        snprintf(msg_user_joined.data, NAMESIZE, "%s", user_name);
        sv_broadcast(&svd.sess_list, &msg_user_joined);
    }

    sv_stop_server(&svd);
    closelog();

    return 0;
}
