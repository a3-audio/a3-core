# A³ Core

The C++ program `a3-core` (Core, engine, window) is built from this repository too: see `PROGRAM.md`.

The 3D sound server of [A³ Audio](https://github.com/a3-audio/a3-system): a
Debian x86_64 machine running PipeWire, the a3-core program and the beat-analyzer. A³ Mixer and
A³ Motion control it over OSC. This repository *is* the deployment: the `.deb`
package tree under `platform-config/debian-x86_64/a3-core/`, not application
source.

The beat-analyzer, [a3-beat-analyzer](https://github.com/a3-audio/a3-beat-analyzer),
is this repository's submodule `a3-beat-analyzer` (since 2026-10-31) and ships
as the package `beat-analyzer`; `git submodule update --init a3-beat-analyzer`
checks it out.
The C++ build needs only `third_party/a3-library` (and, inside it, its `third_party/IEMPluginSuite`),
not the beat-analyzer.

![Four StemDecks around the A³ desk and A³ Motion, each deck playing its own track](https://a3-audio.github.io/img/a3-setup.jpg)

**Documentation: https://a3-audio.github.io/a3-doc/**

- [Using A³ Core](https://a3-audio.github.io/a3-doc/user/a3core.html)
- [Configuration](https://a3-audio.github.io/a3-doc/configuration/core.html):
  installing, what the package does, the services, the files
- [Development](https://a3-audio.github.io/a3-doc/development/core.html):
  the Core, the window, the OSC register

## Install

On a blank Debian with a user `aaa` who may use `sudo`
([before you start](https://a3-audio.github.io/a3-doc/configuration/core.html#core-package)):

```sh
wget -qO- "https://raw.githubusercontent.com/a3-audio/a3-core/main/platform-config/debian-x86_64/a3-core_install.sh" | sudo bash
sudo dpkg-reconfigure a3-core     # network, bridge, headless screen
```

The script switches the machine to Debian testing. Updates after that are
`sudo apt update && sudo apt install a3-core`.

## Install from the A³ apt archive

`a3-core` is the Core machine's deployment; `a3-core-app` alone is the program (`a3-core`), for any machine, and the only one of the two on `trixie`. Add the signed archive once (suite `forky`: Debian testing, amd64; `trixie`: Debian 13 or Raspberry Pi OS, arm64), then install:

```sh
SUITE=forky   # or trixie
wget -qO- https://a3-audio.github.io/a3-system/KEY.gpg | sudo gpg --dearmor -o /usr/share/keyrings/a3-audio.gpg
sudo tee /etc/apt/sources.list.d/a3-audio.sources >/dev/null <<EOF
Types: deb
URIs: https://a3-audio.github.io/a3-system
Suites: $SUITE
Components: main
Signed-By: /usr/share/keyrings/a3-audio.gpg
EOF
sudo apt update && sudo apt install a3-core
```

More: [installing A³](https://a3-audio.github.io/a3-doc/configuration/install.html).

## Build and test

The umbrella a3-system's workflow builds and publishes every package (a3-core
included) from its pins to https://a3-audio.github.io/a3-system. The version is the last `v*` tag plus
the commits since it; `python3 tools/package_version.py` prints it.

The repository builds two packages. `a3-core-app` is the program
(`/usr/bin/a3-core`, built from this repository's C++ source), its user units,
the engine data and its helpers; it installs on any machine, a laptop included.
Its recipe is `packaging/app/stage`, its control file and maintainer scripts are
in `packaging/app/DEBIAN/`. `a3-core` is the Core machine's deployment: the
payload under `platform-config/debian-x86_64/a3-core/`, the RT kernel and the
conflicts with what would take the machine's network over; it depends on
`a3-core-app` at its own version. Its recipe is `packaging/stage`, its control
file and maintainer scripts are in `packaging/DEBIAN/`. The packages a build
needs are listed in `packaging/build-depends`. `a3-core` takes over from the
old `a3-engine` package (`Conflicts`/`Replaces`). To build by hand, from a
clean checkout and with JUCE installed, use the umbrella's builder once per
recipe:

```sh
python3 /path/to/a3-system/installer/package.py <a3-core checkout> --recipe packaging/app --out <dir> --juce ~/local/juce
python3 /path/to/a3-system/installer/package.py <a3-core checkout> --recipe packaging --out <dir> --juce ~/local/juce
```

The package runs no Python. The tests
and the dev tools are Python on the development machine; they need only the
standard library, and read the truth through `tools/lib/a3_osc.py`:

```sh
python3 -m unittest discover -s tools/tests
```

The OSC register test needs the other A³ repositories checked out beside this
one, as in [a3-system](https://github.com/a3-audio/a3-system); without them it
skips.

## Looking at the audio connections

`a3-core --links` prints who is connected to whom in the JACK/PipeWire graph, in plain words
(`capture 1–8 → analog 1–8 (channels 1–4, L/R)`), and how many configured links have no port to land
on. Use it instead of qjackctl. Details in `PROGRAM.md`.

## Screencast for OBS

`a3-screencast` streams the picture of this machine's screen (x264 on the CPU,
MPEG-TS, picture only unless asked for sound) as a listener on the port `screencast.stream` of
`a3-osc.json` (9930). It runs niced on core 0, which the audio units
(`CPUAffinity=1 2 3`) leave free, with no muxer delay and a short grab queue, so
the picture arrives within a frame or two. The package does not enable it; per machine:

```sh
systemctl --user enable --now a3-screencast
```

Optional settings in `~/.config/a3/screencast.env`: `A3_SCREENCAST_CPUS`
(default: 0), `A3_SCREENCAST_FPS` (30), `A3_SCREENCAST_CRF` (23, lower is
better).

- `A3_SCREENCAST_PUSH`: send to this target (`udp://<host>:<port>`) instead of listening. The script
  waits until a route to the host exists (polling every 2 s, one log line) before it starts ffmpeg; if
  ffmpeg dies later, the unit restarts it as before.
- `A3_SCREENCAST_AUDIO=1` (default 0): Core's stereo REC bus (`a3-engine:rec_L`/`rec_R`) goes into the
  same ffmpeg and the same MPEG-TS as AAC (128 kbit/s), through a JACK client `a3-screencast`. Both inputs run
  on the wall clock and the sound passes `aresample=async`, so a restart or a stall cannot shift picture and
  sound against each other. The script links the two ports itself (and again after every ffmpeg start);
  `linksItself` keeps the engine from removing them. Only a machine with the engine has the ports: leave it
  off elsewhere.
- `A3_SCREENCAST_DELAY_MS` (default 20): delays the picture by this much, picture only, so with sound the
  picture runs behind the sound. 20 ms is an untested start value: measure it with a click test and
  correct it. 0 adds no filter.

On the viewing machine, tunnel to the rigs and add a Media Source in OBS:

```sh
ssh -N -L 5931:192.168.8.10:9930 -L 5932:192.168.8.20:9930 <jump host>
```

Uncheck *Local File*, Input `tcp://127.0.0.1:5931`, Input Format `mpegts`,
enable *Restart playback when source becomes active*, and reduce buffering.
Anyone on the rig's LAN can watch the port; it is never forwarded on the router.

## License

REUSE-compliant: the license of each path is in `.reuse/dep5`, the texts are in
`LICENSES/` (GPL-3.0-or-later, CC-BY-SA-4.0, CC0-1.0).
