// cdochat
//
// Utilities
//
// Author:      Christopher Denker
// License:     See LICENSE.txt
// Date:        October 2025
//

#include "common.h"

#include <netinet/in.h>
#include <stdio.h>
#include <sys/socket.h>

void list_element_init(ListElement *elem)
{
    elem->next = elem;
    elem->prev = elem;
}

void list_insert_after(ListElement *elem_new, ListElement *elem)
{
    ListElement *prev = elem;
    ListElement *next = elem->next;

    next->prev = elem_new;
    elem_new->next = next;
    elem_new->prev = prev;
    prev->next = elem_new;
}

void list_insert_tail(ListElement *elem_new, ListElement *elem)
{
    ListElement *prev = elem->prev;
    ListElement *next = elem;

    next->prev = elem_new;
    elem_new->next = next;
    elem_new->prev = prev;
    prev->next = elem_new;
}

void list_remove(ListElement *elem)
{
    ListElement *prev = elem->prev;
    ListElement *next = elem->next;

    next->prev = prev;
    prev->next = next;
}

void list_print(ListElement *head)
{
    // Print head
    printf("this: %p\n", head);
    printf("next: %p\n", head->next);
    printf("prev: %p\n", head->prev);
    printf("(head)\n");

    size_t node_count = 1;
    for (ListElement *it = head->next; it != head; it = it->next) {
        printf("this: %p\n", it);
        printf("next: %p\n", it->next);
        printf("prev: %p\n", it->prev);
        printf("(node %zu)\n", node_count);
        node_count++;
    }
}

void * net_get_in_addr(struct sockaddr *sa)
{
    if (sa->sa_family == AF_INET) {
        return &(((struct sockaddr_in *) sa)->sin_addr);
    }

    return &(((struct sockaddr_in6 *) sa)->sin6_addr);
}

int net_send_msg(int sockfd, Message *msg)
{
    msg->proto_ver = PROTOCOL_VERSION;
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