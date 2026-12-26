// server.c - Assignment 8 (Optimized, Scalable & Reliable)
// Changes: session_timeout default 0 (disabled) to stop idle forced disconnects
// that triggered unwanted client auto-reconnect. Added PING/HEARTBEAT handling.
// Cleaner skips timeout logic when disabled. Config driven.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/time.h>
#include <openssl/sha.h>

#define DEFAULT_PORT 5000
#define MAX_CLIENTS 30
#define BUF_SIZE 1024
#define MAX_USERS 100
#define CONFIG_FILE "config.json"

// ===================== Configuration =====================
typedef struct {
    int port;
    int max_clients;
    int session_timeout;
    int recv_timeout;
    int max_failed;
    int lockout_time;
    int heartbeat_interval;
} Config;

Config config = {
    .port = DEFAULT_PORT,
    .max_clients = 20,
    .session_timeout = 0,       // 0 = disabled (prevents idle auto-disconnect/reconnect)
    .recv_timeout = 60,
    .max_failed = 5,
    .lockout_time = 30,
    .heartbeat_interval = 20
};

// ===================== Data Structures =====================
typedef struct {
    char username[32];
    char hash[65];
} User;

typedef struct {
    int sock;
    char username[32];
    int active;
    time_t last_activity;
    time_t connect_time;
} Client;

User users[MAX_USERS];
int user_count = 0;

Client clients[MAX_CLIENTS];
pthread_mutex_t clients_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t users_mutex = PTHREAD_MUTEX_INITIALIZER;

typedef struct {
    char username[32];
    int fail_count;
    time_t lock_until;
} FailInfo;

FailInfo fails[MAX_USERS];
int fail_count = 0;

FILE *security_log = NULL;
volatile int server_running = 1;

// ===================== Utility Functions =====================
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
    for (int i = 0; i < SHA256_DIGEST_LENGTH; i++)
        sprintf(output + (i * 2), "%02x", hash[i]);
    output[64] = '\0';
}

// Simple config loader (supports basic key:value)
void load_config() {
    FILE *f = fopen(CONFIG_FILE, "r");
    if (!f) {
        printf("config.json not found. Using default settings.\n");
        return;
    }
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, "\"port\"")) sscanf(line, "%*[^0-9]%d", &config.port);
        else if (strstr(line, "\"max_clients\"")) sscanf(line, "%*[^0-9]%d", &config.max_clients);
        else if (strstr(line, "\"session_timeout\"")) sscanf(line, "%*[^0-9]%d", &config.session_timeout);
        else if (strstr(line, "\"recv_timeout\"")) sscanf(line, "%*[^0-9]%d", &config.recv_timeout);
        else if (strstr(line, "\"max_failed_attempts\"")) sscanf(line, "%*[^0-9]%d", &config.max_failed);
        else if (strstr(line, "\"lockout_time\"")) sscanf(line, "%*[^0-9]%d", &config.lockout_time);
        else if (strstr(line, "\"heartbeat_interval\"")) sscanf(line, "%*[^0-9]%d", &config.heartbeat_interval);
    }
    fclose(f);
    if (config.max_clients > MAX_CLIENTS) config.max_clients = MAX_CLIENTS;
    printf("Config loaded: port=%d, max_clients=%d, session_timeout=%d\n",
           config.port, config.max_clients, config.session_timeout);
}

// ===================== User Management =====================
void load_users() {
    FILE *f = fopen("users.csv", "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f) && user_count < MAX_USERS) {
        char *u = strtok(line, ",");
        char *h = strtok(NULL, "\n");
        if (u && h) {
            strncpy(users[user_count].username, u, 31);
            strncpy(users[user_count].hash, h, 64);
            user_count++;
        }
    }
    fclose(f);
    printf("Loaded %d users\n", user_count);
}

void save_users() {
    FILE *f = fopen("users.csv", "w");
    if (!f) return;
    for (int i = 0; i < user_count; i++)
        fprintf(f, "%s,%s\n", users[i].username, users[i].hash);
    fclose(f);
    printf("Saved %d users to users.csv\n", user_count);
}

int find_user(const char *username) {
    for (int i = 0; i < user_count; i++)
        if (strcmp(users[i].username, username) == 0) return i;
    return -1;
}

// ===================== Client Management =====================
int is_logged_in(const char *username) {
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < config.max_clients; i++) {
        if (clients[i].active && strcmp(clients[i].username, username) == 0) {
            pthread_mutex_unlock(&clients_mutex);
            return 1;
        }
    }
    pthread_mutex_unlock(&clients_mutex);
    return 0;
}

void remove_client(int idx) {
    if (idx < 0 || idx >= config.max_clients) return;
    pthread_mutex_lock(&clients_mutex);
    if (clients[idx].active) {
        char uname[32];
        strncpy(uname, clients[idx].username, 31);
        close(clients[idx].sock);
        clients[idx].active = 0;
        clients[idx].sock = -1;
        pthread_mutex_unlock(&clients_mutex);

        char msg[128];
        snprintf(msg, sizeof(msg), "Client disconnected / cleaned: %s", uname);
        log_security(msg);

        char leave[BUF_SIZE];
        snprintf(leave, sizeof(leave), "SYSTEM:%s has left\n", uname);
        // broadcast will be called outside if needed
    } else {
        pthread_mutex_unlock(&clients_mutex);
    }
}

