// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <set>
#include <gtest/gtest.h>
#include "AppTruth.h"
#include "ConfigEdits.h"
#include "ConfigFile.h"
#include "EngineFixture.h"
#include "EnginePorts.h"
#include "SpatialTestData.h"

namespace
{
struct Scratch
{
    Scratch() : dir (juce::File::createTempFile ("a3-app-config")) { dir.createDirectory(); }
    ~Scratch() { dir.deleteRecursively(); }
    juce::File write (const juce::String& name, const juce::String& text) const
    {
        auto file = dir.getChildFile (name);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (text);
        return file;
    }
    juce::File dir;
};

juce::String withSpatial (const juce::String& body)
{
    const auto spatial = juce::JSON::toString (juce::var (a3test::shippedSpatialDirectory.getFullPathName()));
    return "{" + body + (body.isEmpty() ? "" : ",") + "\"spatial\":" + spatial + "}";
}

a3app::AppConfig sample()
{
    a3app::AppConfig config;
    config.engine = a3test::engineConfig (4, 2);
    config.backend.type = a3app::BackendSettings::Type::device;
    config.backend.deviceType = "ALSA";
    config.backend.inputDevice = "hw:1";
    config.backend.outputDevice = "hw:2";
    config.backend.sampleRate = 48000;
    config.backend.blockSize = 256;
    config.backend.periods = 2;
    config.io.jack["main_top_1"] = { "system:playback_1", "other:in" };
    config.io.jack["analog_1"] = { "system:capture_1" };
    config.io.directLinks = { { "system:capture_9", "analyzer:in_1" } };
    config.io.deviceChannels["analog_1"] = 0;
    config.io.deviceChannels["main_top_1"] = 3;
    a3app::setDeckSource (config.io, 1, a3app::DeckSource::local);   // every slot linked: a load adds nothing (A9)
    a3app::setDeckSource (config.io, 2, a3app::DeckSource::aes67);
    config.spatialDirectory = a3test::shippedSpatialDirectory;
    return config;
}
}

TEST (ConfigFile, ChoosesArgumentThenHomeThenPackage)
{
    const juce::File home ("/home/x");
    const auto homeFile = home.getChildFile (".config/a3/engine/engine.json");
    const juce::File package ("/usr/share/a3-engine/engine.json");
    const auto everything = [] (const juce::File&) { return true; };
    const auto nothingButPackage = [&] (const juce::File& f) { return f == package; };

    EXPECT_EQ (a3app::chooseConfigFile ("/tmp/mine.json", home, everything), juce::File ("/tmp/mine.json"));
    EXPECT_EQ (a3app::chooseConfigFile ("", home, everything), homeFile);
    EXPECT_EQ (a3app::chooseConfigFile ("", home, nothingButPackage), package);
    EXPECT_EQ (a3app::chooseConfigFile ("", home, [] (const juce::File&) { return false; }), package);
}

TEST (ConfigFile, RoundTrips)
{
    Scratch scratch;
    const auto file = scratch.dir.getChildFile ("engine.json");
    const auto saved = sample();
    ASSERT_TRUE (a3app::saveAppConfig (saved, file).wasOk());

    juce::String error;
    const auto loaded = a3app::loadAppConfig (file, error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded.has_value()) << error;
    EXPECT_EQ (loaded->engine, saved.engine);
    EXPECT_EQ (loaded->backend.type, saved.backend.type);
    EXPECT_EQ (loaded->backend.deviceType, saved.backend.deviceType);
    EXPECT_EQ (loaded->backend.inputDevice, saved.backend.inputDevice);
    EXPECT_EQ (loaded->backend.outputDevice, saved.backend.outputDevice);
    EXPECT_EQ (loaded->backend.sampleRate, 48000);
    EXPECT_EQ (loaded->backend.blockSize, 256);
    EXPECT_EQ (loaded->backend.periods, 2);
    EXPECT_EQ (loaded->io.jack, saved.io.jack);
    EXPECT_EQ (loaded->io.directLinks, saved.io.directLinks);
    EXPECT_EQ (loaded->io.deviceChannels, saved.io.deviceChannels);
    EXPECT_EQ (loaded->spatialDirectory, saved.spatialDirectory);
}

