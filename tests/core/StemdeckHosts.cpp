// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Every StemDeck host that says hello is followed, each on its own (gap H, 2026-12-08).
#include <gtest/gtest.h>

#include "StemdeckHosts.h"

using namespace a3core;
using Strings = std::vector<std::string>;

namespace
{
bool onTheRig (const std::string& host) { return host.rfind ("127.", 0) == 0; }
}

TEST (StemdeckHosts, EveryFirstHelloIsNews)
{
    StemdeckHosts hosts (60);
    EXPECT_TRUE (hosts.hello ("192.168.8.30", 0.0));
    EXPECT_TRUE (hosts.hello ("192.168.8.20", 0.5));
    EXPECT_EQ (hosts.hosts(), (Strings { "192.168.8.30", "192.168.8.20" }));
    EXPECT_TRUE (hosts.follows ("192.168.8.20"));
}

TEST (StemdeckHosts, AHelloInTimeIsNotNews)
{
    StemdeckHosts hosts (60);
    hosts.hello ("192.168.8.30", 0.0);
    hosts.hello ("192.168.8.20", 0.0);
    EXPECT_FALSE (hosts.hello ("192.168.8.30", 30.0));
    EXPECT_FALSE (hosts.hello ("192.168.8.20", 30.0));
}

TEST (StemdeckHosts, EachHostFallsSilentOnItsOwn)
{
    StemdeckHosts hosts (60);
    hosts.hello ("192.168.8.30", 0.0);
    hosts.hello ("192.168.8.20", 0.0);
    hosts.hello ("192.168.8.20", 50.0);
    EXPECT_TRUE (hosts.silence (59.0).empty());
    EXPECT_EQ (hosts.silence (61.0), (Strings { "192.168.8.30" }));
    EXPECT_TRUE (hosts.silence (62.0).empty());   // said once
    EXPECT_EQ (hosts.hosts(), (Strings { "192.168.8.20" }));
    EXPECT_FALSE (hosts.follows ("192.168.8.30"));
    EXPECT_EQ (hosts.silence (111.0), (Strings { "192.168.8.20" }));
}

TEST (StemdeckHosts, AHelloAfterItsSilenceIsNewsAgain)
{
    StemdeckHosts hosts (60);
    hosts.hello ("192.168.8.30", 0.0);
    EXPECT_TRUE (hosts.hello ("192.168.8.30", 100.0));   // before the silence was noticed: news, and no silence
    EXPECT_TRUE (hosts.silence (100.0).empty());
    hosts.silence (200.0);
    EXPECT_TRUE (hosts.hello ("192.168.8.30", 201.0));
}

TEST (StemdeckHosts, TheLeadIsTheHostFollowedLongest)
{
    StemdeckHosts hosts (60);
    EXPECT_FALSE (hosts.lead().has_value());
    hosts.hello ("192.168.8.30", 0.0);
    hosts.hello ("192.168.8.20", 1.0);
    EXPECT_EQ (hosts.lead(), "192.168.8.30");
    hosts.hello ("192.168.8.20", 40.0);
    hosts.silence (61.0);
    EXPECT_EQ (hosts.lead(), "192.168.8.20");
}

TEST (StemdeckHosts, AHostOnAnotherMachineLeadsBeforeTheRigsOwn)
{
    StemdeckHosts hosts (60, onTheRig);
    hosts.hello ("127.0.0.2", 0.0);
    EXPECT_EQ (hosts.lead(), "127.0.0.2");
    hosts.hello ("192.168.8.30", 1.0);
    EXPECT_EQ (hosts.lead(), "192.168.8.30");
}

TEST (StemdeckHosts, ADroppedHostIsLetGoWithoutASilence)
{
    StemdeckHosts hosts (60);
    hosts.hello ("192.168.8.30", 0.0);
    hosts.hello ("192.168.8.20", 0.0);
    hosts.drop ("192.168.8.20");
    EXPECT_EQ (hosts.hosts(), (Strings { "192.168.8.30" }));
    EXPECT_EQ (hosts.silence (100.0), (Strings { "192.168.8.30" }));
    EXPECT_TRUE (hosts.hello ("192.168.8.20", 101.0));   // news when it is followed again
}
