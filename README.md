# eq-ane
Yeah it's AI Slop.

10-band parametric equalizer + reverb for Linux, built on PipeWire.

Written in C with no external dependencies beyond libpipewire and math.h.
Controlled via web UI or command-line client over Unix socket.


## Requirements

- PipeWire (with development headers)
- GCC
- pkg-config


## Build

```
make
```

Produces two binaries: `eq-ane` (daemon) and `eq-ctl` (CLI client).


## Usage

```
./eq-ane [options]
```

Options:

| Flag       | Description                     | Default       |
|------------|---------------------------------|---------------|
| `-p PORT`  | HTTP/SSE server port            | 9711          |
| `-w PATH`  | Web UI root directory           | `./web`       |
| `-a NODE`  | Auto-link PipeWire source node  | (none)        |

Example with MPD:

```
./eq-ane -a mpd.PipeWire
```

This starts the DSP engine, connects MPD's output through eq-ane to your
default audio output, and serves the web UI at `http://localhost:9711`.


## Web UI

Open `http://localhost:9711` in a browser.

- 10 vertical sliders for EQ bands (31 Hz -- 16 kHz, +/- 12 dB)
- 3 horizontal sliders for reverb (room, damp, wet)
- Each slider has +/- buttons for fine adjustment
- Preset dropdown
- Bypass toggle
- Real-time spectrum visualizer

Four themes available: white, warm, dark, rosepine. Selection is saved
in the browser.


## CLI

```
eq-ctl status
eq-ctl eq <freq> <gain> [q <Q>]
eq-ctl reverb <param> <value>
eq-ctl preset <name>
eq-ctl preset save <name>
eq-ctl bypass
```

Examples:

```
eq-ctl eq 1000 3.5           # boost 1 kHz by 3.5 dB
eq-ctl eq 125 -2 q 0.8       # cut 125 Hz by 2 dB, Q=0.8
eq-ctl reverb wet 0.15        # set reverb wet to 0.15
eq-ctl preset iem-harman      # load preset
eq-ctl preset save my-preset  # save current state as preset
eq-ctl bypass                 # toggle bypass
eq-ctl status                 # print current state as JSON
```

The CLI communicates with the daemon over a Unix socket at `/tmp/eq-ane.sock`.


## Presets

Preset files are stored as JSON in the `presets/` directory.

Included presets: flat, bass-boost, vocal, iem-harman, v-shape, night.

Format:

```json
{
  "name": "bass-boost",
  "eq": [
    {"freq": 31, "gain": 6.0, "q": 1.4},
    {"freq": 63, "gain": 4.0, "q": 1.4},
    ...
  ],
  "reverb": {"room": 0.0, "damp": 0.0, "wet": 0.0}
}
```


## Audio Routing

eq-ane creates a PipeWire filter node with stereo input/output ports.
With `-a`, it automatically runs `pw-link` to set up the chain:

```
source -> eq-ane:input -> [DSP] -> eq-ane:output -> speaker
```

Without `-a`, connect manually using `pw-link` or `qpwgraph`.


## Architecture

```
src/
  main.c         daemon main loop, command dispatch
  dsp.c          biquad EQ + freeverb, FFT for visualizer
  pipewire.c     pw_filter integration
  httpserver.c   HTTP file server + SSE broadcast + POST API
  ipc.c          Unix socket server for CLI
  config.c       preset load/save/list

cli/
  eq-ctl.c       command-line client

web/
  index.html     single-page UI
  app.js         EventSource + fetch, slider/visualizer logic
  style.css      CSS variable themes
```

The web UI uses Server-Sent Events for real-time data (FFT, state updates)
and fetch POST for commands. No WebSocket, no frameworks, no bundler.