TEST (ConfigFile, MissingSectionsTakeTheDefaults)
{
    Scratch scratch;
    juce::String error;
    const auto loaded = a3app::loadAppConfig (scratch.write ("engine.json", withSpatial ("")), error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded.has_value()) << error;
    auto defaults = a3::EngineConfig {};
    defaults.decks = a3apptest::truthDecks();
    EXPECT_EQ (loaded->engine, defaults);
    EXPECT_EQ (loaded->backend.type, a3app::BackendSettings::Type::jack);
    EXPECT_EQ (loaded->backend.blockSize, 128);   // the shipped quantum (2026-12-15; 64 from 2026-11-06)
    EXPECT_EQ (loaded->backend.periods, 3);       // today's ALSA periods: no WirePlumber drop-in
    EXPECT_EQ (loaded->backend.sampleRate, 44100);
    EXPECT_EQ (loaded->io.jack.size(), (size_t) defaults.decks * 36);   // only the slots' local StemDeck links, the stereo pair with them
    EXPECT_TRUE (loaded->io.directLinks.empty());
    EXPECT_TRUE (loaded->io.deviceChannels.empty());
}

// A8: a file that names no deck count gets the truth's slots, and each slot it names no port of links to
// its local StemDeck; a slot it names any port of stays as written.
TEST (ConfigFile, SlotsTheFileNamesNoPortOfLinkTheirLocalStemDeck)
{
    Scratch scratch;
    juce::String error;
    const auto file = scratch.write ("engine.json", withSpatial ("\"io\":{\"jack\":{\"deckB_1\":[\"AES67 deck B MAIN:receive_MAIN1\"]}}"));
    for (const int truthDecks : { 4, 6 })
    {
        const auto loaded = a3app::loadAppConfig (file, error, truthDecks);
        ASSERT_TRUE (loaded.has_value()) << error;
        EXPECT_EQ (loaded->engine.decks, truthDecks);
        for (int slot = 1; slot <= truthDecks; ++slot)
        {
            if (slot == 2)
                continue;
            EXPECT_EQ (a3app::deckSourceOf (loaded->io, slot), a3app::DeckSource::local) << slot;
        }
        EXPECT_EQ (loaded->io.jack.at ("deckB_1"), std::vector<std::string> { "AES67 deck B MAIN:receive_MAIN1" });
        EXPECT_EQ (loaded->io.jack.count ("deckB_2"), 0u);   // the file's own slot is not completed behind its back
    }
    EXPECT_EQ (file.loadFileAsString(), withSpatial ("\"io\":{\"jack\":{\"deckB_1\":[\"AES67 deck B MAIN:receive_MAIN1\"]}}"));
}

// A9: one rule whether or not the file names its count. The rig's file with "decks": 4 and only A/B linked
// brings C and D up on their local StemDeck; A and B stay exactly as saved.
TEST (ConfigFile, ANamedDeckCountGetsLocalLinksForSlotsItLinksNowhere)
{
    Scratch scratch;
    juce::String error;
    const auto text = withSpatial ("\"engine\":{\"decks\":4},\"io\":{\"jack\":{\"deckA_1\":[\"StemDeck-A:bformat_1\"],"
                                   "\"deckB_1\":[\"AES67 deck B MAIN:receive_MAIN1\"]}}");
    const auto file = scratch.write ("engine.json", text);
    const auto loaded = a3app::loadAppConfig (file, error, 6);
    ASSERT_TRUE (loaded.has_value()) << error;
    EXPECT_EQ (loaded->engine.decks, 4);
    EXPECT_EQ (a3app::deckSourceOf (loaded->io, 3), a3app::DeckSource::local);
    EXPECT_EQ (a3app::deckSourceOf (loaded->io, 4), a3app::DeckSource::local);
    EXPECT_EQ (loaded->io.jack.at ("deckB_1"), std::vector<std::string> { "AES67 deck B MAIN:receive_MAIN1" });
    EXPECT_EQ (loaded->io.jack.count ("deckA_2"), 0u);
    EXPECT_EQ (loaded->io.jack.count ("deckB_2"), 0u);
    EXPECT_EQ (loaded->io.jack.count ("deckE_1"), 0u);   // the named count, not the truth's
    EXPECT_EQ (file.loadFileAsString(), text);
}

