// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// a3-strip-hash: renders a fixed input through ChannelStrip and DeckStrip with a fixed control
// schedule and prints one 64-bit hash per case. A bit-exact before/after check for moving the strip
// units between repositories: the same build of the same code must print the same lines.
// Not a gtest, so the runners' counts stay what they were.
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <random>
#include <vector>
#include <juce_audio_basics/juce_audio_basics.h>
#include "ChannelStrip.h"
#include "DeckStrip.h"

namespace
{
constexpr double sampleRate = 44100.0;
constexpr int maxBlock = 512;
constexpr int totalFrames = 10 * 44100;
// Irregular periods, so the 128-frame control grid is crossed at every phase.
constexpr std::array<int, 7> blockSizes { 37, 128, 200, 1, 64, 512, 93 };

class Fnv1a
{
public:
    void add (const float* data, int count)
    {
        const auto* bytes = reinterpret_cast<const unsigned char*> (data);
        for (size_t i = 0; i < (size_t) count * sizeof (float); ++i)
            hash = (hash ^ bytes[i]) * 0x100000001b3ull;
    }
    void add (float value) { add (&value, 1); }
    uint64_t value() const { return hash; }

private:
    uint64_t hash = 0xcbf29ce484222325ull;
};

std::vector<std::vector<float>> noise (int channels, uint32_t seed)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> dist (-0.5f, 0.5f);
    std::vector<std::vector<float>> x ((size_t) channels, std::vector<float> ((size_t) totalFrames));
    for (int i = 0; i < totalFrames; ++i)
        for (auto& ch : x)
            ch[(size_t) i] = dist (rng);
    return x;
}

// One control step per second: gain, volume, EQ, filter and 3D each pass through their ends
// (0 is the silence path, R18) and back.
void scheduleControls (int second, a3::StripControls& c, a3::FilterControls& f)
{
    struct Step { float gain, volume, high, mid, low, threeD, filterOn, freq, res; int mode, kind; };
    static constexpr std::array<Step, 10> steps { {
        { 0.75f, 0.75f, 0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 0.5f, 0.0f, 1, 0 },
        { 0.75f, 0.75f, 0.9f, 0.2f, 0.7f, 0.6f, 1.0f, 0.3f, 0.4f, 1, 0 },
        { 0.0f,  0.75f, 0.9f, 0.2f, 0.7f, 0.6f, 1.0f, 0.3f, 0.4f, 0, 0 },
        { 0.6f,  0.0f,  0.1f, 0.8f, 0.3f, 1.0f, 1.0f, 0.8f, 0.9f, 0, 1 },
        { 0.6f,  0.9f,  0.1f, 0.8f, 0.3f, 0.0f, 0.0f, 0.8f, 0.9f, 1, 1 },
        { 1.0f,  0.5f,  0.5f, 0.0f, 1.0f, 0.3f, 1.0f, 0.6f, 0.2f, 1, 0 },
        { 0.4f,  1.0f,  0.0f, 1.0f, 0.0f, 0.9f, 1.0f, 0.1f, 0.7f, 0, 1 },
        { 0.75f, 0.75f, 0.5f, 0.5f, 0.5f, 0.05f, 0.0f, 0.5f, 0.0f, 0, 0 },
        { 0.0f,  0.0f,  0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 0.5f, 0.0f, 1, 0 },
        { 0.8f,  0.8f,  0.6f, 0.4f, 0.6f, 0.5f, 1.0f, 0.4f, 0.5f, 1, 0 },
    } };
    const auto& s = steps[(size_t) second % steps.size()];
    c.gain = s.gain;
    c.volume = s.volume;
    c.eqHigh = s.high;
    c.eqMid = s.mid;
    c.eqLow = s.low;
    c.threeD = s.threeD;
    c.frequency = s.freq;
    c.q = s.res;
    c.filterOn = s.filterOn;
    f.frequency = s.freq;
    f.resonance = s.res;
    f.mode = s.mode;
    f.kind = s.kind;
}

// Walks the input in irregular blocks, setting the controls on each second boundary.
void renderInBlocks (a3::StripControls& c, a3::FilterControls& f, const std::function<void (int, int)>& block)
{
    int pos = 0, sizeIndex = 0, second = -1;
    while (pos < totalFrames)
    {
        const int n = std::min (blockSizes[(size_t) sizeIndex++ % blockSizes.size()], totalFrames - pos);
        if (pos / 44100 != second)
            scheduleControls (second = pos / 44100, c, f);
        block (pos, n);
        pos += n;
    }
}

uint64_t channelStripHash (bool withFilter)
{
    const auto in = noise (2, 1);
    a3::FilterControls filterControls;
    a3::ChannelStrip strip;
    if (withFilter)
        strip.setSharedFilter (&filterControls);
    strip.prepare (sampleRate, maxBlock);

    std::vector<std::vector<float>> bufs (10, std::vector<float> ((size_t) maxBlock));
    Fnv1a hash;
    renderInBlocks (strip.controls(), filterControls, [&] (int pos, int n) {
        const float* inPtr[2] { in[0].data() + pos, in[1].data() + pos };
        a3::StripBuffers out { { bufs[0].data(), bufs[1].data() }, { bufs[2].data(), bufs[3].data() },
                               { bufs[4].data(), bufs[5].data() }, { bufs[6].data(), bufs[7].data() },
                               { bufs[8].data(), bufs[9].data() } };
        strip.process (inPtr, out, n);
        for (auto& b : bufs)
            hash.add (b.data(), n);
        const auto m = strip.meters();
        for (int ch = 0; ch < 2; ++ch)
            for (float v : { m.prePeak[ch], m.preRms[ch], m.postPeak[ch], m.postRms[ch] })
                hash.add (v);
    });
    return hash.value();
}

uint64_t deckStripHash()
{
    const auto in = noise (a3::DeckStrip::channels, 2);
    a3::FilterControls filterControls;
    a3::StripControls controls;
    a3::DeckStrip strip;
    strip.setSharedFilter (&filterControls);
    strip.prepare (sampleRate, maxBlock);

    std::vector<std::vector<float>> bufs (2 * a3::DeckStrip::channels, std::vector<float> ((size_t) maxBlock));
    Fnv1a hash;
    renderInBlocks (controls, filterControls, [&] (int pos, int n) {
        const float* inPtr[a3::DeckStrip::channels];
        a3::DeckTaps taps {};
        for (int ch = 0; ch < a3::DeckStrip::channels; ++ch)
        {
            inPtr[ch] = in[(size_t) ch].data() + pos;
            taps.preVolume[ch] = bufs[(size_t) ch].data();
            taps.postVolume[ch] = bufs[(size_t) (a3::DeckStrip::channels + ch)].data();
        }
        strip.process (inPtr, taps, n, controls);
        for (auto& b : bufs)
            hash.add (b.data(), n);
        for (const auto m : { strip.preMeterW(), strip.postMeterW() })
        {
            hash.add (m.peak);
            hash.add (m.rms);
        }
    });
    return hash.value();
}
}

int main()
{
    juce::ScopedNoDenormals noDenormals;   // as on the engine's audio thread
    std::printf ("channel-strip          %016llx\n", (unsigned long long) channelStripHash (false));
    std::printf ("channel-strip-filter   %016llx\n", (unsigned long long) channelStripHash (true));
    std::printf ("deck-strip             %016llx\n", (unsigned long long) deckStripHash());
    return 0;
}
