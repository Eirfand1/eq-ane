#pragma once

#define IPC_MAX_CLIENTS 8

struct ipc_client {
    int fd;
    char buf[65536];
    int buf_len;
};

struct ipc_server {
    int listen_fd;
    char path[256];
    struct ipc_client clients[IPC_MAX_CLIENTS];
    void (*on_message)(const char *msg, int len, int client_fd, void *ud);
    void *ud;
};

int  ipc_server_init(struct ipc_server *s, const char *path);
int  ipc_server_poll(struct ipc_server *s, int timeout_ms);
void ipc_server_set_handler(struct ipc_server *s, void (*on_message)(const char *msg, int len, int client_fd, void *ud), void *ud);
void ipc_server_reply(struct ipc_server *s, int client_fd, const char *msg, int len);
void ipc_server_destroy(struct ipc_server *s);