// A10: the fill belongs to the load from disk. A config body parsed from JSON (the I/O page's edit posted
// over HTTP, the window's poll) keeps a slot the user just emptied empty.
TEST (ConfigFile, OnlyALoadFromDiskFillsUnlinkedSlots)
{
    Scratch scratch;
    juce::String error;
    const auto text = withSpatial ("\"engine\":{\"decks\":2},\"io\":{\"jack\":{\"deckA_1\":[\"StemDeck-A:bformat_1\"]}}");
    const auto file = scratch.write ("engine.json", text);
    const auto posted = a3app::parseAppConfig (juce::JSON::parse (text), file.getParentDirectory(), error, 4);
    ASSERT_TRUE (posted.has_value()) << error;
    EXPECT_EQ (posted->io.jack.size(), 1u);
    EXPECT_FALSE (a3app::deckSourceOf (posted->io, 2).has_value());
    const auto loaded = a3app::loadAppConfig (file, error, 4);
    ASSERT_TRUE (loaded.has_value()) << error;
    EXPECT_EQ (a3app::deckSourceOf (loaded->io, 2), a3app::DeckSource::local);
}

TEST (ConfigFile, BadJsonIsRefusedWithFileAndReason)
{
    Scratch scratch;
    juce::String error;
    const auto broken = scratch.write ("broken.json", "{ \"engine\": ");
    EXPECT_FALSE (a3app::loadAppConfig (broken, error, a3apptest::truthDecks()).has_value());
    EXPECT_TRUE (error.contains (broken.getFullPathName())) << error;
    EXPECT_TRUE (error.containsIgnoreCase ("json")) << error;

    const auto missing = scratch.dir.getChildFile ("nothing.json");
    EXPECT_FALSE (a3app::loadAppConfig (missing, error, a3apptest::truthDecks()).has_value());
    EXPECT_TRUE (error.contains (missing.getFullPathName())) << error;

    const auto notObject = scratch.write ("list.json", "[1,2]");
    EXPECT_FALSE (a3app::loadAppConfig (notObject, error, a3apptest::truthDecks()).has_value());
    EXPECT_TRUE (error.contains (notObject.getFullPathName())) << error;

    const auto badEngine = scratch.write ("engine-bad.json", withSpatial ("\"engine\":{\"channels\":0}"));
    EXPECT_FALSE (a3app::loadAppConfig (badEngine, error, a3apptest::truthDecks()).has_value());
    EXPECT_TRUE (error.contains (badEngine.getFullPathName()) && error.contains ("channels")) << error;

    const auto badSpatial = scratch.write ("spatial-bad.json", "{\"spatial\":\"" + scratch.dir.getFullPathName() + "/nowhere\"}");
    EXPECT_FALSE (a3app::loadAppConfig (badSpatial, error, a3apptest::truthDecks()).has_value());
    EXPECT_TRUE (error.contains (badSpatial.getFullPathName())) << error;

    for (const char* section : { "\"backend\":{\"type\":\"pulse\"}", "\"backend\":{\"blockSize\":16}",
                                 "\"backend\":{\"periods\":1}", "\"backend\":{\"periods\":4}", "\"backend\":{\"periods\":2.5}",
                                 "\"backend\":{\"blockSize\":4096}", "\"backend\":{\"sampleRate\":0}",
                                 "\"backend\":{\"mystery\":1}", "\"io\":{\"mystery\":1}", "\"mystery\":1" })
    {
        const auto file = scratch.write ("section.json", withSpatial (section));
        EXPECT_FALSE (a3app::loadAppConfig (file, error, a3apptest::truthDecks()).has_value()) << section;
        EXPECT_TRUE (error.contains (file.getFullPathName())) << section << ": " << error;
    }
}

