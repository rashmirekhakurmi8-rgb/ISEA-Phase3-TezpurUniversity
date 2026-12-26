#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define PORT 5000
#define BUF_SIZE 1024

// Global widgets
GtkWidget *window;
GtkWidget *chat_view;
GtkWidget *msg_entry;
GtkWidget *users_list;
GtkWidget *status_label;
GtkWidget *connect_btn;
GtkWidget *send_btn;
GtkWidget *username_entry;
GtkWidget *ip_entry;

int sock = -1;
int running = 0;
char username[32] = {0};
pthread_t recv_thread;

// Forward declarations
void append_message(const char *msg);
void *receive_messages(void *arg);
void on_connect_clicked(GtkButton *button, gpointer user_data);
void on_send_clicked(GtkButton *button, gpointer user_data);
void on_disconnect(void);

// ===================== Append message to chat =====================
void append_message(const char *msg) {
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(chat_view));
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buffer, &end);
    gtk_text_buffer_insert(buffer, &end, msg, -1);
    gtk_text_buffer_insert(buffer, &end, "\n", -1);

    // Auto scroll
    gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(chat_view), &end, 0.0, FALSE, 0.0, 0.0);
}

// ===================== Receive thread =====================
void *receive_messages(void *arg) {
    char buffer[BUF_SIZE];
    while (running) {
        int n = recv(sock, buffer, BUF_SIZE - 1, 0);
        if (n <= 0) {
            running = 0;
            gdk_threads_add_idle((GSourceFunc)on_disconnect, NULL);
            break;
        }
        buffer[n] = '\0';

        // Remove trailing newline
        size_t len = strlen(buffer);
        if (len > 0 && buffer[len-1] == '\n') buffer[len-1] = '\0';

        // Update GUI from main thread
        char *msg_copy = g_strdup(buffer);
        gdk_threads_add_idle((GSourceFunc)append_message, msg_copy);
    }
    return NULL;
}

// Helper to free the duplicated string after append
gboolean append_message_idle(gpointer data) {
    append_message((char *)data);
    g_free(data);
    return G_SOURCE_REMOVE;
}

// ===================== Connect Button =====================
void on_connect_clicked(GtkButton *button, gpointer user_data) {
    const char *user = gtk_entry_get_text(GTK_ENTRY(username_entry));
    const char *ip   = gtk_entry_get_text(GTK_ENTRY(ip_entry));

    if (strlen(user) == 0) {
        gtk_label_set_text(GTK_LABEL(status_label), "Status: Username cannot be empty");
        return;
    }

    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        gtk_label_set_text(GTK_LABEL(status_label), "Status: Socket creation failed");
        return;
    }

    struct sockaddr_in server_addr = {0};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(PORT);

    if (inet_pton(AF_INET, ip, &server_addr.sin_addr) <= 0) {
        gtk_label_set_text(GTK_LABEL(status_label), "Status: Invalid IP address");
        close(sock);
        return;
    }

    if (connect(sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        gtk_label_set_text(GTK_LABEL(status_label), "Status: Connection refused");
        close(sock);
        return;
    }

    // Send login
    char login_msg[BUF_SIZE];
    snprintf(login_msg, sizeof(login_msg), "LOGIN:%s\n", user);
    send(sock, login_msg, strlen(login_msg), 0);

    // Wait for response
    char response[BUF_SIZE];
    int n = recv(sock, response, BUF_SIZE - 1, 0);
    if (n <= 0 || strncmp(response, "OK:", 3) != 0) {
        gtk_label_set_text(GTK_LABEL(status_label), "Status: Login failed");
        close(sock);
        return;
    }

    strncpy(username, user, sizeof(username) - 1);
    running = 1;

    gtk_label_set_text(GTK_LABEL(status_label), "Status: Connected");
    gtk_widget_set_sensitive(connect_btn, FALSE);
    gtk_widget_set_sensitive(send_btn, TRUE);
    gtk_widget_set_sensitive(msg_entry, TRUE);

    // Start receive thread
    pthread_create(&recv_thread, NULL, receive_messages, NULL);
    pthread_detach(recv_thread);

    append_message("=== Connected to server ===");
}

