#pragma once

#include <pipewire/pipewire.h>

typedef void (*pw_process_cb)(float *left, float *right, int nframes, void *userdata);

struct pw_engine {
	struct pw_main_loop *loop;
	struct pw_filter *filter;
	struct port *port_in[2];
	struct port *port_out[2];
	pw_process_cb cb;
	void *userdata;
	uint32_t sample_rate;
};

int  pw_engine_init(struct pw_engine *e, pw_process_cb cb, void *userdata);
int  pw_engine_start(struct pw_engine *e);
void pw_engine_stop(struct pw_engine *e);
void pw_engine_destroy(struct pw_engine *e);
uint32_t pw_engine_get_sample_rate(struct pw_engine *e);
