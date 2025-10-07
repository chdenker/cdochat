// cochat
//
// Client GUI
//
// Author:      Christopher Denker
// License:     See LICENSE.txt
// Date:        October 2025
//

#include "gui.h"

#include <glib.h>
#include <gtk/gtk.h>

#include <stdbool.h>
#include <string.h>

#define UNUSED(x)   ((void) (x))

static GtkWidget *user_list = NULL;
static GtkWidget *chat_view = NULL;

static bool connected = false;

static void gui_notify_connected(void)
{
    connected = true;
}

static void gui_notify_disconnected(void)
{
    connected = false;
}

static void gui_display_msg(char *username, char *msg)
{
    if (chat_view != NULL && msg != NULL) {
        char *line;
        if (username) {
            line = g_strdup_printf("<%s> %s\n", username, msg);
        } else {
            line = g_strdup_printf("%s\n", msg);
        }

        // Get the buffer and insert at the end
        GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(chat_view));
        GtkTextIter end_iter;
        gtk_text_buffer_get_end_iter(buffer, &end_iter);
        gtk_text_buffer_insert(buffer, &end_iter, line, -1);

        g_free(line);   // TODO: necessary?
    }
    if (username) {
        free(username);
    }
    free(msg);
}

static void gui_add_user(char *username)
{
    if (user_list != NULL && username != NULL) {
        gtk_list_box_append(GTK_LIST_BOX(user_list), gtk_label_new(username));
    }
    free(username);
}

static void gui_remove_user(char *username)
{
    if (user_list != NULL && username != NULL) {
        GtkWidget *row = gtk_widget_get_first_child(user_list);
        while (row != NULL) {
            GtkWidget *label = gtk_list_box_row_get_child(GTK_LIST_BOX_ROW(row));
            const char *label_text = gtk_label_get_text(GTK_LABEL(label));
            if (label_text != NULL && (strcmp(label_text, username) == 0)) {
                gtk_list_box_remove(GTK_LIST_BOX(user_list), row);
                break;
            }
            row = gtk_widget_get_next_sibling(row);
        }
    }
    free(username);
}

// Callback for the Send button
static void gui_cb_on_send_clicked(GtkButton *button, gpointer user_data)
{
    UNUSED(button);
    
    GtkEditable *editable = GTK_EDITABLE(user_data);
    const gchar *text = gtk_editable_get_text(editable);

    if (!connected) {
        gui_display_msg(NULL, strdup("* Error: No connection to a server"));
        gtk_editable_set_text(editable, "");
        return;
    }

    if (text != NULL && *text != '\0') {
        char *msg_text = strdup(text);
        cl_pres_send_msg(msg_text);
        gtk_editable_set_text(editable, "");
    }
    // g_free(text);    // TODO: Does this leak memory if not free'd?
}

static void gui_cb_on_entry_activate(GtkEntry *entry, gpointer user_data)
{
    UNUSED(entry);

    // Simulate clicking the Send button by calling the same callback
    gui_cb_on_send_clicked(NULL, user_data);
}

static void gui_activate(GtkApplication *app, gpointer user_data)
{
    sem_t *gui_init_sem = (sem_t *) user_data;

    // Main window
    GtkWidget *window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(window), "PrimitiveChat");
    gtk_window_set_default_size(GTK_WINDOW(window), 600, 400);

    // Main horizontal box: left (chat), right (users)
    GtkWidget *main_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_window_set_child(GTK_WINDOW(window), main_box);

    // Left: vertical box for chat display and input
    GtkWidget *chat_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_box_append(GTK_BOX(main_box), chat_vbox);

    // Chat display (GtkTextView, non-editable, scrollable)
    GtkWidget *scrolled = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scrolled, TRUE);
    gtk_widget_set_hexpand(scrolled, TRUE);
    gtk_box_append(GTK_BOX(chat_vbox), scrolled);

    chat_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(chat_view), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(chat_view), FALSE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), chat_view);

    // Chat input area (horizontal box)
    GtkWidget *input_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_box_append(GTK_BOX(chat_vbox), input_hbox);

    // Entry for chat message (bottom left & center)
    GtkWidget *chat_entry = gtk_entry_new();
    gtk_widget_set_hexpand(chat_entry, TRUE);
    gtk_box_append(GTK_BOX(input_hbox), chat_entry);

    // Send button (bottom right)
    GtkWidget *send_button = gtk_button_new_with_label("Send");
    gtk_box_append(GTK_BOX(input_hbox), send_button);

    // Connect send button
    g_signal_connect(send_button, "clicked", G_CALLBACK(gui_cb_on_send_clicked), chat_entry);

    // Connect Enter key in entry to send callback
    g_signal_connect(chat_entry, "activate", G_CALLBACK(gui_cb_on_entry_activate), chat_entry);

    // Right: user list (vertical box)
    GtkWidget *user_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_widget_set_size_request(user_vbox, 150, -1); // Fixed width for user list
    gtk_box_append(GTK_BOX(main_box), user_vbox);

    GtkWidget *user_label = gtk_label_new("Users");
    gtk_box_append(GTK_BOX(user_vbox), user_label);

    user_list = gtk_list_box_new();
    gtk_box_append(GTK_BOX(user_vbox), user_list);

    gtk_window_present(GTK_WINDOW(window));

    // Signal that GUI ops are registered and GUI is initialized
    sem_post(gui_init_sem);
}

void gui_init(int argc, char **argv, sem_t *gui_init_sem)
{
    cl_pres_display_msg = gui_display_msg;
    cl_pres_add_user = gui_add_user;
    cl_pres_remove_user = gui_remove_user;
    cl_pres_notify_connected = gui_notify_connected;
    cl_pres_notify_disconnected = gui_notify_disconnected;
    
    GtkApplication *app;
    
    app = gtk_application_new(NULL, G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(gui_activate), gui_init_sem);
    g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
}