TEST (ConfigFile, MapNamingAnUnknownEnginePortIsRefused)
{
    Scratch scratch;
    juce::String error;
    const auto unknownJack = scratch.write ("a.json", withSpatial ("\"io\":{\"jack\":{\"main_top_9\":[\"x:y\"]}}"));
    EXPECT_FALSE (a3app::loadAppConfig (unknownJack, error, a3apptest::truthDecks()).has_value());
    EXPECT_TRUE (error.contains ("main_top_9") && error.contains (unknownJack.getFullPathName())) << error;

    const auto unknownDevice = scratch.write ("b.json", withSpatial ("\"io\":{\"deviceChannels\":{\"nope\":1}}"));
    EXPECT_FALSE (a3app::loadAppConfig (unknownDevice, error, a3apptest::truthDecks()).has_value());
    EXPECT_TRUE (error.contains ("nope")) << error;

    // A deck port that the config's deck count does not have.
    const auto deckBeyond = scratch.write ("c.json", withSpatial ("\"engine\":{\"decks\":1},\"io\":{\"jack\":{\"deckB_1\":[\"x:y\"]}}"));
    EXPECT_FALSE (a3app::loadAppConfig (deckBeyond, error, a3apptest::truthDecks()).has_value());

    const auto known = scratch.write ("d.json", withSpatial ("\"engine\":{\"decks\":2},\"io\":{\"jack\":{\"deckB_1\":[\"x:y\"]},\"deviceChannels\":{\"rec_L\":0}}"));
    EXPECT_TRUE (a3app::loadAppConfig (known, error, a3apptest::truthDecks()).has_value()) << error;

    const auto badChannel = scratch.write ("e.json", withSpatial ("\"io\":{\"deviceChannels\":{\"rec_L\":-1}}"));
    EXPECT_FALSE (a3app::loadAppConfig (badChannel, error, a3apptest::truthDecks()).has_value());
    const auto badPeer = scratch.write ("f.json", withSpatial ("\"io\":{\"jack\":{\"rec_L\":[3]}}"));
    EXPECT_FALSE (a3app::loadAppConfig (badPeer, error, a3apptest::truthDecks()).has_value());
}

TEST (ConfigFile, RetiredDeckPortsAreDroppedNotRefused)
{
    Scratch scratch;
    juce::String error;
    const auto file = scratch.write ("old.json", withSpatial (
        "\"engine\":{\"decks\":2},\"io\":{\"jack\":{"
        "\"deckA_cue_L\":[\"x:y\"],\"deckB_aux_R\":[\"p:q\"],\"deckA_1\":[\"keep:1\"],\"main_top_1\":[\"system:playback_1\"]},"
        "\"deviceChannels\":{\"deckA_cue_R\":4,\"rec_L\":0}}"));
    const auto config = a3app::loadAppConfig (file, error, a3apptest::truthDecks());
    ASSERT_TRUE (config.has_value()) << error;
    EXPECT_EQ (config->droppedLinks, (std::vector<std::string> { "deckA_cue_L -> x:y", "deckB_aux_R -> p:q", "deckA_cue_R -> device channel 4" }));
    EXPECT_EQ (config->io.jack.count ("deckA_cue_L"), 0u);
    EXPECT_EQ (config->io.jack.count ("deckB_aux_R"), 0u);
    EXPECT_EQ (config->io.jack.at ("deckA_1"), (std::vector<std::string> { "keep:1" }));
    EXPECT_EQ (config->io.jack.at ("main_top_1"), (std::vector<std::string> { "system:playback_1" }));
    EXPECT_EQ (config->io.deviceChannels.count ("deckA_cue_R"), 0u);
    EXPECT_EQ (config->io.deviceChannels.at ("rec_L"), 0);

    const auto clean = scratch.write ("new.json", withSpatial ("\"io\":{\"jack\":{\"main_top_1\":[\"x:y\"]}}"));
    const auto loaded = a3app::loadAppConfig (clean, error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded.has_value()) << error;
    EXPECT_TRUE (loaded->droppedLinks.empty());
}

