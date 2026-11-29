#include "dsp.h"
#include <alloca.h>
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const int comb_tunings[DSP_COMB_COUNT] = {
	1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617
};
static const int ap_tunings[DSP_AP_COUNT] = { 556, 441, 341, 225 };

static int scale_len(int base, float sr)
{
	int len = (int)(base * sr / 44100.0f + 0.5f);
	if (len > DSP_MAX_DELAY)
		len = DSP_MAX_DELAY;
	if (len < 1)
		len = 1;
	return len;
}

static void biquad_calc_peaking(struct biquad *b, float freq, float gain_db, float q, float sr)
{
	float A = powf(10.0f, gain_db / 40.0f);
	float w0 = 2.0f * (float)M_PI * freq / sr;
	float sinw = sinf(w0);
	float cosw = cosf(w0);
	float alpha = sinw / (2.0f * q);

	float a0_inv = 1.0f / (1.0f + alpha / A);

	b->b0 = (1.0f + alpha * A) * a0_inv;
	b->b1 = (-2.0f * cosw) * a0_inv;
	b->b2 = (1.0f - alpha * A) * a0_inv;
	b->a1 = b->b1;
	b->a2 = (1.0f - alpha / A) * a0_inv;
}

static float biquad_process(struct biquad *b, float in, int ch)
{
	float out = b->b0 * in + b->z1[ch];
	b->z1[ch] = b->b1 * in - b->a1 * out + b->z2[ch];
	b->z2[ch] = b->b2 * in - b->a2 * out;
	return out;
}

static float comb_process(struct comb_filter *c, float in, float damp, float feedback, int ch)
{
	float out = c->buf[ch][c->idx[ch]];
	c->filterstore[ch] = out * (1.0f - damp) + c->filterstore[ch] * damp;
	c->buf[ch][c->idx[ch]] = in + c->filterstore[ch] * feedback;
	if (++c->idx[ch] >= c->len)
		c->idx[ch] = 0;
	return out;
}

static float allpass_process(struct allpass_filter *a, float in, int ch)
{
	float bufout = a->buf[ch][a->idx[ch]];
	float out = bufout - in;
	a->buf[ch][a->idx[ch]] = in + bufout * 0.5f;
	if (++a->idx[ch] >= a->len)
		a->idx[ch] = 0;
	return out;
}

static const float default_eq_freqs[DSP_EQ_BANDS] = {
	31, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000
};

void dsp_init(struct dsp *d, float sample_rate)
{
	memset(d, 0, sizeof(*d));
	d->sample_rate = sample_rate;
	d->room_size = 0.5f;
	d->damping = 0.5f;
	d->wet = 0.0f;

	for (int i = 0; i < DSP_EQ_BANDS; i++) {
		d->eq_freq[i] = default_eq_freqs[i];
		d->eq_gain[i] = 0.0f;
		d->eq_q[i] = 1.4f;
		biquad_calc_peaking(&d->eq[i], default_eq_freqs[i], 0.0f, 1.4f, sample_rate);
	}

	for (int i = 0; i < DSP_COMB_COUNT; i++)
		d->combs[i].len = scale_len(comb_tunings[i], sample_rate);
	for (int i = 0; i < DSP_AP_COUNT; i++)
		d->allpasses[i].len = scale_len(ap_tunings[i], sample_rate);
}

void dsp_process(struct dsp *d, float *left, float *right, int nframes)
{
	if (d->bypass)
		return;

	float feedback = d->room_size * 0.28f + 0.7f;
	float damp = d->damping * 0.4f + 0.1f;
	float wet = d->wet;
	float dry = 1.0f - wet;

	for (int i = 0; i < nframes; i++) {
		float l = left[i];
		float r = right[i];

		for (int b = 0; b < DSP_EQ_BANDS; b++) {
			l = biquad_process(&d->eq[b], l, 0);
			r = biquad_process(&d->eq[b], r, 1);
		}

		if (wet > 0.0f) {
			float in_mono = (l + r) * 0.5f;
			float wl = 0, wr = 0;

			for (int c = 0; c < DSP_COMB_COUNT; c++) {
				wl += comb_process(&d->combs[c], in_mono, damp, feedback, 0);
				wr += comb_process(&d->combs[c], in_mono, damp, feedback, 1);
			}

			for (int a = 0; a < DSP_AP_COUNT; a++) {
				wl = allpass_process(&d->allpasses[a], wl, 0);
				wr = allpass_process(&d->allpasses[a], wr, 1);
			}

			l = l * dry + wl * wet;
			r = r * dry + wr * wet;
		}

		left[i] = l;
		right[i] = r;

		d->fft_ring[0][d->fft_pos] = l;
		d->fft_ring[1][d->fft_pos] = r;
		d->fft_pos = (d->fft_pos + 1) & (DSP_FFT_SIZE - 1);
	}
}

void dsp_set_eq_band(struct dsp *d, int band, float freq, float gain_db, float q)
{
	if (band < 0 || band >= DSP_EQ_BANDS)
		return;
	if (q < 0.01f)
		q = 0.01f;
	if (freq < 20.0f)
		freq = 20.0f;
	if (freq > d->sample_rate * 0.49f)
		freq = d->sample_rate * 0.49f;

	d->eq_freq[band] = freq;
	d->eq_gain[band] = gain_db;
	d->eq_q[band] = q;
	biquad_calc_peaking(&d->eq[band], freq, gain_db, q, d->sample_rate);
}

void dsp_set_reverb(struct dsp *d, float room_size, float damping, float wet)
{
	if (room_size < 0) room_size = 0;
	if (room_size > 1) room_size = 1;
	if (damping < 0) damping = 0;
	if (damping > 1) damping = 1;
	if (wet < 0) wet = 0;
	if (wet > 1) wet = 1;

	d->room_size = room_size;
	d->damping = damping;
	d->wet = wet;
}

void dsp_set_bypass(struct dsp *d, int bypass)
{
	d->bypass = bypass;
}

/* ponytail: replace DFT with real FFT (kiss_fft/pffft) when nbins > ~64 */
void dsp_get_fft_magnitudes(struct dsp *d, float *out, int nbins)
{
	int N = DSP_FFT_SIZE;
	int pos = d->fft_pos;
	int half = N / 2;

	float *buf = (float *)alloca(N * sizeof(float));
	for (int i = 0; i < N; i++) {
		int idx = (pos + i) & (N - 1);
		buf[i] = (d->fft_ring[0][idx] + d->fft_ring[1][idx]) * 0.5f;
	}

	for (int i = 0; i < N; i++) {
		float w = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * i / (N - 1)));
		buf[i] *= w;
	}

	for (int b = 0; b < nbins; b++) {
		int k_start = b * half / nbins;
		int k_end = (b + 1) * half / nbins;
		if (k_end > half)
			k_end = half;

		float mag_sum = 0;
		for (int k = k_start; k < k_end; k++) {
			float re = 0, im = 0;
			float w_step = 2.0f * (float)M_PI * k / N;
			for (int n = 0; n < N; n++) {
				float angle = w_step * n;
				re += buf[n] * cosf(angle);
				im -= buf[n] * sinf(angle);
			}
			mag_sum += sqrtf(re * re + im * im);
		}

		int count = k_end - k_start;
		out[b] = (count > 0) ? mag_sum / count / (N * 0.5f) : 0;
	}
}
