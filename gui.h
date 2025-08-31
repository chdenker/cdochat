#ifndef GUI_H
#define GUI_H

#include <semaphore.h>

typedef struct gui_startup_params {
    int argc;
    char **argv;
    sem_t gui_init_sem;
} GUI_Startup_Params;

typedef struct gui_ops {
    void (*display_msg)(char *username, char *msg);
    void (*send_msg)(char *msg);
    void (*add_user)(char *username);
    void (*remove_user)(char *username);
} GUI_OPS;

typedef struct client_presenter {
    GUI_OPS gui_ops;
    void *client_data;
} ClientPresenter;

extern ClientPresenter cl_pres;

#define cl_pres_display_msg     cl_pres.gui_ops.display_msg
#define cl_pres_send_msg        cl_pres.gui_ops.send_msg
#define cl_pres_add_user        cl_pres.gui_ops.add_user
#define cl_pres_remove_user     cl_pres.gui_ops.remove_user

void gui_init(int argc, char **argv, sem_t *gui_init_sem);

#endif