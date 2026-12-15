// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's link pass runs on a graph change, not once a second: on 2026-12-15 the one-second pass started a
// pw-metadata (one short-lived PipeWire client) every second on a3nuc1 for nothing.
#include <gtest/gtest.h>
#include "AppTruth.h"
#include "ConfigFile.h"
#include "ConnectionPlan.h"
#include "LinkPass.h"
#include "SpatialBusFixture.h"
#include "SpatialTestData.h"
#include "Aes67Streams.h"

namespace
{
using a3app::GraphChange;

std::string entry (const std::string& key, const std::string& node)
{
    return "update: id:0 key:'" + key + "' value:'{\"name\":\"" + node + "\"}' type:'Spa:String:JSON'\n";
}

const std::string scarlettOut = "alsa_output.usb-Focusrite_Scarlett_18i20_USB_P9P0A77190B57F-00.pro-output-0";
const std::string scarlettIn = "alsa_input.usb-Focusrite_Scarlett_18i20_USB_P9P0A77190B57F-00.pro-input-0";

std::string metadata (const std::string& sink, const std::string& source)
{
    return "Found \"default\" metadata 421\n" + entry ("default.configured.audio.sink", scarlettOut)
           + entry ("default.configured.audio.source", scarlettIn) + entry ("default.audio.sink", sink)
           + entry ("default.audio.source", source);
}

struct FakeRunner final : a3app::CommandRunner
{
    Result run (const a3app::Command& command) override
    {
        ran.push_back (command);
        return next;
    }
    bool start (const a3app::Command&) override { return false; }
    std::optional<int> finished() override { return std::nullopt; }
    Result next { 0, metadata (scarlettOut, scarlettIn) };
    std::vector<a3app::Command> ran;
};

a3app::IoMap smallMap()
{
    a3app::IoMap io;
    io.jack["analog_1"] = { "system:capture_1" };
    io.jack["main_sub"] = { "system:playback_1" };
    io.jack["deckA_1"] = { "AES67 deck A MAIN:receive_MAIN1" };
    return io;
}

std::size_t linkCount (const a3::links::LinkMap& map)
{
    std::size_t links = map.directLinks.size();
    for (const auto& [port, peers] : map.jack)
        links += peers.size();
    return links;
}

// The rig's io map on 2026-12-15 (rebuilt from `pw-link -l` there: research note jack-clients-and-patchbay-rebuild).
a3app::AppConfig rigConfig()
{
    const juce::File file { juce::File (A3_TRUTH_COPY).getSiblingFile ("rig-engine-2026-12-15.json") };
    juce::String error;
    const auto config = a3app::parseAppConfig (juce::JSON::parse (file), a3test::shippedSpatialDirectory.getParentDirectory(), error,
                                               a3apptest::truthDecks());
    EXPECT_TRUE (config.has_value()) << error;
    return config.value_or (a3app::AppConfig {});
}

std::vector<a3core::StreamSpec> rigStreams()
{
    const auto truth = std::get<a3core::Truth> (a3core::Truth::load (juce::File (A3_PACKAGE_TRUTH), std::nullopt));
    return a3core::resolveTxStreams (truth, a3test::loadedSpatialConfig (a3test::shippedSpatialDirectory), "a3nuc1");
}
}

TEST (LinkPass, TheFirstCallPlansAndReadsTheDevice)
{
    FakeRunner runner;
    a3app::LinkPass pass (runner);
    const auto planned = pass.due (smallMap(), true, GraphChange::none, 100.0);
    ASSERT_TRUE (planned.has_value());
    EXPECT_EQ (planned->jack, smallMap().jack);
    ASSERT_EQ (runner.ran.size(), 1u);
    EXPECT_EQ (runner.ran.front(), a3app::defaultNodesCommand());
}

TEST (LinkPass, NothingIsPlannedOrSpawnedWithoutAChange)
{
    FakeRunner runner;
    a3app::LinkPass pass (runner);
    ASSERT_TRUE (pass.due (smallMap(), true, GraphChange::ports, 100.0));
    for (double now = 100.1; now < 100.0 + a3app::linkSafetySeconds; now += 0.1)
        ASSERT_FALSE (pass.due (smallMap(), true, GraphChange::none, now)) << "at " << now;
    EXPECT_EQ (runner.ran.size(), 1u) << "no pw-metadata between changes";
}

TEST (LinkPass, APortOrClientEventPlansAndReadsTheDevice)
{
    FakeRunner runner;
    a3app::LinkPass pass (runner);
    ASSERT_TRUE (pass.due (smallMap(), true, GraphChange::ports, 100.0));
    EXPECT_TRUE (pass.due (smallMap(), true, GraphChange::ports, 100.2)) << "at once, however soon";
    EXPECT_EQ (runner.ran.size(), 2u);
}

