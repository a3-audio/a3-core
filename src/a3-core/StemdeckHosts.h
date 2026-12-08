// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Every StemDeck host Core follows (gap H, 2026-12-08): each deck host (one deck letter each) and the
// two-deck app alike. Each host is watched on its own; a minute without its hello and it is let go,
// said once. The lead -- where a pro-DJ app's pointer goes and the place it is told StemDeck runs -- is
// the host followed longest, one on another machine before the rig's own. Pure: the clock is passed in.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Presence.h"

namespace a3core
{
class StemdeckHosts
{
public:
    explicit StemdeckHosts (double silence, std::function<bool (const std::string&)> isLocal = {});

    // True when the host is news (its first hello, or the first after its silence): ask it for everything.
    bool hello (const std::string& host, double now);
    // The hosts that fell silent since the last call, each once, in the order they were followed; they are let go.
    std::vector<std::string> silence (double now);
    // Let a host go without a silence (a deck host refused for its letter).
    void drop (const std::string& host);

    bool follows (const std::string& host) const;
    // The hosts followed, in the order they were followed.
    std::vector<std::string> hosts() const;
    std::optional<std::string> lead() const;

private:
    bool isLocalHost (const std::string& host) const { return isLocal && isLocal (host); }

    double silenceAfter;
    std::function<bool (const std::string&)> isLocal;
    std::vector<std::pair<std::string, Presence>> followed;
};
}
