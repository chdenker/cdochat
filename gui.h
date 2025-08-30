#ifndef GUI_H
#define GUI_H

#include <gtk/gtk.h>

typedef struct gui_ops {
    void (*display_msg)(const char *username, const char *msg);
    void (*send_msg)(char *msg);
    void (*add_user)(const char *username);
    void (*remove_user)(const char *username);
} GUI_OPS;

typedef struct client_presenter {
    GUI_OPS gui_ops;
    void *client_data;
} ClientPresenter;

extern ClientPresenter cl_pres;

// void gui_init(void);
void gui_init(int *argc, char ***argv);

#endif