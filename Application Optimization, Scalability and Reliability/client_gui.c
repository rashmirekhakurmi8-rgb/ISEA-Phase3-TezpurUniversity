// client_gui.c - Assignment 8 (Optimized + Auto Reconnect) - Fixed
// Bugfix: SO_RCVTIMEO caused n<=0 every few seconds (treated as disconnect).
// Now correctly ignores EAGAIN/EWOULDBLOCK timeouts. Auto-reconnect only on real
// server restart / network failure. Heartbeat keeps connection alive. Session
// timeout disabled by default on server (session_timeout=0).
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>

#define PORT 5000
#define BUF_SIZE 1024
#define RECONNECT_DELAY 3

// Widgets
GtkWidget *window;
GtkWidget *stack;
GtkWidget *username_entry;
GtkWidget *password_entry;
GtkWidget *ip_entry;
GtkWidget *status_label;
GtkWidget *login_btn;
GtkWidget *signup_btn;
GtkWidget *chat_view;
GtkWidget *msg_entry;
GtkWidget *send_btn;
GtkWidget *logout_btn;
GtkWidget *chat_status_label;

int sock = -1;
int running = 0;
int should_reconnect = 0;
int allow_auto_reconnect = 1;  // set to 0 on intentional logout to prevent race
char username[32] = {0};
char password[64] = {0};
char server_ip[64] = "10.0.0.1";
pthread_t recv_thread;
pthread_t reconnect_thread;
guint heartbeat_id = 0;   // g_timeout_add source id for keep-alive

// ===================== Forward Declarations =====================
void append_message(const char *msg);
void switch_to_chat(void);
void switch_to_login(void);
void on_disconnect(void);
int try_connect_and_login(void);
void *receive_messages(void *arg);
void *reconnect_handler(void *arg);

// ===================== Utility =====================
void set_status(const char *text) {
    if (status_label) gtk_label_set_text(GTK_LABEL(status_label), text);
    if (chat_status_label) gtk_label_set_text(GTK_LABEL(chat_status_label), text);
}

void append_message(const char *msg) {
    if (!chat_view) return;
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(chat_view));
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buffer, &end);
    gtk_text_buffer_insert(buffer, &end, msg, -1);
    gtk_text_buffer_insert(buffer, &end, "\n", -1);
    gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(chat_view), &end, 0.0, FALSE, 0.0, 0.0);
}

gboolean append_message_idle(gpointer data) {
    append_message((const char *)data);
    g_free(data);
    return G_SOURCE_REMOVE;
}

gboolean set_status_idle(gpointer data) {
    set_status((const char *)data);
    g_free(data);
    return G_SOURCE_REMOVE;
}

// Periodic keep-alive so server does not idle-timeout the connection.
// Sends PING which server treats as no-op (activity refresh only).
// This prevents the "auto reconnect after time interval" bug.
gboolean send_heartbeat(gpointer data) {
    if (!running || sock < 0) {
        heartbeat_id = 0;
        return G_SOURCE_REMOVE;
    }
    // Non-blocking best-effort send; ignore errors (recv thread will detect real disconnect)
    const char *ping = "PING\n";
    send(sock, ping, 5, MSG_NOSIGNAL);
    return G_SOURCE_CONTINUE;  // keep repeating
}

void start_heartbeat(void) {
    if (heartbeat_id != 0) {
        g_source_remove(heartbeat_id);
        heartbeat_id = 0;
    }
    // every 20 seconds (matches typical heartbeat_interval)
    heartbeat_id = g_timeout_add_seconds(20, send_heartbeat, NULL);
}

gboolean start_heartbeat_idle(gpointer data) {
    start_heartbeat();
    return G_SOURCE_REMOVE;
}

void stop_heartbeat(void) {
    if (heartbeat_id != 0) {
        g_source_remove(heartbeat_id);
        heartbeat_id = 0;
    }
}

// ===================== Network =====================
int connect_to_server(const char *ip) {
    if (sock >= 0) {
        close(sock);
        sock = -1;
    }
    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return -1;

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PORT);
    if (inet_pton(AF_INET, ip, &addr.sin_addr) <= 0) {
        close(sock); sock = -1;
        return -1;
    }

    struct timeval tv = {.tv_sec = 5, .tv_usec = 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(sock); sock = -1;
        return -1;
    }
    return 0;
}