// Background cleaner thread - removes inactive / dead clients
void *cleaner_thread(void *arg) {
    while (server_running) {
        sleep(10);  // check every 10 seconds
        // Skip inactivity timeout when session_timeout == 0 (disabled)
        // This prevents unwanted periodic disconnects that trigger client auto-reconnect.
        // Auto-reconnect is intended only for real server restarts / network failures.
        if (config.session_timeout <= 0) {
            continue;
        }
        time_t now = time(NULL);
        pthread_mutex_lock(&clients_mutex);
        for (int i = 0; i < config.max_clients; i++) {
            if (clients[i].active) {
                // Session timeout (only when explicitly enabled via config)
                if (now - clients[i].last_activity > config.session_timeout) {
                    char uname[32];
                    strncpy(uname, clients[i].username, 31);
                    close(clients[i].sock);
                    clients[i].active = 0;
                    clients[i].sock = -1;
                    printf("Session timeout: %s\n", uname);
                }
            }
        }
        pthread_mutex_unlock(&clients_mutex);
    }
    return NULL;
}

// ===================== Messaging =====================
void broadcast(const char *msg, int exclude_sock) {
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < config.max_clients; i++) {
        if (clients[i].active && clients[i].sock != exclude_sock) {
            if (send(clients[i].sock, msg, strlen(msg), MSG_NOSIGNAL) < 0) {
                // Client is dead
                close(clients[i].sock);
                clients[i].active = 0;
                clients[i].sock = -1;
            }
        }
    }
    pthread_mutex_unlock(&clients_mutex);
}

void send_private(const char *target, const char *msg) {
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < config.max_clients; i++) {
        if (clients[i].active && strcmp(clients[i].username, target) == 0) {
            send(clients[i].sock, msg, strlen(msg), MSG_NOSIGNAL);
            break;
        }
    }
    pthread_mutex_unlock(&clients_mutex);
}

void update_userlist() {
    char list[BUF_SIZE] = "USERLIST:";
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < config.max_clients; i++) {
        if (clients[i].active) {
            strcat(list, clients[i].username);
            strcat(list, ",");
        }
    }
    pthread_mutex_unlock(&clients_mutex);
    strcat(list, "\n");
    broadcast(list, -1);
}

// ===================== Fail / Lockout =====================
int is_locked(const char *username) {
    time_t now = time(NULL);
    for (int i = 0; i < fail_count; i++) {
        if (strcmp(fails[i].username, username) == 0) {
            if (now < fails[i].lock_until) return 1;
        }
    }
    return 0;
}

