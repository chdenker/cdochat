// cdochat
//
// Client GUI
//
// Author:      Christopher Denker
// License:     See LICENSE.txt
// Date:        October 2025
//

#ifndef GUI_H
#define GUI_H

#include <semaphore.h>

typedef struct gui_startup_params {
    int argc;
    char **argv;
    sem_t gui_init_sem;
} GUI_Startup_Params;

typedef struct ui_ops {
    void (*display_msg)(char *username, char *msg);
    void (*send_msg)(char *msg);
    void (*add_user)(char *username);
    void (*remove_user)(char *username);
    void (*notify_connected)(void);
    void (*notify_disconnected)(void);
} UI_OPS;

typedef struct client_presenter {
    UI_OPS ui_ops;
    void *client_data;
} ClientPresenter;

extern ClientPresenter cl_pres;

#define cl_pres_display_msg             cl_pres.ui_ops.display_msg
#define cl_pres_send_msg                cl_pres.ui_ops.send_msg
#define cl_pres_add_user                cl_pres.ui_ops.add_user
#define cl_pres_remove_user             cl_pres.ui_ops.remove_user
#define cl_pres_notify_connected        cl_pres.ui_ops.notify_connected
#define cl_pres_notify_disconnected     cl_pres.ui_ops.notify_disconnected

void gui_init(int argc, char **argv, sem_t *gui_init_sem);

#endif