// ===================== Receive Thread =====================
void *receive_messages(void *arg) {
    char buffer[BUF_SIZE];
    while (running) {
        int n = recv(sock, buffer, BUF_SIZE - 1, 0);
        if (n <= 0) {
            // Distinguish timeout (SO_RCVTIMEO) from real disconnect.
            // Timeout is normal when idle; do NOT treat as connection loss.
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
                continue;  // just a receive timeout, keep listening
            }
            // Real disconnect (n==0 or other error)
            running = 0;
            // Only auto-reconnect on unexpected disconnect (server restart / network drop).
            // Intentional logout sets allow_auto_reconnect = 0 to avoid race with close().
            if (allow_auto_reconnect && should_reconnect == 0) {
                should_reconnect = 1;
                pthread_create(&reconnect_thread, NULL, reconnect_handler, NULL);
                pthread_detach(reconnect_thread);
            }
            break;
        }
        buffer[n] = '\0';

        char *line = strtok(buffer, "\n");
        while (line) {
            if (strncmp(line, "USERLIST:", 9) == 0) {
                char *msg = g_strdup_printf("[Online Users] %s", line + 9);
                gdk_threads_add_idle(append_message_idle, msg);
            }
            else if (strncmp(line, "SYSTEM:", 7) == 0) {
                char *msg = g_strdup_printf("*** %s", line + 7);
                gdk_threads_add_idle(append_message_idle, msg);
            }
            else if (strncmp(line, "PRIVATE:", 8) == 0) {
                char sender[32] = {0}, content[BUF_SIZE] = {0};
                if (sscanf(line + 8, "%31[^:]:%1023[^\n]", sender, content) == 2) {
                    char *msg = g_strdup_printf("[Private from %s]: %s", sender, content);
                    gdk_threads_add_idle(append_message_idle, msg);
                }
            }
            else if (strncmp(line, "OK:", 3) == 0 || strncmp(line, "ERROR:", 6) == 0) {
                char *msg = g_strdup(line);
                gdk_threads_add_idle(set_status_idle, msg);
            }
            else {
                char *msg = g_strdup(line);
                gdk_threads_add_idle(append_message_idle, msg);
            }
            line = strtok(NULL, "\n");
        }
    }
    return NULL;
}

// ===================== Auto Reconnect Thread =====================
void *reconnect_handler(void *arg) {
    while (should_reconnect && !running) {
        char *msg = g_strdup("Status: Connection lost. Reconnecting...");
        gdk_threads_add_idle(set_status_idle, msg);

        sleep(RECONNECT_DELAY);

        if (try_connect_and_login()) {
            running = 1;
            should_reconnect = 0;
            allow_auto_reconnect = 1;

            char *okmsg = g_strdup("Status: Reconnected successfully!");
            gdk_threads_add_idle(set_status_idle, okmsg);

            pthread_create(&recv_thread, NULL, receive_messages, NULL);
            pthread_detach(recv_thread);

            // Start keep-alive from main thread context
            gdk_threads_add_idle(start_heartbeat_idle, NULL);

            char *chatmsg = g_strdup("=== Reconnected to server ===");
            gdk_threads_add_idle(append_message_idle, chatmsg);
            break;
        }
    }
    return NULL;
}

// ===================== Login Helper =====================
int try_connect_and_login(void) {
    if (connect_to_server(server_ip) < 0) return 0;

    char msg[BUF_SIZE];
    snprintf(msg, sizeof(msg), "LOGIN:%s:%s\n", username, password);
    if (send(sock, msg, strlen(msg), 0) < 0) {
        close(sock); sock = -1;
        return 0;
    }

    char response[BUF_SIZE];
    int n = recv(sock, response, BUF_SIZE - 1, 0);
    if (n <= 0 || strncmp(response, "OK:", 3) != 0) {
        close(sock); sock = -1;
        return 0;
    }
    return 1;
}

