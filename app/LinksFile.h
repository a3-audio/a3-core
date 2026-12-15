// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's links in one shipped file (usr/share/a3/a3-links.json): rules by role, so the wiring is written once
// and the user's engine.json only has to say which device channel and which deck source. Until the I/O page writes
// choices only, the engine links from the loaded engine.json (linkMapFor, ConnectionPlan.h); this file and its
// parity tests are the declared form of the same links, and `choicesOf` reads today's engine.json into choices.
//
// A rule has one end on the engine ("a3-engine:<pattern>") and one peer. Patterns:
//   {X}   a deck letter (A, B, ... AA)         {n}   a number
//   {LR}  L or R                               {ch}  a zone channel: sub, top_<n>
// The peer may use the same placeholders, or be a device channel the user chose:
//   device:capture[analog]                     device:playback[main|booth|phones|rec]
// "for" narrows a rule:
//   "deck source=aes67" / "deck source=stemdeck"   only for deck slots with that source
//   "aes67_streams sender=core"                    one link per channel of the Core's AES67 senders (the truth's
//                                                  aes67_streams): "a3-engine:{port}" -> "{session}:send_{channel}"
#pragma once
#include "Aes67Streams.h"
#include "EnginePorts.h"
#include "IoMap.h"
#include <juce_core/juce_core.h>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace a3app
{
inline const juce::File packageLinksFile { "/usr/share/a3/a3-links.json" };

struct LinkRule
{
    std::string from, to, forClause;
};

// nullopt + error naming the rule ("links[3]: ...").
std::optional<std::vector<LinkRule>> parseLinksFile (const juce::var& root, juce::String& error);
std::optional<std::vector<LinkRule>> loadLinksFile (const juce::File&, juce::String& error);

// What an engine.json chooses, read from its io map: device channels (1-based) per engine port, each deck slot's
// source ("aes67", "stemdeck") by letter, and every entry that is neither ("<port> -> <peer>", "<from> -> <to>").
struct LinkChoices
{
    std::map<std::string, std::vector<int>> capture, playback;
    std::map<std::string, std::string> deckSource;
    std::vector<std::string> unmatched;
};
LinkChoices choicesOf (const IoMap&);

// One link and the index of the rule that made it. `port`: the engine's own port (short name), `peer`: full name.
struct SourcedLink
{
    std::string port, peer;
    int rule = -1;
};

// The rules over the engine's ports, the choices and the Core's AES67 senders, in rule order.
std::vector<SourcedLink> expandLinks (const std::vector<LinkRule>&, const LinkChoices&, const PortNames&,
                                      const std::vector<a3core::StreamSpec>& senders);
}
