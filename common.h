#ifndef COMMON_H
#define COMMON_H

#define MAXNAMELEN  15
#define NAMESIZE    (MAXNAMELEN + 1)

#define MAXMSGLEN   255
#define MSGSIZE     (MAXMSGLEN + 1)

#define MAXPORTLEN   6
#define BACKLOG     10  // how many pending connections queue will hold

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

// Iterate over linked list
//
// iter (ListElement *) -- used as an iterator
// head (ListElement *) -- the head of the list
#define list_for_each(iter, head) \
    for (iter = (head)->next; iter != (head); iter = iter->next)

// Assuming "member" is a contained in a struct, then
// container_of will return a pointer to the containing struct.
//
// ptr              -- the pointer to the member
// type             -- the type of the containing struct
// member (string)  -- the name of the member within the struct
#define container_of(ptr, type, member) \
    ((type *) (((char *) ptr) - offsetof(type, member)))

// Get the containing struct of the list entry
//
// ptr (ListElement *)  -- the pointer to the list element
// type                 -- the type of the containing struct
// member (string)      -- the name of the list member within the struct
#define list_entry(ptr, type, member)   \
    container_of(ptr, type, member)

// Protocol definitions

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