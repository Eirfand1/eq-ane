#include "dsp.h"
#include "pipewire.h"
#include "httpserver.h"
#include "ipc.h"
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <pthread.h>
#include <time.h>

#define DEFAULT_PORT    9711
#define DEFAULT_WEBROOT "./web"
#define PRESET_DIR      "presets"
#define IPC_SOCK        "/tmp/eq-ane.sock"
#define FFT_INTERVAL_MS 50
#define FFT_BINS        64

static volatile int running = 1;
static struct dsp dsp;
static struct pw_engine pw;
static struct http_server http;
static struct ipc_server ipc;
static const char *link_target = NULL;

static void sig_handler(int sig)
{
	(void)sig;
	running = 0;
}

static void pw_callback(float *left, float *right, int nframes, void *ud)
{
	(void)ud;
	dsp_process(&dsp, left, right, nframes);
}

static const char *json_str(const char *json, const char *key, char *out, int outsize)
{
	char pat[128];
	snprintf(pat, sizeof(pat), "\"%s\"", key);
	const char *p = strstr(json, pat);
	if (!p) return NULL;
	p += strlen(pat);
	while (*p == ' ' || *p == ':') p++;
	if (*p == '"') {
		p++;
		int i = 0;
		while (*p && *p != '"' && i < outsize - 1)
			out[i++] = *p++;
		out[i] = '\0';
		return out;
	}
	return NULL;
}

static int json_int(const char *json, const char *key, int *out)
{
	char pat[128];
	snprintf(pat, sizeof(pat), "\"%s\"", key);
	const char *p = strstr(json, pat);
	if (!p) return -1;
	p += strlen(pat);
	while (*p == ' ' || *p == ':') p++;
	return sscanf(p, "%d", out) == 1 ? 0 : -1;
}

static int json_float(const char *json, const char *key, float *out)
{
	char pat[128];
	snprintf(pat, sizeof(pat), "\"%s\"", key);
	const char *p = strstr(json, pat);
	if (!p) return -1;
	p += strlen(pat);
	while (*p == ' ' || *p == ':') p++;
	return sscanf(p, "%f", out) == 1 ? 0 : -1;
}

static int build_state_json(char *buf, int size)
{
	int n = snprintf(buf, size, "{\"type\":\"state\",\"bypass\":%d,\"eq\":[", dsp.bypass);
	for (int i = 0; i < DSP_EQ_BANDS && n < size - 128; i++) {
		n += snprintf(buf + n, size - n,
			"%s{\"freq\":%.0f,\"gain\":%.1f,\"q\":%.1f}",
			i ? "," : "", dsp.eq_freq[i], dsp.eq_gain[i], dsp.eq_q[i]);
	}
	n += snprintf(buf + n, size - n,
		"],\"reverb\":{\"room\":%.2f,\"damp\":%.2f,\"wet\":%.2f}}",
		dsp.room_size, dsp.damping, dsp.wet);
	return n;
}

static int build_fft_json(char *buf, int size)
{
	float mag[FFT_BINS];
	dsp_get_fft_magnitudes(&dsp, mag, FFT_BINS);
	int n = snprintf(buf, size, "{\"type\":\"fft\",\"data\":[");
	for (int i = 0; i < FFT_BINS && n < size - 32; i++)
		n += snprintf(buf + n, size - n, "%s%.2f", i ? "," : "", mag[i]);
	n += snprintf(buf + n, size - n, "]}");
	return n;
}

static void dispatch(const char *msg, int len, char *resp, int resp_size)
{
	(void)len;
	resp[0] = '\0';
	char cmd[64] = {0};
	json_str(msg, "cmd", cmd, sizeof(cmd));

	if (strcmp(cmd, "set_eq") == 0) {
		int band = 0;
		float freq = 0, gain = 0, q = 1.4f;
		json_int(msg, "band", &band);
		json_float(msg, "freq", &freq);
		json_float(msg, "gain", &gain);
		json_float(msg, "q", &q);
		if (band >= 0 && band < DSP_EQ_BANDS)
			dsp_set_eq_band(&dsp, band, freq, gain, q);
		build_state_json(resp, resp_size);

	} else if (strcmp(cmd, "set_reverb") == 0) {
		float room = dsp.room_size, damp = dsp.damping, wet = dsp.wet;
		json_float(msg, "room", &room);
		json_float(msg, "damp", &damp);
		json_float(msg, "wet", &wet);
		char param[32] = {0};
		float value = 0;
		if (json_str(msg, "param", param, sizeof(param)) && json_float(msg, "value", &value) == 0) {
			if (strcmp(param, "room") == 0) room = value;
			else if (strcmp(param, "damp") == 0) damp = value;
			else if (strcmp(param, "wet") == 0) wet = value;
		}
		dsp_set_reverb(&dsp, room, damp, wet);
		build_state_json(resp, resp_size);

	} else if (strcmp(cmd, "bypass") == 0) {
		dsp_set_bypass(&dsp, !dsp.bypass);
		build_state_json(resp, resp_size);

	} else if (strcmp(cmd, "get_state") == 0) {
		build_state_json(resp, resp_size);

	} else if (strcmp(cmd, "load_preset") == 0) {
		char name[64] = {0};
		json_str(msg, "name", name, sizeof(name));
		if (config_load_preset(PRESET_DIR, name, &dsp) < 0)
			snprintf(resp, resp_size, "{\"error\":\"preset not found\"}");
		else
			build_state_json(resp, resp_size);

	} else if (strcmp(cmd, "save_preset") == 0) {
		char name[64] = {0};
		json_str(msg, "name", name, sizeof(name));
		if (config_save_preset(PRESET_DIR, name, &dsp) < 0)
			snprintf(resp, resp_size, "{\"error\":\"save failed\"}");
		else
			snprintf(resp, resp_size, "{\"ok\":true}");

	} else if (strcmp(cmd, "list_presets") == 0) {
		char names[64][64];
		int count = config_list_presets(PRESET_DIR, names, 64);
		int n = snprintf(resp, resp_size, "{\"presets\":[");
		for (int i = 0; i < count && n < resp_size - 128; i++)
			n += snprintf(resp + n, resp_size - n, "%s\"%s\"", i ? "," : "", names[i]);
		snprintf(resp + n, resp_size - n, "]}");

	} else {
		snprintf(resp, resp_size, "{\"error\":\"unknown command\"}");
	}
}

