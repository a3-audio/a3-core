// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The Core's AES67 transmit streams: the truth's table resolved against the live speaker layout.
#include <gtest/gtest.h>

#include <functional>
#include <regex>
#include <tuple>

#include "Aes67Streams.h"

using namespace a3core;

namespace
{
using Names = std::vector<std::string>;

const Truth& shippedTruth()
{
    static const auto truth = std::get<Truth> (Truth::load (juce::File (A3_PACKAGE_TRUTH), std::nullopt));
    return truth;
}

a3::SpatialConfig loadedSpatial (const char* directory)
{
    juce::String error;
    const auto spatial = a3::loadSpatialConfig (juce::File (directory), error);
    EXPECT_TRUE (spatial.has_value()) << error;
    return spatial.value_or (a3::SpatialConfig {});
}

// The package's default (data/spatial, "Default 4.1").
a3::SpatialConfig shippedSpatial() { return loadedSpatial (A3_SPATIAL_DATA); }

// A 6.1 in both zones: the engine tests' REAPER booth copy has it in the booth; main takes the same.
a3::SpatialConfig sixOneSpatial()
{
    auto spatial = loadedSpatial (A3_SPATIAL_REAPER_BOOTH_DATA);
    spatial.main.layout = spatial.booth.layout;
    return spatial;
}

a3::Layout layout (int subChannel, int tops)
{
    a3::Layout made;
    made.subChannel = subChannel;
    for (int k = 1; k <= tops; ++k)
        made.topChannels.push_back (k + (subChannel > 0 ? 1 : 0));
    return made;
}

a3::SpatialConfig spatialWith (const a3::Layout& main, const a3::Layout& booth)
{
    a3::SpatialConfig spatial;
    spatial.main.layout = main;
    spatial.booth.layout = booth;
    return spatial;
}

const StreamSpec& stream (const std::vector<StreamSpec>& streams, const std::string& key)
{
    for (const auto& candidate : streams)
        if (candidate.key == key)
            return candidate;
    ADD_FAILURE() << "no stream " << key;
    static const StreamSpec none;
    return none;
}

Names numbered (const std::string& prefix, int count, int first = 1)
{
    Names names;
    for (int k = first; k < first + count; ++k)
        names.push_back (prefix + std::to_string (k));
    return names;
}
}

TEST (Aes67Streams, TheShippedSixOneLayoutGivesSevenChannelsPerZone)
{
    const auto streams = resolveTxStreams (shippedTruth(), sixOneSpatial(), "a3nuc1");
    for (const std::string zone : { "main", "booth" })
    {
        const auto& spec = stream (streams, "core-" + zone);
        Names names { "SUB" };
        for (const auto& top : numbered ("T", 6))
            names.push_back (top);
        Names ports { zone + "_sub" };
        for (const auto& top : numbered (zone + "_top_", 6))
            ports.push_back (top);
        EXPECT_EQ (spec.channelNames, names) << zone;
        EXPECT_EQ (spec.enginePorts, ports) << zone;
    }

    const auto fourOne = resolveTxStreams (shippedTruth(), shippedSpatial(), "a3nuc1");
    EXPECT_EQ (stream (fourOne, "core-main").channelNames, (Names { "SUB", "T1", "T2", "T3", "T4" }));
}

TEST (Aes67Streams, ALayoutWithoutASubHasNChannels)
{
    const auto streams = resolveTxStreams (shippedTruth(), spatialWith (layout (0, 4), layout (0, 4)), "a3nuc1");
    const auto& main = stream (streams, "core-main");
    EXPECT_EQ (main.channelNames, numbered ("T", 4));
    EXPECT_EQ (main.enginePorts, numbered ("main_top_", 4));
}

TEST (Aes67Streams, OneSpeakerAndASubIsTwoChannels)
{
    const auto streams = resolveTxStreams (shippedTruth(), spatialWith (layout (1, 1), layout (1, 1)), "a3nuc1");
    const auto& booth = stream (streams, "core-booth");
    EXPECT_EQ (booth.channelNames, (Names { "SUB", "T1" }));
    EXPECT_EQ (booth.enginePorts, (Names { "booth_sub", "booth_top_1" }));
}

