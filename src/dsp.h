#pragma once

#include <stdint.h>

#define DSP_EQ_BANDS  10
#define DSP_FFT_SIZE  2048
#define DSP_MAX_DELAY 2048
#define DSP_COMB_COUNT 8
#define DSP_AP_COUNT   4

struct biquad {
	float b0, b1, b2, a1, a2;
	float z1[2], z2[2];
};

struct comb_filter {
	float buf[2][DSP_MAX_DELAY];
	float filterstore[2];
	int idx[2];
	int len;
};

struct allpass_filter {
	float buf[2][DSP_MAX_DELAY];
	int idx[2];
	int len;
};

struct dsp {
	float sample_rate;
	int bypass;

	struct biquad eq[DSP_EQ_BANDS];
	float eq_freq[DSP_EQ_BANDS];
	float eq_gain[DSP_EQ_BANDS];
	float eq_q[DSP_EQ_BANDS];

	float room_size;
	float damping;
	float wet;

	struct comb_filter combs[DSP_COMB_COUNT];
	struct allpass_filter allpasses[DSP_AP_COUNT];

	float fft_ring[2][DSP_FFT_SIZE];
	int fft_pos;
};

void dsp_init(struct dsp *d, float sample_rate);
void dsp_process(struct dsp *d, float *left, float *right, int nframes);
void dsp_set_eq_band(struct dsp *d, int band, float freq, float gain_db, float q);
void dsp_set_reverb(struct dsp *d, float room_size, float damping, float wet);
void dsp_set_bypass(struct dsp *d, int bypass);
void dsp_get_fft_magnitudes(struct dsp *d, float *out, int nbins);