static void on_http_message(const char *msg, int len, void *ud)
{
	(void)ud;
	char resp[8192] = {0};
	dispatch(msg, len, resp, sizeof(resp));
	if (resp[0])
		http_server_broadcast(&http, resp, strlen(resp));
}

static void on_ipc_message(const char *msg, int len, int client_fd, void *ud)
{
	(void)ud;
	char resp[8192];
	dispatch(msg, len, resp, sizeof(resp));
	ipc_server_reply(&ipc, client_fd, resp, strlen(resp));
}

static void *pw_thread(void *arg)
{
	(void)arg;
	pw_main_loop_run(pw.loop);
	return NULL;
}

static long ms_now(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int main(int argc, char **argv)
{
	int port = DEFAULT_PORT;
	const char *webroot = DEFAULT_WEBROOT;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
			port = atoi(argv[++i]);
		else if (strcmp(argv[i], "-w") == 0 && i + 1 < argc)
			webroot = argv[++i];
		else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc)
			link_target = argv[++i];
	}

	signal(SIGINT, sig_handler);
	signal(SIGTERM, sig_handler);

	if (pw_engine_init(&pw, pw_callback, NULL) < 0) {
		fprintf(stderr, "pipewire init failed\n");
		return 1;
	}
	if (pw_engine_start(&pw) < 0) {
		fprintf(stderr, "pipewire start failed\n");
		return 1;
	}

	uint32_t sr = pw_engine_get_sample_rate(&pw);
	if (sr == 0) sr = 48000;
	dsp_init(&dsp, (float)sr);

	config_load_preset(PRESET_DIR, "default", &dsp);

	if (http_server_init(&http, port, webroot) < 0) {
		fprintf(stderr, "http server init failed\n");
		return 1;
	}
	http_server_set_handler(&http, on_http_message, NULL);

	if (ipc_server_init(&ipc, IPC_SOCK) < 0) {
		fprintf(stderr, "ipc init failed\n");
		return 1;
	}
	ipc_server_set_handler(&ipc, on_ipc_message, NULL);

	printf("eq-ane berjalan\n");
	printf("  web: http://localhost:%d\n", port);
	printf("  ipc: %s\n", IPC_SOCK);
	printf("  sample rate: %u Hz\n", sr);

	pthread_t pw_tid;
	pthread_create(&pw_tid, NULL, pw_thread, NULL);

	if (link_target) {
		usleep(500000);
		char cmd[2048];
		snprintf(cmd, sizeof(cmd),
			"sh -c '"
			"SINK_L=$(pw-link -i 2>/dev/null | grep \"alsa_output.*:playback_FL\" | head -1);"
			"SINK_R=$(pw-link -i 2>/dev/null | grep \"alsa_output.*:playback_FR\" | head -1);"
			"pw-link -d \"%s:output_FL\" \"$SINK_L\" 2>/dev/null;"
			"pw-link -d \"%s:output_FR\" \"$SINK_R\" 2>/dev/null;"
			"pw-link \"%s:output_FL\" \"eq-ane:input_L\" 2>/dev/null;"
			"pw-link \"%s:output_FR\" \"eq-ane:input_R\" 2>/dev/null;"
			"pw-link \"eq-ane:output_L\" \"$SINK_L\" 2>/dev/null;"
			"pw-link \"eq-ane:output_R\" \"$SINK_R\" 2>/dev/null;"
			"'", link_target, link_target, link_target, link_target);
		system(cmd);
		printf("  auto-linked: %s -> eq-ane -> output\n", link_target);
	}

	long last_fft = 0;

	while (running) {
		http_server_poll(&http, 10);
		ipc_server_poll(&ipc, 10);

		long now = ms_now();
		if (now - last_fft >= FFT_INTERVAL_MS) {
			char fft_buf[32768];
			int n = build_fft_json(fft_buf, sizeof(fft_buf));
			http_server_broadcast(&http, fft_buf, n);
			last_fft = now;
		}
	}

	printf("eq-ane: shutting down\n");
	pw_main_loop_quit(pw.loop);
	pthread_join(pw_tid, NULL);

	ipc_server_destroy(&ipc);
	http_server_destroy(&http);
	pw_engine_destroy(&pw);
	unlink(IPC_SOCK);

	return 0;
}
