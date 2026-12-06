// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Port of a3-core's tools/tests/test_osc_render.py (B0 f3345dc7feeb): what lives outside the core
// is rendered from the one truth. Plus what tools/parity/record_render.py recorded from B0's
// renderer -- the strings and four homes, compared byte for byte. The tests that read the package's
// own files (postinst, templates, the x11vnc unit, the viewer recipe) read B0's copies from
// data/parity/render/package/; Task 27 rewrites the live files and their pins.
#include <fstream>
#include <map>
#include <regex>
#include <sstream>

#include <gtest/gtest.h>

#include "B0Truth.h"
#include "Render.h"
#include "StateRecorded.h"

using namespace a3core;

namespace
{
const juce::File renderData (A3_CORE_TEST_DATA "/parity/render");

std::string fixture (const juce::String& relative) { return recorded::readBytes (renderData.getChildFile (relative)); }

juce::File aes67Template() { return renderData.getChildFile ("aes67.conf.in"); }

// KEY=value lines, comments and blanks left out.
std::map<std::string, std::string> pairs (const std::string& text)
{
    std::map<std::string, std::string> found;
    std::istringstream stream (text);
    for (std::string line; std::getline (stream, line);)
    {
        const auto trimmed = juce::String (line).trim().toStdString();
        const auto equals = trimmed.find ('=');
        if (trimmed.empty() || trimmed[0] == '#' || equals == std::string::npos)
            continue;
        found[trimmed.substr (0, equals)] = trimmed.substr (equals + 1);
    }
    return found;
}

std::vector<std::string> linesOf (const std::string& text)
{
    std::vector<std::string> out;
    std::istringstream stream (text);
    for (std::string line; std::getline (stream, line);)
        out.push_back (line);
    return out;
}

bool someLineMatches (const std::string& text, const std::string& pattern)
{
    const std::regex re (pattern);
    for (const auto& line : linesOf (text))
        if (std::regex_search (line, re))
            return true;
    return false;
}

juce::var parsed (const std::string& text)
{
    juce::String error;
    auto value = parseJson (juce::String::fromUTF8 (text.data(), static_cast<int> (text.size())), error);
    EXPECT_EQ (error, juce::String());
    return value;
}

juce::var object (std::initializer_list<std::pair<const char*, juce::var>> members)
{
    auto* made = new juce::DynamicObject();
    for (const auto& member : members)
        made->setProperty (juce::Identifier (member.first), member.second);
    return juce::var (made);
}

// The contract with a network.json joined in, as Truth::load makes of it.
Truth joinedWith (const std::string& key, const juce::var& value)
{
    const auto contract = b0::truth().data();
    auto network = contract["network"].clone();
    network.getDynamicObject()->setProperty (juce::Identifier (key), value);
    auto local = object ({ { "hosts", contract["hosts"].clone() }, { "network", network } });
    return Truth (joinTruth (contract, local));
}

Truth shipped() { return b0::truth(); }

// The shipped file as it is on disk, keys in file order -- the canonical text b0::truth() is built
// from sorts them, and json.dumps without sort_keys writes the order it was given.
Truth shippedFile()
{
    auto loaded = Truth::load (renderData.getChildFile ("package/a3-osc.json"), std::nullopt);
    EXPECT_TRUE (std::holds_alternative<Truth> (loaded));
    return std::get<Truth> (loaded);
}
Truth withoutAudioPort() { return joinedWith ("audio_port", juce::String()); }

juce::File truthFile (recorded::TempDir& temp)
{
    const auto file = temp.dir.getChildFile ("a3-osc.json");
    recorded::writeBytes (file, b0::truth().canonical());
    return file;
}

constexpr const char* hostname = "a3nuc1";

std::string analyzerOf (const juce::File& home) { return recorded::readBytes (home.getChildFile (analyzerConfPath)); }
}

// ---- zita is gone (2026-10-14) ----

TEST (Render, TheRenderedFileNamesNoZita) { EXPECT_EQ (oscEnv (shipped()).find ("ZITA"), std::string::npos); }

// ---- VNC ----

TEST (Render, TheTruthNamesVncsListener) { EXPECT_EQ (shipped().listener ("x11vnc", "vnc")["host"].toString(), "any"); }

TEST (Render, TheRenderedFileCarriesVncsPort)
{
    EXPECT_EQ (std::stoi (pairs (oscEnv (shipped()))["A3_VNC_PORT"]), shipped().port ("x11vnc", "vnc"));
}

TEST (Render, TheUnitTakesItsPortFromTheRenderedFile)
{
    const auto text = fixture ("package/x11vnc.service");
    // A system unit's %h is root's home, whatever User= says.
    EXPECT_NE (text.find (std::string ("EnvironmentFile=/home/aaa/") + envFilePath), std::string::npos);
    std::string start;
    for (const auto& line : linesOf (text))
        if (line.rfind ("ExecStart=", 0) == 0)
            start = line;
    EXPECT_NE (start.find ("-rfbport ${A3_VNC_PORT}"), std::string::npos);
    EXPECT_FALSE (std::regex_search (start, std::regex (R"(\b\d{4,5}\b)")));
}

