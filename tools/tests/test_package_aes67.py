"""AES67 and PTP on the Core, enabled (2026-10-14).

The Core sends AES67 on its audio socket -- the second one, the truth's
network.audio_port -- and is PTP master there. Remote StemDecks play into it
and record from it. PipeWire runs the AES67 side as a second instance
(a3-aes67.service) with the config a3-osc-render renders from a template: the
socket is this machine's, everything else is the package's. The senders are
the aes67_streams table's Core rows, one rtp-sink block each from
pipewire-aes67-sink.conf.in (the C++ renderer, tests/core/Render.cpp); this
Python renderer renders the rest of the config and no sender.

What the rig settled on (2026-10-13/14), each a test below: the sender is not
in the PTP group -- the Scarlett drives it like the engine (then REAPER), so
the samples go out unconverted and the engine is never pulled under PTP; received streams are in the
PTP group with 12 ms of buffer; the PTP driver outranks every other driver;
errors only in the log, or journald throttles the real errors away under the
sender's "missing timeout" warnings.

A machine without an audio socket gets neither AES67 nor PTP.
"""

import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from tools.tests.paths import DEBIAN, DEPLOYMENT_UNITS, PACKAGE

LIB = Path(__file__).resolve().parents[1] / "lib"
UNITS = DEPLOYMENT_UNITS
UNIT = UNITS / "a3-aes67.service"
POSTINST = DEBIAN / "postinst"
TRUTH_FILE = PACKAGE / "usr/share/a3/a3-osc.json"

sys.path.insert(0, str(LIB))
import a3_osc          # noqa: E402
import a3_osc_render   # noqa: E402

TRUTH = a3_osc.load(TRUTH_FILE)

# The last commit before the deck rule; the sender part must stay byte-equal to it.
BASELINE = "06293e5"


class TruthWithPort:
    """The package's truth with another audio socket."""

    def __init__(self, port):
        self._port = port

    def __getattr__(self, name):
        return getattr(TRUTH, name)

    def network(self):
        network = TRUTH.network()
        network["audio_port"] = self._port
        return network


def rendered(port="enp9s0", hostname="core-x"):
    return a3_osc_render.aes67_conf(TruthWithPort(port), hostname)


def sink_template():
    return a3_osc_render.AES67_SINK_TEMPLATE.read_text()


def source_template():
    return a3_osc_render.AES67_SOURCE_TEMPLATE.read_text()


def block(text, start):
    """The `{ ... }` block that opens on the first line matching `start`."""
    begin = re.search(start, text).start()
    depth, i = 0, text.index("{", begin)
    for j in range(i, len(text)):
        if text[j] == "{":
            depth += 1
        elif text[j] == "}":
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
    raise AssertionError(f"no closed block after {start}")


def settings(text):
    """Every `key = value` outside comments, in order."""
    found = []
    for line in text.splitlines():
        line = line.split("#", 1)[0]
        match = re.match(r"\s*([\w.-]+)\s*=\s*(.+?)\s*$", line)
        if match:
            found.append((match.group(1), match.group(2).strip('"')))
    return found


def value(text, key):
    values = [v for k, v in settings(text) if k == key]
    if len(values) != 1:
        raise AssertionError(f"{key} set {len(values)} times")
    return values[0]


class TheConfigIsThisMachines(unittest.TestCase):
    def test_every_socket_named_is_the_audio_port(self):
        text = rendered("enp9s0")
        named = [v for k, v in settings(text)
                 if k in ("local.ifname", "clock.interface")]
        self.assertEqual(named, ["enp9s0"] * 2)
        self.assertEqual(value(sink_template(), "local.ifname"), "@AUDIO_PORT@")

    def test_no_sender_is_named_after_the_host(self):
        # The 12-channel "AES67 <host> out" was retired on 2026-11-17.
        text = rendered(hostname="core-x")
        self.assertNotIn("core-x", text)
        self.assertNotIn("libpipewire-module-rtp-sink", text)
        self.assertEqual(value(sink_template(), "sess.name"), "@SENDER_NAME@")

    def test_nothing_is_left_unrendered(self):
        self.assertNotIn("@", rendered())

    def test_it_says_where_it_comes_from(self):
        self.assertTrue(rendered().startswith(a3_osc_render.HEADER))

    def test_no_audio_port_is_no_config(self):
        self.assertIsNone(rendered(port=""))


