// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The patched DualDelay node under the engine's own code: DelayLoop's tempo and SpatialConfig's order.
// The node's cases that need only a3-library moved there (third_party/a3-library/tests/DualDelay.cpp).
#include <gtest/gtest.h>
#include "DelayModulation.h"
#include "IemNode.h"
#include "SpatialConfig.h"
#include "SpatialTestData.h"

namespace
{
constexpr int busChannels = 16;
constexpr double sampleRate = 44100.0;
constexpr int blockSize = 64;

std::unique_ptr<a3::IemNode> makeDualDelay()
{
    auto node = a3::IemNode::create (a3::IemKind::dualDelay, busChannels, busChannels);
    EXPECT_TRUE (node != nullptr);
    juce::String error;
    const auto config = a3::loadSpatialConfig (a3test::shippedSpatialDirectory, error);
    EXPECT_TRUE (config.has_value()) << error;
    EXPECT_TRUE (node->setParameters (config->fxParameters).wasOk());
    return node;
}

// Feeds `input` (channel 0 only) in blocks and returns channel 0 of the output.
std::vector<float> render (a3::IemNode& node, const std::vector<float>& input)
{
    std::vector<float> out (input.size());
    juce::AudioBuffer<float> io (busChannels, blockSize);
    for (size_t start = 0; start < input.size(); start += blockSize)
    {
        const int n = (int) std::min ((size_t) blockSize, input.size() - start);
        io.clear();
        io.copyFrom (0, 0, input.data() + start, n);
        juce::AudioBuffer<float> view (io.getArrayOfWritePointers(), busChannels, 0, n);
        node.process (view);
        std::copy_n (io.getReadPointer (0), n, out.begin() + (long) start);
    }
    return out;
}

// Sample index of the largest |x| at or after `from`.
size_t peakAfter (const std::vector<float>& x, size_t from)
{
    size_t best = from;
    for (size_t i = from; i < x.size(); ++i)
        if (std::abs (x[i]) > std::abs (x[best]))
            best = i;
    return best;
}

size_t firstEchoAt (float bpm)
{
    auto node = makeDualDelay();
    node->prepare (sampleRate, blockSize);
    a3::DelayLoop loop (*node);
    loop.prepare (sampleRate);
    loop.set (bpm, a3::delay::defaultBeat, a3::delay::defaultFeedback, blockSize);   // the time is held until the next set
    render (*node, std::vector<float> (44100 * 2, 0.0f));   // let the delay time settle
    std::vector<float> impulse (44100, 0.0f);
    impulse[0] = 1.0f;
    const auto out = render (*node, impulse);
    return peakAfter (out, 1000);
}
}

TEST (DualDelay, ImpulseEchoesAtTheTempo)
{
    // The default quarter beat (R1, what delayMult 4 played): one echo every 60 / (bpm * 4) seconds.
    const double expected120 = sampleRate * 60.0 / (120.0 * 4.0);
    const double expected90 = sampleRate * 60.0 / (90.0 * 4.0);
    EXPECT_NEAR ((double) firstEchoAt (120.0f), expected120, blockSize);
    EXPECT_NEAR ((double) firstEchoAt (90.0f), expected90, blockSize);
}

TEST (DualDelay, TheEngineChoosesSecondOrderAndNoSync)
{
    auto node = makeDualDelay();
    EXPECT_FLOAT_EQ (node->rawParameter ("orderSetting")->load(), 3.0f);
    EXPECT_FLOAT_EQ (node->rawParameter ("syncL")->load(), 0.0f);
    EXPECT_FLOAT_EQ (node->rawParameter ("syncR")->load(), 0.0f);
    EXPECT_FLOAT_EQ (node->rawParameter ("lfoDepthL")->load(), 0.0f);
}
