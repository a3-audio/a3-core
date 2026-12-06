// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Aes67Streams.h"

#include <cmath>
#include <cstdio>
#include <optional>

namespace a3core
{
namespace
{
const char* const coreSender = "core";

std::string text (const juce::var& row, const char* property) { return row[property].toString().toStdString(); }

bool isDottedAddress (const std::string& group)
{
    const auto parts = juce::StringArray::fromTokens (juce::String (group), ".", "");
    if (parts.size() != 4)
        return false;
    for (const auto& part : parts)
        if (part.isEmpty() || ! part.containsOnly ("0123456789"))
            return false;
    return true;
}

// A row's group is an address as written or a hosts key (Truth::host throws for an unknown one).
std::string resolveGroup (const Truth& truth, const std::string& group)
{
    return isDottedAddress (group) ? group : truth.host (group);
}

std::string withHost (std::string session, const std::string& hostname)
{
    const std::string placeholder = "{host}";
    for (auto at = session.find (placeholder); at != std::string::npos; at = session.find (placeholder, at + hostname.size()))
        session.replace (at, placeholder.size(), hostname);
    return session;
}

void addZone (StreamSpec& spec, const std::string& zone, const a3::Layout& layout)
{
    for (const auto& channel : a3::zoneChannels (layout))
    {
        spec.channelNames.push_back (channel.name);
        spec.enginePorts.push_back (zone + "_" + channel.portSuffix);
    }
}

void addPair (StreamSpec& spec, const std::string& base)
{
    for (const auto& side : a3::pairChannels())
    {
        spec.channelNames.push_back (side.name);
        spec.enginePorts.push_back (base + "_" + side.portSuffix);
    }
}

void addFixed (StreamSpec& spec, int channels)
{
    for (int k = 1; k <= channels; ++k)
        spec.channelNames.push_back ("CH" + std::to_string (k));
}

void addChannels (StreamSpec& spec, const juce::var& row, const a3::SpatialConfig& spatial)
{
    const auto source = text (row, "source");
    if (source == "fixed")
        return addFixed (spec, static_cast<int> (row["channels"]));
    if (source == "zone:main")
        return addZone (spec, "main", spatial.main.layout);
    if (source == "zone:booth")
        return addZone (spec, "booth", spatial.booth.layout);
    if (source == "pair:rec")
        return addPair (spec, "rec");
    if (source == "pair:phones")
        return addPair (spec, "phones");
    throw TruthError { "aes67_streams: '" + spec.key + "' has an unknown source '" + source + "'" };
}

StreamSpec resolveRow (const juce::var& row, const Truth& truth, const a3::SpatialConfig& spatial, const std::string& hostname)
{
    StreamSpec spec;
    spec.key = text (row, "key");
    spec.session = withHost (text (row, "session"), hostname);
    spec.group = resolveGroup (truth, text (row, "group"));
    spec.port = static_cast<int> (row["port"]);
    spec.ptimeMs = static_cast<double> (row["ptime"]);
    addChannels (spec, row, spatial);
    return spec;
}

// One RTP packet a 1500-byte frame: L24 at 44.1 kHz, the 12-byte RTP header, 28 bytes of IP and UDP.
constexpr int packetLimitBytes = 1472;

int packetBytes (const StreamSpec& spec)
{
    const auto samples = static_cast<int> (std::lround (spec.ptimeMs * 44.1));
    return static_cast<int> (spec.channelNames.size()) * 3 * samples + 12;
}

std::optional<std::string> packetProblem (const StreamSpec& spec)
{
    const auto bytes = packetBytes (spec);
    if (bytes <= packetLimitBytes)
        return std::nullopt;
    char ptime[32];
    std::snprintf (ptime, sizeof (ptime), "%.6g", spec.ptimeMs);
    return "aes67_streams: '" + spec.key + "' refused: " + std::to_string (spec.channelNames.size()) + " channels at " + ptime
           + " ms are a " + std::to_string (bytes) + "-byte packet, above the " + std::to_string (packetLimitBytes) + "-byte limit";
}

void report (std::vector<std::string>* problems, const std::string& line)
{
    if (problems != nullptr)
        problems->push_back (line);
}

bool isNumber (const juce::var& value) { return value.isInt() || value.isInt64() || value.isDouble(); }

std::string refusedRow (const juce::var& row, const std::string& why) { return "aes67_streams: '" + text (row, "key") + "' refused: " + why; }

// Why a row cannot be sent as written (port, ptime, a fixed row's channels, a group), or nothing.
std::optional<std::string> rowProblem (const juce::var& row)
{
    const auto port = row["port"];
    if (! isNumber (port) || static_cast<int> (port) < 1 || static_cast<int> (port) > 65535)
        return refusedRow (row, "port '" + port.toString().toStdString() + "' is not 1-65535");
    if (! isNumber (row["ptime"]) || static_cast<double> (row["ptime"]) <= 0.0)
        return refusedRow (row, "ptime '" + row["ptime"].toString().toStdString() + "' is not above 0");
    if (text (row, "source") == "fixed" && (! isNumber (row["channels"]) || static_cast<int> (row["channels"]) <= 0))
        return refusedRow (row, "a fixed stream's channels '" + row["channels"].toString().toStdString() + "' are not above 0");
    if (text (row, "group").empty())
        return refusedRow (row, "no group");
    return std::nullopt;
}

bool isCoreRow (const juce::var& row) { return row["sender"].toString() == coreSender; }

//==============================================================================
// The deck rows: what every deck sends, received by Core.

const char* const deckSender = "deck";

bool isDeckRow (const juce::var& row) { return row["sender"].toString() == deckSender; }

// The channel names a deck's sender gives a row's stream (StemDeck's stemdeck-aes67-deck: MAIN1-16, AUX1-9, CUE1-9 and
// MASTER_L/R); the engine links its deck inputs to receive_<name>. Nothing for a row StemDeck sends no stream for.
std::optional<std::vector<std::string>> deckChannelNames (const std::string& key, int channels)
{
    const auto numbered = [channels] (const std::string& prefix) {
        std::vector<std::string> names;
        for (int k = 1; k <= channels; ++k)
            names.push_back (prefix + std::to_string (k));
        return names;
    };
    if (key == "deck-main")
        return numbered ("MAIN");
    if (key == "deck-aux")
        return numbered ("AUX");
    if (key == "deck-cue")
        return numbered ("CUE");
    if (key == "deck-stereo" && channels == 2)
        return std::vector<std::string> { "MASTER_L", "MASTER_R" };
    return std::nullopt;
}

std::string deckLetter (int deck) { return std::string (1, static_cast<char> ('A' + deck - 1)); }

std::string withDeck (std::string session, int deck)
{
    const std::string placeholder = "{deck}";
    if (const auto at = session.find (placeholder); at != std::string::npos)
        session.replace (at, placeholder.size(), deckLetter (deck));
    return session;
}

std::string addressPlus (const std::string& base, long long offset)
{
    unsigned a = 0, b = 0, c = 0, d = 0;
    std::sscanf (base.c_str(), "%u.%u.%u.%u", &a, &b, &c, &d);
    const auto value = static_cast<unsigned long long> ((a << 24) | (b << 16) | (c << 8) | d) + static_cast<unsigned long long> (offset);
    return std::to_string ((value >> 24) & 255) + "." + std::to_string ((value >> 16) & 255) + "." + std::to_string ((value >> 8) & 255)
           + "." + std::to_string (value & 255);
}

// Why a deck row cannot be received as written, or nothing.
std::optional<std::string> deckRowProblem (const juce::var& row)
{
    const auto port = row["port"];
    if (! isNumber (port) || static_cast<int> (port) < 1 || static_cast<int> (port) > 65535)
        return refusedRow (row, "port '" + port.toString().toStdString() + "' is not 1-65535");
    if (! isNumber (row["ptime"]) || static_cast<double> (row["ptime"]) <= 0.0)
        return refusedRow (row, "ptime '" + row["ptime"].toString().toStdString() + "' is not above 0");
    if (! isNumber (row["channels"]) || static_cast<int> (row["channels"]) <= 0)
        return refusedRow (row, "channels '" + row["channels"].toString().toStdString() + "' are not above 0");
    if (! deckChannelNames (text (row, "key"), static_cast<int> (row["channels"])))
        return refusedRow (row, "no deck sends a stream '" + text (row, "key") + "' of " + row["channels"].toString().toStdString() + " channels");
    if (! isDottedAddress (text (row, "group_base")) || ! isNumber (row["group_step"]))
        return refusedRow (row, "group_base '" + text (row, "group_base") + "' and group_step are no address and number");
    return std::nullopt;
}

StreamSpec resolveDeckRow (const juce::var& row, int deck)
{
    StreamSpec spec;
    spec.key = text (row, "key");
    spec.session = withDeck (text (row, "session"), deck);
    spec.group = addressPlus (text (row, "group_base"), static_cast<long long> (static_cast<int> (row["group_step"])) * (deck - 1));
    spec.port = static_cast<int> (row["port"]);
    spec.ptimeMs = static_cast<double> (row["ptime"]);
    spec.channelNames = *deckChannelNames (spec.key, static_cast<int> (row["channels"]));
    return spec;
}

bool needsNoLayout (const juce::var& row) { return ! row["source"].toString().startsWith ("zone:"); }

// The table's Core rows that `wanted` keeps, each resolved, checked and either kept or said.
template <typename Wanted>
std::vector<StreamSpec> resolveCoreRows (const Truth& truth, const a3::SpatialConfig& spatial, const std::string& hostname,
                                         std::vector<std::string>* problems, Wanted wanted)
{
    std::vector<StreamSpec> streams;
    const auto table = truth.streamTable();
    for (const auto& row : *table.getArray())
    {
        if (! isCoreRow (row) || ! wanted (row))
            continue;
        if (const auto invalid = rowProblem (row))
        {
            report (problems, *invalid);
            continue;
        }
        auto spec = resolveRow (row, truth, spatial, hostname);
        if (const auto tooBig = packetProblem (spec))
            report (problems, *tooBig);
        else
            streams.push_back (std::move (spec));
    }
    return streams;
}
}

std::vector<StreamSpec> resolveTxStreams (const Truth& truth, const a3::SpatialConfig& spatial, const std::string& hostname,
                                          std::vector<std::string>* problems)
{
    return resolveCoreRows (truth, spatial, hostname, problems, [] (const juce::var&) { return true; });
}

std::vector<StreamSpec> layoutFreeTxStreams (const Truth& truth, const std::string& hostname, std::vector<std::string>* problems)
{
    return resolveCoreRows (truth, a3::SpatialConfig {}, hostname, problems, needsNoLayout);
}

int deckCountOf (const Truth& truth)
{
    try
    {
        return truth.indexRange ("stemdeck.deck-hello", "deck").second;
    }
    catch (const TruthError&)
    {
        return 0;
    }
}

std::vector<StreamSpec> resolveRxDeckStreams (const Truth& truth, int decks, std::vector<std::string>* problems)
{
    // Checked once, not once per deck: a refused row is said one time.
    std::vector<juce::var> receivable;
    const auto table = truth.streamTable();
    for (const auto& row : *table.getArray())
    {
        if (! isDeckRow (row))
            continue;
        if (const auto invalid = deckRowProblem (row))
            report (problems, *invalid);
        else if (const auto tooBig = packetProblem (resolveDeckRow (row, 1)))
            report (problems, *tooBig);
        else
            receivable.push_back (row);
    }
    std::vector<StreamSpec> streams;
    for (int deck = 1; deck <= decks; ++deck)
        for (const auto& row : receivable)
            streams.push_back (resolveDeckRow (row, deck));
    return streams;
}

std::string streamsSignature (const std::vector<StreamSpec>& streams)
{
    std::string signature;
    for (const auto& spec : streams)
    {
        char ptime[32];
        std::snprintf (ptime, sizeof (ptime), "%.6g", spec.ptimeMs);
        signature += spec.session + '\t' + spec.group + '\t' + std::to_string (spec.port) + '\t' + ptime;
        for (const auto& name : spec.channelNames)
            signature += '\t' + name;
        signature += '\n';
    }
    return signature;
}

bool streamsChanged (const std::string& renderedSignature, const std::vector<StreamSpec>& streams)
{
    return renderedSignature != streamsSignature (streams);
}
}