class TheTruthNamesTheAudioNetwork(unittest.TestCase):
    """The audio network's groups and ports are in the truth like every other
    port (decided 2026-10-14), so the ports page lists them and the config
    takes them from there instead of writing them a second time."""

    def endpoint(self, program, role):
        listener = TRUTH.listener(program, role)
        return TRUTH.host(listener["host"]), listener["port"]

    def test_the_hosts_stream_is_gone(self):
        with self.assertRaises(Exception):
            TRUTH.listener("aes67", "stream")

    def test_the_announcements(self):
        self.assertEqual(("239.255.255.255", 9875), self.endpoint("aes67", "sap"))

    def test_ptp(self):
        self.assertEqual(("224.0.1.129", 319), self.endpoint("ptp4l", "event"))
        self.assertEqual(("224.0.1.129", 320), self.endpoint("ptp4l", "general"))

    def test_the_sender_takes_the_stream_from_the_truth(self):
        sender = block(sink_template(), "libpipewire-module-rtp-sink")
        self.assertEqual("@STREAM_IP@", value(sender, "destination.ip"))
        self.assertEqual("@STREAM_PORT@", value(sender, "destination.port"))

    def test_the_config_takes_the_announcements_from_the_truth(self):
        sap = block(rendered(), "libpipewire-module-rtp-sap")
        self.assertEqual("239.255.255.255", value(sap, "sap.ip"))
        self.assertEqual("9875", value(sap, "sap.port"))

    def test_the_template_writes_none_of_them(self):
        template = (a3_osc_render.AES67_TEMPLATE.read_text()
                    + a3_osc_render.AES67_SINK_TEMPLATE.read_text()
                    + a3_osc_render.AES67_SOURCE_TEMPLATE.read_text())
        for written in ("239.69.", "239.255.255.255", "5004", "9875"):
            self.assertNotIn(written, template)


