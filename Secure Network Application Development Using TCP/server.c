// server.c - Assignment 7 Secure Version
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <openssl/sha.h>

#define PORT 5000
#define MAX_CLIENTS 20
#define BUF_SIZE 1024
#define MAX_USERS 100
#define SESSION_TIMEOUT 300   // 5 minutes
#define MAX_FAILED 5
#define LOCKOUT_TIME 30       // seconds

typedef struct {
    char username[32];
    char hash[65];            // SHA-256 hex
} User;

typedef struct {
    int sock;
    char username[32];
    int active;
    time_t last_activity;
} Client;

User users[MAX_USERS];
int user_count = 0;

Client clients[MAX_CLIENTS];
pthread_mutex_t clients_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t users_mutex = PTHREAD_MUTEX_INITIALIZER;

// Failed login tracking
typedef struct {
    char username[32];
    int fail_count;
    time_t lock_until;
} FailInfo;

FailInfo fails[MAX_USERS];
int fail_count = 0;

FILE *security_log = NULL;

void log_security(const char *msg) {
    time_t now = time(NULL);
    char tbuf[64];
    strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M:%S", localtime(&now));
    if (security_log) {
        fprintf(security_log, "[%s] %s\n", tbuf, msg);
        fflush(security_log);
    }
    printf("[%s] %s\n", tbuf, msg);
}

void sha256_hex(const char *input, char *output) {
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256((unsigned char*)input, strlen(input), hash);
    for (int i = 0; i < SHA256_DIGEST_LENGTH; i++) {
        sprintf(output + (i * 2), "%02x", hash[i]);
    }
    output[64] = '\0';
}

void load_users() {
    FILE *f = fopen("users.csv", "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f) && user_count < MAX_USERS) {
        char *user = strtok(line, ",");
        char *hash = strtok(NULL, "\n");
        if (user && hash) {
            strncpy(users[user_count].username, user, 31);
            strncpy(users[user_count].hash, hash, 64);
            user_count++;
        }
    }
    fclose(f);
    printf("Loaded %d users from users.csv\n", user_count);
}

void save_users() {
    FILE *f = fopen("users.csv", "w");
    if (!f) return;
    for (int i = 0; i < user_count; i++) {
        fprintf(f, "%s,%s\n", users[i].username, users[i].hash);
    }
    fclose(f);
    printf("Saved %d users to users.csv\n", user_count);
}

int find_user(const char *username) {
    for (int i = 0; i < user_count; i++) {
        if (strcmp(users[i].username, username) == 0) return i;
    }
    return -1;
}

int is_logged_in(const char *username) {
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && strcmp(clients[i].username, username) == 0) {
            pthread_mutex_unlock(&clients_mutex);
            return 1;
        }
    }
    pthread_mutex_unlock(&clients_mutex);
    return 0;
}

int is_locked(const char *username) {
    time_t now = time(NULL);
    for (int i = 0; i < fail_count; i++) {
        if (strcmp(fails[i].username, username) == 0) {
            if (now < fails[i].lock_until) return 1;
            if (fails[i].fail_count >= MAX_FAILED) {
                fails[i].fail_count = 0; // reset after lockout
            }
        }
    }
    return 0;
}

void record_fail(const char *username) {
    for (int i = 0; i < fail_count; i++) {
        if (strcmp(fails[i].username, username) == 0) {
            fails[i].fail_count++;
            if (fails[i].fail_count >= MAX_FAILED) {
                fails[i].lock_until = time(NULL) + LOCKOUT_TIME;
                char msg[128];
                snprintf(msg, sizeof(msg), "Account locked due to failed logins: %s", username);
                log_security(msg);
            }
            return;
        }
    }
    if (fail_count < MAX_USERS) {
        strncpy(fails[fail_count].username, username, 31);
        fails[fail_count].fail_count = 1;
        fails[fail_count].lock_until = 0;
        fail_count++;
    }
}

void reset_fail(const char *username) {
    for (int i = 0; i < fail_count; i++) {
        if (strcmp(fails[i].username, username) == 0) {
            fails[i].fail_count = 0;
            fails[i].lock_until = 0;
            return;
        }
    }
}