// P47: a file saved while the analog return existed names engine.returnAnalogPair. It loads, the key
// is ignored and listed beside the dropped links, and a save no longer writes it.
TEST (ConfigFile, TheRetiredReturnPairIsIgnoredNotRefused)
{
    Scratch scratch;
    juce::String error;
    const auto file = scratch.write ("old.json", withSpatial ("\"engine\":{\"decks\":2,\"returnAnalogPair\":6}"));
    const auto config = a3app::loadAppConfig (file, error, a3apptest::truthDecks());
    ASSERT_TRUE (config.has_value()) << error;
    EXPECT_EQ (config->ignoredKeys, (std::vector<std::string> { "engine.returnAnalogPair" }));
    EXPECT_TRUE (a3app::droppedLinkLines (*config).contains ("ignored retired key engine.returnAnalogPair"));
    EXPECT_FALSE (a3app::toJson (*config)["engine"].getDynamicObject()->hasProperty ("returnAnalogPair"));

    const auto clean = scratch.write ("new.json", withSpatial ("\"engine\":{\"decks\":2}"));
    const auto loaded = a3app::loadAppConfig (clean, error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded.has_value()) << error;
    EXPECT_TRUE (loaded->ignoredKeys.empty());
}

TEST (ConfigFile, UnknownNamesAreStillRefused)
{
    Scratch scratch;
    juce::String error;
    const auto file = scratch.write ("bad.json", withSpatial ("\"engine\":{\"decks\":2},\"io\":{\"jack\":{\"deckA_cue_10\":[\"x:y\"]}}"));
    EXPECT_FALSE (a3app::loadAppConfig (file, error, a3apptest::truthDecks()).has_value());
    EXPECT_TRUE (error.contains ("deckA_cue_10")) << error;
}

TEST (ConfigFile, TrimsOutsideNinetyToPlusSixAreRefusedNotClamped)
{
    Scratch scratch;
    juce::String error;
    for (const char* trim : { "\"main\":6.5", "\"booth\":-90.5", "\"phones\":100", "\"rec\":-200", "\"main\":1e999" })
    {
        const auto file = scratch.write ("trim.json", withSpatial (juce::String ("\"engine\":{\"trimsDb\":{") + trim + "}}"));
        EXPECT_FALSE (a3app::loadAppConfig (file, error, a3apptest::truthDecks()).has_value()) << trim;
        EXPECT_TRUE (error.contains (file.getFullPathName())) << trim << ": " << error;
    }
    const auto edges = scratch.write ("edges.json", withSpatial ("\"engine\":{\"trimsDb\":{\"main\":6,\"booth\":-90,\"phones\":0,\"rec\":-3}}"));
    const auto loaded = a3app::loadAppConfig (edges, error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded.has_value()) << error;
    EXPECT_EQ (*loaded->engine.trims.main, 6.0f);
    EXPECT_EQ (*loaded->engine.trims.booth, -90.0f);
}

TEST (ConfigFile, SaveNeverWritesWithoutBeingAsked)
{
    Scratch scratch;
    const auto savedHome = juce::SystemStats::getEnvironmentVariable ("HOME", {});
    ::setenv ("HOME", scratch.dir.getFullPathName().toRawUTF8(), 1);
    const auto source = scratch.write ("elsewhere/engine.json", withSpatial (""));

    juce::String error;
    EXPECT_TRUE (a3app::loadAppConfig (source, error, a3apptest::truthDecks()).has_value()) << error;
    a3app::chooseConfigFile ("", juce::File::getSpecialLocation (juce::File::userHomeDirectory), [] (const juce::File&) { return true; });

    EXPECT_FALSE (scratch.dir.getChildFile (".config").exists());

    // A failed save leaves the old file as it was.
    const auto before = source.loadFileAsString();
    EXPECT_FALSE (a3app::saveAppConfig (sample(), source.getChildFile ("not-a-directory/engine.json")).wasOk());
    EXPECT_EQ (source.loadFileAsString(), before);
    ::setenv ("HOME", savedHome.toRawUTF8(), 1);
}