class WhatTheRigSettledOn(unittest.TestCase):
    def setUp(self):
        self.text = rendered()
        self.sink = block(sink_template(), "libpipewire-module-rtp-sink")

    def test_each_streams_channels_at_the_rigs_rate(self):
        self.assertEqual(value(self.sink, "audio.channels"), "@CHANNELS@")
        self.assertEqual(value(self.sink, "audio.rate"), "44100")

    def test_the_sender_is_outside_the_ptp_group(self):
        self.assertNotIn("node.group", dict(settings(block(self.sink, "stream.props"))))

    def rules(self):
        """The stream.rules list: everything from there on (the rendered
        config has no sender module after it)."""
        return self.text[self.text.index("stream.rules"):]

    def rule(self, name_pattern):
        """The stream rule whose match is `rtp.session = name_pattern`."""
        start = self.rules().index(f'rtp.session = "{name_pattern}"')
        return block(self.rules()[start:], "create-stream")

    def test_no_receive_rule_matches_on_sess_name(self):
        # PipeWire 1.6.9 module-rtp-sap matches stream.rules against the
        # properties of the *received* session, which session_new() fills with
        # rtp.session (the SDP s= name), node.name, media.name and rtp.*; there
        # is no sess.name, so such a rule never matches and no stream is
        # created (found on the rig 2026-10-28). sess.name stays valid only in
        # the rtp-sink args, the sender side.
        self.assertNotIn("sess.name", self.rules())

    def test_received_streams_are_in_the_ptp_group_with_12_ms(self):
        create = self.rule("~^AES67 Core ")
        self.assertEqual(value(create, "node.group"), "pipewire.ptp0")
        self.assertEqual(value(create, "sess.latency.msec"), "12")

    def deck_source(self):
        """The static receive source of a deck stream (2026-12-06): one per deck
        and deck row, rendered by the C++ renderer from this template."""
        return block(source_template(), "libpipewire-module-rtp-source")

    def test_deck_streams_are_received_outside_the_ptp_group(self):
        keys = dict(settings(self.deck_source()))
        self.assertNotIn("node.group", keys)
        self.assertEqual(keys["node.virtual"], "false")
        self.assertEqual(keys["media.class"], "Audio/Source")
        self.assertEqual(keys["device.api"], "aes67")
        # The receive buffer must hold one quantum plus the arrival jitter.
        # 2026-10-30 at Block 128 (2.9 ms) on the lossy network, decks B and C:
        # 4 ms clean, 2 ms crackled. At Block 64 on 2026-11-07 (clean network):
        # 2 ms was clean for about 15 minutes, then artifacts on both decks;
        # 3 ms had artifacts; 4 ms was clean.
        self.assertEqual(keys["sess.latency.msec"], "4")

    def test_a_restarted_deck_sender_is_heard_again(self):
        # A restarted sender has a new SSRC; a source that keeps the old one is
        # silent for good (bench, 2026-12-06).
        self.assertEqual(value(self.deck_source(), "sess.ignore-ssrc"), "true")

    def test_the_core_has_no_discovery_rule_for_the_decks(self):
        # Beside the static sources a rule would make every deck stream twice.
        self.assertNotIn("~^AES67 deck ", self.rules())

    def test_every_receiver_keeps_its_resampler(self):
        # 2026-10-30, review of the one clock: with the clock role steering
        # the PTP clock to the Scarlett, the deck receivers' correction is
        # about 1.0 and costs nothing. Without the resampler, any clock role
        # that is not locked (no `clock` group yet, a fault, a holdover) walks
        # the decks' 6 ms FIFO into a resync click within minutes. Turning it off
        # is a later, separate, soak-gated step (PROGRAM.md, "The one clock").
        self.assertNotIn("resample.disable", self.text)

    def test_deck_source_receives_the_whole_packet(self):
        # rtp-source's receive buffer is net.mtu bytes (default 1280); the
        # deck's packet was 1365 B and was cut to 10 of 11 frames.
        self.assertEqual(value(self.deck_source(), "net.mtu"), "1500")

    def test_deck_source_sets_no_packet_time(self):
        # PipeWire 1.6.9 died of SIGFPE with both set.
        keys = dict(settings(self.deck_source()))
        self.assertNotIn("rtp.ptime", keys)
        self.assertNotIn("rtp.framecount", keys)

    def test_the_core_rule_comes_before_the_announcements(self):
        rules = self.rules()
        self.assertLess(rules.index("~^AES67 Core "), rules.index("sess.sap.announce"))

    def test_the_core_rule_and_the_deck_rule_are_disjoint(self):
        # Since 2026-11-17 the Core sends "AES67 Core MAIN|BOOTH|REC|PHONES";
        # the retired "AES67 <host> out" is matched by neither rule.
        deck = re.compile(r"^AES67 deck ")
        core = re.compile(r"^AES67 Core ")
        for name in ("AES67 deck A", "AES67 deck B"):
            self.assertTrue(deck.search(name), name)
            self.assertFalse(core.search(name), name)
        for name in ("AES67 Core MAIN", "AES67 Core BOOTH", "AES67 Core REC", "AES67 Core PHONES"):
            self.assertTrue(core.search(name), name)
            self.assertFalse(deck.search(name), name)
        for name in ("AES67 a3nuc1 out", "AES67 a3nuc2 out"):
            self.assertFalse(core.search(name), name)
            self.assertFalse(deck.search(name), name)

    def test_the_core_rule_matches_every_core_row_of_the_table(self):
        core = re.compile(r"^AES67 Core ")
        for row in TRUTH.data()["aes67_streams"]:
            if row["sender"] == "core":
                self.assertTrue(core.search(row["session"]), row["key"])

    def test_sender_part_is_unchanged(self):
        # The sender block moved into pipewire-aes67-sink.conf.in (one per
        # stream since 2026-11-06), so the sink template, filled with the
        # values the baseline wrote in place and without the session-id
        # line (added 2026-11-17), is held against the baseline's sender,
        # setting by setting.
        marker = "    { name = libpipewire-module-rtp-sink"
        template = PACKAGE / "home/aaa/.local/share/a3-core/pipewire/pipewire-aes67.conf.in"
        before = subprocess.run(
            ["git", "show", f"{BASELINE}:{template.relative_to(PACKAGE.parents[2])}"],
            cwd=PACKAGE, capture_output=True, text=True)
        if before.returncode != 0:
            self.skipTest(f"{BASELINE} is not in this clone")
        baseline = before.stdout
        sink = sink_template().replace("            @SESS_ID_LINE@\n", "")
        names = ", ".join(f'"CH{k}"' for k in range(1, 13))
        for placeholder, filled in (("@PTIME@", "0.5"), ("@CHANNELS@", "12"),
                                    ("@CHANNEL_NAMES@", names),
                                    ("@NODE_NAME@", "rtp-sink")):
            sink = sink.replace(placeholder, filled)
        # Settings, not bytes: the comments may say what changed since.
        self.assertEqual(settings(sink), settings(baseline[baseline.index(marker):]))

    def test_the_ptp_driver_outranks_the_others(self):
        driver = block(self.text, "factory = spa-node-factory")
        self.assertEqual(value(driver, "node.name"), "PTP0-Driver")
        self.assertEqual(value(driver, "priority.driver"), "1000")

    def test_errors_only_in_the_log(self):
        self.assertEqual(value(block(self.text, "context.properties"), "log.level"), "1")


