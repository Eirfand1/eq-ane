#include "httpserver.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

static void set_nonblock(int fd) {
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}

static void close_client(struct http_client *c) {
	if (c->fd > 0) close(c->fd);
	c->fd = 0;
	c->type = CLIENT_NONE;
	c->buf_len = 0;
}

static const char *mime_for(const char *path) {
	const char *dot = strrchr(path, '.');
	if (!dot) return "application/octet-stream";
	if (!strcmp(dot, ".html")) return "text/html";
	if (!strcmp(dot, ".css"))  return "text/css";
	if (!strcmp(dot, ".js"))   return "application/javascript";
	if (!strcmp(dot, ".json")) return "application/json";
	if (!strcmp(dot, ".png"))  return "image/png";
	if (!strcmp(dot, ".svg"))  return "image/svg+xml";
	return "application/octet-stream";
}

static void serve_file(int fd, const char *raw_path, const char *webroot) {
	if (strstr(raw_path, "..")) goto e404;
	const char *path = raw_path;
	if (!strcmp(path, "/")) path = "/index.html";

	char fpath[1024];
	snprintf(fpath, sizeof(fpath), "%s%s", webroot, path);

	struct stat st;
	if (stat(fpath, &st) || !S_ISREG(st.st_mode)) goto e404;

	FILE *f = fopen(fpath, "rb");
	if (!f) goto e404;

	char hdr[512];
	int hn = snprintf(hdr, sizeof(hdr),
		"HTTP/1.1 200 OK\r\n"
		"Content-Type: %s\r\n"
		"Content-Length: %ld\r\n"
		"Cache-Control: no-cache\r\n"
		"Connection: close\r\n\r\n",
		mime_for(fpath), (long)st.st_size);
	send(fd, hdr, hn, MSG_NOSIGNAL);

	char fbuf[8192];
	size_t r;
	while ((r = fread(fbuf, 1, sizeof(fbuf), f)) > 0)
		send(fd, fbuf, r, MSG_NOSIGNAL);
	fclose(f);
	return;

e404:;
	const char *r404 = "HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\nConnection: close\r\n\r\nNot Found";
	send(fd, r404, strlen(r404), MSG_NOSIGNAL);
}

static void start_sse(int fd) {
	const char *hdr =
		"HTTP/1.1 200 OK\r\n"
		"Content-Type: text/event-stream\r\n"
		"Cache-Control: no-cache\r\n"
		"Connection: keep-alive\r\n"
		"Access-Control-Allow-Origin: *\r\n\r\n";
	send(fd, hdr, strlen(hdr), MSG_NOSIGNAL);
	int flag = 1;
	setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
}

static void handle_post(struct http_client *c, struct http_server *s) {
	/* find body after \r\n\r\n */
	char *body = strstr(c->buf, "\r\n\r\n");
	if (!body) return;
	body += 4;
	int body_len = c->buf_len - (int)(body - c->buf);
	if (body_len <= 0) return;

	/* find Content-Length to know if body is complete */
	const char *cl = strcasestr(c->buf, "Content-Length:");
	if (cl) {
		int expected = atoi(cl + 15);
		if (body_len < expected) return; /* wait for more data */
	}

	if (s->on_message)
		s->on_message(body, body_len, s->ud);

	const char *resp =
		"HTTP/1.1 200 OK\r\n"
		"Content-Type: application/json\r\n"
		"Content-Length: 4\r\n"
		"Access-Control-Allow-Origin: *\r\n"
		"Connection: close\r\n\r\n"
		"{}\r\n";
	send(c->fd, resp, strlen(resp), MSG_NOSIGNAL);
}

static void handle_options(int fd) {
	const char *resp =
		"HTTP/1.1 204 No Content\r\n"
		"Access-Control-Allow-Origin: *\r\n"
		"Access-Control-Allow-Methods: POST, GET, OPTIONS\r\n"
		"Access-Control-Allow-Headers: Content-Type\r\n"
		"Access-Control-Max-Age: 86400\r\n"
		"Connection: close\r\n\r\n";
	send(fd, resp, strlen(resp), MSG_NOSIGNAL);
}

/* ---- public API ---- */