// ===================== Login Button =====================
void on_login_clicked(GtkButton *btn, gpointer data) {
    const char *user = gtk_entry_get_text(GTK_ENTRY(username_entry));
    const char *pass = gtk_entry_get_text(GTK_ENTRY(password_entry));
    const char *ip   = gtk_entry_get_text(GTK_ENTRY(ip_entry));

    if (strlen(user) < 3) {
        set_status("Status: Username too short");
        return;
    }
    if (strlen(pass) < 4) {
        set_status("Status: Password too short");
        return;
    }

    strncpy(username, user, 31);
    strncpy(password, pass, 63);
    strncpy(server_ip, ip, 63);

    if (connect_to_server(ip) < 0) {
        set_status("Status: Connection refused");
        return;
    }

    char msg[BUF_SIZE];
    snprintf(msg, sizeof(msg), "LOGIN:%s:%s\n", user, pass);
    send(sock, msg, strlen(msg), 0);

    char response[BUF_SIZE];
    int n = recv(sock, response, BUF_SIZE - 1, 0);
    if (n <= 0) {
        set_status("Status: Server closed connection");
        close(sock); sock = -1;
        return;
    }
    response[n] = '\0';

    if (strncmp(response, "OK:", 3) == 0) {
        running = 1;
        should_reconnect = 0;
        allow_auto_reconnect = 1;  // enable auto-reconnect for unexpected drops
        set_status("Status: Login successful");
        switch_to_chat();

        pthread_create(&recv_thread, NULL, receive_messages, NULL);
        pthread_detach(recv_thread);
        start_heartbeat();
        append_message("=== Successfully logged in ===");
    } else {
        char *err = strchr(response, ':');
        set_status(err ? err + 1 : response);
        close(sock); sock = -1;
    }
}

// ===================== Sign Up =====================
void on_signup_clicked(GtkButton *btn, gpointer data) {
    const char *user = gtk_entry_get_text(GTK_ENTRY(username_entry));
    const char *pass = gtk_entry_get_text(GTK_ENTRY(password_entry));
    const char *ip   = gtk_entry_get_text(GTK_ENTRY(ip_entry));

    if (strlen(user) < 3 || strlen(pass) < 4) {
        set_status("Status: Username/Password too short");
        return;
    }

    if (connect_to_server(ip) < 0) {
        set_status("Status: Connection refused");
        return;
    }

    char msg[BUF_SIZE];
    snprintf(msg, sizeof(msg), "SIGNUP:%s:%s\n", user, pass);
    send(sock, msg, strlen(msg), 0);

    char response[BUF_SIZE];
    int n = recv(sock, response, BUF_SIZE - 1, 0);
    if (n > 0) {
        response[n] = '\0';
        if (strncmp(response, "OK:", 3) == 0)
            set_status("Status: Signup successful! Now Login.");
        else {
            char *err = strchr(response, ':');
            set_status(err ? err + 1 : response);
        }
    }
    close(sock); sock = -1;
}

// ===================== Send =====================
void on_send_clicked(GtkButton *btn, gpointer data) {
    if (!running || sock < 0) return;
    const char *text = gtk_entry_get_text(GTK_ENTRY(msg_entry));
    if (strlen(text) == 0) return;

    if (strncmp(text, "/msg ", 5) == 0) {
        char target[32] = {0}, content[BUF_SIZE] = {0};
        if (sscanf(text + 5, "%31s %1023[^\n]", target, content) == 2) {
            char out[BUF_SIZE + 64];
            snprintf(out, sizeof(out), "PRIVATE:%s:%s\n", target, content);
            send(sock, out, strlen(out), 0);
        } else {
            append_message("Usage: /msg <username> <message>");
        }
    } else {
        char out[BUF_SIZE + 2];
        snprintf(out, sizeof(out), "%s\n", text);
        send(sock, out, strlen(out), 0);
    }
    gtk_entry_set_text(GTK_ENTRY(msg_entry), "");
}

// ===================== Logout =====================
void on_logout_clicked(GtkButton *btn, gpointer data) {
    allow_auto_reconnect = 0;   // prevent race: recv thread must not start reconnect
    should_reconnect = 0;
    if (running && sock >= 0) {
        send(sock, "/logout\n", 8, 0);
    }
    on_disconnect();
}

void on_disconnect(void) {
    running = 0;
    should_reconnect = 0;
    allow_auto_reconnect = 0;
    stop_heartbeat();
    if (sock >= 0) {
        close(sock);
        sock = -1;
    }
    set_status("Status: Disconnected");
    switch_to_login();
}

// ===================== Page Switch =====================
void switch_to_chat(void) {
    gtk_stack_set_visible_child_name(GTK_STACK(stack), "chat");
    char *title = g_strdup_printf("Secure Chat - %s", username);
    gtk_window_set_title(GTK_WINDOW(window), title);
    g_free(title);
}

void switch_to_login(void) {
    gtk_stack_set_visible_child_name(GTK_STACK(stack), "login");
    gtk_window_set_title(GTK_WINDOW(window), "Secure Chat - Login / Sign Up");
    gtk_entry_set_text(GTK_ENTRY(password_entry), "");
}

