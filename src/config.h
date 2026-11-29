#pragma once

struct dsp;

int  config_save_preset(const char *dir, const char *name, struct dsp *d);
int  config_load_preset(const char *dir, const char *name, struct dsp *d);
int  config_list_presets(const char *dir, char names[][64], int max);
