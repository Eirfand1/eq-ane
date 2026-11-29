#pragma once

#include <poll.h>

#define HTTP_MAX_CLIENTS 16

/* Client types */
#define CLIENT_NONE 0
#define CLIENT_HTTP 1
#define CLIENT_SSE  2

struct http_client {
	int fd;
	int type;
	char buf[8192];
	int buf_len;
};

struct http_server {
	int listen_fd;
	int port;
	const char *webroot;
	struct http_client clients[HTTP_MAX_CLIENTS];
	void (*on_message)(const char *msg, int len, void *ud);
	void *ud;
};

int  http_server_init(struct http_server *s, int port, const char *webroot);
int  http_server_poll(struct http_server *s, int timeout_ms);
void http_server_broadcast(struct http_server *s, const char *msg, int len);
void http_server_set_handler(struct http_server *s, void (*on_message)(const char *msg, int len, void *ud), void *ud);
void http_server_destroy(struct http_server *s);
