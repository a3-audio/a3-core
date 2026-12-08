// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "StemdeckHosts.h"

#include <algorithm>

namespace a3core
{
StemdeckHosts::StemdeckHosts (double silence, std::function<bool (const std::string&)> isLocalHost)
    : silenceAfter (silence), isLocal (std::move (isLocalHost))
{
}

bool StemdeckHosts::hello (const std::string& host, double now)
{
    for (auto& [known, presence] : followed)
        if (known == host)
            return presence.heard (now);
    followed.emplace_back (host, Presence (silenceAfter));
    return followed.back().second.heard (now);
}

std::vector<std::string> StemdeckHosts::silence (double now)
{
    std::vector<std::string> gone;
    for (auto it = followed.begin(); it != followed.end();)
    {
        if (it->second.present (now))
        {
            ++it;
            continue;
        }
        gone.push_back (it->first);
        it = followed.erase (it);
    }
    return gone;
}

void StemdeckHosts::drop (const std::string& host)
{
    followed.erase (std::remove_if (followed.begin(), followed.end(), [&host] (const auto& entry) { return entry.first == host; }),
                    followed.end());
}

bool StemdeckHosts::follows (const std::string& host) const
{
    return std::any_of (followed.begin(), followed.end(), [&host] (const auto& entry) { return entry.first == host; });
}

std::vector<std::string> StemdeckHosts::hosts() const
{
    std::vector<std::string> names;
    for (const auto& entry : followed)
        names.push_back (entry.first);
    return names;
}

std::optional<std::string> StemdeckHosts::lead() const
{
    if (followed.empty())
        return std::nullopt;
    for (const auto& entry : followed)
        if (! isLocalHost (entry.first))
            return entry.first;
    return followed.front().first;
}
}