// ===================== Send Button =====================
void on_send_clicked(GtkButton *button, gpointer user_data) {
    if (!running) return;

    const char *text = gtk_entry_get_text(GTK_ENTRY(msg_entry));
    if (strlen(text) == 0) return;

    char out[BUF_SIZE + 2];
    snprintf(out, sizeof(out), "%s\n", text);
    send(sock, out, strlen(out), 0);

    gtk_entry_set_text(GTK_ENTRY(msg_entry), "");
}

// ===================== Disconnect =====================
void on_disconnect(void) {
    running = 0;
    if (sock >= 0) {
        close(sock);
        sock = -1;
    }
    gtk_label_set_text(GTK_LABEL(status_label), "Status: Disconnected");
    gtk_widget_set_sensitive(connect_btn, TRUE);
    gtk_widget_set_sensitive(send_btn, FALSE);
    gtk_widget_set_sensitive(msg_entry, FALSE);
    append_message("=== Disconnected ===");
}

// ===================== Window close =====================
gboolean on_window_close(GtkWidget *widget, GdkEvent *event, gpointer data) {
    on_disconnect();
    gtk_main_quit();
    return FALSE;
}

// ===================== Build GUI =====================
void create_gui() {
    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), "C GUI Chat Client");
    gtk_window_set_default_size(GTK_WINDOW(window), 700, 500);
    g_signal_connect(window, "delete-event", G_CALLBACK(on_window_close), NULL);

    GtkWidget *main_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    gtk_container_add(GTK_CONTAINER(window), main_box);
    gtk_container_set_border_width(GTK_CONTAINER(main_box), 10);

    // ===== Login Frame =====
    GtkWidget *login_frame = gtk_frame_new("Login");
    gtk_box_pack_start(GTK_BOX(main_box), login_frame, FALSE, FALSE, 0);

    GtkWidget *login_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_container_add(GTK_CONTAINER(login_frame), login_box);
    gtk_container_set_border_width(GTK_CONTAINER(login_box), 5);

    gtk_box_pack_start(GTK_BOX(login_box), gtk_label_new("Username:"), FALSE, FALSE, 0);
    username_entry = gtk_entry_new();
    gtk_box_pack_start(GTK_BOX(login_box), username_entry, TRUE, TRUE, 0);

    gtk_box_pack_start(GTK_BOX(login_box), gtk_label_new("Server IP:"), FALSE, FALSE, 0);
    ip_entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(ip_entry), "10.0.0.1");
    gtk_box_pack_start(GTK_BOX(login_box), ip_entry, TRUE, TRUE, 0);

    connect_btn = gtk_button_new_with_label("Connect");
    g_signal_connect(connect_btn, "clicked", G_CALLBACK(on_connect_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(login_box), connect_btn, FALSE, FALSE, 0);

    // ===== Chat Area =====
    GtkWidget *chat_frame = gtk_frame_new("Chat");
    gtk_box_pack_start(GTK_BOX(main_box), chat_frame, TRUE, TRUE, 0);

    GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(chat_frame), scrolled);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);

    chat_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(chat_view), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(chat_view), GTK_WRAP_WORD_CHAR);
    gtk_container_add(GTK_CONTAINER(scrolled), chat_view);

    // ===== Message Input =====
    GtkWidget *input_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_box_pack_start(GTK_BOX(main_box), input_box, FALSE, FALSE, 0);

    msg_entry = gtk_entry_new();
    gtk_widget_set_sensitive(msg_entry, FALSE);
    gtk_box_pack_start(GTK_BOX(input_box), msg_entry, TRUE, TRUE, 0);
    g_signal_connect(msg_entry, "activate", G_CALLBACK(on_send_clicked), NULL);

    send_btn = gtk_button_new_with_label("Send");
    gtk_widget_set_sensitive(send_btn, FALSE);
    g_signal_connect(send_btn, "clicked", G_CALLBACK(on_send_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(input_box), send_btn, FALSE, FALSE, 0);

    // ===== Status =====
    status_label = gtk_label_new("Status: Disconnected");
    gtk_box_pack_start(GTK_BOX(main_box), status_label, FALSE, FALSE, 0);

    gtk_widget_show_all(window);
}

// ===================== Main =====================
int main(int argc, char *argv[]) {
    gtk_init(&argc, &argv);

    create_gui();

    gtk_main();
    return 0;
}