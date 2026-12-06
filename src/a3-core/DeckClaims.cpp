// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckClaims.h"

#include <algorithm>

namespace a3core
{
DeckClaims::Verdict DeckClaims::hello (int deck, const std::string& host, double now)
{
    const auto known = claims.find (deck);
    if (known != claims.end() && known->second.host == host)
    {
        known->second.lastHeard = now;
        return Verdict::held;
    }
    if (known != claims.end() && ! silent (known->second, now))
    {
        refuse (deck, host, known->second.host);
        return Verdict::refused;
    }
    claims.insert_or_assign (deck, Claim { host, now });
    auto& list = refused[deck];
    list.erase (std::remove (list.begin(), list.end(), host), list.end());
    return Verdict::claimed;
}

void DeckClaims::refuse (int deck, const std::string& host, const std::string& holder)
{
    auto& list = refused[deck];
    if (std::find (list.begin(), list.end(), host) != list.end())
        return;
    list.push_back (host);
    news.push_back ({ deck, host, holder });
}

std::optional<std::string> DeckClaims::holder (int deck, double now) const
{
    const auto known = claims.find (deck);
    if (known == claims.end() || silent (known->second, now))
        return std::nullopt;
    return known->second.host;
}

std::optional<DeckClaims::Claim> DeckClaims::lastClaim (int deck) const
{
    const auto known = claims.find (deck);
    if (known == claims.end())
        return std::nullopt;
    return known->second;
}

std::vector<DeckClaims::Refusal> DeckClaims::takeRefusals()
{
    return std::exchange (news, {});
}

std::vector<std::string> DeckClaims::refusedHosts (int deck) const
{
    const auto list = refused.find (deck);
    return list != refused.end() ? list->second : std::vector<std::string> {};
}
}
