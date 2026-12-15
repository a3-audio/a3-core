# a3-engine — the A³ audio engine

**Status 2026-10-17.** Plan 2 and Plan 3 are the code that is built here. Plan 2: the channel strip
(`src/a3-engine/`: TRIM, 3-band EQ, VOLUME, isolator, level-identical to REAPER's chain, tested in
`tests/engine/`) and `a3-engine-bench` (`bench/`), a headless JACK client with four strips. The Plan 1
code described below (`src/a3-audio-engine/`, `tests/unit/`, `host/`) stays **parked and unbuilt**.
No A³ device runs this engine yet; REAPER remains the audio engine of A³ Core.

## Plan 3: the spatial half

Built: IEM's MultiEncoder and SimpleDecoder/BinauralDecoder compiled from the submodule as nodes
(`src/iem-adapter/`, `src/iem-nodes/` in a3-library), the `SpatialBus` (order 3, SN3D, 16 channels: encoder, then
the rec, main and booth decoders), and the bench's spatial ports next to Plan 2's (12 with the
default data, 14 with the REAPER 6.1 booth variant; the count follows the files): `rec_L`, `rec_R`,
`<zone>_sub` (only when the zone has a sub) and `<zone>_top_1…N` for main and booth. Channel
positions arrive on the `engine.osc` listener (port 9004) and are clamped like Core. The bench
registers ports and never connects them.

**Timing target** (four strips plus the bus, worst block on the rig): the rig runs PipeWire at
quantum 128 (a3-core 03.0+510), so the acceptance is worst < 0.6 ms per 128-frame block. That is the
same share of the cycle as the stretch goal, worst < 0.3 ms per 64-frame block. `SpatialTiming` only
guards against regressions; the bench's run on the rig decides.

**Spatial data** (`data/spatial/`, installed to `/usr/share/a3-engine/spatial/`): per zone the speaker
layout, the decoder and its parameters, plus the encoder inputs. The default is 4.1 for main and
booth, shown as "Default 4.1" (its `variant.json`). REAPER's 6.1 booth left the package on 2026-10-31: it is the
tests' fixture `tests/engine/data/spatial-reaper-booth-6.1/`, and a config naming it runs on the default and says so. The bench takes `--spatial DIR`, else
`~/.config/a3/engine/spatial/` if it exists, else `/usr/share/a3-engine/spatial/`; the package never
writes `~/.config`. To change the speakers of a zone, copy `/usr/share/a3-engine/spatial/` (or the 6.1
variant) to `~/.config/a3/engine/spatial/`, edit the decoder JSON and parameters, and restart the
bench; the ports follow the files.

