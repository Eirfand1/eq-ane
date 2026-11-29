#include "config.h"
#include "dsp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

static void make_path(char *out, int size, const char *dir, const char *name)
{
	snprintf(out, size, "%s/%s.json", dir, name);
}

int config_save_preset(const char *dir, const char *name, struct dsp *d)
{
	mkdir(dir, 0755);
	char path[512];
	make_path(path, sizeof(path), dir, name);

	FILE *f = fopen(path, "w");
	if (!f)
		return -1;

	fprintf(f, "{\n  \"name\": \"%s\",\n  \"eq\": [\n", name);
	for (int i = 0; i < DSP_EQ_BANDS; i++) {
		fprintf(f, "    {\"freq\": %.0f, \"gain\": %.1f, \"q\": %.1f}%s\n",
			d->eq_freq[i], d->eq_gain[i], d->eq_q[i],
			i < DSP_EQ_BANDS - 1 ? "," : "");
	}
	fprintf(f, "  ],\n  \"reverb\": {\"room\": %.1f, \"damp\": %.1f, \"wet\": %.1f}\n}\n",
		d->room_size, d->damping, d->wet);

	fclose(f);
	return 0;
}

static const char *skip_ws(const char *p)
{
	while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
		p++;
	return p;
}

static const char *find_key(const char *json, const char *key)
{
	char needle[128];
	snprintf(needle, sizeof(needle), "\"%s\"", key);
	const char *p = strstr(json, needle);
	if (!p)
		return NULL;
	p += strlen(needle);
	p = skip_ws(p);
	if (*p == ':')
		p++;
	return skip_ws(p);
}

static int parse_eq_array(const char *p, struct dsp *d)
{
	static const float default_freqs[DSP_EQ_BANDS] = {
		31, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000
	};

	if (*p != '[')
		return -1;
	p++;
	for (int i = 0; i < DSP_EQ_BANDS; i++) {
		p = skip_ws(p);
		if (*p == ']')
			break;
		float freq = default_freqs[i], gain = 0, q = 1.4f;
		const char *fv = find_key(p, "freq");
		const char *gv = find_key(p, "gain");
		const char *qv = find_key(p, "q");
		const char *end = strchr(p, '}');
		if (!end)
			break;
		if (fv && fv < end) sscanf(fv, "%f", &freq);
		if (gv && gv < end) sscanf(gv, "%f", &gain);
		if (qv && qv < end) sscanf(qv, "%f", &q);
		dsp_set_eq_band(d, i, freq, gain, q);
		p = end + 1;
		p = skip_ws(p);
		if (*p == ',')
			p++;
	}
	return 0;
}

static void parse_reverb(const char *p, struct dsp *d)
{
	float room = 0, damp = 0, wet = 0;
	const char *rv = find_key(p, "room");
	const char *dv = find_key(p, "damp");
	const char *wv = find_key(p, "wet");
	if (rv) sscanf(rv, "%f", &room);
	if (dv) sscanf(dv, "%f", &damp);
	if (wv) sscanf(wv, "%f", &wet);
	dsp_set_reverb(d, room, damp, wet);
}

int config_load_preset(const char *dir, const char *name, struct dsp *d)
{
	char path[512];
	make_path(path, sizeof(path), dir, name);

	FILE *f = fopen(path, "r");
	if (!f)
		return -1;

	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	if (len <= 0 || len > 65536) {
		fclose(f);
		return -1;
	}
	rewind(f);

	char *buf = malloc(len + 1);
	fread(buf, 1, len, f);
	buf[len] = '\0';
	fclose(f);

	const char *eq = find_key(buf, "eq");
	if (eq)
		parse_eq_array(eq, d);

	const char *rev = find_key(buf, "reverb");
	if (rev)
		parse_reverb(rev, d);

	free(buf);
	return 0;
}

int config_list_presets(const char *dir, char names[][64], int max)
{
	DIR *dp = opendir(dir);
	if (!dp)
		return 0;
	int count = 0;
	struct dirent *de;
	while ((de = readdir(dp)) && count < max) {
		int len = strlen(de->d_name);
		if (len > 5 && strcmp(de->d_name + len - 5, ".json") == 0) {
			int nlen = len - 5;
			if (nlen > 63) nlen = 63;
			memcpy(names[count], de->d_name, nlen);
			names[count][nlen] = '\0';
			count++;
		}
	}
	closedir(dp);
	return count;
}