// A file of the single-"spatial" form keeps loading (both zones from it); a save writes the per-zone form.
TEST (ConfigFile, ASingleSpatialLoadsBothZonesAndASaveWritesBoth)
{
    Scratch scratch;
    auto text = juce::JSON::toString (a3app::toJson (sample()));
    auto root = juce::JSON::parse (text);
    root.getDynamicObject()->setProperty ("spatial", a3test::shippedSpatialDirectory.getFullPathName());   // the old form
    const auto file = scratch.write ("engine.json", juce::JSON::toString (root));
    juce::String error;
    const auto loaded = a3app::loadAppConfig (file, error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded) << error;
    EXPECT_EQ (a3app::zoneSpatialDirectory (*loaded, a3::SpeakerZone::main), a3test::shippedSpatialDirectory);
    EXPECT_EQ (a3app::zoneSpatialDirectory (*loaded, a3::SpeakerZone::booth), a3test::shippedSpatialDirectory);
    EXPECT_EQ (file.loadFileAsString(), juce::JSON::toString (root));   // a load writes nothing

    const auto json = a3app::toJson (*loaded)["spatial"];
    EXPECT_EQ (json["main"].toString(), a3test::shippedSpatialDirectory.getFullPathName());
    EXPECT_EQ (json["booth"].toString(), a3test::shippedSpatialDirectory.getFullPathName());
}

// MAIN from one variant, BOOTH from another: the booth's decoder, parameters and zone file come from BOOTH's,
// everything else (main's and the shared files) from MAIN's.
TEST (ConfigFile, ZonesLoadFromTheirOwnVariants)
{
    Scratch scratch;
    auto config = sample();
    config.spatialDirectory = a3test::shippedSpatialDirectory;
    config.boothSpatialDirectory = a3test::reaperBoothSpatialDirectory;
    const auto file = scratch.dir.getChildFile ("engine.json");
    ASSERT_TRUE (a3app::saveAppConfig (config, file).wasOk());
    juce::String error;
    const auto loaded = a3app::loadAppConfig (file, error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded) << error;
    EXPECT_EQ (a3app::zoneSpatialDirectory (*loaded, a3::SpeakerZone::booth), a3test::reaperBoothSpatialDirectory);
    EXPECT_FALSE (a3app::sameConfig (*loaded, sample()));

    const auto mixed = a3app::loadZonesSpatial (*loaded, error);
    const auto shipped = a3::loadSpatialConfig (a3test::shippedSpatialDirectory, error);
    const auto reaper = a3::loadSpatialConfig (a3test::reaperBoothSpatialDirectory, error);
    ASSERT_TRUE (mixed && shipped && reaper) << error;
    EXPECT_EQ (mixed->booth.layout.decoderJson, reaper->booth.layout.decoderJson);
    EXPECT_EQ (mixed->booth.topDirections, reaper->booth.topDirections);
    EXPECT_EQ (mixed->main.layout.decoderJson, shipped->main.layout.decoderJson);
    EXPECT_EQ (juce::JSON::toString (mixed->encoderParameters), juce::JSON::toString (shipped->encoderParameters));
    EXPECT_EQ (juce::JSON::toString (mixed->phonesParameters), juce::JSON::toString (shipped->phonesParameters));

    auto broken = config;
    broken.boothSpatialDirectory = scratch.dir.getChildFile ("missing");
    EXPECT_FALSE (a3app::loadZonesSpatial (broken, error));
    EXPECT_TRUE (error.contains ("missing")) << error;   // the refusal names the booth's directory
}

// The PipeWire block goes down to 32 frames (the AUDIO page's smallest choice).
// REAPER's 6.1 booth left the package (2026-10-31): a file naming it, and it is not there, runs on the default beside it
// ("Default 4.1") and says so; the shipped default is called by its variant.json name.
TEST (ConfigFile, TheRetiredReaperBoothFallsBackToTheDefault)
{
    Scratch scratch;
    const auto spatial = scratch.dir.getChildFile ("spatial");
    ASSERT_TRUE (a3test::shippedSpatialDirectory.copyDirectoryTo (spatial));
    auto config = sample();
    config.spatialDirectory = spatial;
    const auto file = scratch.dir.getChildFile ("engine.json");
    ASSERT_TRUE (a3app::saveAppConfig (config, file).wasOk());
    auto json = juce::JSON::parse (file.loadFileAsString());
    json["spatial"].getDynamicObject()->setProperty ("booth", scratch.dir.getChildFile (a3app::retiredSpatialVariant).getFullPathName());
    file.replaceWithText (juce::JSON::toString (json));
    juce::String error;
    const auto loaded = a3app::loadAppConfig (file, error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded) << error;
    EXPECT_EQ (a3app::zoneSpatialDirectory (*loaded, a3::SpeakerZone::booth), spatial);
    ASSERT_EQ (loaded->ignoredKeys.size(), 1u);
    EXPECT_TRUE (juce::String (loaded->ignoredKeys.front()).contains ("Default 4.1")) << loaded->ignoredKeys.front();
    EXPECT_EQ (a3app::variantDisplayName (a3test::shippedSpatialDirectory, scratch.dir.getChildFile ("user")), "Default 4.1");
    EXPECT_EQ (a3app::variantDisplayName (spatial, scratch.dir), "spatial") << "a user's variant by its own name";
}

