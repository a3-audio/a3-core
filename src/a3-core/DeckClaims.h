// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Who holds a deck letter (A-D, as set at the deck like on a CDJ): the first host to say hello for it.
// A holder silent for longer than releaseAfterSeconds may be replaced by the next host with that letter;
// the old holder is then refused like any other. Pure: the clock is passed in, the caller logs. Claims
// live in memory only -- after a restart of Core the first hello wins again.
#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace a3core
{
class DeckClaims
{
public:
    // "A longer time" in the maintainer's rule; half of StemDeck's minute of silence.
    static constexpr double releaseAfterSeconds = 30.0;

    // claimed: a new holder (the first, or one that took over); held: the holder again.
    enum class Verdict { claimed, held, refused };
    struct Refusal { int deck; std::string host, holder; };
    struct Claim { std::string host; double lastHeard; };

    Verdict hello (int deck, const std::string& host, double now);
    // nullopt: nobody holds the letter, or its holder has been silent past releaseAfterSeconds.
    std::optional<std::string> holder (int deck, double now) const;
    // The last holder and when it was heard, silent or not: what a takeover replaced.
    std::optional<Claim> lastClaim (int deck) const;
    // Each (deck, host) refusal once, until that host holds the letter.
    std::vector<Refusal> takeRefusals();
    // The hosts refused for a letter since they last held it, in the order they were refused.
    std::vector<std::string> refusedHosts (int deck) const;
    // True when `host` was refused for a letter and holds none: a deck host Core does not follow.
    bool onlyRefused (const std::string& host, double now) const;

private:
    bool silent (const Claim& claim, double now) const { return now - claim.lastHeard > releaseAfterSeconds; }
    void refuse (int deck, const std::string& host, const std::string& holder);

    std::map<int, Claim> claims;
    std::map<int, std::vector<std::string>> refused;
    std::vector<Refusal> news;
};
}
