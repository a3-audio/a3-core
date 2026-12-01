// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The zone decoder's output held against a recording, so a change of where its code lives cannot
// change what the speakers get. Recorded from a3-core 1d208b4e (before the zone reader and the
// decoder core moved to a3-library) with A3_ZONE_GOLDEN_RECORD=<dir>: that writes the files here
// instead of comparing. The engine's zone was a3::ZoneDecoder then; it is EngineZone over a3-library's
// ZoneDecoder now, and the decoder files are a3-library's tests/data/zone-golden too.
//   core-<layout>.f32     the whole zone (decoder, level, gate, routing) as the engine runs it
//   decoder-<layout>.f32  the decoder alone: the zone's ports after render at level 1.0 (PurestGain
//                         at 0 dB and an open SilenceFade are exact identities), no gate
// Raw float32, little endian, port-major (the zone's ports in order: sub, then tops 1..N).
#include <gtest/gtest.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "EngineStages.h"
#include "SpatialConfig.h"
#include "SpatialTestData.h"

namespace
{
constexpr double rate = 44100.0;
constexpr int block = 128;
constexpr int impulseSpacing = 384;
constexpr int noiseFrames = 2048;
constexpr int frames = 16 * impulseSpacing + noiseFrames;   // 8192
constexpr int calls[] { 128, 61, 128, 3, 128, 64 };          // odd counts too: the routing's offsets

// Other compilers and machines may fuse IEM's filter arithmetic differently (a3-library rounds its
// spatial code with -ffp-contract=off for that reason, IEM's nodes are not); on this machine the
// comparison is exact, and the test prints how many samples were.
constexpr float relativeTolerance = 1e-5f;   // of the recording's peak: -100 dB

using Ports = std::vector<std::vector<float>>;

// A known B-format: a unit-ish impulse on each ACN channel in turn, then seeded noise on all 16.
juce::AudioBuffer<float> knownBFormat()
{
    juce::AudioBuffer<float> bus (16, frames);
    bus.clear();
    for (int ch = 0; ch < 16; ++ch)
        bus.setSample (ch, ch * impulseSpacing, 0.5f);
    uint32_t seed = 0x1234567u;
    for (int i = 16 * impulseSpacing; i < frames; ++i)
        for (int ch = 0; ch < 16; ++ch)
        {
            seed = seed * 1664525u + 1013904223u;
            bus.setSample (ch, i, ((float) (seed >> 8) / (float) (1u << 24) - 0.5f) * 0.5f);
        }
    return bus;
}

struct GoldenLayout
{
    const char* name;
    const juce::File& directory;
    a3::SpeakerZone zone;
};

const GoldenLayout layouts[] {
    { "default-4.1-main", a3test::shippedSpatialDirectory, a3::SpeakerZone::main },
    { "reaper-booth-6.1", a3test::reaperBoothSpatialDirectory, a3::SpeakerZone::booth },
};

a3::ZoneConfig zoneOf (const GoldenLayout& layout)
{
    juce::String error;
    const auto config = a3::loadSpatialConfig (layout.directory, error);
    if (! config)
        throw std::runtime_error (error.toStdString());
    return layout.zone == a3::SpeakerZone::main ? config->main : config->booth;
}

// One call's samples of the B-format, as the engine hands a zone its bus.
juce::AudioBuffer<float> chunkOf (const juce::AudioBuffer<float>& bus, int offset, int count)
{
    juce::AudioBuffer<float> chunk (16, block);
    chunk.clear();
    for (int ch = 0; ch < 16; ++ch)
        chunk.copyFrom (ch, 0, bus, ch, offset, count);
    return chunk;
}

template <typename EachCall>
void inCalls (EachCall&& each)
{
    int call = 0;
    for (int offset = 0; offset < frames;)
    {
        const int count = std::min (calls[call++ % (int) std::size (calls)], frames - offset);
        each (offset, count);
        offset += count;
    }
}

// The engine's way: render and emit per call, the level moving and the gate opening and closing.
Ports wholeZone (const a3::ZoneConfig& config)
{
    a3::EngineZone zone (config, "golden");
    zone.prepare (rate, block);
    a3::OutputGate gate;
    gate.prepare (rate);
    gate.setTrim (-30.88f);
    gate.startAt (1.0f);

    Ports ports ((size_t) zone.ports(), std::vector<float> ((size_t) frames));
    a3::ZoneOutputs out;
    size_t port = 0;
    if (zone.hasSub())
        out.sub = ports[port++].data();
    for (; port < ports.size(); ++port)
        out.tops.push_back (ports[port].data());

    const auto bus = knownBFormat();
    inCalls ([&] (int offset, int count)
    {
        zone.setLevel (offset < 2048 ? 1.0f : offset < 4096 ? 0.8f : offset < 6000 ? 0.3f : offset < 7000 ? 0.0f : 1.0f);
        zone.process (chunkOf (bus, offset, count), out, offset, count, gate, offset < 7500);
    });
    return ports;
}

// The decoder alone: the ports after render at level 1.0, before the gate.
Ports decoderOnly (const a3::ZoneConfig& config)
{
    a3::EngineZone zone (config, "golden");
    zone.prepare (rate, block);
    zone.setLevel (1.0f);
    Ports ports ((size_t) zone.ports(), std::vector<float> ((size_t) frames));
    const auto bus = knownBFormat();
    inCalls ([&] (int offset, int count)
    {
        zone.render (chunkOf (bus, offset, count), count);
        for (int p = 0; p < zone.ports(); ++p)
            std::memcpy (ports[(size_t) p].data() + offset, zone.port (p), sizeof (float) * (size_t) count);
    });
    return ports;
}

juce::File goldenFile (const juce::String& kind, const char* layout)
{
    return juce::File (A3_ZONE_GOLDEN_DATA).getChildFile (kind + "-" + layout + ".f32");
}

void write (const Ports& ports, const juce::File& file)
{
    juce::MemoryBlock data;
    for (const auto& port : ports)
        data.append (port.data(), sizeof (float) * port.size());   // x86-64 and aarch64: little endian
    ASSERT_TRUE (file.replaceWithData (data.getData(), data.getSize())) << file.getFullPathName();
}

void expectMatches (const Ports& ports, const juce::File& file)
{
    juce::MemoryBlock data;
    ASSERT_TRUE (file.loadFileAsData (data)) << file.getFullPathName();
    ASSERT_EQ (data.getSize(), sizeof (float) * ports.size() * (size_t) frames) << file.getFileName();
    const auto* golden = static_cast<const float*> (data.getData());
    size_t exact = 0, total = 0;
    float worst = 0.0f, peak = 0.0f;
    for (const auto& port : ports)
        for (float sample : port)
        {
            const float expected = golden[total++];
            exact += std::memcmp (&sample, &expected, sizeof (float)) == 0 ? 1 : 0;
            worst = std::max (worst, std::abs (sample - expected));
            peak = std::max (peak, std::abs (expected));
        }
    EXPECT_GT (peak, 1e-3f) << file.getFileName() << ": the recording is silent";
    EXPECT_LE (worst, relativeTolerance * peak) << file.getFileName();
    std::printf ("  %s: %zu of %zu samples bit-exact, worst |difference| %g\n", file.getFileName().toRawUTF8(),
                 exact, total, (double) worst);
}

void check (const juce::String& kind, const GoldenLayout& layout, const Ports& ports)
{
    if (const auto* record = std::getenv ("A3_ZONE_GOLDEN_RECORD"))
        return write (ports, juce::File (record).getChildFile (kind + "-" + layout.name + ".f32"));
    expectMatches (ports, goldenFile (kind, layout.name));
}
}

TEST (ZoneDecoderGolden, TheWholeZoneMatchesTheRecording)
{
    for (const auto& layout : layouts)
        check ("core", layout, wholeZone (zoneOf (layout)));
}

TEST (ZoneDecoderGolden, TheDecoderAloneMatchesTheRecording)
{
    for (const auto& layout : layouts)
        check ("decoder", layout, decoderOnly (zoneOf (layout)));
}