TEST (Render, TheViewerRecipeAsksTheTruth)
{
    // The recipe is a script that asks the truth for the Core's host and VNC's port; run, it prints
    // "QualityLevel 2 <host>::<port>". The script is B0's copy and needs Python to run, which this
    // suite does not (O12): its question is held against the truth, and so is the line it builds.
    const auto recipe = fixture ("package/a3vnc.sh");
    EXPECT_NE (recipe.find ("print(truth.host(\"core\"), truth.port(\"x11vnc\", \"vnc\"))"), std::string::npos);
    EXPECT_NE (recipe.find ("vncviewer QualityLevel 2 \"${host}::${port}\""), std::string::npos);
    EXPECT_EQ (fixture ("texts/viewer-recipe-output"),
               "QualityLevel 2 " + shipped().host ("core") + "::" + std::to_string (shipped().port ("x11vnc", "vnc")) + "\n");
}

// ---- the default network ----

TEST (Render, TheDefaultNetworkIsTheTruths)
{
    const auto shell = pairs (networkDefaults (shipped()));
    const auto network = shipped().network();
    EXPECT_EQ (shell.at ("INTERFACE"), network["interface"].toString().toStdString());
    EXPECT_EQ (shell.at ("ADDR"), network["address"].toString().toStdString());
    EXPECT_EQ (shell.at ("GATEWAY"), network["gateway"].toString().toStdString());
    EXPECT_EQ (shell.at ("DNS"), network["dns"].toString().toStdString());
}

TEST (Render, TheDefaultPutsTheAudioNetworkOnTheOtherPort)
{
    const auto shell = pairs (networkDefaults (shipped()));
    const auto network = shipped().network();
    EXPECT_EQ (shell.at ("AUDIO_PORT"), network["audio_port"].toString().toStdString());
    EXPECT_EQ (shell.at ("AUDIO_ADDR"), network["audio_address"].toString().toStdString());
    EXPECT_EQ (shell.count ("BRIDGE_WITH"), 0u);
}