TEST (Aes67Streams, RecAndPhonesAreStereoPairs)
{
    const auto streams = resolveTxStreams (shippedTruth(), shippedSpatial(), "a3nuc1");
    const auto& rec = stream (streams, "core-rec");
    const auto& phones = stream (streams, "core-phones");
    EXPECT_EQ (rec.channelNames, (Names { "L", "R" }));
    EXPECT_EQ (rec.enginePorts, (Names { "rec_L", "rec_R" }));
    EXPECT_EQ (phones.channelNames, (Names { "L", "R" }));
    EXPECT_EQ (phones.enginePorts, (Names { "phones_L", "phones_R" }));
}

TEST (Aes67Streams, TheStreamsAreTheTablesCoreRowsInTableOrder)
{
    const auto streams = resolveTxStreams (shippedTruth(), shippedSpatial(), "a3nuc1");
    ASSERT_EQ (streams.size(), 4u);

    const Names keys { "core-main", "core-booth", "core-rec", "core-phones" };
    const Names sessions { "AES67 Core MAIN", "AES67 Core BOOTH", "AES67 Core REC", "AES67 Core PHONES" };
    for (size_t i = 0; i < keys.size(); ++i)
    {
        const auto& spec = streams[i];
        EXPECT_EQ (spec.key, keys[i]);
        EXPECT_EQ (spec.session, sessions[i]);
        EXPECT_EQ (spec.group, "239.69.200." + std::to_string (i + 1));
        EXPECT_EQ (spec.port, 5004);
        EXPECT_DOUBLE_EQ (spec.ptimeMs, 0.5);
    }
}

// Decided 2026-11-17: the 12-channel "AES67 <host> out" is gone; a truth without a table sends nothing.
TEST (Aes67Streams, NoTableMeansNoStreams)
{
    auto data = shippedTruth().data();
    data.getDynamicObject()->removeProperty ("aes67_streams");
    const Truth withoutTable (data);
    EXPECT_EQ (withoutTable.streamTable().size(), 0);

    EXPECT_TRUE (resolveTxStreams (withoutTable, shippedSpatial(), "a3nuc1").empty());
    EXPECT_TRUE (layoutFreeTxStreams (withoutTable, "a3nuc1").empty());
}

// Decided 2026-11-17: without a readable layout a machine sends the rows that need none (pairs, fixed), not the zones.
TEST (Aes67Streams, TheLayoutFreeStreamsAreTheRowsWithoutAZone)
{
    const auto free = layoutFreeTxStreams (shippedTruth(), "a3nuc1");
    ASSERT_EQ (free.size(), 2u);
    EXPECT_EQ (free[0].key, "core-rec");
    EXPECT_EQ (free[1].key, "core-phones");
    const auto all = resolveTxStreams (shippedTruth(), sixOneSpatial(), "a3nuc1");
    EXPECT_EQ (streamsSignature (free), streamsSignature ({ stream (all, "core-rec"), stream (all, "core-phones") }));
    EXPECT_EQ (free[0].enginePorts, (Names { "rec_L", "rec_R" }));
}

TEST (Aes67Streams, TheSignatureChangesWithTheSpeakerCountAndNotOtherwise)
{
    const auto spatial = shippedSpatial();
    const auto once = streamsSignature (resolveTxStreams (shippedTruth(), spatial, "a3nuc1"));
    const auto twice = streamsSignature (resolveTxStreams (shippedTruth(), spatial, "a3nuc1"));
    EXPECT_FALSE (once.empty());
    EXPECT_EQ (once, twice);

    auto grown = spatial;
    grown.main.layout.topChannels.push_back (grown.main.layout.numOutputs() + 1);
    EXPECT_NE (streamsSignature (resolveTxStreams (shippedTruth(), grown, "a3nuc1")), once);
}

// F2 (2026-11-06): one packet a frame (1472 bytes of UDP payload under a 1500-byte MTU). A layout above it refuses
// just that stream and says so; the others are still sent.
TEST (Aes67Streams, AZoneAboveThePacketLimitIsDroppedAloneAndSaid)
{
    std::vector<std::string> problems;
    const auto streams = resolveTxStreams (shippedTruth(), spatialWith (layout (1, 22), layout (1, 4)), "a3nuc1", &problems);
    Names keys;
    for (const auto& spec : streams)
        keys.push_back (spec.key);
    EXPECT_EQ (keys, (Names { "core-booth", "core-rec", "core-phones" }));
    ASSERT_EQ (problems.size(), 1u);
    EXPECT_NE (problems[0].find ("'core-main'"), std::string::npos) << problems[0];
    EXPECT_NE (problems[0].find ("1472"), std::string::npos) << problems[0];
}