class WritingIt(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.home = Path(self.tmp.name)
        self.conf = self.home / a3_osc_render.AES67_CONF

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, port="enp9s0"):
        return a3_osc_render.write_aes67_conf(TruthWithPort(port), self.home, "core-x")

    def test_it_is_written_into_pipewires_folder(self):
        self.write()
        self.assertEqual(self.conf.read_text(), rendered(hostname="core-x"))

    def test_a_rendered_one_is_rendered_again(self):
        self.write("enp1s0")
        self.write("enp9s0")
        self.assertIn('"enp9s0"', self.conf.read_text())

    def test_one_written_by_hand_is_kept_and_named(self):
        self.conf.parent.mkdir(parents=True)
        self.conf.write_text("# mine\n")
        said = self.write()
        self.assertEqual(self.conf.read_text(), "# mine\n")
        self.assertIn("kept", said)

    def test_without_an_audio_port_a_rendered_one_goes(self):
        self.write()
        self.write(port="")
        self.assertFalse(self.conf.exists())

    def test_without_an_audio_port_one_written_by_hand_stays(self):
        self.conf.parent.mkdir(parents=True)
        self.conf.write_text("# mine\n")
        self.write(port="")
        self.assertEqual(self.conf.read_text(), "# mine\n")

    def test_the_user_files_include_it(self):
        a3_osc_render.write_user_files(TRUTH, self.home)
        self.assertIn(f'"{TRUTH.network()["audio_port"]}"', self.conf.read_text())


def unit_value(key):
    found = re.findall(rf"(?m)^{key}=(.*)$", UNIT.read_text())
    return " ".join(found)


class TheUnit(unittest.TestCase):
    def test_it_runs_pipewire_on_the_rendered_config(self):
        self.assertEqual(unit_value("ExecStart"),
                         f"/usr/bin/pipewire -c %h/{a3_osc_render.AES67_CONF}")

    def test_it_comes_and_goes_with_pipewire(self):
        self.assertIn("pipewire.service", unit_value("Requires").split())
        after = unit_value("After").split()
        self.assertIn("pipewire.service", after)
        self.assertIn("wireplumber.service", after)

    def test_without_a_config_it_does_not_start(self):
        self.assertEqual(unit_value("ConditionPathExists"),
                         f"%h/{a3_osc_render.AES67_CONF}")

    def test_it_comes_back_by_itself(self):
        self.assertEqual(unit_value("Restart"), "always")

    def test_it_is_started_with_the_session(self):
        self.assertEqual(unit_value("WantedBy"), "default.target")


def postinst_function(name):
    body = re.search(rf"^{name}\(\) \{{.*?^\}}$", POSTINST.read_text(),
                     re.MULTILINE | re.DOTALL)
    if body is None:
        raise AssertionError(f"postinst defines no {name}()")
    return body.group(0)


class ThePostinstEnablesThem(unittest.TestCase):
    """enable_aes67 with the commands it calls stood in for, logged."""

    def run_enable(self, audio_port):
        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp) / "log"
            script = (
                'render_default_network() { printf "INTERFACE=eno1\\nAUDIO_PORT=%s\\n" "$TEST_PORT"; }\n'
                f'systemctl() {{ echo "system $*" >> {log}; }}\n'
                f'user_systemctl() {{ echo "user $*" >> {log}; }}\n'
                f'{postinst_function("audio_port")}\n'
                f'{postinst_function("enable_aes67")}\n'
            )
            script += "enable_aes67\necho went-on\n"
            done = subprocess.run(["sh", "-c", f"set -e\n{script}", "sh"],
                                  env=dict(os.environ, TEST_PORT=audio_port),
                                  capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertIn("went-on", done.stdout)
            return (log.read_text() if log.exists() else ""), done.stdout

    def test_ptp_and_the_sender_on_the_audio_port(self):
        log, _ = self.run_enable("enp9s0")
        self.assertIn("system enable ptp4l@enp9s0.service", log)
        self.assertIn("user enable a3-aes67.service", log)

    def test_no_audio_port_enables_neither(self):
        log, said = self.run_enable("")
        self.assertNotIn("enable ptp4l", log)
        self.assertNotIn("user enable a3-aes67", log)
        self.assertIn("no audio port", said)

    def test_the_clock_role_comes_with_ptp(self):
        log, _ = self.run_enable("enp9s0")
        self.assertIn("user enable a3-clock.service", log)

    def test_no_audio_port_no_clock_role(self):
        log, _ = self.run_enable("")
        self.assertNotIn("user enable a3-clock", log)
        self.assertIn("user disable a3-clock.service", log)

    def test_the_postinst_calls_it(self):
        self.assertRegex(POSTINST.read_text(), r"(?m)^\s*enable_aes67\s*$")


if __name__ == "__main__":
    unittest.main()