TEST (ConfigFile, ABlockOf32FramesLoads)
{
    Scratch scratch;
    juce::String error;
    const auto loaded = a3app::loadAppConfig (scratch.write ("engine.json", withSpatial ("\"backend\":{\"type\":\"jack\",\"blockSize\":32,\"periods\":2}")),
                                              error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded.has_value()) << error;
    EXPECT_EQ (loaded->backend.blockSize, 32);
    EXPECT_EQ (loaded->backend.periods, 2);
}

// The AUDIO page's block and periods go into the file at once; nothing else in it changes.
TEST (ConfigFile, StoringTheTimingChangesOnlyTheBackendsBlockAndPeriods)
{
    Scratch scratch;
    const auto spatial = juce::JSON::toString (juce::var (a3test::shippedSpatialDirectory.getFullPathName()));
    const auto running = scratch.write ("package/engine.json", "{\"engine\":{\"channels\":3},\"backend\":{\"type\":\"jack\"},"
                                                              "\"io\":{\"jack\":{\"main_sub\":[\"system:playback_1\"]}},\"spatial\":" + spatial + "}");
    const auto saved = scratch.dir.getChildFile ("home/engine.json");
    const auto stored = a3app::storeBackendTiming (running, saved, 64, 2, a3apptest::truthDecks());
    ASSERT_TRUE (stored.wasOk()) << stored.getErrorMessage();
    juce::String error;
    const auto loaded = a3app::loadAppConfig (saved, error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded.has_value()) << error;
    EXPECT_EQ (loaded->backend.blockSize, 64);
    EXPECT_EQ (loaded->backend.periods, 2);
    EXPECT_EQ (loaded->backend.type, a3app::BackendSettings::Type::jack);
    EXPECT_EQ (loaded->engine.channels, 3);
    EXPECT_FALSE (juce::JSON::parse (saved)["io"].getDynamicObject()->hasProperty ("deviceChannels"));   // not rewritten whole

    const auto refused = a3app::storeBackendTiming (running, saved, 16, 3, a3apptest::truthDecks());
    EXPECT_TRUE (refused.failed());   // 16 is no block the file takes: the stored file stays
    EXPECT_EQ (a3app::loadAppConfig (saved, error, a3apptest::truthDecks())->backend.blockSize, 64);
}

// Until 2026-10-30 the REC row named the beat-analyzer (rec_L -> beat-analyzer:bpm_1). It is a built-in link now
// (ConnectionPlan.h): a loaded rec entry naming it loses that peer, and the row is empty unless it names another.
TEST (ConfigFile, ARecEntryNamingTheBeatAnalyzerIsDropped)
{
    Scratch scratch;
    juce::String error;
    const auto file = scratch.write ("engine.json", withSpatial ("\"io\":{\"jack\":{\"rec_L\":[\"beat-analyzer:bpm_1\"],"
                                                                "\"rec_R\":[\"system:playback_8\",\"beat-analyzer:bpm_2\"],"
                                                                "\"main_sub\":[\"system:playback_1\"]}}"));
    const auto loaded = a3app::loadAppConfig (file, error, a3apptest::truthDecks());
    ASSERT_TRUE (loaded.has_value()) << error;
    EXPECT_EQ (loaded->io.jack.count ("rec_L"), 0u);
    EXPECT_EQ (loaded->io.jack.at ("rec_R"), (std::vector<std::string> { "system:playback_8" }));
    EXPECT_EQ (loaded->io.jack.at ("main_sub"), (std::vector<std::string> { "system:playback_1" }));
}