TEST (Render, PostinstTakesTheDefaultFromTheTool)
{
    const auto text = fixture ("package/postinst");
    EXPECT_TRUE (someLineMatches (text, R"(a3-osc-render"? network)"));
    EXPECT_EQ (text.find ("ADDR=\"192.168."), std::string::npos);
}

TEST (Render, TheQuestionsDefaultToTheTruth)
{
    // debconf reads its defaults from the static templates file, so they cannot be rendered -- they
    // are held against the truth instead.
    std::map<std::string, std::string> defaults;
    std::string question;
    for (const auto& line : linesOf (fixture ("package/templates")))
    {
        if (line.rfind ("Template: ", 0) == 0)
            question = line.substr (10);
        else if (line.rfind ("Default:", 0) == 0)
            defaults[question] = juce::String (line.substr (8)).trim().toStdString();
    }
    const auto network = shipped().network();
    EXPECT_EQ (defaults["a3-core/interface"], network["interface"].toString().toStdString());
    EXPECT_EQ (defaults["a3-core/address"], network["address"].toString().toStdString());
    EXPECT_EQ (defaults["a3-core/gateway"], network["gateway"].toString().toStdString());
    EXPECT_EQ (defaults["a3-core/dns"], network["dns"].toString().toStdString());
    EXPECT_EQ (defaults["a3-core/audio-address"], network["audio_address"].toString().toStdString());
}

TEST (Render, NetworkDefaultsAsPython)
{
    EXPECT_EQ (networkDefaults (shipped()), fixture ("texts/network-defaults"));
    EXPECT_EQ (networkDefaults (joinedWith ("address", juce::String ("10.1.2.3/24"))), fixture ("texts/network-defaults-moved"));
}

// ---- the analyzer's targets ----

TEST (Render, EveryRouteFromTheAnalyzerIsATarget)
{
    const auto truth = shipped();
    const auto targets = pairs (analyzerBlock (truth));
    for (const auto& route : truth.routes())
    {
        if (route["from"].toString() != "beat-analyzer")
            continue;
        const auto to = route["to"].toString().toStdString();
        const auto dot = to.find ('.');
        const auto program = to.substr (0, dot), role = to.substr (dot + 1);
        if (carriesVu (route))
            continue;
        const auto endpoint = truth.endpoint (program, role);
        SCOPED_TRACE (to);
        EXPECT_EQ (targets.at ("OSC_HOST_" + program), endpoint.host + ":" + std::to_string (endpoint.port));
    }
}

TEST (Render, AMeterRouteOfTheAnalyzersRendersNoLine)
{
    // The analyzer has no meter code left since O13 (the engine measures /vu). B0's truth still
    // routes /vu from it, to the mixer among others: no OSC_VU_ line for any of them.
    EXPECT_EQ (analyzerBlock (shipped()).find ("OSC_VU_"), std::string::npos);
}

TEST (Render, TheAnalyzerGetsNoMeterAddress)
{
    EXPECT_EQ (analyzerBlock (shipped()).find ("OSC_ADDRESS_VU"), std::string::npos);
}

TEST (Render, NothingElseIsATarget)
{
    const auto targets = pairs (analyzerBlock (shipped()));
    size_t routed = 0, sentTo = 0;
    for (const auto& route : shipped().routes())
        routed += route["from"].toString() == "beat-analyzer" && ! carriesVu (route) ? 1 : 0;
    for (const auto& target : targets)
        sentTo += target.first.rfind ("OSC_HOST_", 0) == 0 ? 1 : 0;
    EXPECT_EQ (sentTo, routed);
}

TEST (Render, TheAnalyzerSpeaksTheTruthsWords)
{
    // Its addresses and the Pro DJ Link ports, too (beat-analyzer's Config::OscWords reads them).
    const auto truth = shipped();
    const auto targets = pairs (analyzerBlock (truth));
    EXPECT_EQ (targets.at ("OSC_ADDRESS_BEAT"), truth.pattern ("beat"));
    EXPECT_EQ (targets.at ("OSC_ADDRESS_TAP"), truth.pattern ("tap"));
    EXPECT_EQ (targets.at ("OSC_ADDRESS_CLOCKMODE"), truth.pattern ("clockmode"));
    EXPECT_EQ (std::stoi (targets.at ("PIONEER_PORT_ANNOUNCE")), truth.port ("prolink", "announce"));
    EXPECT_EQ (std::stoi (targets.at ("PIONEER_PORT_BEAT")), truth.port ("prolink", "beat"));
    EXPECT_EQ (std::stoi (targets.at ("PIONEER_PORT_STATUS")), truth.port ("prolink", "status"));
}

TEST (Render, TheAnalyzerListensWhereTheTruthSays)
{
    EXPECT_EQ (std::stoi (pairs (analyzerBlock (shipped())).at ("OSC_PORT_A3MOTION")), shipped().port ("beat-analyzer", "clock"));
}

// ---- the analyzer's file of its own ----

TEST (Render, TheFileSitsInTheAnalyzersConfD) { EXPECT_STREQ (analyzerConfPath, ".config/beat-analyzer/conf.d/50-a3-osc.env"); }

TEST (Render, TheFileSaysWhoseItIs)
{
    const auto block = analyzerBlock (shipped());
    const auto first = linesOf (block).front();
    EXPECT_EQ (first[0], '#');
    EXPECT_NE (first.find ("a3-osc-render"), std::string::npos);
}

TEST (Render, WrittenWholeAndTheSameAgain)
{
    recorded::TempDir temp;
    writeUserFiles (shipped(), temp.dir, hostname, aes67Template(), layoutFreeTxStreams (shipped(), hostname));
    const auto once = analyzerOf (temp.dir);
    EXPECT_EQ (once, analyzerBlock (shipped()));
    auto stale = once;
    stale.replace (stale.find ('='), 1, "=stale");
    recorded::writeBytes (temp.dir.getChildFile (analyzerConfPath), stale);
    writeUserFiles (shipped(), temp.dir, hostname, aes67Template(), layoutFreeTxStreams (shipped(), hostname));
    EXPECT_EQ (analyzerOf (temp.dir), once);
}

TEST (Render, AReaderNeverSeesAnEmptyFile)
{
    // Core rewrites the file at every start while the analyzer may be reading it: the new file is
    // swapped in whole, never emptied first.
    recorded::TempDir temp;
    const auto conf = temp.dir.getChildFile (analyzerConfPath);
    recorded::writeBytes (conf, "OLD=1\n");
    std::ifstream reader (conf.getFullPathName().toStdString(), std::ios::binary);
    writeUserFiles (shipped(), temp.dir, hostname, aes67Template(), layoutFreeTxStreams (shipped(), hostname));
    std::stringstream seen;
    seen << reader.rdbuf();
    EXPECT_EQ (seen.str(), "OLD=1\n");
    EXPECT_EQ (analyzerOf (temp.dir), analyzerBlock (shipped()));
}

TEST (Render, NoTemporaryFileIsLeftForTheAnalyzerToRead)
{
    recorded::TempDir temp;
    writeUserFiles (shipped(), temp.dir, hostname, aes67Template(), layoutFreeTxStreams (shipped(), hostname));
    juce::StringArray names;
    for (const auto& entry : juce::RangedDirectoryIterator (temp.dir.getChildFile (analyzerConfPath).getParentDirectory(), false))
        names.add (entry.getFile().getFileName());
    EXPECT_EQ (names.joinIntoString (","), "50-a3-osc.env");
}

TEST (Render, TheOldCheckoutEnvIsLeftAlone)
{
    // The package never reads build/.env; the rig's copy is carried over by hand, not rewritten here.
    recorded::TempDir temp;
    const auto old = temp.dir.getChildFile ("a3-system/beat-analyzer/build/.env");
    recorded::writeBytes (old, "LOG_LEVEL=1\n");
    writeUserFiles (shipped(), temp.dir, hostname, aes67Template(), layoutFreeTxStreams (shipped(), hostname));
    EXPECT_EQ (recorded::readBytes (old), "LOG_LEVEL=1\n");
}

// ---- the tool writes the files ----

TEST (Render, UserWritesTheEnvFileAndTheAnalyzersFile)
{
    recorded::TempDir temp;
    writeUserFiles (shipped(), temp.dir, hostname, aes67Template(), layoutFreeTxStreams (shipped(), hostname));
    EXPECT_EQ (recorded::readBytes (temp.dir.getChildFile (envFilePath)), oscEnv (shipped()));
    EXPECT_EQ (analyzerOf (temp.dir), analyzerBlock (shipped()));
    EXPECT_FALSE (temp.dir.getChildFile ("a3-system").exists());
}

TEST (Render, ARefusedNetworkFileIsSaid)
{
    // Final review 2026-10-02: the postinst would configure the interface from the package's values
    // without a word about the maintainer's file.
    recorded::TempDir temp;
    const auto broken = temp.dir.getChildFile ("network.json");
    recorded::writeBytes (broken, "{");
    auto loaded = Truth::load (truthFile (temp), broken);
    ASSERT_TRUE (std::holds_alternative<Truth> (loaded));
    const auto notice = refusedNetworkNotice (std::get<Truth> (loaded));
    ASSERT_TRUE (notice.has_value());
    EXPECT_NE (notice->find ("network.json"), std::string::npos);
    EXPECT_NE (notice->find ("refused"), std::string::npos);
    EXPECT_EQ (notice->rfind ("network.json refused, the package's defaults are used: ", 0), 0u);
    EXPECT_EQ (notice->back(), '\n');
    EXPECT_FALSE (refusedNetworkNotice (shipped()).has_value());
}

TEST (Render, NetworkPrintsShellAssignments)
{
    EXPECT_EQ (networkDefaults (shipped()), fixture ("texts/network-defaults"));
    EXPECT_EQ (pairs (networkDefaults (shipped())).size(), 6u);
}

TEST (Render, PostinstRendersForTheUser) { EXPECT_TRUE (someLineMatches (fixture ("package/postinst"), R"(a3-osc-render"? user)")); }

TEST (Render, PostinstCreatesTheNetworkFileAsTheUser)
{
    EXPECT_TRUE (someLineMatches (fixture ("package/postinst"), R"(sudo -u "\$APPUSER" -H [^\n]*a3-osc-render"? network-file)"));
}

TEST (Render, PostinstRendersTheUsersNetworkAsRoot)
{
    EXPECT_TRUE (someLineMatches (fixture ("package/postinst"),
                                  R"(A3_NETWORK="\$\{USER_HOME\}/\.config/a3/network\.json" [^\n]*a3-osc-render"? network$)"));
}

// ---- the network file ----

TEST (Render, ItHoldsTheTwoNetworkBlocks)
{
    const auto data = parsed (networkFile (shipped()));
    ASSERT_NE (data.getDynamicObject(), nullptr);
    EXPECT_EQ (data.getDynamicObject()->getProperties().size(), 2);
    EXPECT_TRUE (data.hasProperty ("hosts"));
    EXPECT_TRUE (data.hasProperty ("network"));
    EXPECT_EQ (data["hosts"]["mixer"].toString().toStdString(), shipped().host ("mixer"));
}

TEST (Render, ItIsCreatedOnceAndNeverOverwritten)
{
    recorded::TempDir temp;
    const auto path = temp.dir.getChildFile ("a3/network.json");
    EXPECT_TRUE (writeNetworkFileOnce (shipped(), path));
    recorded::writeBytes (path, "{\"mine\": true}");
    EXPECT_FALSE (writeNetworkFileOnce (shipped(), path));
    EXPECT_EQ (recorded::readBytes (path), "{\"mine\": true}");
}

TEST (Render, TheNetworkRenderReadsTheNamedFile)
{
    // The postinst renders Core's interface as root; A3_NETWORK points at the user's file, so
    // root's home is never read.
    recorded::TempDir temp;
    auto data = parsed (networkFile (shipped()));
    data["network"].getDynamicObject()->setProperty ("address", juce::String ("10.1.2.3/24"));
    const auto path = temp.dir.getChildFile ("network.json");
    recorded::writeBytes (path, dumpIndented (data, -1));
    const auto where = networkPath (false, temp.dir.getChildFile ("root-home"), path.getFullPathName().toRawUTF8());
    ASSERT_TRUE (where.has_value());
    auto loaded = Truth::load (truthFile (temp), where);
    ASSERT_TRUE (std::holds_alternative<Truth> (loaded));
    EXPECT_NE (networkDefaults (std::get<Truth> (loaded)).find ("10.1.2.3/24"), std::string::npos);
}

TEST (Render, NetworkFileAsPythonAndOnlyOnce)
{
    EXPECT_EQ (networkFile (shippedFile()), fixture ("texts/network.json"));
    recorded::TempDir temp;
    const auto path = temp.dir.getChildFile ("network.json");
    ASSERT_TRUE (writeNetworkFileOnce (shippedFile(), path));
    EXPECT_EQ (recorded::readBytes (path), fixture ("texts/network.json"));
    EXPECT_FALSE (writeNetworkFileOnce (shippedFile(), path));
    EXPECT_EQ (recorded::readBytes (path), fixture ("texts/network.json"));
}

// ---- the files, byte for byte as B0 wrote them ----

TEST (Render, EnvAndAnalyzerTextAsPython)
{
    EXPECT_EQ (oscEnv (shipped()), fixture ("texts/osc.env"));
    EXPECT_EQ (analyzerBlock (shipped()), fixture ("texts/analyzer.env"));
}

namespace
{
void copyTree (const juce::File& from, const juce::File& to)
{
    if (! from.isDirectory())
        return;
    for (const auto& entry : juce::RangedDirectoryIterator (from, true, "*", juce::File::findFiles))
    {
        const auto target = to.getChildFile (entry.getFile().getRelativePathFrom (from));
        target.getParentDirectory().createDirectory();
        ASSERT_TRUE (entry.getFile().copyFileTo (target));
    }
}

std::map<std::string, std::string> filesUnder (const juce::File& root)
{
    std::map<std::string, std::string> files;
    for (const auto& entry : juce::RangedDirectoryIterator (root, true, "*", juce::File::findFiles))
        files[entry.getFile().getRelativePathFrom (root).toStdString()] = recorded::readBytes (entry.getFile());
    return files;
}

void expectHomeAsPython (const char* name, const Truth& truth)
{
    SCOPED_TRACE (name);
    const auto recordedCase = renderData.getChildFile ("homes").getChildFile (name);
    recorded::TempDir temp;
    copyTree (recordedCase.getChildFile ("before"), temp.dir);
    const auto message = writeUserFiles (truth, temp.dir, hostname, aes67Template(), layoutFreeTxStreams (truth, hostname));
    EXPECT_EQ (message, recorded::readBytes (recordedCase.getChildFile ("message.txt")));
    // The streams' signature is ours, not the Python renderer's: its own tests below.
    auto got = filesUnder (temp.dir);
    got.erase (aes67SignaturePath);
    const auto want = filesUnder (recordedCase.getChildFile ("after"));
    EXPECT_FALSE (want.empty());
    EXPECT_EQ (got, want);
}
}

TEST (Render, UserFilesByteEqualToPython)
{
    expectHomeAsPython ("shipped", shipped());
    // The joined network has no audio port, and a rendered AES67 file waits: it goes, the rest stays.
    expectHomeAsPython ("removed", withoutAudioPort());
    // A config written by hand is never replaced.
    expectHomeAsPython ("hand-written", shipped());
    expectHomeAsPython ("empty", withoutAudioPort());
}

// Decided 2026-11-17: B0's truth has no aes67_streams table, and a truth without one sends nothing; the receiving
// side (SAP, PTP) is still rendered. No sender is named after the host any more.
TEST (Render, ATruthWithoutATableRendersNoSender)
{
    const auto text = aes67Conf (shipped(), "a3nuc2", aes67Template(), layoutFreeTxStreams (shipped(), "a3nuc2"));
    ASSERT_TRUE (text.has_value());
    EXPECT_EQ (text->find ("libpipewire-module-rtp-sink"), std::string::npos);
    EXPECT_NE (text->find ("libpipewire-module-rtp-sap"), std::string::npos);
    EXPECT_EQ (text->find ("a3nuc2"), std::string::npos);
    EXPECT_EQ (text->find ('@'), std::string::npos);
    EXPECT_FALSE (aes67Conf (withoutAudioPort(), "a3nuc2", aes67Template(), layoutFreeTxStreams (withoutAudioPort(), "a3nuc2")).has_value());
}

TEST (Render, OnlyTheFirstLineSaysWhoseAFileIs)
{
    recorded::TempDir temp;
    const auto file = temp.dir.getChildFile ("conf");
    const std::string header = renderedHeader;
    recorded::writeBytes (file, header + "\nmore\n");
    EXPECT_TRUE (isRendered (file));
    recorded::writeBytes (file, header);
    EXPECT_TRUE (isRendered (file));
    recorded::writeBytes (file, header + "\r\nmore\n");
    EXPECT_TRUE (isRendered (file));
    recorded::writeBytes (file, "# mine\n" + header + "\n");
    EXPECT_FALSE (isRendered (file));
    EXPECT_FALSE (isRendered (temp.dir.getChildFile ("missing")));
    EXPECT_FALSE (isRendered (temp.dir));
}

// ---- one sender per stream ----

namespace
{
const Truth& packageTruth()
{
    static const auto truth = std::get<Truth> (Truth::load (juce::File (A3_PACKAGE_TRUTH), std::nullopt));
    return truth;
}

juce::File packageTemplate() { return juce::File (A3_PACKAGE_SHARE).getChildFile ("pipewire/pipewire-aes67.conf.in"); }

// A 6.1 in both zones: the engine tests' REAPER booth copy has it in the booth; main takes the same.
a3::SpatialConfig sixOneSpatial()
{
    juce::String error;
    auto spatial = a3::loadSpatialConfig (juce::File (A3_SPATIAL_REAPER_BOOTH_DATA), error);
    EXPECT_TRUE (spatial.has_value()) << error;
    auto loaded = spatial.value_or (a3::SpatialConfig {});
    loaded.main.layout = loaded.booth.layout;
    return loaded;
}

std::string rendered (const std::vector<StreamSpec>& streams, const std::string& host = hostname)
{
    const auto text = aes67Conf (packageTruth(), host, packageTemplate(), streams);
    EXPECT_TRUE (text.has_value());
    return text.value_or ("");
}

// Each rtp-sink module block, from its opening line up to the next one (or the end).
std::vector<std::string> sinkBlocks (const std::string& text)
{
    const std::string opening = "{ name = libpipewire-module-rtp-sink";
    std::vector<std::string> blocks;
    for (auto at = text.find (opening); at != std::string::npos;)
    {
        const auto next = text.find (opening, at + opening.size());
        blocks.push_back (text.substr (at, next == std::string::npos ? std::string::npos : next - at));
        at = next;
    }
    return blocks;
}

// The value of the first `key = value` line of a block, as written.
std::string valueOf (const std::string& block, const std::string& key)
{
    std::smatch found;
    const std::regex line ("(^|\n)[ \t]*" + std::regex_replace (key, std::regex ("\\."), "\\.") + " = ([^\n]*)");
    if (! std::regex_search (block, found, line))
        return "<no " + key + ">";
    return found[2].str();
}

std::vector<std::string> valuesOf (const std::vector<std::string>& blocks, const std::string& key)
{
    std::vector<std::string> values;
    for (const auto& block : blocks)
        values.push_back (valueOf (block, key));
    return values;
}

using Texts = std::vector<std::string>;
}

TEST (Render, EachResolvedStreamGetsOneSinkBlock)
{
    const auto text = rendered (resolveTxStreams (packageTruth(), sixOneSpatial(), hostname));
    const auto blocks = sinkBlocks (text);
    ASSERT_EQ (blocks.size(), 4u);
    EXPECT_EQ (valuesOf (blocks, "sess.name"),
               (Texts { "\"AES67 Core MAIN\"", "\"AES67 Core BOOTH\"", "\"AES67 Core REC\"", "\"AES67 Core PHONES\"" }));
    EXPECT_EQ (valuesOf (blocks, "destination.ip"), (Texts { "239.69.200.1", "239.69.200.2", "239.69.200.3", "239.69.200.4" }));
    EXPECT_EQ (valuesOf (blocks, "destination.port"), Texts (4, "5004"));
    EXPECT_EQ (valuesOf (blocks, "audio.channels"), (Texts { "7", "7", "2", "2" }));
    EXPECT_EQ (valuesOf (blocks, "sess.min-ptime"), Texts (4, "0.5"));
    EXPECT_EQ (valuesOf (blocks, "sess.max-ptime"), Texts (4, "0.5"));
    EXPECT_EQ (valuesOf (blocks, "local.ifname"), Texts (4, "\"enp5s0\""));
    EXPECT_EQ (valuesOf (blocks, "node.name"),
               (Texts { "\"rtp-sink-core-main\"", "\"rtp-sink-core-booth\"", "\"rtp-sink-core-rec\"", "\"rtp-sink-core-phones\"" }));
    EXPECT_EQ (text.find ('@'), std::string::npos);
}

TEST (Render, EveryStreamAnnouncesASessionOfItsOwn)
{
    // PipeWire gives every sink of one process the same SDP origin ("o=" line), and a receiver keys a SAP
    // session by it: the Core streams were taken for repeats of another and got no node (2026-11-17).
    // The group's address as a number is stable and unique per stream.
    const auto blocks = sinkBlocks (rendered (resolveTxStreams (packageTruth(), sixOneSpatial(), hostname)));
    ASSERT_EQ (blocks.size(), 4u);
    EXPECT_EQ (valuesOf (blocks, "sess.id"), (Texts { "4014327809", "4014327810", "4014327811", "4014327812" }));
}

TEST (Render, ZoneChannelNamesAreAnnounced)
{
    const auto blocks = sinkBlocks (rendered (resolveTxStreams (packageTruth(), sixOneSpatial(), hostname)));
    ASSERT_EQ (blocks.size(), 4u);
    EXPECT_EQ (valueOf (blocks[0], "node.channel-names"), R"(["SUB", "T1", "T2", "T3", "T4", "T5", "T6"])");
    EXPECT_EQ (valueOf (blocks[2], "node.channel-names"), R"(["L", "R"])");
}

TEST (Render, AnUnchangedLayoutRendersTheSameBytes)
{
    const auto streams = resolveTxStreams (packageTruth(), sixOneSpatial(), hostname);
    EXPECT_EQ (rendered (streams), rendered (resolveTxStreams (packageTruth(), sixOneSpatial(), hostname)));

    recorded::TempDir temp;
    writeAes67Conf (packageTruth(), temp.dir, hostname, packageTemplate(), streams);
    const auto once = recorded::readBytes (temp.dir.getChildFile (aes67ConfPath));
    writeAes67Conf (packageTruth(), temp.dir, hostname, packageTemplate(), streams);
    EXPECT_EQ (recorded::readBytes (temp.dir.getChildFile (aes67ConfPath)), once);
}

TEST (Render, ASavedLayoutChangesTheRenderedChannels)
{
    auto grown = sixOneSpatial();
    grown.main.layout.topChannels.push_back (grown.main.layout.numOutputs() + 1);
    const auto blocks = sinkBlocks (rendered (resolveTxStreams (packageTruth(), grown, hostname)));
    ASSERT_EQ (blocks.size(), 4u);
    EXPECT_EQ (valueOf (blocks[0], "audio.channels"), "8");
    EXPECT_EQ (valueOf (blocks[0], "node.channel-names"), R"(["SUB", "T1", "T2", "T3", "T4", "T5", "T6", "T7"])");
    EXPECT_EQ (valueOf (blocks[1], "audio.channels"), "7");
}

// Without a readable layout (decided 2026-11-17): the streams that need none, REC and PHONES, and not the zones.
TEST (Render, TheLayoutFreeStreamsAreRecAndPhones)
{
    const auto blocks = sinkBlocks (rendered (layoutFreeTxStreams (packageTruth(), hostname)));
    EXPECT_EQ (valuesOf (blocks, "sess.name"), (Texts { "\"AES67 Core REC\"", "\"AES67 Core PHONES\"" }));
    EXPECT_EQ (valuesOf (blocks, "sess.id"), (Texts { "4014327811", "4014327812" }));
}

TEST (Render, AWriteStoresTheStreamsSignature)
{
    const auto streams = resolveTxStreams (packageTruth(), sixOneSpatial(), hostname);
    recorded::TempDir temp;
    const auto signature = temp.dir.getChildFile (aes67SignaturePath);
    writeAes67Conf (packageTruth(), temp.dir, hostname, packageTemplate(), streams);
    EXPECT_EQ (recorded::readBytes (signature), aes67Signature (packageTruth(), streams));
}

TEST (Render, AConfigKeptOrAbsentStoresNoSignature)
{
    const auto streams = layoutFreeTxStreams (packageTruth(), hostname);
    recorded::TempDir handWritten;
    recorded::writeBytes (handWritten.dir.getChildFile (aes67ConfPath), "# mine\n");
    writeAes67Conf (packageTruth(), handWritten.dir, hostname, packageTemplate(), streams);
    EXPECT_FALSE (handWritten.dir.getChildFile (aes67SignaturePath).exists());

    recorded::TempDir noAudio;
    writeAes67Conf (withoutAudioPort(), noAudio.dir, hostname, packageTemplate(), streams);
    EXPECT_FALSE (noAudio.dir.getChildFile (aes67SignaturePath).exists());
}

TEST (Render, ATemplateWithoutTheSinksLineIsRefused)
{
    recorded::TempDir temp;
    const auto main = temp.dir.getChildFile ("pipewire-aes67.conf.in");
    recorded::writeBytes (main, "context.modules = [\n]\n");
    recorded::writeBytes (temp.dir.getChildFile ("pipewire-aes67-sink.conf.in"), "    { name = libpipewire-module-rtp-sink }\n");
    EXPECT_THROW (aes67Conf (packageTruth(), hostname, main, layoutFreeTxStreams (packageTruth(), hostname)), RenderError);
}

// ---- one static receive source per deck stream (2026-12-06) ----

namespace
{
std::vector<std::string> blocksOf (const std::string& text, const std::string& module)
{
    const std::string opening = "{ name = " + module;
    std::vector<std::string> blocks;
    for (auto at = text.find (opening); at != std::string::npos;)
    {
        const auto next = text.find ("{ name = ", at + opening.size());
        blocks.push_back (text.substr (at, next == std::string::npos ? std::string::npos : next - at));
        at = text.find (opening, at + opening.size());
    }
    return blocks;
}

std::vector<std::string> sourceBlocks (const std::string& text) { return blocksOf (text, "libpipewire-module-rtp-source"); }

// The shipped truth with one aes67_streams row changed.
Truth packageTruthWithRow (const std::string& key, const char* property, juce::var value)
{
    auto data = packageTruth().data();
    for (auto& row : *data["aes67_streams"].getArray())
        if (row["key"].toString().toStdString() == key)
            row.getDynamicObject()->setProperty (property, value);
    return Truth (data);
}
}

TEST (Render, EveryDeckStreamGetsOneStaticSource)
{
    const auto blocks = sourceBlocks (rendered (layoutFreeTxStreams (packageTruth(), hostname)));
    ASSERT_EQ (blocks.size(), 16u);
    const auto& cMain = blocks[8];
    EXPECT_EQ (valueOf (cMain, "node.name"), "\"AES67 deck C MAIN\"");
    EXPECT_EQ (valueOf (cMain, "sess.name"), "\"AES67 deck C MAIN\"");
    EXPECT_EQ (valueOf (cMain, "source.ip"), "\"239.69.160.2\"");
    EXPECT_EQ (valueOf (cMain, "source.port"), "5004");
    EXPECT_EQ (valueOf (cMain, "local.ifname"), "\"enp5s0\"");
    EXPECT_EQ (valueOf (cMain, "audio.channels"), "16");
    EXPECT_EQ (valueOf (blocks[11], "node.channel-names"), R"(["MASTER_L", "MASTER_R"])");
    EXPECT_EQ (valueOf (blocks[11], "audio.position"), "[AUX0, AUX1]");
    for (const auto& block : blocks)
    {
        EXPECT_EQ (valueOf (block, "sess.latency.msec"), "4");
        EXPECT_EQ (valueOf (block, "net.mtu"), "1500");
        EXPECT_EQ (valueOf (block, "sess.ignore-ssrc"), "true");
        EXPECT_EQ (valueOf (block, "audio.format"), "\"S24BE\"");
        EXPECT_EQ (valueOf (block, "audio.rate"), "44100");
        EXPECT_EQ (valueOf (block, "media.class"), "\"Audio/Source\"");
        EXPECT_EQ (block.find ("rtp.ptime"), std::string::npos) << "1.6.9 died of SIGFPE with rtp.ptime and rtp.framecount";
    }
}

// Exactly one node per session: discovery would make a second "AES67 deck C MAIN" beside the static one (spike,
// 2026-12-06), so the deck rule is gone from rtp-sap and every session is the node.name of one block only.
TEST (Render, EveryDeckSessionIsExactlyOneNode)
{
    const auto text = rendered (resolveTxStreams (packageTruth(), sixOneSpatial(), hostname));
    EXPECT_EQ (text.find ("\"~^AES67 deck "), std::string::npos);
    EXPECT_NE (text.find ("\"~^AES67 Core "), std::string::npos) << "the Core rule stays";
    for (const auto& spec : resolveRxDeckStreams (packageTruth(), deckCountOf (packageTruth())))
    {
        const auto line = "node.name = \"" + spec.session + "\"";
        const auto first = text.find (line);
        EXPECT_NE (first, std::string::npos) << spec.session;
        EXPECT_EQ (text.find (line, first + 1), std::string::npos) << spec.session << " twice";
    }
    EXPECT_EQ (text.find ('@'), std::string::npos);
}

TEST (Render, ATemplateWithoutTheSourcesLineIsRefusedWhenThereAreDeckStreams)
{
    recorded::TempDir temp;
    const auto main = temp.dir.getChildFile ("pipewire-aes67.conf.in");
    recorded::writeBytes (main, "context.modules = [\n@RTP_SINKS@\n]\n");
    recorded::writeBytes (temp.dir.getChildFile ("pipewire-aes67-sink.conf.in"), "    { name = libpipewire-module-rtp-sink }\n");
    recorded::writeBytes (temp.dir.getChildFile ("pipewire-aes67-source.conf.in"), "    { name = libpipewire-module-rtp-source }\n");
    EXPECT_THROW (aes67Conf (packageTruth(), hostname, main, layoutFreeTxStreams (packageTruth(), hostname)), RenderError);
}

TEST (Render, TheStoredSignatureCoversTheDeckStreams)
{
    const auto streams = layoutFreeTxStreams (packageTruth(), hostname);
    recorded::TempDir temp;
    writeAes67Conf (packageTruth(), temp.dir, hostname, packageTemplate(), streams);
    const auto stored = recorded::readBytes (temp.dir.getChildFile (aes67SignaturePath));
    EXPECT_EQ (stored, aes67Signature (packageTruth(), streams));
    EXPECT_FALSE (aes67Changed (stored, packageTruth(), streams));
    EXPECT_TRUE (aes67Changed (stored, packageTruthWithRow ("deck-main", "group_base", "239.69.161.0"), streams));
    EXPECT_TRUE (aes67Changed (stored, packageTruthWithRow ("deck-aux", "channels", 8), streams));
    // Without deck rows (B0's truth) the signature is the senders' alone, as before.
    EXPECT_EQ (aes67Signature (shipped(), streams), streamsSignature (streams));
}
