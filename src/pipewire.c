#include "pipewire.h"
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <string.h>

struct port {
	float *buf;
};

static void on_process(void *data, struct spa_io_position *position)
{
	struct pw_engine *e = data;
	uint32_t n = position->clock.duration;

	float *in_l  = pw_filter_get_dsp_buffer(e->port_in[0], n);
	float *in_r  = pw_filter_get_dsp_buffer(e->port_in[1], n);
	float *out_l = pw_filter_get_dsp_buffer(e->port_out[0], n);
	float *out_r = pw_filter_get_dsp_buffer(e->port_out[1], n);

	if (!out_l || !out_r) return;

	if (in_l) memcpy(out_l, in_l, n * sizeof(float));
	else memset(out_l, 0, n * sizeof(float));
	if (in_r) memcpy(out_r, in_r, n * sizeof(float));
	else memset(out_r, 0, n * sizeof(float));

	if (e->cb)
		e->cb(out_l, out_r, (int)n, e->userdata);
}

static void on_param_changed(void *data, void *port __attribute__((unused)), uint32_t id,
			     const struct spa_pod *param)
{
	struct pw_engine *e = data;
	if (!param || id != SPA_PARAM_Format)
		return;

	struct spa_audio_info_raw info;
	if (spa_format_audio_raw_parse(param, &info) >= 0)
		e->sample_rate = info.rate;
}

static const struct pw_filter_events filter_events = {
	PW_VERSION_FILTER_EVENTS,
	.process = on_process,
	.param_changed = on_param_changed,
};

int pw_engine_init(struct pw_engine *e, pw_process_cb cb, void *userdata)
{
	memset(e, 0, sizeof(*e));
	e->cb = cb;
	e->userdata = userdata;

	pw_init(NULL, NULL);

	e->loop = pw_main_loop_new(NULL);
	if (!e->loop)
		return -1;

	e->filter = pw_filter_new_simple(
		pw_main_loop_get_loop(e->loop),
		"eq-ane",
		pw_properties_new(
			PW_KEY_MEDIA_TYPE, "Audio",
			PW_KEY_MEDIA_CATEGORY, "Filter",
			PW_KEY_MEDIA_ROLE, "DSP",
			PW_KEY_NODE_AUTOCONNECT, "true",
			PW_KEY_NODE_WANT_DRIVER, "true",
			NULL),
		&filter_events, e);
	if (!e->filter)
		return -1;

	/* ponytail: hardcoded stereo F32; extend to N-channel via config if needed */
	e->port_in[0] = pw_filter_add_port(e->filter, PW_DIRECTION_INPUT,
		PW_FILTER_PORT_FLAG_MAP_BUFFERS, sizeof(struct port),
		pw_properties_new(
			PW_KEY_FORMAT_DSP, "32 bit float mono audio",
			PW_KEY_PORT_NAME, "input_L",
			PW_KEY_AUDIO_CHANNEL, "FL",
			NULL), NULL, 0);

	e->port_in[1] = pw_filter_add_port(e->filter, PW_DIRECTION_INPUT,
		PW_FILTER_PORT_FLAG_MAP_BUFFERS, sizeof(struct port),
		pw_properties_new(
			PW_KEY_FORMAT_DSP, "32 bit float mono audio",
			PW_KEY_PORT_NAME, "input_R",
			PW_KEY_AUDIO_CHANNEL, "FR",
			NULL), NULL, 0);

	e->port_out[0] = pw_filter_add_port(e->filter, PW_DIRECTION_OUTPUT,
		PW_FILTER_PORT_FLAG_MAP_BUFFERS, sizeof(struct port),
		pw_properties_new(
			PW_KEY_FORMAT_DSP, "32 bit float mono audio",
			PW_KEY_PORT_NAME, "output_L",
			PW_KEY_AUDIO_CHANNEL, "FL",
			NULL), NULL, 0);

	e->port_out[1] = pw_filter_add_port(e->filter, PW_DIRECTION_OUTPUT,
		PW_FILTER_PORT_FLAG_MAP_BUFFERS, sizeof(struct port),
		pw_properties_new(
			PW_KEY_FORMAT_DSP, "32 bit float mono audio",
			PW_KEY_PORT_NAME, "output_R",
			PW_KEY_AUDIO_CHANNEL, "FR",
			NULL), NULL, 0);

	return 0;
}

int pw_engine_start(struct pw_engine *e)
{
	return pw_filter_connect(e->filter, PW_FILTER_FLAG_RT_PROCESS, NULL, 0);
}

void pw_engine_stop(struct pw_engine *e)
{
	if (e->filter)
		pw_filter_disconnect(e->filter);
}

void pw_engine_destroy(struct pw_engine *e)
{
	pw_engine_stop(e);
	if (e->filter)
		pw_filter_destroy(e->filter);
	if (e->loop)
		pw_main_loop_destroy(e->loop);
	pw_deinit();
	memset(e, 0, sizeof(*e));
}

uint32_t pw_engine_get_sample_rate(struct pw_engine *e)
{
	return e->sample_rate;
}
