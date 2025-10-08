// cdochat
//
// Utilities
//
// Author:      Christopher Denker
// License:     See LICENSE.txt
// Date:        October 2025
//

#ifndef COMMON_H
#define COMMON_H

#define MAXNAMELEN  15
#define NAMESIZE    (MAXNAMELEN + 1)

#define MAXMSGLEN   255
#define MSGSIZE     (MAXMSGLEN + 1)

#define MAXPORTLEN   6
#define BACKLOG     10  // how many pending connections queue will hold

#include <stdint.h>
#include <sys/socket.h>
#include <syslog.h>

// Linked list implementation

typedef struct list_element {
    struct list_element *next;
    struct list_element *prev;
} ListElement;

#define LIST_ELEMENT_INIT(name) { &(name), &(name) }

void list_element_init(ListElement *elem);

// Adds elem_new directly after elem
// Note: There's no first or last element, any element will do as the "elem"
void list_insert_after(ListElement *elem_new, ListElement *elem);

// Add elem_new to the end of the list (adds elem_new immediately *before* elem)
void list_insert_tail(ListElement *elem_new, ListElement *elem);

void list_remove(ListElement *elem);

inline int list_empty(const ListElement *head)
{
	return head->next == head;
}

// For debugging purposes
void list_print(ListElement *head);

// Assuming "member" is a contained in a struct, then
// container_of will return a pointer to the containing struct.
//
// ptr              -- the pointer to the member
// type             -- the type of the containing struct
// member (string)  -- the name of the member within the struct
#define container_of(ptr, type, member) \
    ((type *) (((char *) ptr) - offsetof(type, member)))

// Protocol definitions

#define PROTOCOL_VERSION                0x01

typedef uint8_t MessageType;
#define MSGTYPE_SERVER_INFO             0x00
#define MSGTYPE_SERVER_MSG              0x01
#define MSGTYPE_SERVER_QUIT             0x02
#define MSGTYPE_SERVER_DENY             0x03
#define MSGTYPE_SERVER_USER_JOINED      0x04
#define MSGTYPE_SERVER_USER_LEFT        0x05
#define MSGTYPE_SERVER_USER_LIST        0x06
#define MSGTYPE_CLIENT_INFO             0x80
#define MSGTYPE_CLIENT_MSG              0x81
#define MSGTYPE_CLIENT_QUIT             0x82

typedef struct user {
    char name[NAMESIZE];
} User;

typedef struct message {
    uint8_t proto_ver;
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

#define log_info(fmt, ...)                                              \
    do {                                                                \
        syslog(LOG_INFO, "%s: " fmt, __FUNCTION__, ##__VA_ARGS__);      \
    } while (0)

#define log_debug(fmt, ...)                                             \
    do {                                                                \
        syslog(LOG_DEBUG, "%s: " fmt, __FUNCTION__, ##__VA_ARGS__);     \
    } while (0)

// Other utilities

#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)

#endif