**Initialise the submodules** (never `--recursive`; IEM's own nested submodules are never used). Since 2026-11-28 the
code a3-core shares with StemDeck (gain laws, link planning, delay parameters, the IEM nodes and their patches) is the
submodule `third_party/a3-library` ([a3-audio/a3-library](https://github.com/a3-audio/a3-library)), and IEM is that
library's submodule, from our mirror `a3-audio/IEMPluginSuite` of IEM's `git.iem.at/audioplugins/IEMPluginSuite`
(GPL-3.0): their server answered HTTP 500 on clones for hours on 2026-11-28 and stopped every package build:
`git submodule update --init third_party/a3-library && git -C third_party/a3-library submodule update --init third_party/IEMPluginSuite`.
In a worktree without network, take both from the main checkout:
`git -C <worktree> -c protocol.file.allow=always -c url./home/aaa/a3-system/a3-core/third_party/a3-library.insteadOf=https://github.com/a3-audio/a3-library.git submodule update --init third_party/a3-library`, then
`git -C <worktree>/third_party/a3-library -c protocol.file.allow=always -c url./home/aaa/a3-system/a3-core/third_party/a3-library/third_party/IEMPluginSuite.insteadOf=https://github.com/a3-audio/IEMPluginSuite.git submodule update --init third_party/IEMPluginSuite`.

**Null tests** (opt-in, they need IEM's installed 1.15 VST3s): configure with
`-DA3_ENGINE_IEM_NULLTESTS=ON` in `build-nulltests/`. Result of 2026-10-17: MultiEncoder
bit-identical, SimpleDecoder at most 9.6e-6 (about −92 dB re RMS) against the installed 1.15 VST3s,
BinauralDecoder about −134 dB.

**Package.** `packaging/app/stage` (package `a3-core-app`) installs the bench, both data directories and a copyright file that
carries the MIT, CC BY 3.0 and Apache-2.0 texts (the GPL texts are Debian's
`/usr/share/common-licenses`). Library dependencies come from `dpkg-shlibdeps`; the bench links only
libjack, freetype and fontconfig. IEM's editors are compiled in but never opened, so the X11
libraries JUCE would `dlopen` for a window are not needed.

## Plan 4a: the graph

`a3::Engine` (`src/a3-engine/Engine.h`) is the whole A³ signal path in one object, tested offline in
`tests/engine/Engine*.cpp`; nothing hosts it yet (the app is Plan 4c). For N channels and D deck slots
(`EngineConfig`, any N ≥ 1):

- **Channels.** Each channel selects its source: its analog pair (the stereo strip of Plan 2 plus the
  DJ filter, into its own moving encoder source and the shared bed) or deck slot k (StemDeck's 16
  B-format channels through the 16-channel deck strip: TRIM, EQ, filter, VOLUME). Analog ↔ deck
  crossfades over 10 ms, deck ↔ deck dips out and in. A path at gain 0 is not processed and is reset
  before it fades in (R14), the analog strip included. A channel without an analog pair is deck-only
  and has no encoder source (R10). Positions, 3D, FREQ and Q do nothing on a deck channel, except on a
  deck in stereo (StemDeck's Output: Stereo): its pair runs through the analog strip, the engine reports
  the mode to Core (`engine.deck-stereo`), and Core sends that channel's position, 3D, FREQ and Q as for
  an analog one and tells the devices (`stemdeck.stereo`). The values are the channel's, whatever plays:
  when it turns analog again (a pick, or the deck's mode changing) Core first sends its current ones.
- **Buses.** `enc_main`, `enc_fx` (AUX, into IEM's DualDelay) and `enc_phones` (cue pre-VOLUME, mix
  post-VOLUME), order 3. A deck's 16 post-VOLUME channels are added to `enc_main` directly and, times the
  channel's AUX send (post-fader, like an analog channel's), to `enc_fx`. Its 16-channel `aux` bus
  (StemDeck's own send) runs through a second deck strip on the channel's controls and joins `enc_fx`
  after the select fade and VOLUME at unity, not times the AUX send: a pulled fader or a deck on no
  channel sends nothing. Decks are 1…D on the wire (R12).
- **FX Return (P45/P47).** The master of the delay channel, like a channel strip whose input is the
  delay's output: RETURN scales it into main, booth and rec (0 is silence); the phones take it as a
  channel, post-RETURN times MIX plus pre-RETURN times CUE (a PFL, `aux-return.cue`). Every analog
  channel reaches the delay through its AUX send, encoded at its position (B-format); there is no analog
  return input and no return source any more. A saved `engine.returnAnalogPair` is a retired key: it
  loads, is ignored and listed (`ignored retired key engine.returnAnalogPair`), and is never written.
- **The delay page (AUX-RTN).** Core's `aux-return.delay.beat/feedback/color/spread` set IEM's
  DualDelay: BEAT with the tempo to delayBPM × delayMult, FEEDBK to the direct and cross feedback (a
  30 ms ramp), both on the audio thread; COLOR to the in-loop filters and SPREAD to ± yaw, glided on the
  control tick. The rules and constants are `src/a3-delay/DelayParameters.h` in a3-library (plain C++, library
  `a3-delay`, shared with Core). The engine owns the delay (R15): rotate mode, pitch and roll 0, and no
  `delayModulation` of what it sets, whatever a saved spatial directory or `engine.json` says; when that
  overrides a saved value it says so once at start, in `--check-config` and on STATUS. A delay-time
  change above 2 % jumps with an equal-power crossfade (patched DualDelay, see Third-party code), a
  smaller one (the beat clock's drift) keeps IEM's glide.
- **Stem cue.** Every deck slot's 9 `cue` channels (second-order B-format, ACN 0..8) are added to
  `enc_phones` ahead of the phones decoder, weighted by the CUE↔MIX knob only, whether the deck is on
  a channel or not (R13); they share the HRTF and PHONES with the desk's cue.
- **Outputs.** main and booth: SimpleDecoder → MASTER/BOOTH → trim and gate; rec: BinauralDecoder ×
  `trims.rec`, never gated; phones: BinauralDecoder (`enc_fx` + `enc_phones`, which carries the stem cue) → PHONES → trim and gate. The
  `fixedGainDb` stages of `data/spatial/*.zone.json` are not applied: they are the MASTER/BOOTH knobs
  (R1). Every gain control at 0 is exact silence, every send at 0 too (R2, R18).
- **Orders (2026-11-06).** The buses and the main/booth decoders are 3rd order. The two headphone
  decoders (rec, phones) and the delay run at 2nd order (`headphoneAndDelayOrder` in
  `src/a3-engine/SpatialConfig.h`, set as IEM's own order parameter): the BinauralDecoders read ACN
  0..8 with IEM's 2nd-order HRIR set, and the DualDelay works on ACN 0..8 and leaves 9..15 at zero, so
  its return adds nothing above 2nd order to main and booth. Why: the two BinauralDecoders were 65 % of
  the engine's instructions, and a 64-frame block did not fit. The cost is spatial sharpness on the
  headphones, on rec and in the echoes; the dry signal on the speakers is unchanged.
- **Gate.** A fresh or re-prepared `Engine` has main, booth and phones closed (exactly 0). `gateOpen`
  ramps each to its trim over 1 s, linear in gain; closing reaches 0 within 10 ms. A zone without a
  trim in the config stays closed. `gateLevels()` / `startGateAt()` hand the level over to a rebuilt
  engine.
- **Meters.** `outputMeters()` gives peak and RMS (beat-analyzer's ballistics) per output port, in port
  order: main, booth, rec L/R, phones L/R, then per channel pre L/R and post L/R (a deck channel's
  W on both sides).
- **The /vu meters (O13, since Task 24 of "A³ Core as one program").** The engine measures the 56 meters
  beat-analyzer measured, at the points the patchbay fed it (`tests/engine/data/vu-points.json`):
  `analog1_L`…`analog4_R` = analog inputs 1-8, raw; `aux_L/R` = the FX Return after RETURN, its W on both sides;
  `main_*`, `booth_*` (tops beyond the layout stay 0) = those outputs after MASTER/BOOTH and before the
  zone's calibration trim and gate (the desk's master meters; the CALIBRATION page does not move them);
  `phones_L/R`, `rec_L/R` = those outputs as they leave; `in{n}_pre/post_L/R` = the channel taps above; `deck_<letters>` = that deck slot's W as it arrives.
  The truth names `deck_a`…`deck_d` (/vu 37-40), so slots 1-4 have a meter; a slot beyond has none, and the
  engine says so once at start, in `--check-config` and on STATUS. `VuTaps` (`src/a3-engine/VuTaps.h`) is
  beat-analyzer's `VuMeter` per point (per block: raw peak kept until taken, RMS followed 0.8 / 0.2),
  fed in `process` by `Engine::attachVuTaps`, separate from `outputMeters()` (two readers, two
  accumulators). The host sends them on the control tick at 25 Hz as beat-analyzer's six bundles
  (`VuBundles.h`: `/vu/1-40` in blocks of 10, `/vu/51-66` in blocks of 8, `ff` peak and rms, byte-equal
  to its `serializeBundle`) to Core's `core.vu-relay`, which forwards them; free numbers (9-10) are
  sent as 0, 41-50 are StemDeck's. The default map no longer links anything to `beat-analyzer:vu_*`.

**Timing guard.** `EngineTiming.FullGraphAnalogUnderOneDecksUnderOnePointTwoFiveMillisecondsPer128`
fails when the best of five repetition means exceeds its budget per 128-frame block on the build
machine (a3coreV01, i5-4440): 1.25 ms with all four channels on decks, 1.0 ms with all four on
analog (two stem cues, every send open in both). The deck budget is higher because each deck channel
runs a second 16-ch strip for its aux bus (design 4.2); StemDeck A's removed cue decoder pays for it on
the same machine. Background load only adds time, so it cannot fail the guard, but a real regression
still does. 2026-10-26: 0.84 ms (decks), 0.80 ms (analog); 2026-10-27 with the aux strips: about
1.0 ms (decks). The two BinauralDecoders are about half of it.
`ReportsCostPerChannelAtThirtyTwo` prints the cost of one more channel (about 43 µs analog, 44 µs
deck). The rig's own run decides.

**CPU per deck count.** `a3-engine-cpu-bench [--decks N] [--paced]` (`bench/CpuBenchMain.cpp`, no JACK) runs the
whole engine offline at 128 frames and 48 kHz with every deck slot fed on its B-format, AUX and cue
inputs and each deck on its own channel (the others analog, as Core's deck selector allows), and prints mean and p99 block time as a share of the block period
(one RESULT line). Without `--decks` it takes the truth's deck range, as the engine does. It is a
relative tool: the numbers belong to the machine they ran on.

**Known upstream allocations.** IEM's SimpleDecoder copies a `juce::Array` on every call (one small
malloc and free per zone per block), and DualDelay resizes scratch buffers when the block size
changes. Both are upstream and unedited; `EngineAllocation` checks that the engine adds nothing to them.
IEM's DualDelay also sounds slightly different at different block sizes, so the echoes follow the JACK
quantum, as they do in REAPER.

## Plan 4c: the app

**Superseded in part (2026-10-27):** the binary is now `a3-core`, and this engine is its
`--role engine`, without a window (see "The program" below). The text here is Plan 4c as built.

`a3-engine` (CMake option `A3_ENGINE_APP`, default ON, needs libjack) hosts the engine: it reads
the truth (`/usr/share/a3/a3-osc.json`), `engine.json` and the spatial data, runs the signal path
on JACK (the rig) or on a JUCE audio device (anywhere else), listens for Core on `engine.osc`,
says hello on `core.osc` and shows a window.

    a3-engine [--config FILE] [--spatial DIR] [--truth FILE] [--no-connect] [--no-window]
              [--service] [--timing] [--check-config]

- `--config`: else `~/.config/a3/engine/engine.json`, else `/usr/share/a3-engine/engine.json`.
  Save writes to the file the app started with. A saved file is checked the way a start checks it
  and is refused, leaving the old file in place, if the start would refuse it.
- `--no-connect`: the engine makes no JACK link (a run beside REAPER). `--no-window`: no window
  (a unit without a screen). `--service`: closing the window only hides it.
- `--check-config`: prints `ok` or `<file>: <reason>`, exit 0 or 1, opens nothing.

The window's look is its own small module, `app/ui/look/` (2026-10-30): `Tokens.h` (the palette and the layout grid:
every size a share of the page's row height -- a sixteenth of the page since 2026-10-31 (a fourteenth until then; the
maintainer: "the text can be somewhat smaller overall, the elements too"): at the rig's 768 x 1024 a full page's row is
56 px (64), its text 20.2 px (23.0), a control 46 px tall (52), the unit 10 px (12); a page under sub-page keys 52 px (59);
the key row and the footer are the window's own shares and unchanged; unit = a sixth of the window's row, page margin 2 units, card padding 1,
gap between cards 1, a card's heading 3/5 of a row, a control's inset half a unit, card radius 1 unit and no outline,
one text height of 0.36 rows), `A3LookAndFeel` (JUCE's widgets, cards, the touch dropdown's rows, the workspace switch's
keys), `Card.h` (a page of cards), `Dropdown`, `SubPageKeys`. It depends on JUCE only and knows no page: it is the seed of
a shared `a3_look` JUCE module for every A3 app (StemDeck, the desk, Motion UI, Canvas). Every page is cards on that grid
(a test walks them all: margins, paddings, gaps).

The window has one page per job and a Save bar under them; no tooltips and no explanation lines (2026-10-30/31: a page
says status, values and short errors, nothing else):

| Page | What it edits |
|---|---|
| AUDIO | Four cards (2026-10-30). DRIVER: one device-type list, `PipeWire (JACK)` (the JACK backend; `"type": "jack"` in the file) beside JUCE's types, and every setting a dropdown showing what is set. PipeWire: sample rate (the graph's, its one choice: the engine does not change PipeWire's rate), Block and Periods, applied by the engine on APPLY (see "Block on PipeWire"). A JUCE type: input, output, rate, block size, an edit that Save applies; it opens no device. STEREO CHANNELS AND STEMDECKS (CHANNELS until 2026-10-30, which was not understood): Stereo channels, N (1..128), and StemDecks, the deck count (1..26, one letter a slot A..Z; the engine has no cap), each with the count that runs (the CHANNELS page until then). MEASURE: the round trip, measured over the digital loop (MEASURE), and the analog chain (MEASURE ANALOG CHAIN); see "The measured round trip". Each MEASURE is off while its pair is not set, its line naming the I/O page. CLOCK: the master and the one-word state. Every text one size; what runs in detail is on STATUS |
| SPEAKERS | Two sub-pages (2026-10-30). SPEAKERS: the speaker map in IEM's AllRADecoder per zone, its editor scaled whole into the card. The editor -- and its 3D view's OpenGL context, a native window that paints over everything -- exists only while the sub-page is shown and the window is on the screen (another page, or another i3 workspace, which unmaps the window without telling JUCE: none); the 3D view is hidden while a dropdown's list or a question is open and comes back as a fresh editor (IEM's view sets its projection only on a resize, so a context attached again drew one dot). ZONES (a page of its own until then): which spatial directory per zone (the installed "Default 4.1" and the user's under `~/.config/a3/engine/spatial`), LOAD (the zones' choice written and applied now, other pending edits staying pending), RENAME and DELETE in the footer, the picked variant's decoders as a card; no explanation lines (2026-10-31) |
| I/O | Sub-pages INPUT, OUTPUT and, with Core, DEPARTMENTS (a page of its own until 2026-10-30). INPUT: per channel L/R a dropdown and the decks' sources; no direct links (2026-10-30: a file's `io.directLinks` still loads and the engine still makes them, but the page neither shows nor edits them). OUTPUT: per zone channel a dropdown; REC is empty by default (for an analog recorder). A dropdown runs the row's width and names the device's port as the user means it (`Scarlett 18i20 USB out 1`, from the configured ALSA node; `Device out 1` without one), never a raw `system:*` and nothing beside it. Each list ends with MEASURE: the digital loop and the analog test cable, its side of each, one channel a side. The digital loop's channels are offered in no route, and a one-line notice names them and what a load unrouted. No list of foreign links and no free-text port field: the engine removes every link on its ports it does not plan (see "Who owns a link") |
| CALIBRATION | trim per zone, -90..+6 dB; a slider only proposes, a dialog names the old and the new value, a zone without a trim stays closed. The FILTER card (a page until 2026-10-31): SVF or LADDER, live: acts at once, needs no Save |
| RIG | The Canvas's rig (see "RIG and ABOUT"); a page of the key row again since 2026-10-31 |
| STATUS | Two sub-pages (2026-10-31). A³ CORE: one card of compact rows, each "Label: value" with one label column: Mode, Core (its last word), Gate, Audio (rate and block x periods), Rate from, Bit depth, DSP load, Xruns, then in the same rows Estimated (the driver's sum), Measured digital (value and time, or "not measured"), Measured analog (that and the stored converters' share, value and date, or "not measured") and "AES67 deck to Core, calculated" (a deck stream: StemDeck's shipped sender, sess.latency 3 ms and 0.25 ms packets, plus the deck rule's sess.latency.msec read from `~/.config/pipewire/pipewire-aes67.conf`, 4 ms: 7.3 ms; 2 and 3 ms gave artifacts at Block 64 on 2026-11-07). Every value in the text colour; dim only for what should be there and is not ("not measured", no AES67 config, Core not heard yet), red for a fault (the engine not running, Core silent, a truth mismatch, DSP load from 90 %, an xrun). Xruns counts from the moment the engine is up (`app/XrunCount.h`): running, its links made (when it makes any), the device there and WirePlumber not restarting; from the first round-trip measurement that ends after that, or 10 s of being up, whichever comes first. Down and up again (the device unplugged, a WirePlumber restart, another device, a new session) is a start again, 0 until then; the API's `xrunsTotal` keeps the backend's own count. The clock's detail (state with phase error, PTP role, rates, counters; compact lines, a line with nothing to say left out, no note), meters. The MISSING/DROPPED card went; the retired links and keys are on the MONITOR's TRUTH & DEVICES. ABOUT: the Canvas's project and PUBLISHED (see "RIG and ABOUT") |

**RIG and ABOUT** (2026-10-30, the maintainer: "all content from the Canvas goes to the Engine"; `app/ui/SystemPage.cpp`,
the model in `SystemAbout`, `SystemCheckout`, `RigModel`, `RigPlan`, read by `SystemProbe`). RIG is the rig: MAIN (Start
all, Stop all and the plan's word) and ENTITIES, a row per program scrolled by a finger inside the card (a3-core = `a3-engine.service` and `a3-core.service` -- "A³ Engine" until 2026-10-31: the Engine is only the audio backend, never the window's own unit; a deck per slot of the truth's
`stemdeck.deck-hello` range as `stemdeck@<letter>.service`; A³ Mixer = the desk, a transient `a3-desk` unit run by
`systemd-run`; A³ Motion; Beat analyzer -- inside the a3-core card when it is one of the Core's units, as on a3nuc1) with
its light and state; the a3-core card adds a compact line per unit of the Core here, its name and state
(`active · enabled`, `· system` for a system unit, read-only): the unit files of the packages a3-core and a3-core-app
(`dpkg-query -L`, the `.wants` links left out) and what `a3-main.service` Wants (`systemctl --user show -p Wants`), less the
units that are another row's (the decks, the desk, Motion), read every 30 s; on a3nuc1 that is a3-aes67,
a3-bar-per-workspace, a3-clock, a3-core, a3-core-window, a3-engine, a3-main, a3-screencast, beat-analyzer and the system's
a3-ptp-state (by its timer), set_irq_prio, x11vnc; grey only for a unit that should run (enabled, static or wanted by a3-main) and does not, a disabled one that does not run without a hue. Start and Stop stay on the card (a3-engine and
a3-core); the units have no keys. Each row has where it runs (Core's `/api/rig` first, then the truth's
`hosts`; `local · <address>` on this machine), its audio address (the device's report, else the truth's `<host>-audio`), its
software (the device's `device.version` in `/api/rig`'s `versions`; a3-core's is Core's `/api/status` version) and, for the
Mixer and Motion, its firmware -- "not reported" only where the device said nothing. A program of this machine has Start/Stop and
Restart (Stop and Restart ask first); Start all and Stop all act on this machine's programs in the Canvas's order (engine and
Core first and waited for, then the analyzer, the decks -- skipped when the engine did not come up --, the desk, Motion; Stop
all the other way round and asks first; the questions say nothing but the question). A program of another machine shows what Core hears of it and has no key. ABOUT: the
project (Spatial DJ setup, Documentation / Website / Source, the copyright and the contact), Support A³ (one fixed link, the website footer's PayPal.Me, the same for everyone; no config file, no QR code -- that would be a new dependency), PUBLISHED (`~/a3-system`: its own tag, then each repository in two
columns, its name a link to where it is published -- the url in `.gitmodules` at the pin, a relative one beside its parent's,
a firmware its folder there -- and the tag of its pinned commit; the firmware of a3-mixer and a3-motion as the tag of the last
commit that changed it; a3-motion's ui; "not checked out" muted) and the licences last; every line compact, none empty. Not
keys of their own: as a seventh key the rig made the key row's text 11.95 px, under the quarter of the key (12.25 px) the row
keeps. **Who asks what:** only while RIG or ABOUT is shown, a thread of the window
asks `systemctl --user show` and Core's `/api/rig` and `/api/status` (the truth's `core.web`) once a second and the checkout by
git every 30 s; a plan runs on a thread of its own; every command is a `posix_spawn` (never a fork), never on the message thread.

Edits are pending until Save ("not saved" shows while the edit differs from what runs; STATUS
keeps describing what runs). **Save** writes the file atomically, then applies it: the whole
session is re-created (new engine, new boot id; Core replays its state through the hello). That
holds for every change (N, layout, backend, trims, I/O map) and also works while the backend is
stopped. If the new session does not open, the previous setting is opened again and the error
is shown. The digital loop and the analog test pair are edits like any other (2026-10-31: until then a Save that only
picked the loop wrote the file but did not apply it, so the engine kept "no loop configured" and MEASURE stayed off);
after an apply that sets a new loop the engine measures it at once.

On the rig the window lives on i3 workspace 3, labelled `A3-CORE` (`3:A3-CORE` in the shipped i3 config; `3:ENGINE` until
2026-10-31: the window is the program a3-core, "Engine" names only its audio backend). The postinst offers the i3 config
among the parts to replace (ticked; an unattended install replaces it, the old one kept in the backup) but does not
reload i3: until `i3-msg reload` and a rename of the running workspace (or a reboot) the old label stays.

## Plan 4d: the package and the unit

The Debian package is now `a3-engine` (it `Replaces`/`Conflicts`/`Provides` `a3-engine-bench`). It
ships `/usr/bin/a3-core` (the program; Task 28, no `/usr/bin/a3-engine`), `/usr/bin/a3-engine-bench` (kept as a tool), both spatial
directories, `/usr/share/a3-engine/engine.json` (the default config) and the user unit
`/usr/lib/systemd/user/a3-engine.service` and `a3-core-window.service`. The postinst enables the unit for every user and reloads
the running user managers; nothing is written under a home and nothing is restarted.

**The unit** (Task 28). `PartOf=a3-main.service`, and it runs `/usr/bin/a3-core --role engine`
after `jack_wait -w`: no window, so no `DISPLAY`, no wait for the screen and no `ExecCondition`.
There is also no `Conflicts=`: a3-main Wants REAPER's unit and this one in one transaction, and a
`Conflicts=` would drop a start job before any condition runs. The engine always starts (there is no
fallback); REAPER and StemDeck's units stay off through a3-core's own drop-ins (`ExecCondition`
`a3-engine-runs --reaper`), and `a3-engine-runs` belongs to a3-core. `Restart=on-failure` with a
start limit of 5 in 60 s: a failed open (a port taken) restarts a few times and then stops visibly.
`LD_PRELOAD` (the JACK realtime-priority library) and `CPUAffinity=1 2 3` stay. The package `Breaks`
the Python Core (a3-core before the cut) and the metering beat-analyzer (before no-vu); the version
numbers are in `packaging/DEBIAN/control` only. It depends on no Python.

**The window unit** (`a3-core-window.service`). `PartOf=a3-main.service`, `After=a3-core.service
a3-engine.service`: the window attaches to the Core and the engine that are up. It waits for the screen (`DISPLAY=:0` and `/usr/lib/a3-core/a3-wait-for-the-screen`, a
helper shipped with the program in `a3-core-app`), then runs `/usr/bin/a3-core` with no role, which is
the window. It attaches to Core and the engine and spawns a role only when no unit has it enabled or
running (`systemctl --user is-enabled` / `is-active`; `After=` orders the start only, and Core is
`Type=idle`). `Restart=on-failure`, `RestartSec=2`, `TimeoutStopSec=10` (the quit question can hold SIGTERM): a close, also after the quit question, and SIGTERM
exit 0 and stay closed; a crash or a kill signal starts it again. There is no `[Install]` section
(a3-core's `a3-main.service` Wants the unit, so the postinst enables nothing for it) and no
`Conflicts=`, for the reason above.

**The deck count** (A8, no cap): a config that names `"decks"` keeps it (never raised, never rewritten); one
that names none takes the truth's deck range (`stemdeck.deck-hello`'s upper bound, 4 today), and a Save leaves
it out again. When the engine loads the file from disk at start, each slot whose ports the file links nowhere
links to its local `StemDeck-<X>`, whether or not the file names its count (A9); a slot linked anywhere stays as
saved. A config posted from the I/O page is never filled (A10), so a slot emptied there stays empty until the
next start. Port letters run A…Z, AA, AB, … (`a3::deckLetters`). The count is set on the window's CHANNELS page beside N
(A17, 1..26 there): a count set there is named in the file, a removed slot's links leave the map and an added
slot the map names none of links to its local `StemDeck-<X>`; Save re-creates the engine as for N. A file that
names fewer decks than the truth gets one line at start, in STATUS and from `--check-config` naming the hidden
slots and pointing to that setting.

**The default config** (`data/engine.json`): four channels on analog pairs 1-4 (pairs 5 and 6 free), no deck
count (the truth's), trims main/booth -30.88 dB (REAPER's output faders), phones 0, rec 0, SVF filter, no delay
modulation (R5), the JACK backend, and the rig's connections: what `a3-patchbay.xml` connected for REAPER,
moved to the engine's ports (analog capture and Scarlett playback; the analyzer's beat input `bpm_1` is a built-in
link since 2026-10-30, see below, so the REC row is empty), except
what the round-trip loop needs (2026-10-30): the booth is left unwired (assigned on the I/O page) and analog
11/12 come from device inputs 13/14, because device channels 11-12 were the loop (since it is one channel a side, 12 is free again; the default leaves that routing as it was);
deck A to `StemDeck-A` (`bformat_1..16`, `aux_1..16`, `cue_1..9`), deck B to `AES67 deck B` (`receive_MAIN/AUX/CUE…`), and
every other slot to its local `StemDeck-<X>` by the rule above (a StemDeck's ports exist once StemDeck's S4 is
installed; until then they are reported as missing, not an error). Since Task 24 the links into the
analyzer's meter ports (`beat-analyzer:vu_*`, and the direct capture links that only fed them) are gone:
the engine measures those meters itself. Left out on purpose: REAPER's inputs
13-24 (StemDeck's stems and AES67's cue have no engine counterpart) and every link to the AES67 senders: they
come from the truth's `aes67_streams` table, one sender per Core row (`AES67 Core MAIN`, `BOOTH`, `REC`, `PHONES`),
whose channels depend on the speaker layout, so the file cannot name them. Instead the engine links each stream's
engine outputs to its sender (`addStreamSenders`): `rec_L/R -> AES67 Core REC:send_L/R` carries the one recording
source to the deck hosts. These links are added to whatever map is loaded at link time and never written to the
file, so they also hold for an `engine.json` saved before M10. STATUS and `a3-core links` count them like any other
link (missing while a sender is not there). Until 2026-11-17 a 12-channel `AES67 <host name> out` carried the
recording on CH1/2 (P40, P46); it is retired, `AES67 Core REC` carries the same signal. No StemDeck recorder is in the map (P39):
every StemDeck links its own `rec_L/R` from `a3-engine:rec_L/R`; an old saved map that still names
`StemDeck:rec_L/R` makes the same link, which is harmless. The beat-analyzer is a built-in link too
(2026-10-30): `rec_L -> beat-analyzer:bpm_1`, planned whenever the map is linked (missing while the analyzer is not
running), so the REC row stays free for an analog recorder; a loaded file whose `rec_L`/`rec_R` names
`beat-analyzer:*` loses that peer (the row is empty unless it names another). The engine reads the file from
`~/.config/a3/engine/engine.json` first; the package never writes there.

### One links file (2026-12-15)

`usr/share/a3/a3-links.json` (shipped by `a3-core-app` beside the truth) declares every link the engine makes, by
role: analog capture, the deck slots from AES67 or the local StemDeck, the zones and buses to device channels, the
Core's AES67 senders (one rule over the truth's `aes67_streams`) and the analyzer. The user's `engine.json` then only
has to choose: which device channel, which deck source (`choicesOf`, `app/LinksFile.h`). Each expanded link knows its
rule. A parity test proves that the file plus the rig's `engine.json` of 2026-12-15 gives exactly its 176 links, and
the file plus the shipped default gives the default's. The engine still links from the loaded `engine.json`
(`linkMapFor`); the switch to the file waits for the I/O page to write choices only. The round-trip loops stay the
loop's own (`addRoundTripLoopLinks`): they follow the loop setting, not a role.

### Who owns a link (2026-10-30)

**Why**: on 2026-10-30 a WirePlumber restart (written by the AUDIO page's Periods) took the Scarlett away for
seconds. PipeWire's `system:*` is whatever the default sink and source are (`jack.default-as-system`), and they were
the AES67 receiver `AES67 deck C` and the AES67 sender: the engine linked deck C to analog 1-8 and main into the
sender, and when the Scarlett came back nothing removed those links.

**The rule** (`src/a3-links/LinkPlan.h`, in a3-library): the engine owns every link that has one of its own ports at one end,
except a link whose other end belongs to a client that links itself to the engine: `StemDeck-<X>` (it links its
recorder from `a3-engine:rec_L/R`) and `beat-analyzer`. On every change in the graph (a port or a client comes or
goes, a link is made or removed) it makes what the plan wants and removes every owned link the plan does not name,
whoever made it; links between two ports that are not its own (direct links) are removed only when it made them. So a
link made by hand onto an engine port (qjackctl, `pw-link`) is gone at once unless it goes to StemDeck or the analyzer.
The plan is the I/O map plus the built-in links (the AES67 senders of the truth's streams, the analyzer, the loops).

**When it runs** (`app/LinkPass.h`, since 2026-12-15): on a change, not once a second. The one-second pass started a
`pw-metadata` each time, one short-lived PipeWire client a second on the rig. A port or client event reads the device
(below) and links; a link event links with the device as last read; a safety pass every 30 s reads the device and
links, for a callback the engine missed and for a default sink or source that changes with no node coming or going.

**The device** (`app/SystemDevice.h`): `system:playback_N` / `system:capture_N` are linked only while the default
sink / source is the configured device (`pw-metadata -n default 0`: `default.audio.*` equals
`default.configured.audio.*`; with nothing configured, an ALSA node `alsa_…`), each side on its own, read on a port
or client event and by the safety pass. While it is not, the plan names nothing on that side, so nothing lands on whatever `system` is then, and
the links made to it are removed; STATUS lists those peers as missing. Without PipeWire (pw-metadata never answered)
`system` is the JACK server's own device; after a first answer a failed read keeps the last one.

## Where the units live (2026-10-31)

**One place.** Every A³ user unit ships in a package under `/usr/lib/systemd/user/`, each unit once;
`~/.config/systemd/user/` holds only a machine's own drop-ins. Until then the deployment copied a3-main,
a3-aes67, a3-screencast, the bar and a second `a3-core.service` into `~/.config`, where they hid the
packaged units (the rig's `a3-core.service` still said "python osc server", and only a drop-in made it run
the program).

| Unit or drop-in | Source in this repo | Package | Enabled by |
|---|---|---|---|
| `a3-engine.service` | `packaging/` | a3-core-app | a3-core's postinst, `systemctl --global enable` |
| `a3-core.service` (the one, any machine) | `packaging/` | a3-core-app | nothing: a3-main Wants it |
| `a3-core-window.service` | `packaging/` | a3-core-app | nothing (no `[Install]`): a3-main Wants it |
| `a3-clock.service` | `packaging/` | a3-core-app | a3-core's postinst for aaa, only with an audio port |
| `a3-main.service` | `platform-config/…/a3-core/usr/lib/systemd/user/` | a3-core | a3-core's postinst for aaa |
| `a3-bar-per-workspace.service` | same | a3-core | a3-core's postinst for aaa |
| `a3-aes67.service` | same | a3-core | a3-core's postinst for aaa, only with an audio port |
| `a3-screencast.service` | same | a3-core | each machine by hand |
| `beat-analyzer.service.d/a3-core.conf` | same | a3-core | drop-in on the beat-analyzer package's unit |
| `stemdeck.service.d/a3-core.conf`, `two-deck-off.conf` | same | a3-core | drop-ins on StemDeck's unit |

The units in `/usr/lib` are no conffiles: an upgrade replaces them. A machine that needs one line different
writes a drop-in, `~/.config/systemd/user/<unit>.d/<name>.conf`, with only that line (`ExecStart=` needs an
empty `ExecStart=` before it), then `systemctl --user daemon-reload`. A drop-in in `~/.config` with the same
file name as a packaged one replaces it; any other name is applied on top, in file-name order across both
folders. `systemctl --user cat <unit>` shows what runs.

**The migration** (a3-core's postinst, `move_aside_unit_copies`). A unit or drop-in in `~/.config/systemd/user`
whose sha256 is one of a version this package once copied there (`units_before_one_place`, from git history by
`tools/units_before_one_place.py`; a test holds the two equal) is renamed to `<name>.before-one-place`, never
deleted, and a `.wants` link that pointed at it is pointed at `/usr/lib/systemd/user/<name>`: what was enabled
stays enabled. A copy changed by hand stays in place and is named in the postinst's output. A drop-in in
`a3-core.service.d/` that starts the old Core script (`a3-core.py`; a3nuc1's `override.conf`) goes to the
backup in `~/.config/a3-replaced/<date>/`: without the deployment's `program.conf` after it, it would start a
file that is not there.

## The program: one binary, a3-core

Since Task 23 of "A³ Core as one program" the app is **one binary, `build/app/a3-core`** (CMake
target `a3-core-app`), with roles. Plan 4c's `a3-engine` binary is gone; its engine is the `engine`
role, without a window (the window becomes its own role and reaches the engine over the control
API, P2). The package ships it as `/usr/bin/a3-core` (Task 28); there is no `/usr/bin/a3-engine`.

    a3-core                                   the window: attaches to Core and the engine
    a3-core --headless                        the supervisor: Core and the engine as children
    a3-core --role core [--ip HOST] [--port N] [--mixer HOST:PORT] [--motion HOST:PORT]
                        [--subscriber NAME=HOST:PORT]... [--print-osc] [--web-bind HOST:PORT] [--no-web]
    a3-core --role engine [--config FILE] [--spatial DIR] [--truth FILE] [--no-connect] [--timing]
                          [--check-config]
    a3-core --role screencast-fanout --port N [--linger SECONDS] -- COMMAND...
    a3-core --role i3-bar                     (not built yet)
    a3-core --role clock [--device PATH] [--scarlett NODE] [--observe]   the PTP clock steered from the Scarlett
    a3-core --render-truth user|network-file|network      (not built yet)
    a3-core --truth host NAME | --truth port PROGRAM ROLE (not built yet)
    a3-core --links                           the JACK/PipeWire connections, explained

- Each role takes only its own flags; another role's flag, an unknown one or a missing value is
  exit 2 with the usage.
- **core**: the C++ Core (`src/a3-core`, `CoreService`). Every default is B1's: `--ip` the truth's
  `any`, `--port` `core.osc`, `--mixer`/`--motion` their `osc` listeners, `--web-bind` `core.web`.
  The truth is `$A3_OSC_TRUTH`, else `/usr/share/a3/a3-osc.json`; the network file `$A3_NETWORK`,
  else `~/.config/a3/network.json` (never with an explicit truth); the state under
  `$XDG_STATE_HOME/a3-core`, else `~/.local/state/a3-core`. Departments (see "Departments" below) in
  `~/.config/a3/core/departments.json`. SIGTERM/SIGINT write state, evening and
  the address list and exit 0; a serve loop that ends by itself exits 1 (the unit decides whether to restart). A
  start that is refused says why on stderr and exits 1.
- **engine**: Plan 4c's flags; `--no-window` and `--service` are still accepted and do nothing.
- **--links**: replaces looking at qjackctl. Prints the audio connections of the running graph, grouped
  by the two programs they join (`Scarlett inputs → engine`, `engine → Scarlett`, `StemDeck A →
  engine`, ...). Ports that run in parallel on both sides are one range (`capture 1–8 → analog 1–8`),
  each with what it is for: a channel, the PA, the booth, the phones, the tempo. The
  meanings are the engine's own port names and config (`analogPairs`) and the
  truth's `vu_meters`; level-meter feeds to the analyzer are counted on one line. The last line counts
  the links that `io.jack` of `engine.json` names but whose port is not in the graph, and points to the
  window's STATUS page, which lists them. It only reads: no JACK server is exit 1 with one line on
  stderr; anything else is exit 0. The wording is `app/LinksOverview.cpp` (a pure function, tested in
  `tests/app/LinksOverview.cpp`); reading the graph is `app/LinksCommand.cpp`.
- **Departments** (light and video desks told every A³ message, as Mixer and Motion are): the window's
  DEPARTMENTS page (`app/ui/DepartmentsPage.cpp`) edits the list Core keeps in
  `~/.config/a3/core/departments.json` (`src/a3-core/Departments.cpp`), over `GET`/`POST /api/departments`
  (`CoreApi.h`). An entry is checked as it is typed (name non-empty, unique, no space, `@` or `=`, not
  `mixer`/`motion`/`engine`/`self`; host an IPv4 address or a host name; port 1–65535); the POST checks it
  again and also that a host name resolves, so a refused list is never stored. A stored list is written
  atomically and handed to the serve thread: Core subscribes the entries that are on, drops the rest and
  tells one that joins or moved the whole state, all without a restart. At the start a bad file or entry is
  said and left out; it never stops Core. `--subscriber` keeps working: those entries are shown as
  "service file, read-only". **Ruling: a name in both, the command line wins** -- the stored entry is kept,
  reported `overridden`, and Core sends only to the service file's address (a drop-in is the deliberate,
  machine-level choice; the window must not silently re-route it). The report per entry: subscribed, sent
  (messages Core sent that name), `last_sent` (seconds ago, null before the first).
- **screencast-fanout**: `--port` defaults to `$A3_SCREENCAST_PORT`; a port of 0 or no command is
  refused as the Python fan-out refused it (exit 2).
- **--headless**: starts `a3-core --role core` and `a3-core --role engine` and keeps them as the
  engine unit keeps the engine (Restart=on-failure, RestartSec=1, StartLimitBurst=5 in 60 s): a
  failed child starts again after 1 s, a clean end (exit 0, SIGTERM/SIGINT/SIGHUP/SIGPIPE) is left
  alone, a role that fails its fifth start within a minute is given up with one line. Once nothing is
  left to run it exits (1 if a role was given up, else 0); on SIGTERM it ends both (SIGKILL after 5 s). A role whose user unit
  (`a3-core.service`, `a3-engine.service`) is enabled (`systemctl --user is-enabled`) is never
  started a second time.
- **the window** (`a3-core` without a role, Task 26): reaches Core over its HTTP API on the truth's
  `core.web` and the engine over its control API on `engine.control`, both on loopback. It asks both
  once at start; a role that does not answer and whose user unit is not enabled (a laptop) is started
  as the window's own child (`a3-core --role core|engine`, in a process group of its own, so a Ctrl-C
  in the terminal or the terminal closing does not end it), and on the rig, where the units run them,
  nothing is started. Closing asks once, inside the window, "Stop Core and the engine too?" (naming
  only the ones it started); Stop ends only those, Leave running (or Escape) leaves them; a second
  close or a SIGTERM while the question is open is ignored. It never stops a role it did not start
  and never touches a unit; SIGTERM without a question open ends the window and asks nobody. The page list on the
  left carries the engine's pages (AUDIO … STATUS, over the remote view), DEPARTMENTS (Core's; asked only
  while shown, not behind the monitor switch) and, below them, the OSC
  monitor that replaces the Python Core's HTML page: TRAFFIC (direction, address, peer, count, rate,
  last value, age; filter by address, only active = younger than 6 s, one device; the picked row's
  history), TRUTH & DEVICES (Core's fingerprint, each device "is Core's" or "DIFFERS", the audio
  engine, and since 2026-10-31 the engine's retired links and keys as compact lines -- STATUS' DROPPED until then), NOT UNDERSTOOD and REGISTER (fetched with FETCH, never streamed), BENCH (to self, mixer
  or motion; the truth's `state.recall`; Core's answer or refusal). The **MONITOR** switch (OSC MONITOR until 2026-10-31) at the
  bottom of the list shows them; it is remembered in `~/.config/a3/core/window.settings`
  (`{"monitor": true}`), written only when it is flipped, off when the file is missing. Only while
  the monitor is on does the window ask Core anything: the traffic from Core's `/api/stream`
  (`/api/traffic` would carry the whole history ring every time) and devices/status/rig once a
  second. The pages copy from the client only when it has news, and TRAFFIC only the rows and the
  history it shows (120 entries), never the ring.
- Everything that asks the operating system (environment, home, host name, unit state, child
  processes) goes through `a3core::Platform` (`src/a3-core/Platform.h`, Linux only).
- The journal: one whole line per write, flushed at once, from any thread.

## What each device reports: `device.version`

**Why** (2026-10-30): the Canvas shows, for every row of the rig, the software and firmware it runs and
the machine's two addresses; most rows read "not reported" because no device told Core anything but its
truth hash. This is the contract the devices follow (Motion UI, the desk, the Mixer script, StemDeck,
the beat analyzer). It is **additive**: `device.hello` (`ss`) and `stemdeck.deck-hello` (`s`) are
unchanged, an old sender keeps working and simply reads "not reported".

**What a device sends**, to Core's `core.osc` (the truth's `core` host, port 9000), right after each
`device.hello` -- at start and every 30 s:

    /device/version  s:name  s:version  s:firmware  s:audio

- `name`: the same word as in its `device.hello`: `motion`, `desk`, `mixer`, `prodj`, `stemdeck`, and
  `beat-analyzer` (which sends no hello; the truth lists it as a sender of this word only).
- `version`: its own software version as its package carries it (`03.0+855`, the newest `v*` tag and
  the commits since, as installer/package.py stamps it -- e.g. a3-canvas's `A3_PACKAGE_VERSION` route);
  a build no package made says what it knows (`dev`).
- `firmware`: the version of the firmware on its own board -- Motion: the ESP32 panel's; the Mixer
  script: the Pico's -- as the firmware says it (a tag such as `v03.0+80`, else what it has). `""` for
  a device without a board, or while the board has not answered.
- `audio`: its own IPv4 address on the audio network (AES67/PTP, the truth's `network.audio_address`
  subnet, 192.168.9.0/24 on the rig); `""` for a device on none (the Mixer).
- All four are OSC strings (`ssss`). Core needs `name` and `version`; a shorter message (`ss`, `sss`)
  is taken with the rest as `""`. Its control address is not sent: Core takes the packet's source.
- StemDeck sends it once per instance (from each deck's host); a deck's version is the `stemdeck`
  report from that deck's host.

**What Core does with it**: keeps the newest per name and sending host (a desk or pro-DJ app as
`desk@<host>`/`prodj@<host>`, as its hello is named) and shows it in `GET /api/rig`:

- `devices`: each row as before (`device`, `hash`, `matches`, `age`) plus `host` (the control address of
  its last hello) and that host's `version`, `firmware`, `audio` -- `null` where it has sent no
  `device.version`. `/api/devices` (B1's) is unchanged.
- `versions`: every report, `[{device, host, version, firmware, audio, age}]` sorted by device and host,
  also of a device that says no hello (the analyzer) and of each host a name runs on (StemDeck's decks).

Core's own version is in `GET /api/status` as `version` (the package's, handed in at build time:
`A3_PACKAGE_VERSION` → `packaging/app/stage` → `-DA3_CORE_VERSION`; `dev` for a build no package
made). Core's window API (`core.web`) listens on every interface, so a Canvas on another machine asks
it at the truth's `core` host.

**The machines' addresses** come from the truth's `hosts`, never from code: `<role>` is the machine's
control address (`core`, `motion`, `deckhost-a`…`c`), `<role>-audio` the same machine on the audio
network. A device's own report of `audio` wins over the truth's.

## The one clock: `--role clock`

**Why** (2026-10-30, the maintainer): "core gets clock from scarlett. all devices must rely on it. no
software clock at all. tight latency is mandatory for live setup. ... it should never break." Decks B
and C crackled because the deck hosts' graphs followed PTP, and PTP was the Core's I210 hardware clock
running free, 14.1 ppm away from the Scarlett; the Core's receivers resampled the decks all the time.
Research and measurements: the workspace notes `2026-10-30-one-clock*.md`.

**What runs** (stage 1): `a3-core --role clock` (`a3-clock.service`, a user unit in a3-core-app,
enabled by a3-core's postinst where the Core has an audio socket) reads the Scarlett's sample clock
from `pw-profiler -J` (the driver's clock record: position + delay against CLOCK_MONOTONIC; a client,
not a node, so it cannot cause an xrun) and phase-locks the audio port's PTP clock to it with
`clock_adjtime(ADJ_FREQUENCY)`. ptp4l on the Core stays the grandmaster with `--free_running 1` on the
drop-in's command line (it beats the conffile, which dpkg keeps old if it was ever edited), so it never
touches that clock; the deck hosts follow PTP as before and with it the Scarlett.

**The receivers keep their resampler.** With the clock locked their correction is about 1.0 and costs
nothing; without it, a clock role that is not locked walks the decks' 6 ms FIFO into a resync click within a
few minutes. `resample.disable` on the deck receivers is a later, separate step, only after the clock
role has soaked on the rig (zero rtp-source resyncs, lock held for hours), and only for deck hosts with
a healthy PTP lock (not the Pi). The deck C crackle measured on 2026-10-30 (one corrupted 11-sample
packet about every 13) is a packetisation fault, not the clock.

**The profiler's rate.** The role reads `pw-profiler -J`, and PipeWire's profiler module writes a record on every
graph cycle by default: 689 a second at Block 64, each with every node in it. The role cannot drain that; the
module's queue overflows (`mod.profiler: queue full`, ~80 a second from the real-time thread, 2026-11-07), the main
PipeWire grows by ~10 MB a minute, the Scarlett node collects errors and the role loses records. The package ships
`pipewire.conf.d/20-a3-profiler.conf` (`profile.interval.ms = 10`, 100 records a second, five times what the role
uses); it applies when PipeWire starts.

**Which clocks.** The PHC is the audio port's (the truth's `network.audio_port`, where `ptp4l@<port>`
runs), found under `/sys/class/net/<port>/device/ptp/`; a `--device` that is not that clock, a port
without a PHC or a truth without an audio port is a fault that steers nothing. The Scarlett is its
capture node by name (`--scarlett NODE`, a prefix of node.name, default
`alsa_input.usb-Focusrite_Scarlett_18i20`), learnt from the profiler's driver records; another ALSA
driver is never used instead, it is "no measurement" and the journal names what was seen.

**ptp4l's port state.** On the Core, Debian's sandboxed `ptp4l@` unit (ptp4l 4.4) never answers a
user's `pmc`, whatever the client socket (measured on a3nuc1 2026-10-30; the Pi's unsandboxed 4.2 does).
So a3-core ships `a3-ptp-state.timer` (every 10 s, as root): `/usr/lib/a3-core/a3-ptp-state` (from
a3-core-app) asks `pmc -u -b 0 'GET PORT_DATA_SET'` on ptp4l's own socket and writes
`/run/a3/ptp-state.json` (`portState`, `problem`, `writtenAtUnix`; 0644, a temporary renamed over it).
The postinst enables the timer with AES67 and PTP and starts nothing. The clock role reads the file every
10 s: MASTER and at most 30 s old is the grandmaster confirmed; another state pauses the steering
(HOLDOVER, with the state named in red); missing, stale or "no answer from ptp4l" is not known yet. The
maintainer (2026-10-30): a clock that is synced says LOCKED. The PTP role is a second, neutral line on
the AUDIO page ("PTP grandmaster: confirmed", "PTP role: not read yet (why)"); only a real problem gets
a warning word. ptp4l's sandbox is left as Debian ships it.

**The rules** (`src/a3-clock/ClockSteering.h`, tested against synthetic clocks in
`tests/core/ClockSteering.cpp` and `ClockDaemon.cpp`): only the frequency changes, never the time (no
step, whatever happens). Fast acquisition (2026-10-30, the maintainer: the Scarlett's clock is there at
once, so the PTP clock has to follow at once): the rate is measured for 5 s without writing, the PHC is
set to it in one ADJ_FREQUENCY write, and the phase is anchored. Five seconds tell the rate to about
0.9 ppm rms (12.5 µs per profiler record, 20 a second); a PI with a 20 s time constant pulls the rest in
and goes over to 60 s once the error has stayed inside the lock for a minute. A PHC found within 3 ppm of
the measured rate (a restart on a locked clock) is not written at all. A warm start (the last frequency
locked for at least a minute, kept in `$XDG_STATE_HOME/a3-core/clock.json`, used when the PHC reads 0
after a boot) is written at the first update, checked against the next 5 s, and corrected once if it is
more than 1.5 ppm off. These acquisition writes are the only ones not slew-limited; once tracking, the
frequency moves at most 0.1 ppm/s. Measured in simulation over 200 noise seeds: locked within 10 s cold
and 7 s warm, the anchored error at most about 35 µs (cold) and 55 µs (warm), no lock lost.
The numbers against the decks' 6 ms FIFO (about 3 ms of headroom; 4 ms played clean on the rig,
2 ms crackled): the range is ±40 ppm around the free run,
narrowed to the device's max_adj minus 20 ppm (the I210 allows 62.5); a rate beyond it is a fault
before any write; never locked and |error| above 2 ms is a fault; locked and |error| above 1 ms is a
fault; a phase change above 200 µs plus 1 ppm of the gap (at most 1 ms) is a stepped PHC and is
re-anchored. No measurement for 3 s is holdover (the last frequency held, nothing written); a Scarlett
discontinuity (xrun, restart, replug) re-anchors with the error it had. A refused write or a runaway is
a fault: steering stops, the last frequency is held, and it stays so until `a3-clock.service` is
restarted.

**One instance.** The steering role holds an flock on `<runtime dir>/a3/clock.lock` and on the PHC; a
second one exits 1. Only the holder writes the status file. `--observe` measures and reports in the
journal, never writes the PHC, takes no lock and writes no status. pw-profiler is started again when it
ends or when it brings no Scarlett record for 10 s; a start that fails is said at most once a minute.

**Where it shows**: the role writes `$XDG_RUNTIME_DIR/a3/clock.json` once a second; the engine reads it
(at most once a second) and serves it as `clock` and `clockIndicator` (`word`, `tone`, `detail`: what
Canvas shows) in `/api/engine/status`. The window shows the word in its footer on every page, right-aligned directly left of Save (2026-10-30)
(`CLOCK LOCKED` in green, caution or danger otherwise) and a CLOCK section on the AUDIO page, which
keeps at least a quarter of the page in every layout: master, state and phase error, device and port,
the frequency, PTP against the Scarlett now, the counters, framed in caution (acquiring, observing) or danger (holdover, fault, not running). The journal gets one line every 10 s
(`a3-core clock: locked error +2.3 us freq +14.102 ppm rate +0.012 ppm corrections … reanchors … steps
… holdovers … losses … breaks … feed-restarts … port MASTER|unknown`) and one at every state change.

**Write access**: `/dev/ptp*` is `root:clock 0664` on Debian; the postinst puts the app user into
`clock` (effective once the user manager starts again: a reboot). Without it the role measures and
reports a fault at its first write.

**Clock master**: the AUDIO page offers one master, the Scarlett steering the PTP grandmaster. An
external PTP grandmaster would make the Core a PTP client and need the Scarlett on word clock; not
offered in this version.

## The measured round trip

**Why** (2026-10-30): the AUDIO page showed an estimate (capture + one period + playback latency as PipeWire
reports them). The rig's Scarlett 18i20 has its S/PDIF out patched to its S/PDIF in; the maintainer: "make 11-12
free for the measurement", and the same day: one channel a side is enough, so 12 is free again.

**The loop** is `io.roundTripLoop` in `engine.json`: `{"output": 11, "input": 11}` (device channels, 1-based as the
I/O page shows them; only those two are reserved). A file that still says `"channels": 2` (written until then) loads,
reserves only the two channels, and a save leaves the key out. A file without the key gets exactly that default, so
the maintainer's existing file is covered; `null` is no loop.
Reserved means: no dropdown offers those channels, the port editor refuses them, and a route onto them in a
loaded file (a JACK peer, a device channel, a direct link) is dropped and listed (`AppConfig::loopDropped`: on
the I/O page's notice, on stderr at start and from `--check-config` as `unrouted <route>: the round-trip loop`).
A JACK peer counts as a device channel when it is `system:playback_N`/`system:capture_N` or PipeWire's pro-audio
`…pro-output-*:playback_AUXn`/`…pro-input-*:capture_AUXn` (AUX0 = channel 1). On JACK the engine registers
`roundtrip_out`/`roundtrip_in` (not engine ports of the map) and links them to `system:playback_<output>` /
`system:capture_<input>` at link time, like the AES67 sender link; on a device it uses those device channels.

**The measurement** (`app/RoundTripProbe.h`): an 8191-sample maximum-length sequence at -20 dBFS (0.19 s at
44.1 kHz) only on the loop output, the loop input recorded for 24575 samples (loops up to 16384 samples), and
the delay is the lag of the cross-correlation's peak (FFT, on the control thread). A peak less than 6 x the
largest correlation away from it, or a recording that is less than half the signal at that lag (coherence
< 0.5), is "no loop found", never a number. The audio thread only copies into buffers made at open and hands
over through one atomic state. It runs 2 s after the backend opens, after a new quantum or rate, on
`POST /api/engine/roundtrip` and on the AUDIO page's MEASURE. The number is the loop's out-to-in time as the
engine sees it: playback + capture latency + one period.

**Choosing the loop** (2026-10-30): the I/O page's `Digital loop` row, one channel per side (`output 11`,
`input 11`); `none` is no loop (`null` in the file). A first channel sets both sides (out N -> in N, as an S/PDIF cable
runs). The reservation stays: a channel the loop would take that carries a route or the analog test pair
is refused, naming its user, and never taken from it.

**The AUDIO page** says `Round trip (measured, digital loop)   X ms (N samples), HH:MM`, or the estimate as the
fallback, labelled with why: `Round trip (estimated, no loop configured | no loop found on output 11 -> input 11 |
measuring | not measured yet)   …`. The digital loop leaves out the AD/DA converters.

**The analog chain** (analog in -> AD -> engine -> DA -> analog out; the maintainer: what matters most). An
optional `io.analogLoop` `{"output": 6, "input": 8}` names a pair for a temporary cable, chosen on the I/O page
(not reserved: it is refused while any route uses either side). Only MEASURE ANALOG CHAIN (`POST
/api/engine/roundtrip/analog`) runs it, never anything automatic: the same signal at -20 dBFS on the chosen output
only, and the digital loop in the same run. The converters' share = analog - digital is written at once into
the config file as `converterSamples`, `sampleRate` and `measuredOn` (only that key changes; the user's file,
created from the running one if needed). The page then says `Analog chain   X ms (measured: digital loop now +
converters measured on <date>)`, the digital part being the live loop measurement; without a share it says the
converters are not measured yet. Clearing the pair on the I/O page keeps the share (it belongs to the hardware).

## Block on PipeWire

**Why** (2026-10-30, the maintainer: "I want these settings in the Engine's AUDIO page"): the rig ran a fixed
quantum of 128 from a3-core's PipeWire config (measured digital loop 343 samples, 7.8 ms).

**Periods** (removed the same day as they came, back the same evening, the maintainer: "it should stay"): the
sound card's ALSA periods (2 or 3), through the engine's own WirePlumber drop-in
`~/.config/wireplumber/wireplumber.conf.d/80-a3-engine-alsa.conf` (`api.alsa.period-num` on the engine's ALSA nodes
only; 3, PipeWire's own choice on the rig, writes no file) and a WirePlumber restart (`systemctl --user restart
wireplumber`), which takes the device away for about two seconds; the page says so before APPLY. What made the first
attempt unsafe is closed: the drop-in names the configured device (`default.configured.audio.*`, SystemDevice.h), never
the default of the moment, and while WirePlumber restarts the engine links nothing to `system:*` and removes what is
linked there (see "Who owns a link"; tested as a restart window in `tests/app/SystemDevice.cpp`). Measured on the rig:
2 periods 348 samples, 3 periods 344 (PipeWire drives the Scarlett by timer).

**Stored** in `engine.json`'s backend section: `blockSize` (32..2048; the page offers 32, 64, 128, 256, 512,
1024) and `periods` (2 or 3, default 3). Default 128 since 2026-12-15, as the three shipped drop-ins say (a3nuc1's Scarlett glitched at 64; 64 from 2026-11-06, when the digital loop went from 343 samples, 7.8 ms, to 212 samples, 4.8 ms; 128 before). A change on the page is written at once (only
that key, like the converters' share), no Save.

**Block**: `pw-metadata -n settings 0 clock.force-quantum N`, live; the engine follows through its buffer-size
callback and measures the round trip again. At an engine **start** the shipped 128 writes 0 (no force), so PipeWire's own quantum from a3-core's
`pipewire.conf.d` runs as shipped; a **live** change from the page always writes its value, the shipped 128 too:
nodes with `node.lock-quantum` keep a running graph where it is when the force is merely released (2026-11-07). PipeWire 1.6 does not clamp a forced quantum to `clock.min-quantum`
(`settings.check-quantum` is off by default; the graph takes min = max = force), so min-quantum 128 stays untouched (a block of 64 still applies)
and nothing needs restoring. The engine forces its stored block at every start: it remembers it, nothing else sets
it. The engine requests no `node.latency` of its own (jack.conf's 128/44100 applies to every JACK client); a forced
quantum overrides every client's, so the REAPER/CLAP trap of 2026-10-25 (force above node.latency) is gone with
REAPER, but another JACK client that cannot follow a buffer-size change would show it first.

**The page**: a choice is applied only on APPLY; the line before it says a block applies live and new periods
restart WirePlumber. REVERT goes back to the previous choice (previous periods after the same question). The info below then shows the new `Block N frames`, DSP load and xruns, and the measured round
trip. Commands run through `posix_spawn` (never fork, the engine is large; `app/CommandRunner.h`) on the control
thread. Over the control API: `POST /api/engine/timing` `{"block", "periods"}`, and the status's `timing` (applied, previous, message). On a JUCE device type the block is the device's
buffer size (Save).

## Build and test

Prerequisites: CMake 3.16 or newer, a C++17 compiler, JUCE 9.0.3 installed as a CMake package
(`JUCE_PREFIX_PATH`, default `~/local/juce`), `libgtest-dev`, `libfftw3-dev` (JUCE's FFT runs on FFTW; on
JUCE's built-in fallback the engine needs about 1.7 times the time at a block of 64), and the JACK development files (`libjack-jackd2-dev`, found through
pkg-config). JUCE's FFTW wrapper allocates in the audio callback unless it carries
`cmake/patches/juce-9.0.3-fftw-realtime.patch` (`patch -p1 -d <JUCE include dir>/JUCE-9.0.3`); without it
`FftBackend.TransformsAllocateNothing` and the `EngineAllocation` tests fail, so configure refuses an unpatched JUCE
(`cmake/CheckJuceFftPatch.cmake`; `-DA3_ALLOW_UNPATCHED_JUCE_FFT=ON` builds anyway, for a machine that only runs tests). Without JACK, configure with
`-DA3_ENGINE_BENCH=OFF` to build only the strip and its tests.

`./test.sh` builds (at `nice -n 19`) and runs the tests, which compare the rebuilds against the
unchanged upstream Airwindows plugins in `tests/engine/reference/` (MIT, test-only). Packaging tests:
`python3 -m unittest discover -s tests/packaging` (set `A3_SCRATCH` to a roomy directory if `/tmp`
is small).

- The tests of what moved to a3-library (gain laws, PurestGain, link planning, delay parameters, the IEM nodes, the
  Layout parser, the patched DualDelay on its own) run there (`third_party/a3-library/test.sh`); `curves-golden.json`
  went with them.
- `tests/engine/data/a3-osc.json` is a copy of the OSC truth from a3-core's branch
  `feat/plan-4b-engine-mode` (commit 63cdcbe: the engine's words `channel.source`, `aux-return.source`,
  `aux-return.cue`, `delay.bpm`, `engine.open`, `engine.hello`, and what `engine.osc` carries). The
  app's tests read the words the engine understands from `engine.osc`'s `carries` in this copy. That
  branch moves to a3-core's `main` on merge; this reference then changes with it. Refreshed 2026-10-27
  from a3-core `feat/core-truth` 78230b9 (`engine.control`, the meters from the engine: Task 22),
  then from a3-core `feat/core-cut` 62f17a5 (the `vu` meaning names no REAPER outputs);
  `tests/core/EngineTruth.h` loads it for the suites that pin the engine's meters.
- `a3-engine-bench` never connects anything. It reads the truth at runtime from `--truth FILE`
  (default `/usr/share/a3/a3-osc.json`).

## Core in C++

`src/a3-core/` is `a3-core-lib` (namespace `a3core`), a pure library that carries the A³ Core
logic ported from a3-core's Python. It links only `a3-engine-juce`: no audio device, no GUI. Its
own GoogleTest runner is `build/tests/core/a3-core-tests`; `./test.sh --core [gtest args]` builds
and runs just that, plain `./test.sh` builds everything and runs both runners (each prints its
build timestamp). `A3_TARGET=<target> ./build.sh` builds a single target.

The parity guard `tests/parity/test_cases_are_ported.py` checks `tests/core/parity/cases.tsv`
(one row per Python test case: ported, retired or staying in Python) against the `TEST`/`TEST_F`
names in `tests/core` and `tests/engine`. See `tools/parity/README.md`.

## Third-party code and data

- **IEM Plug-in Suite** (Institute of Electronic Music and Acoustics, Graz), GPL-3.0-or-later,
  v1.16.0, a git submodule of a3-library at `third_party/a3-library/third_party/IEMPluginSuite`, compiled
  from source; no file in it is edited (its own nested submodules are not used). Plug-ins are patched in the
  build tree: a3-library's `patches/iem/DualDelay-crossfade.patch` (a delay-time jump crossfades instead of
  gliding) is applied at configure time to a copy of `DualDelay/Source` under the build directory, and
  configure stops, naming the patch, when it no longer applies. Initialise both with
  `git submodule update --init third_party/a3-library && git -C third_party/a3-library submodule update --init third_party/IEMPluginSuite`
  (not `--recursive`); CMake stops with that message when either is missing.
- **KU100 HRIR data** in IEM's BinauralDecoder (`BinauralDecoder/Source/IRs/*.wav`, `EQ/*.wav`),
  GPL-3.0-or-later AND CC BY 3.0: HRIR data: Benjamin Bernschütz, TH Köln, "A Spherical Far Field HRIR/HRTF Compilation of the Neumann KU 100", Proceedings of the 40th Italian (AIA) Annual Conference on Acoustics and the 39th German Annual Conference on Acoustics (DAGA), Merano 2013; dataset https://zenodo.org/records/3928297, licensed CC BY 3.0 (https://creativecommons.org/licenses/by/3.0/). Binaural IRs rendered from it by IEM (MagLS); headphone EQs by Benjamin Bernschütz.
- **Roboto** fonts (Google, Apache-2.0), embedded with IEM's editors, never shown.
- **JUCE** 9.0.3, AGPLv3, as before.

The package copyright (`/usr/share/doc/a3-engine/copyright`) carries the CC BY 3.0 and Apache-2.0
licence texts and the attribution above.

## Plan 1, parked 2026-10-06

### What this is

The C++/JUCE audio-engine foundation written as "Plan 1" (2026-09-21/22) of the A³ app: the first
pieces of an engine that could one day render what REAPER renders today. It was developed inside
`a3-motion-ui` (`src/a3-audio-engine/`, merged there as `0fd6623`, last touched at `ff56cf3`) behind
the CMake switch `A3_AUDIO_ENGINE_ENABLED`, off in the device build.

| Here | Came from (a3-motion-ui) | What it does |
|---|---|---|
| `src/a3-audio-engine/ControlSurface.{hh,cc}` | `src/a3-audio-engine/` | Hands per-channel directions from a control thread to the audio thread without locks. |
| `src/a3-audio-engine/SpatBackendInternal.{hh,cc}` | `src/a3-audio-engine/` | A Motion `SpatBackend` that calls the `ControlSurface` instead of sending OSC. |
| `src/a3-audio-engine/OutputOrder.{hh,cc}` | `src/a3-audio-engine/` | Maps layout outputs to device channels, so a speaker order can be corrected. |
| `src/a3-audio-engine/SpeakerTest.{hh,cc}` | `src/a3-audio-engine/` | Walks pink noise at −40 dBFS from box to box (passed on the rig 2026-09-22, 4.1, no clicks). |
| `src/a3-audio-engine/ChunkedRender.{hh,cc}` | `src/a3-audio-engine/` | The render loop: speaker test → layout buffer → output order, in fixed chunks. |
| `src/a3-audio-engine/CMakeLists.txt` | `src/a3-audio-engine/` | The static library target as it was; it relies on the top-level CMake of a3-motion-ui. |
| `tests/unit/*.cc` | `src/a3-motion-tests/unit/` | GoogleTest suites for the five units above (27 tests). |
| `host/motion-ui-host.cc` | `src/a3-motion-ui/StandaloneApp.*`, `A3MotionAudioProcessor.*` | **An extract, not a compile unit**: the `#ifdef A3_AUDIO_ENGINE_ENABLED` blocks that owned `AudioDeviceManager`/`AudioProcessorPlayer`, switched on `JUCE_JACK` and read `A3_AUDIO_DEVICE_TYPE` / `A3_AUDIO_OUTPUT_DEVICE` / `A3_SPEAKER_TEST`. |

File headers are kept as they were in a3-motion-ui (GPL-3.0-or-later). The commit history lives in
a3-motion-ui: `db8e8a2` (ControlSurface) … `53efd30` (speaker test at −40 dBFS), merged in `0fd6623`,
review fixes `4ef5d80`.

### Why it is here and why it is parked

- **2026-10-06, decided by the maintainer:** a3-motion-ui is a pure OSC interface and contains no
  audio functions. Core does the audio processing, StemDeck plays. So the engine library, the
  channel strip and a future `a3-engine-bench` left a3-motion-ui; they were parked under `engine/` in
  a3-core for a few hours, then given **this repository** (decided the same night). a3-motion-ui now builds with no audio
  device type compiled in (`JUCE_ALSA=0`, `JUCE_JACK=0`), held by its test `MotionIsPureOsc`.
- **2026-10-06 (night):** feature builds stopped; the system is stabilised on today's feature set
  with REAPER. Plan 2 (the channel strip) and Plan 3 (IEM) wait. Hence parked: kept, not built.

The plans and their reasoning (workspace notes, not part of this repository):

- `.claude/notes/2026-09-21-a3-app-und-plattform.md` — the A³ app design, Plan 1, "Wer das Audio
  hostet", the handover list from Plan 1 to Plan 2, the twelve named outputs.
- `.claude/notes/2026-10-06-a3-app-plan-2-channel-strip.md` — Plan 2 (channel strip,
  level-identical to REAPER), "Decided 2026-10-06" and "Parked 2026-10-06".

### What it would need to build

Nothing of this is wired up, on purpose. Whoever takes it up needs:

1. **CMake (3.16 or newer while the precompiled header is kept) and JUCE 9.0.3** (the one JUCE every A³ product builds against; installed as a
   CMake package, `find_package(JUCE CONFIG REQUIRED)`), plus GoogleTest (`libgtest-dev`) for the
   tests. The units use `juce_audio_basics` only.
2. **To be wired into the top-level `CMakeLists.txt`**, which today builds only `src/a3-engine/`,
   `bench/` and the tests: `src/a3-audio-engine/CMakeLists.txt` calls
   `a3_precompile_juce_header()` (defined in a3-motion-ui's top-level CMake) and links
   `a3-motion-engine`. Either drop the precompiled header or bring the helper along.
3. **The Motion coupling decided anew.** `SpatBackendInternal` implements
   `a3-motion-engine/backends/SpatBackend.hh` from a3-motion-ui, and its test drives a
   `MotionEngine` through the constructor that takes a backend. With Motion as a pure OSC device,
   Core would rather feed the `ControlSurface` from the OSC it already receives; then
   `SpatBackendInternal` and its test go, and the engine needs nothing from a3-motion-ui.
4. **A host.** `host/motion-ui-host.cc` shows how the app opened a device; Plan 2 decided against
   JUCE's JACK device (it auto-connects and registers ghost ports) in favour of registering twelve
   named JACK ports itself.
5. **The open handover items** from Plan 1 (logger ownership, thread-safe `OutputOrder`,
   non-throwing `deviceChannelFor()`, >31-channel buffers, `ScopedNoDenormals`, an end-to-end test
   replacing `TheEngineCanSendThroughIt`) — listed in the first note above.

Until then the Plan 1 code is not built by the top-level CMake and not part of the package.
