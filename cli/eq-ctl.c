#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>

#define SOCK_PATH "/tmp/eq-ane.sock"
#define BUF_SIZE 4096

static int sock_connect(void)
{
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) { perror("socket"); return -1; }
	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	strncpy(addr.sun_path, SOCK_PATH, sizeof(addr.sun_path) - 1);
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		perror("connect");
		close(fd);
		return -1;
	}
	return fd;
}

static int send_recv(const char *msg, char *resp, int resp_size)
{
	int fd = sock_connect();
	if (fd < 0) return -1;
	write(fd, msg, strlen(msg));
	write(fd, "\n", 1);
	int n = read(fd, resp, resp_size - 1);
	close(fd);
	if (n < 0) return -1;
	resp[n] = '\0';
	return n;
}

static float parse_freq(const char *s)
{
	float v;
	char suffix = 0;
	sscanf(s, "%f%c", &v, &suffix);
	if (suffix == 'k' || suffix == 'K')
		v *= 1000;
	return v;
}

static int find_band(float freq)
{
	static const float freqs[] = {31,63,125,250,500,1000,2000,4000,8000,16000};
	int best = 0;
	float best_diff = 1e9;
	for (int i = 0; i < 10; i++) {
		float diff = freq > freqs[i] ? freq - freqs[i] : freqs[i] - freq;
		if (diff < best_diff) { best_diff = diff; best = i; }
	}
	return best;
}

static void usage(void)
{
	fprintf(stderr,
		"Usage:\n"
		"  eq-ctl status\n"
		"  eq-ctl eq <freq> <gain> [q <Q>]\n"
		"  eq-ctl reverb <param> <value>\n"
		"  eq-ctl preset <name>\n"
		"  eq-ctl preset save <name>\n"
		"  eq-ctl bypass\n");
	exit(1);
}

int main(int argc, char **argv)
{
	if (argc < 2)
		usage();

	char cmd[BUF_SIZE];
	char resp[BUF_SIZE];

	if (strcmp(argv[1], "status") == 0) {
		snprintf(cmd, sizeof(cmd), "{\"cmd\":\"get_state\"}");

	} else if (strcmp(argv[1], "eq") == 0) {
		if (argc < 4) usage();
		float freq = parse_freq(argv[2]);
		float gain;
		sscanf(argv[3], "%f", &gain);
		int band = find_band(freq);
		float q = 1.4f;
		if (argc >= 6 && strcmp(argv[4], "q") == 0)
			sscanf(argv[5], "%f", &q);
		snprintf(cmd, sizeof(cmd),
			"{\"cmd\":\"set_eq\",\"band\":%d,\"freq\":%.0f,\"gain\":%.1f,\"q\":%.1f}",
			band, freq, gain, q);

	} else if (strcmp(argv[1], "reverb") == 0) {
		if (argc < 4) usage();
		float val;
		sscanf(argv[3], "%f", &val);
		snprintf(cmd, sizeof(cmd),
			"{\"cmd\":\"set_reverb\",\"param\":\"%s\",\"value\":%.2f}",
			argv[2], val);

	} else if (strcmp(argv[1], "preset") == 0) {
		if (argc < 3) usage();
		if (strcmp(argv[2], "save") == 0) {
			if (argc < 4) usage();
			snprintf(cmd, sizeof(cmd),
				"{\"cmd\":\"save_preset\",\"name\":\"%s\"}", argv[3]);
		} else {
			snprintf(cmd, sizeof(cmd),
				"{\"cmd\":\"load_preset\",\"name\":\"%s\"}", argv[2]);
		}

	} else if (strcmp(argv[1], "bypass") == 0) {
		snprintf(cmd, sizeof(cmd), "{\"cmd\":\"bypass\"}");

	} else {
		usage();
	}

	if (send_recv(cmd, resp, sizeof(resp)) < 0) {
		fprintf(stderr, "eq-ctl: failed to communicate with daemon\n");
		return 1;
	}

	printf("%s\n", resp);
	return 0;
}