TEST (Aes67Streams, TwentyTwoChannelsStillFitOnePacket)
{
    std::vector<std::string> problems;
    const auto streams = resolveTxStreams (shippedTruth(), spatialWith (layout (1, 21), layout (1, 4)), "a3nuc1", &problems);
    EXPECT_EQ (stream (streams, "core-main").channelNames.size(), 22u);
    EXPECT_TRUE (problems.empty()) << problems.front();
}

namespace
{
// The shipped truth with one table row changed by `change`.
Truth withRowChanged (const std::string& key, const std::function<void (juce::DynamicObject&)>& change)
{
    auto data = shippedTruth().data();
    for (auto& row : *data["aes67_streams"].getArray())
        if (row["key"].toString().toStdString() == key)
            change (*row.getDynamicObject());
    return Truth (data);
}

std::function<void (juce::DynamicObject&)> setting (const char* property, juce::var value)
{
    return [property, value] (juce::DynamicObject& row) { row.setProperty (property, value); };
}
}

TEST (Aes67Streams, AHostPlaceholderInASessionIsFilledIn)
{
    const auto truth = withRowChanged ("core-rec", setting ("session", "AES67 {host} REC"));
    EXPECT_EQ (stream (resolveTxStreams (truth, shippedSpatial(), "My Box"), "core-rec").session, "AES67 My Box REC");
}

TEST (Aes67Streams, AFixedCoreRowNeedsNoLayout)
{
    const auto truth = withRowChanged ("core-rec", [] (juce::DynamicObject& row) {
        row.setProperty ("source", "fixed");
        row.setProperty ("channels", 4);
    });
    const auto& rec = stream (layoutFreeTxStreams (truth, "a3nuc1"), "core-rec");
    EXPECT_EQ (rec.channelNames, numbered ("CH", 4));
    EXPECT_TRUE (rec.enginePorts.empty());
}

TEST (Aes67Streams, ARowThatDoesNotResolveIsATruthError)
{
    EXPECT_THROW (resolveTxStreams (withRowChanged ("core-rec", setting ("group", "no-such-host")), shippedSpatial(), "a3nuc1"), TruthError);
    EXPECT_THROW (resolveTxStreams (withRowChanged ("core-main", setting ("source", "zone:nowhere")), shippedSpatial(), "a3nuc1"), TruthError);
    EXPECT_THROW (layoutFreeTxStreams (withRowChanged ("core-phones", setting ("group", "no-such-host")), "a3nuc1"), TruthError);
    // A zone row is never resolved without the layout, so it cannot stop the layout-free streams.
    EXPECT_EQ (layoutFreeTxStreams (withRowChanged ("core-main", setting ("group", "no-such-host")), "a3nuc1").size(), 2u);
}

TEST (Aes67Streams, AnInvalidCoreRowIsDroppedAndSaid)
{
    for (const auto& [why, key, truth] : std::vector<std::tuple<std::string, std::string, Truth>> {
             { "port 0", "core-rec", withRowChanged ("core-rec", setting ("port", 0)) },
             { "port 65536", "core-phones", withRowChanged ("core-phones", setting ("port", 65536)) },
             { "ptime -1", "core-booth", withRowChanged ("core-booth", setting ("ptime", -1)) },
             { "no group", "core-main", withRowChanged ("core-main", [] (juce::DynamicObject& row) { row.removeProperty ("group"); }) },
             { "a fixed row without channels", "core-rec",
               withRowChanged ("core-rec", [] (juce::DynamicObject& row) { row.setProperty ("source", "fixed"); row.setProperty ("channels", 0); }) } })
    {
        std::vector<std::string> problems;
        const auto streams = resolveTxStreams (truth, shippedSpatial(), "a3nuc1", &problems);
        EXPECT_EQ (streams.size(), 3u) << why;
        for (const auto& spec : streams)
            EXPECT_NE (spec.key, key) << why;
        ASSERT_EQ (problems.size(), 1u) << why;
        EXPECT_NE (problems[0].find ("'" + key + "'"), std::string::npos) << why << ": " << problems[0];
    }
}

//==============================================================================
// The deck streams Core receives (2026-12-06): a static source per deck and row, from boot, without SAP.

TEST (Aes67Streams, TheTruthsDeckRangeIsFourDecks)
{
    EXPECT_EQ (deckCountOf (shippedTruth()), 4);
    auto data = shippedTruth().data();
    data["addresses"].getDynamicObject()->removeProperty ("stemdeck.deck-hello");
    EXPECT_EQ (deckCountOf (Truth (data)), 0);
}