int http_server_init(struct http_server *s, int port, const char *webroot) {
	memset(s, 0, sizeof(*s));
	s->port = port;
	s->webroot = webroot;

	s->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
	if (s->listen_fd < 0) return -1;

	int opt = 1;
	setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
	set_nonblock(s->listen_fd);

	struct sockaddr_in addr = {
		.sin_family = AF_INET,
		.sin_port = htons(port),
		.sin_addr.s_addr = INADDR_ANY
	};
	if (bind(s->listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		close(s->listen_fd);
		return -1;
	}
	listen(s->listen_fd, 16);
	return 0;
}

void http_server_set_handler(struct http_server *s,
	void (*on_message)(const char *msg, int len, void *ud), void *ud)
{
	s->on_message = on_message;
	s->ud = ud;
}

int http_server_poll(struct http_server *s, int timeout_ms) {
	struct pollfd fds[1 + HTTP_MAX_CLIENTS];
	int slot_map[HTTP_MAX_CLIENTS];
	int nfds = 0;

	fds[nfds].fd = s->listen_fd;
	fds[nfds].events = POLLIN;
	nfds++;

	for (int i = 0; i < HTTP_MAX_CLIENTS; i++) {
		if (s->clients[i].fd > 0) {
			slot_map[nfds - 1] = i;
			fds[nfds].fd = s->clients[i].fd;
			fds[nfds].events = POLLIN;
			nfds++;
		}
	}

	int ret = poll(fds, nfds, timeout_ms);
	if (ret <= 0) return ret;

	/* accept new connections */
	if (fds[0].revents & POLLIN) {
		int cfd = accept(s->listen_fd, NULL, NULL);
		if (cfd >= 0) {
			set_nonblock(cfd);
			int placed = 0;
			for (int i = 0; i < HTTP_MAX_CLIENTS; i++) {
				if (s->clients[i].fd == 0) {
					s->clients[i].fd = cfd;
					s->clients[i].type = CLIENT_HTTP;
					s->clients[i].buf_len = 0;
					placed = 1;
					break;
				}
			}
			if (!placed) close(cfd);
		}
	}

	for (int fi = 1; fi < nfds; fi++) {
		struct http_client *c = &s->clients[slot_map[fi - 1]];

		if (fds[fi].revents & (POLLERR | POLLHUP)) {
			close_client(c);
			continue;
		}

		/* SSE clients don't need to read (but handle close) */
		if (c->type == CLIENT_SSE) {
			if (fds[fi].revents & POLLIN) {
				char tmp[64];
				int n = read(c->fd, tmp, sizeof(tmp));
				if (n <= 0) close_client(c);
			}
			continue;
		}

		if (!(fds[fi].revents & POLLIN)) continue;

		int space = (int)sizeof(c->buf) - c->buf_len - 1;
		if (space <= 0) { close_client(c); continue; }
		int n = read(c->fd, c->buf + c->buf_len, space);
		if (n <= 0) { close_client(c); continue; }
		c->buf_len += n;
		c->buf[c->buf_len] = 0;

		if (!strstr(c->buf, "\r\n\r\n")) continue; /* wait for full headers */

		char method[8] = {0}, path[512] = {0};
		sscanf(c->buf, "%7s %511s", method, path);

		if (strcmp(method, "OPTIONS") == 0) {
			handle_options(c->fd);
			close_client(c);
		} else if (strcmp(method, "GET") == 0 && strcmp(path, "/events") == 0) {
			start_sse(c->fd);
			c->type = CLIENT_SSE;
			c->buf_len = 0;
		} else if (strcmp(method, "POST") == 0 && strcmp(path, "/api") == 0) {
			handle_post(c, s);
			close_client(c);
		} else if (strcmp(method, "GET") == 0) {
			serve_file(c->fd, path, s->webroot);
			close_client(c);
		} else {
			close_client(c);
		}
	}
	return ret;
}

void http_server_broadcast(struct http_server *s, const char *msg, int len) {
	/* SSE format: "data: <json>\n\n" */
	char hdr[] = "data: ";
	char tail[] = "\n\n";
	for (int i = 0; i < HTTP_MAX_CLIENTS; i++) {
		if (s->clients[i].fd > 0 && s->clients[i].type == CLIENT_SSE) {
			int r1 = send(s->clients[i].fd, hdr, 6, MSG_NOSIGNAL);
			int r2 = send(s->clients[i].fd, msg, len, MSG_NOSIGNAL);
			int r3 = send(s->clients[i].fd, tail, 2, MSG_NOSIGNAL);
			if (r1 < 0 || r2 < 0 || r3 < 0)
				close_client(&s->clients[i]);
		}
	}
}

void http_server_destroy(struct http_server *s) {
	for (int i = 0; i < HTTP_MAX_CLIENTS; i++)
		close_client(&s->clients[i]);
	if (s->listen_fd > 0) close(s->listen_fd);
	s->listen_fd = 0;
}
