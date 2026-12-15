// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// One shipped file declares every link the engine makes (usr/share/a3/a3-links.json): the wiring by role, while the
// user's engine.json says only which device channel and which deck source. The file plus today's engine.json must
// give exactly today's links (research note jack-clients-and-patchbay-rebuild, 2026-12-15: 176 on the rig).
#include <gtest/gtest.h>
#include <set>
#include "AppTruth.h"
#include "ConfigFile.h"
#include "ConnectionPlan.h"
#include "EnginePorts.h"
#include "LinksFile.h"
#include "SpatialBusFixture.h"
#include "SpatialTestData.h"
#include "Aes67Streams.h"

namespace
{
using Pair = std::pair<std::string, std::string>;   // engine port (short name) -> peer

const juce::File shippedLinksFile { juce::File (A3_PACKAGE_TRUTH).getSiblingFile ("a3-links.json") };

std::vector<a3app::LinkRule> shippedRules()
{
    juce::String error;
    const auto rules = a3app::loadLinksFile (shippedLinksFile, error);
    EXPECT_TRUE (rules.has_value()) << error;
    return rules.value_or (std::vector<a3app::LinkRule> {});
}

a3app::AppConfig parsedConfig (const juce::File& file)
{
    juce::String error;
    const auto config = a3app::parseAppConfig (juce::JSON::parse (file), a3test::shippedSpatialDirectory.getParentDirectory(), error,
                                               a3apptest::truthDecks());
    EXPECT_TRUE (config.has_value()) << error;
    return config.value_or (a3app::AppConfig {});
}

// The rig's engine.json on 2026-12-15, rebuilt from `pw-link -l` there.
a3app::AppConfig rigConfig() { return parsedConfig (juce::File (A3_TRUTH_COPY).getSiblingFile ("rig-engine-2026-12-15.json")); }

// The shipped default as the engine loads it at start (empty deck slots filled with their local StemDeck).
a3app::AppConfig shippedDefault()
{
    juce::String error;
    const auto config = a3app::loadAppConfig (juce::File (A3_DEFAULT_ENGINE_CONFIG), error, a3apptest::truthDecks());
    EXPECT_TRUE (config.has_value()) << error;
    return config.value_or (a3app::AppConfig {});
}

std::vector<a3core::StreamSpec> rigStreams()
{
    const auto truth = std::get<a3core::Truth> (a3core::Truth::load (juce::File (A3_PACKAGE_TRUTH), std::nullopt));
    return a3core::resolveTxStreams (truth, a3test::loadedSpatialConfig (a3test::shippedSpatialDirectory), "a3nuc1");
}

a3app::PortNames portsOf (const a3app::AppConfig& config)
{
    return a3app::enginePortNames (config.engine, a3test::loadedSpatialConfig (a3test::shippedSpatialDirectory));
}

std::set<Pair> pairsOf (const a3::links::LinkMap& map)
{
    std::set<Pair> pairs;
    for (const auto& [port, peers] : map.jack)
        for (const auto& peer : peers)
            pairs.emplace (port, peer);
    return pairs;
}

std::set<Pair> pairsOf (const std::vector<a3app::SourcedLink>& links)
{
    std::set<Pair> pairs;
    for (const auto& link : links)
        pairs.emplace (link.port, link.peer);
    return pairs;
}

std::vector<a3app::SourcedLink> expandedFor (const a3app::AppConfig& config)
{
    return a3app::expandLinks (shippedRules(), a3app::choicesOf (config.io), portsOf (config), rigStreams());
}

std::size_t countOf (const std::set<Pair>& pairs, const std::string& portPrefix, const std::string& peerPrefix)
{
    std::size_t n = 0;
    for (const auto& [port, peer] : pairs)
        if (port.rfind (portPrefix, 0) == 0 && peer.rfind (peerPrefix, 0) == 0)
            ++n;
    return n;
}
}

TEST (LinksFile, TheShippedFileParses)
{
    EXPECT_TRUE (shippedLinksFile.existsAsFile()) << shippedLinksFile.getFullPathName();
    EXPECT_FALSE (shippedRules().empty());
}

TEST (LinksFile, AWrongRuleIsRefusedWithItsNumber)
{
    juce::String error;
    EXPECT_FALSE (a3app::parseLinksFile (juce::JSON::parse (R"({ "links": [ { "from": "a3-engine:rec_L" } ] })"), error));
    EXPECT_TRUE (error.contains ("links[0]")) << error;
    EXPECT_FALSE (a3app::parseLinksFile (juce::JSON::parse (R"({ "links": [ { "from": "x:y", "to": "z:w" } ] })"), error));
    EXPECT_TRUE (error.contains ("a3-engine")) << error;
    EXPECT_FALSE (a3app::parseLinksFile (juce::JSON::parse (R"({ "links": [ { "from": "a3-engine:rec_{LR}", "to": "device:playback[desk]" } ] })"), error));
    EXPECT_TRUE (error.contains ("desk")) << error;
    EXPECT_FALSE (a3app::parseLinksFile (juce::JSON::parse (R"({ "links": [ { "from": "a3-engine:rec_L", "to": "b:in", "for": "always" } ] })"), error));
    EXPECT_TRUE (error.contains ("always")) << error;
}

// The rig's engine.json holds only what the file can say: device channels and each deck's source.
TEST (LinksFile, TheRigEngineJsonIsOnlyChoices)
{
    const auto choices = a3app::choicesOf (rigConfig().io);
    EXPECT_TRUE (choices.unmatched.empty()) << choices.unmatched.front();
    EXPECT_EQ (choices.capture.at ("analog_8"), std::vector<int> { 8 });
    EXPECT_EQ (choices.playback.at ("main_top_4"), std::vector<int> { 5 });
    EXPECT_EQ (choices.playback.at ("rec_R"), std::vector<int> { 12 });
    for (const auto* letter : { "A", "B", "C", "D" })
        EXPECT_EQ (choices.deckSource.at (letter), "aes67") << letter;
}

