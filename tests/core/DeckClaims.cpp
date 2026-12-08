// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The deck letter rule: the first host to say hello for a letter holds it; a holder silent for longer
// than releaseAfterSeconds may be replaced by the next host with that letter.
#include <gtest/gtest.h>

#include "DeckClaims.h"

using namespace a3core;

namespace
{
const std::string nuc2 = "192.168.8.20";
const std::string motion = "192.168.8.30";
}

TEST (DeckClaims, FirstHostToSayHelloHoldsTheLetter)
{
    DeckClaims claims;
    EXPECT_EQ (claims.hello (3, nuc2, 0.0), DeckClaims::Verdict::claimed);
    EXPECT_EQ (claims.holder (3, 0.0), nuc2);
}

TEST (DeckClaims, ASecondHostForTheSameLetterIsRefused)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 0.0);
    EXPECT_EQ (claims.hello (3, motion, 1.0), DeckClaims::Verdict::refused);
    EXPECT_EQ (claims.holder (3, 1.0), nuc2);
}

TEST (DeckClaims, LettersAreIndependent)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 0.0);
    EXPECT_EQ (claims.hello (2, motion, 0.0), DeckClaims::Verdict::claimed);
    EXPECT_EQ (claims.holder (2, 0.0), motion);
    EXPECT_EQ (claims.holder (3, 0.0), nuc2);
}

TEST (DeckClaims, TheHolderStaysHolderWhileItSaysHello)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 0.0);
    for (double t = 20.0; t <= 200.0; t += 20.0)
        EXPECT_EQ (claims.hello (3, nuc2, t), DeckClaims::Verdict::held);
    EXPECT_EQ (claims.hello (3, motion, 210.0), DeckClaims::Verdict::refused);
    EXPECT_EQ (claims.holder (3, 210.0), nuc2);
}

TEST (DeckClaims, ASilentHolderIsReplacedAfterReleaseAfterSeconds)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 100.0);
    EXPECT_EQ (claims.hello (3, motion, 129.9), DeckClaims::Verdict::refused);
    EXPECT_EQ (claims.hello (3, motion, 130.1), DeckClaims::Verdict::claimed);
    EXPECT_EQ (claims.holder (3, 130.1), motion);
}

TEST (DeckClaims, TheOldHolderIsRefusedAfterTakeover)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 0.0);
    claims.hello (3, motion, 31.0);
    EXPECT_EQ (claims.hello (3, nuc2, 32.0), DeckClaims::Verdict::refused);
    EXPECT_EQ (claims.holder (3, 32.0), motion);
}

TEST (DeckClaims, ARefusalIsReportedOncePerHostAndLetter)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 0.0);
    claims.hello (3, motion, 1.0);
    claims.hello (3, motion, 2.0);
    const auto first = claims.takeRefusals();
    ASSERT_EQ (first.size(), 1u);
    EXPECT_EQ (first[0].deck, 3);
    EXPECT_EQ (first[0].host, motion);
    EXPECT_EQ (first[0].holder, nuc2);
    claims.hello (3, motion, 3.0);
    EXPECT_TRUE (claims.takeRefusals().empty());

    // Once it has held the letter, a later refusal is news again.
    claims.hello (3, motion, 40.0);
    claims.hello (3, nuc2, 41.0);
    claims.hello (3, nuc2, 80.0);
    claims.hello (3, motion, 81.0);
    const auto again = claims.takeRefusals();
    ASSERT_EQ (again.size(), 2u);
    EXPECT_EQ (again[0].host, nuc2);
    EXPECT_EQ (again[1].host, motion);
}

TEST (DeckClaims, HolderIsNoneAfterSilence)
{
    DeckClaims claims;
    EXPECT_FALSE (claims.holder (3, 0.0).has_value());
    claims.hello (3, nuc2, 0.0);
    EXPECT_TRUE (claims.holder (3, 30.0).has_value());
    EXPECT_FALSE (claims.holder (3, 30.1).has_value());
}

TEST (DeckClaims, TheRefusedHostsOfALetterAreListedUntilOneHoldsIt)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 0.0);
    claims.hello (3, motion, 1.0);
    claims.takeRefusals();   // taking the news does not forget who was refused
    EXPECT_EQ (claims.refusedHosts (3), (std::vector<std::string> { motion }));
    EXPECT_TRUE (claims.refusedHosts (2).empty());
    claims.hello (3, motion, 40.0);   // nuc2 silent: motion takes over
    EXPECT_TRUE (claims.refusedHosts (3).empty());
}

TEST (DeckClaims, TheLastClaimIsKeptThroughSilenceForTheTakeoverLine)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 10.0);
    const auto last = claims.lastClaim (3);
    ASSERT_TRUE (last.has_value());
    EXPECT_EQ (last->host, nuc2);
    EXPECT_DOUBLE_EQ (last->lastHeard, 10.0);
    EXPECT_FALSE (claims.lastClaim (2).has_value());
}

TEST (DeckClaims, AHostRefusedForALetterAndHoldingNoneIsOnlyRefused)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 0.0);
    claims.hello (3, motion, 1.0);
    EXPECT_TRUE (claims.onlyRefused (motion, 1.0));
    EXPECT_FALSE (claims.onlyRefused (nuc2, 1.0));
    EXPECT_FALSE (claims.onlyRefused ("192.168.8.40", 1.0));   // never heard
}

TEST (DeckClaims, AHostHoldingAnotherLetterIsNotOnlyRefused)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 0.0);
    claims.hello (2, motion, 0.0);
    claims.hello (3, motion, 1.0);
    EXPECT_FALSE (claims.onlyRefused (motion, 1.0));
}

TEST (DeckClaims, AHostThatTookTheLetterOverIsNoLongerOnlyRefused)
{
    DeckClaims claims;
    claims.hello (3, nuc2, 0.0);
    claims.hello (3, motion, 1.0);
    claims.hello (3, motion, 31.0);
    EXPECT_FALSE (claims.onlyRefused (motion, 31.0));
    EXPECT_FALSE (claims.onlyRefused (nuc2, 31.0));   // silent, not refused yet
    claims.hello (3, nuc2, 32.0);
    EXPECT_TRUE (claims.onlyRefused (nuc2, 32.0));
}