// A link made or removed (by the engine's own pass, or by hand with pw-link) re-plans with the device as last read:
// the device only changes with a node, and a node comes with its ports.
TEST (LinkPass, ALinkEventPlansWithoutSpawning)
{
    FakeRunner runner;
    a3app::LinkPass pass (runner);
    ASSERT_TRUE (pass.due (smallMap(), true, GraphChange::ports, 100.0));
    EXPECT_TRUE (pass.due (smallMap(), true, GraphChange::links, 100.5));
    EXPECT_EQ (runner.ran.size(), 1u);
}

TEST (LinkPass, TheSafetyPassComesAfterThirtySecondsAndReadsTheDevice)
{
    FakeRunner runner;
    a3app::LinkPass pass (runner);
    ASSERT_TRUE (pass.due (smallMap(), true, GraphChange::ports, 100.0));
    EXPECT_FALSE (pass.due (smallMap(), true, GraphChange::none, 129.9));
    EXPECT_TRUE (pass.due (smallMap(), true, GraphChange::none, 130.0));
    EXPECT_EQ (runner.ran.size(), 2u);
    EXPECT_FALSE (pass.due (smallMap(), true, GraphChange::none, 131.0)) << "the next one counts from this one";
    EXPECT_GE (a3app::linkSafetySeconds, 30.0);
}

TEST (LinkPass, AnEventPassRestartsTheSafetyClock)
{
    FakeRunner runner;
    a3app::LinkPass pass (runner);
    ASSERT_TRUE (pass.due (smallMap(), true, GraphChange::ports, 100.0));
    ASSERT_TRUE (pass.due (smallMap(), true, GraphChange::ports, 120.0));
    EXPECT_FALSE (pass.due (smallMap(), true, GraphChange::none, 140.0));
    EXPECT_TRUE (pass.due (smallMap(), true, GraphChange::none, 150.0));
}

TEST (LinkPass, NoConnectNeverPlansNorSpawns)
{
    FakeRunner runner;
    a3app::LinkPass pass (runner);
    for (const auto change : { GraphChange::none, GraphChange::links, GraphChange::ports })
        EXPECT_FALSE (pass.due (smallMap(), false, change, 100.0));
    EXPECT_FALSE (pass.due (smallMap(), false, GraphChange::none, 1000.0));
    EXPECT_TRUE (runner.ran.empty());
}

TEST (LinkPass, WhileTheDeviceIsAbsentItsPeersAreLeftOut)
{
    FakeRunner runner;
    runner.next.output = metadata ("rtp-sink", "AES67 deck C");   // a WirePlumber restart without the Scarlett
    a3app::LinkPass pass (runner);
    const auto planned = pass.due (smallMap(), true, GraphChange::ports, 100.0);
    ASSERT_TRUE (planned.has_value());
    EXPECT_EQ (planned->jack.count ("analog_1"), 0u);
    EXPECT_EQ (planned->jack.count ("main_sub"), 0u);
    EXPECT_EQ (planned->jack.at ("deckA_1"), std::vector<std::string> { "AES67 deck A MAIN:receive_MAIN1" });
    EXPECT_EQ (pass.absentPeers(), (std::vector<std::string> { "system:capture_1", "system:playback_1" }));
    EXPECT_EQ (pass.presence(), (a3app::DevicePresence { false, false }));

    runner.next.output = metadata (scarlettOut, scarlettIn);
    const auto back = pass.due (smallMap(), true, GraphChange::ports, 101.0);
    ASSERT_TRUE (back.has_value());
    EXPECT_EQ (back->jack, smallMap().jack);
    EXPECT_TRUE (pass.absentPeers().empty());
}

TEST (LinkPass, ResetMakesTheNextCallAFullPass)
{
    FakeRunner runner;
    a3app::LinkPass pass (runner);
    ASSERT_TRUE (pass.due (smallMap(), true, GraphChange::ports, 100.0));
    pass.reset();
    EXPECT_TRUE (pass.due (smallMap(), true, GraphChange::none, 100.5));
    EXPECT_EQ (runner.ran.size(), 2u);
}

// The plan the rig links today: its io map (161 links) plus the four Core senders (14) and the analyzer (1).
// The event-driven pass hands on the same plan the one-second pass did.
TEST (LinkPass, TheRigPlanIsUnchangedAt176Links)
{
    const auto config = rigConfig();
    const auto map = a3app::linkMapFor (config, rigStreams());
    EXPECT_EQ (linkCount (config.io), 161u);
    EXPECT_EQ (linkCount (map), 176u);

    FakeRunner runner;
    a3app::LinkPass pass (runner);
    const auto planned = pass.due (map, true, GraphChange::ports, 100.0);
    ASSERT_TRUE (planned.has_value());
    EXPECT_EQ (planned->jack, map.jack);
    EXPECT_EQ (planned->directLinks, map.directLinks);
    EXPECT_EQ (linkCount (*planned), 176u);
}
