// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LinksFile.h"
#include <algorithm>
#include <cstring>
#include <regex>

namespace a3app
{
namespace
{
constexpr const char* enginePrefix = "a3-engine:";
constexpr const char* captureDevice = "device:capture[";
constexpr const char* playbackDevice = "device:playback[";
constexpr const char* aes67Source = "deck source=aes67";
constexpr const char* stemdeckSource = "deck source=stemdeck";
constexpr const char* coreSenders = "aes67_streams sender=core";

bool startsWith (const std::string& text, const std::string& prefix) { return text.rfind (prefix, 0) == 0; }

std::string afterPrefix (const std::string& text, const std::string& prefix) { return text.substr (prefix.size()); }

// "device:playback[main]" -> "main"; "" when `end` is no device end of that kind.
std::string deviceRole (const std::string& end, const std::string& kind)
{
    if (! startsWith (end, kind) || end.back() != ']')
        return {};
    return end.substr (kind.size(), end.size() - kind.size() - 1);
}

bool isDeviceEnd (const std::string& end) { return startsWith (end, captureDevice) || startsWith (end, playbackDevice); }

juce::String checkRule (const LinkRule& rule)
{
    if (rule.from.empty() || rule.to.empty())
        return "needs \"from\" and \"to\"";
    const bool engineFrom = startsWith (rule.from, enginePrefix), engineTo = startsWith (rule.to, enginePrefix);
    if (engineFrom == engineTo)
        return "needs exactly one end on a3-engine";
    const auto& peer = engineFrom ? rule.to : rule.from;
    if (isDeviceEnd (peer))
    {
        const auto role = deviceRole (peer, engineFrom ? playbackDevice : captureDevice);
        const bool known = engineFrom ? (role == "main" || role == "booth" || role == "phones" || role == "rec") : role == "analog";
        if (! known)
            return "no device role '" + juce::String (peer) + "'";
    }
    if (! rule.forClause.empty() && rule.forClause != aes67Source && rule.forClause != stemdeckSource && rule.forClause != coreSenders)
        return "unknown \"for\" '" + juce::String (rule.forClause) + "'";
    return {};
}

// The placeholders a pattern may hold, and what each matches.
struct Placeholder { const char* name; const char* matches; };
constexpr Placeholder placeholders[] = { { "{X}", "([A-Z]+)" }, { "{n}", "([0-9]+)" }, { "{LR}", "(L|R)" }, { "{ch}", "(sub|top_[0-9]+)" } };

struct Pattern
{
    std::regex regex;
    std::vector<std::string> names;   // the placeholders in the order of their groups
};

Pattern compile (const std::string& pattern)
{
    Pattern compiled;
    std::string regex;
    for (std::size_t i = 0; i < pattern.size();)
    {
        bool placed = false;
        for (const auto& p : placeholders)
            if (pattern.compare (i, std::strlen (p.name), p.name) == 0)
            {
                regex += p.matches;
                compiled.names.emplace_back (p.name);
                i += std::strlen (p.name);
                placed = true;
                break;
            }
        if (placed)
            continue;
        const char c = pattern[i++];
        if (std::strchr (".^$|()[]{}*+?\\", c) != nullptr)
            regex += '\\';
        regex += c;
    }
    compiled.regex = std::regex (regex);
    return compiled;
}

std::string substituted (std::string text, const std::map<std::string, std::string>& values)
{
    for (const auto& [name, value] : values)
        for (auto at = text.find (name); at != std::string::npos; at = text.find (name, at + value.size()))
            text.replace (at, name.size(), value);
    return text;
}

// "deckB_aux_3" -> "B"; "" for a port of no deck slot.
std::string deckLetterOf (const std::string& port)
{
    static const std::regex deckPort ("deck([A-Z]+)_.*");
    std::smatch match;
    return std::regex_match (port, match, deckPort) ? match[1].str() : std::string();
}

std::optional<int> deviceChannel (const std::string& peer, const std::string& prefix)
{
    if (! startsWith (peer, prefix))
        return std::nullopt;
    const auto number = afterPrefix (peer, prefix);
    if (number.empty() || number.find_first_not_of ("0123456789") != std::string::npos)
        return std::nullopt;
    return std::stoi (number);
}

void addSenderLinks (std::vector<SourcedLink>& links, int rule, const std::vector<a3core::StreamSpec>& senders)
{
    for (const auto& spec : senders)
    {
        const auto channels = std::min (spec.enginePorts.size(), spec.channelNames.size());
        for (std::size_t k = 0; k < channels; ++k)
            links.push_back ({ spec.enginePorts[k], spec.session + ":send_" + spec.channelNames[k], rule });
    }
}

// The peers of one engine port under a rule whose engine side matched with `values`.
std::vector<std::string> peersFor (const std::string& peerPattern, const std::string& port, bool engineIsSource,
                                   const std::map<std::string, std::string>& values, const LinkChoices& choices)
{
    if (isDeviceEnd (peerPattern))
    {
        const auto& chosen = engineIsSource ? choices.playback : choices.capture;
        const auto found = chosen.find (port);
        if (found == chosen.end())
            return {};
        std::vector<std::string> peers;
        for (const int channel : found->second)
            peers.push_back ((engineIsSource ? "system:playback_" : "system:capture_") + std::to_string (channel));
        return peers;
    }
    return { substituted (peerPattern, values) };
}

bool deckSourceAllows (const LinkRule& rule, const std::string& port, const LinkChoices& choices)
{
    if (rule.forClause != aes67Source && rule.forClause != stemdeckSource)
        return true;
    const auto found = choices.deckSource.find (deckLetterOf (port));
    const std::string wanted = rule.forClause == aes67Source ? "aes67" : "stemdeck";
    return found != choices.deckSource.end() && found->second == wanted;
}

void addPortLinks (std::vector<SourcedLink>& links, const LinkRule& rule, int index, const LinkChoices& choices, const PortNames& ports)
{
    const bool engineIsSource = startsWith (rule.from, enginePrefix);
    const auto enginePattern = compile (afterPrefix (engineIsSource ? rule.from : rule.to, enginePrefix));
    const auto& peerPattern = engineIsSource ? rule.to : rule.from;
    for (const auto& port : engineIsSource ? ports.outputs : ports.inputs)
    {
        std::smatch match;
        if (! std::regex_match (port, match, enginePattern.regex) || ! deckSourceAllows (rule, port, choices))
            continue;
        std::map<std::string, std::string> values;
        for (std::size_t g = 0; g < enginePattern.names.size(); ++g)
            values[enginePattern.names[g]] = match[g + 1].str();
        for (const auto& peer : peersFor (peerPattern, port, engineIsSource, values, choices))
            links.push_back ({ port, peer, index });
    }
}
}

std::optional<std::vector<LinkRule>> parseLinksFile (const juce::var& root, juce::String& error)
{
    const auto* list = root["links"].getArray();
    if (list == nullptr)
    {
        error = "needs a list \"links\"";
        return std::nullopt;
    }
    std::vector<LinkRule> rules;
    for (int i = 0; i < list->size(); ++i)
    {
        const auto& entry = list->getReference (i);
        LinkRule rule { entry["from"].toString().toStdString(), entry["to"].toString().toStdString(), entry["for"].toString().toStdString() };
        if (const auto problem = checkRule (rule); problem.isNotEmpty())
        {
            error = "links[" + juce::String (i) + "]: " + problem;
            return std::nullopt;
        }
        rules.push_back (std::move (rule));
    }
    error = {};
    return rules;
}

std::optional<std::vector<LinkRule>> loadLinksFile (const juce::File& file, juce::String& error)
{
    juce::var root;
    if (const auto parsed = juce::JSON::parse (file.loadFileAsString(), root); parsed.failed())
    {
        error = file.getFullPathName() + ": " + parsed.getErrorMessage();
        return std::nullopt;
    }
    return parseLinksFile (root, error);
}

LinkChoices choicesOf (const IoMap& io)
{
    LinkChoices choices;
    for (const auto& [port, peers] : io.jack)
        for (const auto& peer : peers)
        {
            const auto letter = deckLetterOf (port);
            if (const auto capture = deviceChannel (peer, "system:capture_"); capture && isEngineInputPort (port))
                choices.capture[port].push_back (*capture);
            else if (const auto playback = deviceChannel (peer, "system:playback_"); playback && ! isEngineInputPort (port))
                choices.playback[port].push_back (*playback);
            else if (! letter.empty() && startsWith (peer, "AES67 deck " + letter + " "))
                choices.deckSource[letter] = "aes67";
            else if (! letter.empty() && startsWith (peer, "StemDeck-" + letter + ":"))
                choices.deckSource[letter] = "stemdeck";
            else
                choices.unmatched.push_back (port + " -> " + peer);
        }
    for (const auto& [from, to] : io.directLinks)
        choices.unmatched.push_back (from + " -> " + to);
    return choices;
}

std::vector<SourcedLink> expandLinks (const std::vector<LinkRule>& rules, const LinkChoices& choices, const PortNames& ports,
                                      const std::vector<a3core::StreamSpec>& senders)
{
    std::vector<SourcedLink> links;
    for (std::size_t i = 0; i < rules.size(); ++i)
    {
        if (rules[i].forClause == coreSenders)
            addSenderLinks (links, (int) i, senders);
        else
            addPortLinks (links, rules[i], (int) i, choices, ports);
    }
    return links;
}
}