void record_fail(const char *username) {
    for (int i = 0; i < fail_count; i++) {
        if (strcmp(fails[i].username, username) == 0) {
            fails[i].fail_count++;
            if (fails[i].fail_count >= config.max_failed) {
                fails[i].lock_until = time(NULL) + config.lockout_time;
                char msg[128];
                snprintf(msg, sizeof(msg), "Account locked: %s", username);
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

// ===================== Client Handler =====================
void *handle_client(void *arg) {
    int sock = *(int *)arg;
    free(arg);

    // Set receive timeout
    struct timeval tv;
    tv.tv_sec = config.recv_timeout;
    tv.tv_usec = 0;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    char buffer[BUF_SIZE];
    char username[32] = {0};
    int idx = -1;
    int authenticated = 0;

    while (server_running) {
        int n = recv(sock, buffer, BUF_SIZE - 1, 0);
        if (n <= 0) {
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                // timeout - just continue
                continue;
            }
            break; // real disconnect
        }
        buffer[n] = '\0';
        size_t len = strlen(buffer);
        if (len > 0 && buffer[len-1] == '\n') buffer[len-1] = '\0';

        if (!authenticated) {
            // -------- SIGNUP --------
            if (strncmp(buffer, "SIGNUP:", 7) == 0) {
                char user[32]={0}, pass[64]={0};
                if (sscanf(buffer+7, "%31[^:]:%63s", user, pass) != 2 || strlen(user)<3 || strlen(pass)<4) {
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
                    log_security("New user registered");
                    send(sock, "OK:Signup successful. Please login.\n", 36, 0);
                }
                pthread_mutex_unlock(&users_mutex);
                continue;
            }

            // -------- LOGIN --------
            if (strncmp(buffer, "LOGIN:", 6) == 0) {
                char user[32]={0}, pass[64]={0};
                if (sscanf(buffer+6, "%31[^:]:%63s", user, pass) != 2) {
                    send(sock, "ERROR:Invalid login format\n", 27, 0);
                    continue;
                }
                if (is_locked(user)) {
                    send(sock, "ERROR:Account temporarily locked\n", 33, 0);
                    continue;
                }
                if (is_logged_in(user)) {
                    send(sock, "ERROR:User already logged in\n", 29, 0);
                    log_security("Duplicate login blocked");
                    continue;
                }

                int uidx = find_user(user);
                char hash[65];
                sha256_hex(pass, hash);

                if (uidx >= 0 && strcmp(users[uidx].hash, hash) == 0) {
                    pthread_mutex_lock(&clients_mutex);
                    for (int i = 0; i < config.max_clients; i++) {
                        if (!clients[i].active) {
                            clients[i].sock = sock;
                            strncpy(clients[i].username, user, 31);
                            clients[i].active = 1;
                            clients[i].last_activity = time(NULL);
                            clients[i].connect_time = time(NULL);
                            idx = i;
                            break;
                        }
                    }
                    pthread_mutex_unlock(&clients_mutex);

                    if (idx == -1) {
                        send(sock, "ERROR:Server full\n", 18, 0);
                        break;
                    }
                    authenticated = 1;
                    strncpy(username, user, 31);
                    reset_fail(user);
                    send(sock, "OK:Login successful\n", 20, 0);
                    log_security("Successful login");

                    char join[BUF_SIZE];
                    snprintf(join, sizeof(join), "SYSTEM:%s has joined\n", user);
                    broadcast(join, sock);
                    update_userlist();
                } else {
                    record_fail(user);
                    send(sock, "ERROR:Invalid username or password\n", 36, 0);
                    log_security("Failed login attempt");
                }
                continue;
            }
            send(sock, "ERROR:Please login or signup first\n", 35, 0);
            continue;
        }

        // -------- Authenticated --------
        clients[idx].last_activity = time(NULL);

        if (strcmp(buffer, "/logout") == 0 || strcmp(buffer, "/quit") == 0) {
            send(sock, "OK:Logged out\n", 14, 0);
            break;
        }

        // Keep-alive / heartbeat (client may send periodically). Do not broadcast.
        if (strcmp(buffer, "PING") == 0 || strcmp(buffer, "/ping") == 0 ||
            strcmp(buffer, "HEARTBEAT") == 0 || strlen(buffer) == 0) {
            // activity already updated; optionally reply
            // send(sock, "PONG\n", 5, 0);  // optional
            continue;
        }

        if (strncmp(buffer, "PRIVATE:", 8) == 0) {
            char target[32]={0}, msg[BUF_SIZE]={0};
            if (sscanf(buffer+8, "%31[^:]:%1023[^\n]", target, msg) == 2) {
                char priv[BUF_SIZE+64];
                snprintf(priv, sizeof(priv), "PRIVATE:%s:%s\n", username, msg);
                send_private(target, priv);
                send(sock, priv, strlen(priv), 0);
            }
        } else {
            if (strlen(buffer) > 500) {
                send(sock, "SYSTEM:Message too long\n", 24, 0);
                continue;
            }
            char out[BUF_SIZE+64];
            snprintf(out, sizeof(out), "%s: %s\n", username, buffer);
            broadcast(out, -1);
        }
    }

    // Cleanup
    if (authenticated && idx >= 0) {
        pthread_mutex_lock(&clients_mutex);
        clients[idx].active = 0;
        close(clients[idx].sock);
        clients[idx].sock = -1;
        pthread_mutex_unlock(&clients_mutex);

        char leave[BUF_SIZE];
        snprintf(leave, sizeof(leave), "SYSTEM:%s has left\n", username);
        broadcast(leave, -1);
        update_userlist();
        log_security("User logged out / disconnected");
    } else {
        close(sock);
    }
    return NULL;
}

// ===================== Signal Handler =====================
void handle_signal(int sig) {
    printf("\nGraceful shutdown initiated...\n");
    server_running = 0;
    save_users();
    if (security_log) {
        log_security("Server shutting down gracefully");
        fclose(security_log);
    }
    // Close all client sockets
    pthread_mutex_lock(&clients_mutex);
    for (int i = 0; i < config.max_clients; i++) {
        if (clients[i].active) {
            close(clients[i].sock);
            clients[i].active = 0;
        }
    }
    pthread_mutex_unlock(&clients_mutex);
    exit(0);
}

// ===================== Main =====================
int main() {
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    load_config();
    security_log = fopen("security_log.txt", "a");
    load_users();

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(config.port);

    if (bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return 1;
    }
    listen(server_fd, 32);

    // Start background cleaner thread
    pthread_t cleaner;
    pthread_create(&cleaner, NULL, cleaner_thread, NULL);
    pthread_detach(cleaner);

    log_security("Optimized server started");
    printf("========================================\n");
    printf("  Assignment 8 - Optimized Chat Server\n");
    printf("  Port: %d | Max Clients: %d\n", config.port, config.max_clients);
    printf("  Press Ctrl+C for graceful shutdown\n");
    printf("========================================\n");

    while (server_running) {
        struct sockaddr_in caddr;
        socklen_t len = sizeof(caddr);
        int *csock = malloc(sizeof(int));
        *csock = accept(server_fd, (struct sockaddr*)&caddr, &len);
        if (*csock < 0) {
            free(csock);
            continue;
        }

        pthread_t tid;
        pthread_create(&tid, NULL, handle_client, csock);
        pthread_detach(tid);
    }

    close(server_fd);
    return 0;
}