void broadcast(const char *msg, int exclude_sock) {
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && clients[i].sock != exclude_sock) {
            send(clients[i].sock, msg, strlen(msg), 0);
        }
    }
    pthread_mutex_unlock(&clients_mutex);
}

void send_private(const char *target, const char *msg) {
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && strcmp(clients[i].username, target) == 0) {
            send(clients[i].sock, msg, strlen(msg), 0);
            break;
        }
    }
    pthread_mutex_unlock(&clients_mutex);
}

void update_userlist() {
    char list[BUF_SIZE] = "USERLIST:";
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active) {
            strcat(list, clients[i].username);
            strcat(list, ",");
        }
    }
    pthread_mutex_unlock(&clients_mutex);
    strcat(list, "\n");
    broadcast(list, -1);
}

void *handle_client(void *arg) {
    int sock = *(int *)arg;
    free(arg);
    char buffer[BUF_SIZE];
    char username[32] = {0};
    int idx = -1;
    int authenticated = 0;

    while (1) {
        int n = recv(sock, buffer, BUF_SIZE - 1, 0);
        if (n <= 0) break;
        buffer[n] = '\0';

        // Remove trailing newline
        size_t len = strlen(buffer);
        if (len > 0 && buffer[len-1] == '\n') buffer[len-1] = '\0';

        if (!authenticated) {
            // ===== SIGNUP =====
            if (strncmp(buffer, "SIGNUP:", 7) == 0) {
                char user[32] = {0}, pass[64] = {0};
                if (sscanf(buffer + 7, "%31[^:]:%63s", user, pass) != 2 ||
                    strlen(user) < 3 || strlen(pass) < 4) {
                    send(sock, "ERROR:Invalid username/password\n", 32, 0);
                    continue;
                }
                if (find_user(user) >= 0) {
                    send(sock, "ERROR:Username already exists\n", 30, 0);
                    continue;
                }
                pthread_mutex_lock(&users_mutex);
                if (user_count < MAX_USERS) {
                    strncpy(users[user_count].username, user, 31);
                    sha256_hex(pass, users[user_count].hash);
                    user_count++;
                    save_users();
                    char msg[128];
                    snprintf(msg, sizeof(msg), "New user registered: %s", user);
                    log_security(msg);
                    send(sock, "OK:Signup successful. Please login.\n", 36, 0);
                } else {
                    send(sock, "ERROR:User database full\n", 25, 0);
                }
                pthread_mutex_unlock(&users_mutex);
                continue;
            }

            // ===== LOGIN =====
            if (strncmp(buffer, "LOGIN:", 6) == 0) {
                char user[32] = {0}, pass[64] = {0};
                if (sscanf(buffer + 6, "%31[^:]:%63s", user, pass) != 2) {
                    send(sock, "ERROR:Invalid login format\n", 27, 0);
                    continue;
                }
                if (strlen(user) == 0 || strlen(pass) == 0) {
                    send(sock, "ERROR:Empty username or password\n", 33, 0);
                    continue;
                }
                if (is_locked(user)) {
                    send(sock, "ERROR:Account temporarily locked. Try later.\n", 46, 0);
                    continue;
                }
                if (is_logged_in(user)) {
                    send(sock, "ERROR:User already logged in\n", 29, 0);
                    char msg[128];
                    snprintf(msg, sizeof(msg), "Duplicate login attempt blocked: %s", user);
                    log_security(msg);
                    continue;
                }

                int uidx = find_user(user);
                char hash[65];
                sha256_hex(pass, hash);

                if (uidx >= 0 && strcmp(users[uidx].hash, hash) == 0) {
                    // Success
                    pthread_mutex_lock(&clients_mutex);
                    for (int i = 0; i < MAX_CLIENTS; i++) {
                        if (!clients[i].active) {
                            clients[i].sock = sock;
                            strncpy(clients[i].username, user, 31);
                            clients[i].active = 1;
                            clients[i].last_activity = time(NULL);
                            idx = i;
                            break;
                        }
                    }
                    pthread_mutex_unlock(&clients_mutex);

                    if (idx == -1) {
                        send(sock, "ERROR:Server full\n", 18, 0);
                        continue;
                    }
                    authenticated = 1;
                    strncpy(username, user, 31);
                    reset_fail(user);
                    send(sock, "OK:Login successful\n", 20, 0);

                    char msg[128];
                    snprintf(msg, sizeof(msg), "Successful login: %s", user);
                    log_security(msg);

                    char join_msg[BUF_SIZE];
                    snprintf(join_msg, sizeof(join_msg), "SYSTEM:%s has joined\n", user);
                    broadcast(join_msg, sock);
                    update_userlist();
                } else {
                    record_fail(user);
                    send(sock, "ERROR:Invalid username or password\n", 36, 0);
                    char msg[128];
                    snprintf(msg, sizeof(msg), "Failed login attempt: %s", user);
                    log_security(msg);
                }
                continue;
            }
            send(sock, "ERROR:Please login or signup first\n", 35, 0);
            continue;
        }

        // ===== Authenticated messages =====
        clients[idx].last_activity = time(NULL);

        // Session timeout check
        if (time(NULL) - clients[idx].last_activity > SESSION_TIMEOUT) {
            send(sock, "SYSTEM:Session timed out due to inactivity\n", 44, 0);
            break;
        }

        if (strcmp(buffer, "/logout") == 0 || strcmp(buffer, "/quit") == 0) {
            send(sock, "OK:Logged out\n", 14, 0);
            break;
        }

        if (strncmp(buffer, "PRIVATE:", 8) == 0) {
            char target[32] = {0}, msg[BUF_SIZE] = {0};
            if (sscanf(buffer + 8, "%31[^:]:%1023[^\n]", target, msg) == 2) {
                char priv[BUF_SIZE + 64];
                snprintf(priv, sizeof(priv), "PRIVATE:%s:%s\n", username, msg);
                send_private(target, priv);
                send(sock, priv, strlen(priv), 0);
            }
        } else {
            // Input validation - reject oversized
            if (strlen(buffer) > 500) {
                send(sock, "SYSTEM:Message too long\n", 24, 0);
                continue;
            }
            char out[BUF_SIZE + 64];
            snprintf(out, sizeof(out), "%s: %s\n", username, buffer);
            broadcast(out, -1);
        }
    }

    // Cleanup
    if (authenticated && idx >= 0) {
        pthread_mutex_lock(&clients_mutex);
        clients[idx].active = 0;
        pthread_mutex_unlock(&clients_mutex);

        char leave_msg[BUF_SIZE];
        snprintf(leave_msg, sizeof(leave_msg), "SYSTEM:%s has left\n", username);
        broadcast(leave_msg, -1);
        update_userlist();

        char msg[128];
        snprintf(msg, sizeof(msg), "User logged out: %s", username);
        log_security(msg);
    }
    close(sock);
    return NULL;
}

void handle_signal(int sig) {
    printf("\nShutting down server...\n");
    save_users();
    if (security_log) {
        log_security("Server shutting down");
        fclose(security_log);
    }
    exit(0);
}

int main() {
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    security_log = fopen("security_log.txt", "a");
    load_users();

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(PORT);

    bind(server_fd, (struct sockaddr *)&addr, sizeof(addr));
    listen(server_fd, 10);

    log_security("Secure chat server started on port 5000");
    printf("Secure Chat Server running on port %d\n", PORT);
    printf("Press Ctrl+C to stop and auto-save users.csv + security_log.txt\n");

    while (1) {
        struct sockaddr_in client_addr;
        socklen_t len = sizeof(client_addr);
        int *client_sock = malloc(sizeof(int));
        *client_sock = accept(server_fd, (struct sockaddr *)&client_addr, &len);
        if (*client_sock < 0) { free(client_sock); continue; }

        pthread_t tid;
        pthread_create(&tid, NULL, handle_client, client_sock);
        pthread_detach(tid);
    }
    return 0;
}