// The parity: the file plus the rig's engine.json give exactly the 176 links the engine makes today.
TEST (LinksFile, TheFilePlusTheRigEngineJsonGivesTodays176Links)
{
    const auto config = rigConfig();
    const auto today = pairsOf (a3app::linkMapFor (config, rigStreams()));
    const auto fromFile = pairsOf (expandedFor (config));
    EXPECT_EQ (today.size(), 176u);
    EXPECT_EQ (fromFile, today);
}

// Every row of the note's table "Current links", with its count.
TEST (LinksFile, EveryRowOfTheRigTableAppears)
{
    const auto links = pairsOf (expandedFor (rigConfig()));
    EXPECT_EQ (countOf (links, "analog_", "system:capture_"), 8u);
    for (const auto* letter : { "A", "B", "C", "D" })
    {
        const std::string x (letter);
        EXPECT_EQ (countOf (links, "deck" + x + "_", "AES67 deck " + x + " MAIN:receive_MAIN"), 16u) << x;
        EXPECT_EQ (countOf (links, "deck" + x + "_aux_", "AES67 deck " + x + " AUX:receive_AUX"), 9u) << x;
        EXPECT_EQ (countOf (links, "deck" + x + "_cue_", "AES67 deck " + x + " CUE:receive_CUE"), 9u) << x;
        EXPECT_EQ (countOf (links, "deck" + x + "_stereo_", "AES67 deck " + x + " STEREO:receive_MASTER_"), 2u) << x;
    }
    EXPECT_EQ (countOf (links, "main_", "system:playback_"), 5u);
    EXPECT_EQ (countOf (links, "phones_", "system:playback_"), 2u);
    EXPECT_EQ (countOf (links, "rec_", "system:playback_"), 2u);
    EXPECT_EQ (countOf (links, "main_", "AES67 Core MAIN:send_"), 5u);
    EXPECT_EQ (countOf (links, "booth_", "AES67 Core BOOTH:send_"), 5u);
    EXPECT_EQ (countOf (links, "rec_", "AES67 Core REC:send_"), 2u);
    EXPECT_EQ (countOf (links, "phones_", "AES67 Core PHONES:send_"), 2u);
    EXPECT_EQ (countOf (links, "rec_L", "beat-analyzer:bpm_1"), 1u);
    EXPECT_EQ (countOf (links, "booth_", "system:playback_"), 0u) << "BOOTH stays off the Scarlett (PROGRAM.md)";

    EXPECT_TRUE (links.count ({ "main_sub", "system:playback_1" }));
    EXPECT_TRUE (links.count ({ "main_top_4", "system:playback_5" }));
    EXPECT_TRUE (links.count ({ "phones_R", "system:playback_10" }));
    EXPECT_TRUE (links.count ({ "rec_L", "system:playback_11" }));
    EXPECT_TRUE (links.count ({ "deckC_stereo_R", "AES67 deck C STEREO:receive_MASTER_R" }));
    EXPECT_TRUE (links.count ({ "main_top_1", "AES67 Core MAIN:send_T1" }));
    EXPECT_TRUE (links.count ({ "booth_sub", "AES67 Core BOOTH:send_SUB" }));
}

// The shipped default (deck A on the local StemDeck, B on AES67, C and D filled with their local StemDeck at load)
// gives the same links from the file too; the round-trip loop stays the loop's own (ConnectionPlan.h).
TEST (LinksFile, TheFilePlusTheShippedDefaultGivesItsLinks)
{
    auto config = shippedDefault();
    const auto choices = a3app::choicesOf (config.io);
    EXPECT_TRUE (choices.unmatched.empty()) << choices.unmatched.front();
    EXPECT_EQ (choices.deckSource.at ("A"), "stemdeck");
    EXPECT_EQ (choices.deckSource.at ("B"), "aes67");
    config.io.roundTripLoop.reset();
    EXPECT_EQ (pairsOf (expandedFor (config)), pairsOf (a3app::linkMapFor (config, rigStreams())));
}

// The file names where each link comes from, for `a3-core links`.
TEST (LinksFile, EachLinkKnowsItsRule)
{
    const auto rules = shippedRules();
    for (const auto& link : expandedFor (rigConfig()))
    {
        ASSERT_GE (link.rule, 0);
        ASSERT_LT (link.rule, (int) rules.size());
        if (link.peer == "beat-analyzer:bpm_1")
            EXPECT_EQ (rules[(size_t) link.rule].to, "beat-analyzer:bpm_1");
        if (link.peer.rfind ("AES67 Core ", 0) == 0)
            EXPECT_EQ (rules[(size_t) link.rule].forClause, "aes67_streams sender=core");
    }
}

// What the file cannot say stays with the old loader (the rollback path): a peer no rule covers.
TEST (LinksFile, APeerNoRuleCoversIsReportedNotDropped)
{
    a3app::IoMap io;
    io.jack["rec_L"] = { "StemDeck:rec_L" };
    io.jack["main_sub"] = { "system:playback_1" };
    io.directLinks = { { "system:capture_9", "x:in" } };
    const auto choices = a3app::choicesOf (io);
    EXPECT_EQ (choices.unmatched, (std::vector<std::string> { "rec_L -> StemDeck:rec_L", "system:capture_9 -> x:in" }));
    EXPECT_EQ (choices.playback.at ("main_sub"), std::vector<int> { 1 });
}
