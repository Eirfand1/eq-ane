#include "ipc.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>

static void set_nonblock(int fd) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}

static void ipc_close_client(struct ipc_client *c) {
    if (c->fd > 0) close(c->fd);
    c->fd = 0;
    c->buf_len = 0;
}

int ipc_server_init(struct ipc_server *s, const char *path) {
    memset(s, 0, sizeof(*s));
    snprintf(s->path, sizeof(s->path), "%s", path);
    unlink(path);

    s->listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s->listen_fd < 0) return -1;

    set_nonblock(s->listen_fd);

    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);

    if (bind(s->listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(s->listen_fd);
        return -1;
    }
    listen(s->listen_fd, 4);
    return 0;
}

void ipc_server_set_handler(struct ipc_server *s,
    void (*on_message)(const char *msg, int len, int client_fd, void *ud), void *ud)
{
    s->on_message = on_message;
    s->ud = ud;
}

int ipc_server_poll(struct ipc_server *s, int timeout_ms) {
    struct pollfd fds[1 + IPC_MAX_CLIENTS];
    int slot_map[IPC_MAX_CLIENTS];
    int nfds = 0;

    fds[nfds].fd = s->listen_fd;
    fds[nfds].events = POLLIN;
    nfds++;

    for (int i = 0; i < IPC_MAX_CLIENTS; i++) {
        if (s->clients[i].fd > 0) {
            slot_map[nfds - 1] = i;
            fds[nfds].fd = s->clients[i].fd;
            fds[nfds].events = POLLIN;
            nfds++;
        }
    }

    int ret = poll(fds, nfds, timeout_ms);
    if (ret <= 0) return ret;

    if (fds[0].revents & POLLIN) {
        int cfd = accept(s->listen_fd, NULL, NULL);
        if (cfd >= 0) {
            set_nonblock(cfd);
            int placed = 0;
            for (int i = 0; i < IPC_MAX_CLIENTS; i++) {
                if (s->clients[i].fd == 0) {
                    s->clients[i].fd = cfd;
                    s->clients[i].buf_len = 0;
                    placed = 1;
                    break;
                }
            }
            if (!placed) close(cfd);
        }
    }

    for (int fi = 1; fi < nfds; fi++) {
        struct ipc_client *c = &s->clients[slot_map[fi - 1]];

        if (fds[fi].revents & (POLLERR | POLLHUP)) {
            ipc_close_client(c);
            continue;
        }
        if (!(fds[fi].revents & POLLIN)) continue;

        int space = (int)sizeof(c->buf) - c->buf_len - 1;
        if (space <= 0) { ipc_close_client(c); continue; }
        int n = read(c->fd, c->buf + c->buf_len, space);
        if (n <= 0) { ipc_close_client(c); continue; }
        c->buf_len += n;
        c->buf[c->buf_len] = 0;

        char *line;
        while ((line = memchr(c->buf, '\n', c->buf_len))) {
            int len = (int)(line - c->buf);
            if (s->on_message && len > 0)
                s->on_message(c->buf, len, c->fd, s->ud);
            int consumed = len + 1;
            memmove(c->buf, c->buf + consumed, c->buf_len - consumed);
            c->buf_len -= consumed;
        }
    }
    return ret;
}

void ipc_server_reply(struct ipc_server *s, int client_fd, const char *msg, int len) {
    (void)s;
    send(client_fd, msg, len, MSG_NOSIGNAL);
    send(client_fd, "\n", 1, MSG_NOSIGNAL);
}

void ipc_server_destroy(struct ipc_server *s) {
    for (int i = 0; i < IPC_MAX_CLIENTS; i++)
        ipc_close_client(&s->clients[i]);
    if (s->listen_fd > 0) close(s->listen_fd);
    s->listen_fd = 0;
    unlink(s->path);
}