TEST (Aes67Streams, EveryDeckReceivesEveryDeckRowDeckByDeck)
{
    std::vector<std::string> problems;
    const auto streams = resolveRxDeckStreams (shippedTruth(), 4, &problems);
    EXPECT_TRUE (problems.empty()) << problems.front();
    ASSERT_EQ (streams.size(), 16u);
    Names sessions;
    for (const auto& spec : streams)
        sessions.push_back (spec.session);
    EXPECT_EQ (Names (sessions.begin(), sessions.begin() + 5),
               (Names { "AES67 deck A MAIN", "AES67 deck A AUX", "AES67 deck A CUE", "AES67 deck A STEREO", "AES67 deck B MAIN" }));
    EXPECT_EQ (sessions.back(), "AES67 deck D STEREO");
    const auto& cMain = streams[8];
    EXPECT_EQ (cMain.session, "AES67 deck C MAIN");
    EXPECT_EQ (cMain.key, "deck-main");
    EXPECT_EQ (cMain.group, "239.69.160.2");
    EXPECT_EQ (cMain.port, 5004);
    EXPECT_DOUBLE_EQ (cMain.ptimeMs, 0.25);
    EXPECT_EQ (cMain.channelNames, numbered ("MAIN", 16));
    EXPECT_TRUE (cMain.enginePorts.empty());
    EXPECT_EQ (streams[9].group, "239.69.164.2");
    EXPECT_EQ (streams[9].channelNames, numbered ("AUX", 9));
    EXPECT_EQ (streams[10].group, "239.69.168.2");
    EXPECT_EQ (streams[10].channelNames, numbered ("CUE", 9));
    EXPECT_EQ (streams[11].group, "239.69.172.2");
    EXPECT_EQ (streams[11].channelNames, (Names { "MASTER_L", "MASTER_R" }));
    EXPECT_EQ (streams[0].group, "239.69.160.0");   // deck A: the base itself
}

TEST (Aes67Streams, NoDeckRowsOrNoDecksReceiveNothing)
{
    auto data = shippedTruth().data();
    data.getDynamicObject()->removeProperty ("aes67_streams");
    EXPECT_TRUE (resolveRxDeckStreams (Truth (data), 4).empty());
    EXPECT_TRUE (resolveRxDeckStreams (shippedTruth(), 0).empty());
    EXPECT_EQ (resolveRxDeckStreams (shippedTruth(), 2).size(), 8u);
}

TEST (Aes67Streams, ABadDeckRowIsLeftOutAndSaid)
{
    for (const auto& [why, key, truth] :
         std::vector<std::tuple<std::string, std::string, Truth>> {
             { "45 channels do not fit one packet", "deck-main", withRowChanged ("deck-main", setting ("channels", 45)) },
             { "port 0", "deck-cue", withRowChanged ("deck-cue", setting ("port", 0)) },
             { "an unknown deck row", "deck-x", withRowChanged ("deck-aux", setting ("key", "deck-x")) },
             { "a stereo row of three", "deck-stereo", withRowChanged ("deck-stereo", setting ("channels", 3)) } })
    {
        std::vector<std::string> problems;
        const auto streams = resolveRxDeckStreams (truth, 4, &problems);
        EXPECT_EQ (streams.size(), 12u) << why;
        for (const auto& spec : streams)
            EXPECT_NE (spec.key, key) << why;
        ASSERT_EQ (problems.size(), 1u) << why;   // said once, not once per deck
        EXPECT_NE (problems[0].find ("'" + key + "'"), std::string::npos) << why << ": " << problems[0];
    }
}

TEST (Aes67Streams, FourDecksOfTheTruthsRowsFitThePacketLimit)
{
    for (const auto& spec : resolveRxDeckStreams (shippedTruth(), 4))
        EXPECT_LE (static_cast<int> (spec.channelNames.size()) * 3 * 11 + 12, 1472) << spec.session;
}

TEST (Aes67Streams, AChangedDeckRowChangesTheReceiveSignature)
{
    const auto shipped = streamsSignature (resolveRxDeckStreams (shippedTruth(), 4));
    EXPECT_NE (streamsSignature (resolveRxDeckStreams (withRowChanged ("deck-main", setting ("group_base", "239.69.161.0")), 4)), shipped);
    EXPECT_NE (streamsSignature (resolveRxDeckStreams (withRowChanged ("deck-cue", setting ("channels", 8)), 4)), shipped);
    EXPECT_EQ (streamsSignature (resolveRxDeckStreams (shippedTruth(), 4)), shipped);
}