// ===================== GUI Creation =====================
void create_gui(void) {
    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), "Secure Chat - Login / Sign Up");
    gtk_window_set_default_size(GTK_WINDOW(window), 720, 540);
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    stack = gtk_stack_new();
    gtk_container_add(GTK_CONTAINER(window), stack);

    // LOGIN PAGE
    GtkWidget *login_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(login_box, 40);
    gtk_widget_set_margin_end(login_box, 40);
    gtk_widget_set_margin_top(login_box, 25);
    gtk_widget_set_margin_bottom(login_box, 25);
    gtk_stack_add_named(GTK_STACK(stack), login_box, "login");

    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title),
        "<span size='x-large' weight='bold'>Secure Multi-Client Chat</span>");
    gtk_box_pack_start(GTK_BOX(login_box), title, FALSE, FALSE, 8);

    GtkWidget *subtitle = gtk_label_new("Assignment 8 - Optimized & Reliable Version");
    gtk_box_pack_start(GTK_BOX(login_box), subtitle, FALSE, FALSE, 4);

    gtk_box_pack_start(GTK_BOX(login_box), gtk_label_new("Username:"), FALSE, FALSE, 0);
    username_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(username_entry), "min 3 characters");
    gtk_box_pack_start(GTK_BOX(login_box), username_entry, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(login_box), gtk_label_new("Password:"), FALSE, FALSE, 0);
    password_entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(password_entry), FALSE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(password_entry), "min 4 characters");
    gtk_box_pack_start(GTK_BOX(login_box), password_entry, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(login_box), gtk_label_new("Server IP:"), FALSE, FALSE, 0);
    ip_entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(ip_entry), "10.0.0.1");
    gtk_box_pack_start(GTK_BOX(login_box), ip_entry, FALSE, FALSE, 0);

    GtkWidget *btn_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_halign(btn_box, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(login_box), btn_box, FALSE, FALSE, 12);

    login_btn = gtk_button_new_with_label("Login");
    g_signal_connect(login_btn, "clicked", G_CALLBACK(on_login_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(btn_box), login_btn, FALSE, FALSE, 0);

    signup_btn = gtk_button_new_with_label("Sign Up");
    g_signal_connect(signup_btn, "clicked", G_CALLBACK(on_signup_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(btn_box), signup_btn, FALSE, FALSE, 0);

    status_label = gtk_label_new("Status: Disconnected");
    gtk_box_pack_start(GTK_BOX(login_box), status_label, FALSE, FALSE, 8);

    // CHAT PAGE
    GtkWidget *chat_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(chat_box, 10);
    gtk_widget_set_margin_end(chat_box, 10);
    gtk_widget_set_margin_top(chat_box, 8);
    gtk_widget_set_margin_bottom(chat_box, 8);
    gtk_stack_add_named(GTK_STACK(stack), chat_box, "chat");

    GtkWidget *scrolled = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scrolled, TRUE);
    gtk_box_pack_start(GTK_BOX(chat_box), scrolled, TRUE, TRUE, 0);

    chat_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(chat_view), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(chat_view), GTK_WRAP_WORD_CHAR);
    gtk_container_add(GTK_CONTAINER(scrolled), chat_view);

    GtkWidget *input_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_pack_start(GTK_BOX(chat_box), input_box, FALSE, FALSE, 4);

    msg_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(msg_entry), "Type message... (/msg user message for private)");
    g_signal_connect(msg_entry, "activate", G_CALLBACK(on_send_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(input_box), msg_entry, TRUE, TRUE, 0);

    send_btn = gtk_button_new_with_label("Send");
    g_signal_connect(send_btn, "clicked", G_CALLBACK(on_send_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(input_box), send_btn, FALSE, FALSE, 0);

    logout_btn = gtk_button_new_with_label("Logout");
    g_signal_connect(logout_btn, "clicked", G_CALLBACK(on_logout_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(input_box), logout_btn, FALSE, FALSE, 0);

    chat_status_label = gtk_label_new("Status: Connected");
    gtk_box_pack_start(GTK_BOX(chat_box), chat_status_label, FALSE, FALSE, 2);

    gtk_stack_set_visible_child_name(GTK_STACK(stack), "login");
    gtk_widget_show_all(window);
}

int main(int argc, char *argv[]) {
    gtk_init(&argc, &argv);
    create_gui();
    gtk_main();
    return 0;
}