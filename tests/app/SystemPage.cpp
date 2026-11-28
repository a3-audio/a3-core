// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The SYSTEM page (2026-10-30: the Canvas's content in the Engine window): the project, the A³ System card from the
// umbrella checkout, the rig's rows from systemd and Core's /api/rig, and the plans that start and stop them. No test
// runs systemctl or git: a fake runner answers. Addresses come from the package's truth, never from here.
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <mutex>
#include "CommandRunner.h"
#include "CoreWindowRig.h"
#include "PageSnapshot.h"
#include "RigModel.h"
#include "RigPlan.h"
#include "SystemAbout.h"
#include "SystemCheckout.h"
#include "SystemPage.h"
#include "SystemProbe.h"

namespace
{
using a3app::Command;
namespace rig = a3app::rig;
namespace checkout = a3app::checkout;
namespace about = a3app::about;

juce::String joined (const Command& argv)
{
    juce::StringArray words;
    for (const auto& word : argv)
        words.add (word);
    return words.joinIntoString (" ");
}

// Answers commands by their whole line (a missing one: exit 1, nothing printed); keeps what ran.
struct ScriptedRunner final : a3app::CommandRunner
{
    std::map<juce::String, Result> answers;
    std::vector<juce::String> ran;
    std::mutex lock;
    Result run (const Command& argv) override
    {
        const std::lock_guard<std::mutex> guard (lock);
        ran.push_back (joined (argv));
        const auto found = answers.find (joined (argv));
        return found != answers.end() ? found->second : Result { 1, {} };
    }
    bool start (const Command&) override { return false; }
    std::optional<int> finished() override { return std::nullopt; }
};

// The folders a commit tracks (what `git ls-tree <commit> <folder>` answers for a directory): parts count only from these.
void tracked (ScriptedRunner& runner, const juce::File& dir, const juce::String& commit, std::initializer_list<const char*> folders)
{
    for (const auto* folder : folders)
        runner.answers["git -C " + dir.getFullPathName() + " ls-tree " + commit + " " + folder] = { 0, std::string ("040000 tree t1\t") + folder + "\n" };
}

// The package's truth: it names every machine of the rig (the test copy names only Core's).
const a3core::Truth& packageTruth()
{
    static const auto truth = [] {
        auto loaded = a3core::Truth::load (juce::File (A3_APP_SOURCE_DIR).getSiblingFile ("platform-config/debian-x86_64/a3-core/usr/share/a3/a3-osc.json"),
                                           std::nullopt);
        if (auto* problem = std::get_if<a3core::TruthError> (&loaded))
            throw std::runtime_error ("the package's truth: " + problem->what);
        return std::get<a3core::Truth> (std::move (loaded));
    }();
    return truth;
}

juce::String host (const char* name) { return juce::String (packageTruth().host (name)); }

rig::Network network() { return rig::truthNetwork (packageTruth().data()); }

// The rig of 2026-10-30 as the truth names it: this machine is the core (control and audio address).
rig::Network coreMachine()
{
    auto made = network();
    made.own = { host ("core"), host ("core-audio") };
    return made;
}

juce::String unitBlock (const juce::String& unit, const juce::String& active, const juce::String& load = "loaded")
{
    return "Id=" + unit + "\nLoadState=" + load + "\nActiveState=" + active + "\nSubState=x\nResult=success\n\n";
}

// /api/rig as Core says it: deck B on its own machine, the desk and Motion on Motion's, their reports where given.
juce::String rigBody (bool withReports)
{
    auto* deckA = new juce::DynamicObject();
    deckA->setProperty ("deck", 1); deckA->setProperty ("present", true); deckA->setProperty ("host", host ("deckhost-a"));
    auto* deckB = new juce::DynamicObject();
    deckB->setProperty ("deck", 2); deckB->setProperty ("present", true); deckB->setProperty ("host", host ("deckhost-b"));
    auto* desk = new juce::DynamicObject();
    desk->setProperty ("kind", "desk"); desk->setProperty ("host", host ("motion"));
    auto* motion = new juce::DynamicObject();
    motion->setProperty ("followed", host ("motion"));
    const auto device = [] (const juce::String& name, double age) {
        auto* row = new juce::DynamicObject();
        row->setProperty ("device", name); row->setProperty ("age", age);
        return juce::var (row);
    };
    const auto report = [] (const juce::String& name, const juce::String& from, const char* version, const char* firmware, const juce::String& audio) {
        auto* row = new juce::DynamicObject();
        row->setProperty ("device", name); row->setProperty ("host", from); row->setProperty ("version", version);
        row->setProperty ("firmware", firmware); row->setProperty ("audio", audio); row->setProperty ("age", 1.0);
        return juce::var (row);
    };
    auto* body = new juce::DynamicObject();
    body->setProperty ("decks", juce::Array<juce::var> { juce::var (deckA), juce::var (deckB) });
    body->setProperty ("desks", juce::Array<juce::var> { juce::var (desk) });
    body->setProperty ("motion", juce::var (motion));
    body->setProperty ("devices", juce::Array<juce::var> { device ("desk@" + host ("motion"), 3.0), device ("motion", 2.0), device ("mixer", 120.0) });
    juce::Array<juce::var> versions;
    if (withReports)
    {
        versions.add (report ("stemdeck", host ("deckhost-b"), "03.0+281", "", host ("deckhost-b-audio")));
        versions.add (report ("motion", host ("motion"), "03.0+855", "v03.0+80", ""));
        versions.add (report ("mixer", host ("mixer"), "03.0+40", "v03.0+12", ""));
        versions.add (report ("desk@" + host ("motion"), host ("motion"), "03.0+90", "", ""));
    }
    body->setProperty ("versions", versions);
    return juce::JSON::toString (juce::var (body));
}

const juce::String statusBody = R"({"audio_engine":"engine","reason":"","version":"03.0+857"})";

rig::Facts coreFacts (bool withReports)
{
    rig::Facts facts;
    facts.network = coreMachine();
    facts.core = rig::parseCore (rigBody (withReports), statusBody);
    juce::String units;
    for (const auto* unit : { "a3-engine.service", "a3-core.service", "stemdeck@A.service", "beat-analyzer.service" })
        units << unitBlock (unit, "active");
    units << unitBlock ("stemdeck@D.service", "inactive") << unitBlock ("a3-motion.service", "inactive", "not-found");
    facts.units = rig::parseSystemctlShow (units);
    facts.deskInstalled = false;
    return facts;
}

const rig::Program& programNamed (const std::vector<rig::Program>& list, const juce::String& label)
{
    for (const auto& program : list)
        if (program.label == label)
            return program;
    throw std::runtime_error (("no program " + label).toStdString());
}
}

TEST (SystemAbout, TheProjectAsTheCanvasSaidIt)
{
    EXPECT_EQ (about::tagline(), "Spatial DJ setup");
    EXPECT_EQ (about::copyrightLine(), juce::String::fromUTF8 ("© 2020–2026 Raphael Eismann and contributors"));
    EXPECT_EQ (about::contactAddress(), "p5hcu1@systemli.org");
    const auto links = about::links();
    ASSERT_GE (links.size(), 3u);
    EXPECT_EQ (links[0].label, "Documentation");
    EXPECT_EQ (links[1].label, "Website");
    EXPECT_EQ (links[2].label, "Source");
    EXPECT_TRUE (links[2].url.endsWith ("a3-audio/a3-system"));
    EXPECT_TRUE (about::licenceLine().contains ("GPL-3.0-or-later"));
}

TEST (SystemAbout, SupportIsOneFixedLinkTheSameForEveryone)
{
    EXPECT_EQ (about::supportUrl(), "https://www.paypal.com/paypalme/RaphaelEismann");
    const auto links = about::links();
    ASSERT_EQ (links.size(), 4u);
    EXPECT_EQ (links[3].label, juce::String::fromUTF8 ("Support A³"));
    EXPECT_EQ (links[3].url, about::supportUrl());
}

// What is third-party is decided by origin (maintainer, 2026-10-31): a submodule published under a3-audio is ours, in
// whatever folder it sits (a3-stemdeck's third_party/a3-core); one published elsewhere is not.
TEST (CheckoutThirdParty, OriginDecidesNotTheFolder)
{
    EXPECT_TRUE (checkout::isOurs ("https://github.com/a3-audio/a3-core"));
    EXPECT_TRUE (checkout::isOurs ("git@github.com:a3-audio/a3-core.git"));
    EXPECT_TRUE (checkout::isOurs ("../a3-beat-analyzer.git")) << "a relative url not resolved is a sibling of ours";
    EXPECT_TRUE (checkout::isOurs ("")) << "no url known: not called foreign";
    EXPECT_FALSE (checkout::isOurs ("https://git.iem.at/audioplugins/IEMPluginSuite"));
    EXPECT_FALSE (checkout::isOurs ("https://github.com/adamstark/BTrack"));
    EXPECT_FALSE (checkout::isOurs ("https://github.com/a3-audio-fork/a3-core")) << "the organisation, not a prefix of it";
    const auto links = checkout::parseGitlinks ("160000 commit aaa\tthird_party/a3-core\n160000 commit bbb\tthird_party/IEMPluginSuite\n");
    ASSERT_EQ (links.size(), 2u) << "no folder is dropped: the url decides";
}

// A third party's licence as its author sets it, shortened as our licence column: "-or-later"/"-only" and the
// "LicenseRef-" namespace dropped, everything else as recorded, an expression kept whole.
TEST (CheckoutThirdParty, TheLicenceIsTheAuthorsShort)
{
    EXPECT_EQ (checkout::thirdPartyLicence ("GPL-3.0-or-later"), "GPL-3.0");
    EXPECT_EQ (checkout::thirdPartyLicence ("MIT"), "MIT");
    EXPECT_EQ (checkout::thirdPartyLicence ("BSD-3-Clause"), "BSD-3-Clause");
    EXPECT_EQ (checkout::thirdPartyLicence ("Apache-2.0"), "Apache-2.0");
    EXPECT_EQ (checkout::thirdPartyLicence ("LicenseRef-SnapMagic"), "SnapMagic");
    EXPECT_EQ (checkout::thirdPartyLicence ("AGPL-3.0-only OR LicenseRef-JUCE-9"), "AGPL-3.0 OR JUCE-9");
    EXPECT_EQ (checkout::thirdPartyLicence ("GPL-3.0-or-later AND CC-BY-3.0"), "GPL-3.0 AND CC-BY-3.0");
}

// The REUSE data of a repository names what it holds from others: every stanza with a copyright holder who is not ours
// ("Raphael Eismann and contributors", Patric Schmitz as co-holder), named by X-A3-Name, its licence the X-A3-License
// part where the stanza mixes ours and theirs; a stanza of trivial files (CC0-1.0) is no entry. The header's X-A3-Uses
// names what is built on without a file in the repository (JUCE).
TEST (CheckoutThirdParty, ForeignReuseStanzasAreEntriesAndOursAreNot)
{
    const auto repo = juce::File::createTempFile ("a3-third-party");
    repo.getChildFile (".reuse").createDirectory();
    repo.getChildFile (".reuse/dep5").replaceWithText (
        "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/\n"
        "Upstream-Name: A3 Audio\n"
        "X-A3-Uses: JUCE; AGPL-3.0-only OR LicenseRef-JUCE-9; https://juce.com\n"
        "\n"
        "Files: src/*\nCopyright: 2023-2026 Raphael Eismann and contributors\nLicense: GPL-3.0-or-later\n\n"
        "Files: firmware/*\nCopyright: 2024 Patric Schmitz, Raphael Eismann\nLicense: GPL-3.0-or-later\n\n"
        "Files: src/a3-engine/PurestGain.*\nCopyright: 2018 Chris Johnson\n 2023-2026 Raphael Eismann\n"
        "License: GPL-3.0-or-later AND MIT\nX-A3-Name: Airwindows\nX-A3-License: MIT\nX-A3-Url: https://github.com/airwindows/airwindows\n\n"
        "Files: tests/reference/airwindows/*\nCopyright: 2018 Chris Johnson\nLicense: MIT\nX-A3-Name: Airwindows\nX-A3-Version: 2026-10\n\n"
        "Files: firmware/boards/*\nCopyright: 2014-present PlatformIO <contact@platformio.org>\n           2026 Raphael Eismann\n"
        "License: Apache-2.0\nComment: Board definition adapted from PlatformIO's platform-espressif32.\n\n"
        "Files: hardware/*.kicad_sym\nCopyright: SnapMagic Search, Inc.\nLicense: LicenseRef-SnapMagic\nComment: Third-party symbol, footprint and 3D model.\n\n"
        "Files: build/*.cmake\nCopyright: 2000-2020 Kitware, Inc. and Contributors\nLicense: CC0-1.0\nX-A3-Name: trivial\n");
    juce::StringArray entries;
    for (const auto& entry : checkout::thirdPartyOf (repo))
        entries.add (entry.name + "|" + entry.version + "|" + entry.licence + "|" + entry.url);
    EXPECT_EQ (entries.joinIntoString ("\n"),
               juce::String ("Airwindows||MIT|https://github.com/airwindows/airwindows\n"
                             "Airwindows|2026-10|MIT|\n"   // no version git can read: the stanza's own
                             "JUCE||AGPL-3.0 OR JUCE-9|https://juce.com"));
    EXPECT_TRUE (checkout::thirdPartyOf (repo.getChildFile ("not-here")).empty());
    repo.deleteRecursively();
}

// The tree's last node, "third-party": everything we use from others, each once -- the foreign stanzas of every
// checked-out repository's REUSE data and every submodule published outside a3-audio (its describe, or its short
// commit when not checked out). Our own a3-core under a3-stemdeck's third_party/ is ours, so not third-party -- and as
// the system already lists a3-core, it is not shown a second time (maintainer, 2026-10-31).
TEST (SystemCheckout, ThirdPartyIsOneNodeAtTheEndEachEntryOnce)
{
    const auto repo = juce::File::createTempFile ("a3-third-party-tree");
    const auto touch = [&repo] (const juce::String& path, const juce::String& content = {}) {
        const auto file = repo.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (content);
    };
    touch ("a3-core/.reuse/dep5",
           "Format: x\nX-A3-Uses: JUCE; AGPL-3.0-only OR LicenseRef-JUCE-9; https://juce.com\n\n"
           "Files: src/*\nCopyright: 2023 Raphael Eismann and contributors\nLicense: GPL-3.0-or-later\n\n"
           "Files: tests/reference/airwindows/*\nCopyright: 2018 Chris Johnson\nLicense: MIT\nX-A3-Name: Airwindows\n\n"
           "Files: third_party/IEMPluginSuite/*\nCopyright: 2017-2026 Institute of Electronic Music and Acoustics (IEM), Graz\n"
           "License: GPL-3.0-or-later\nX-A3-Name: IEMPluginSuite\n");
    touch ("a3-core/a3-beat-analyzer/.reuse/dep5",
           "Format: x\n\nFiles: *\nCopyright: 2026 Raphael Eismann\nLicense: GPL-3.0-or-later\n\n"
           "Files: external/BTrack/*\nCopyright: 2008-2014 Queen Mary University of London\nLicense: GPL-3.0-or-later\nX-A3-Name: BTrack\n\n"
           "Files: external/BTrack/libs/kiss_fft130/*\nCopyright: 2003-2010 Mark Borgerding\nLicense: BSD-3-Clause\nX-A3-Name: kiss_fft\nX-A3-Version: 1.3.0\n");
    // a3-stemdeck's own copy of a3-core carries the same REUSE data: its entries are not listed twice.
    touch ("a3-stemdeck/third_party/a3-core/.reuse/dep5",
           "Format: x\nX-A3-Uses: JUCE; AGPL-3.0-only OR LicenseRef-JUCE-9; https://juce.com\n\n"
           "Files: tests/reference/airwindows/*\nCopyright: 2018 Chris Johnson\nLicense: MIT\nX-A3-Name: Airwindows\n");
    const auto git = [&repo] (const juce::String& dir, const juce::String& rest) {
        return "git -C " + (dir.isEmpty() ? repo : repo.getChildFile (dir)).getFullPathName() + " " + rest;
    };
    ScriptedRunner runner;
    runner.answers[git ("", "ls-tree -r HEAD")] = { 0, "160000 commit aaa\ta3-core\n160000 commit ddd\ta3-stemdeck\n" };
    runner.answers[git ("", "config --blob HEAD:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-core.url https://github.com/a3-audio/a3-core\nsubmodule.a3-stemdeck.url https://github.com/a3-audio/a3-stemdeck\n" };
    runner.answers[git ("a3-core", "describe --tags --match v* --always aaa")] = { 0, "v03.1\n" };
    runner.answers[git ("a3-core", "ls-tree -r aaa")] = { 0, "160000 commit iem\tthird_party/IEMPluginSuite\n160000 commit bea\ta3-beat-analyzer\n" };
    runner.answers[git ("a3-core", "config --blob aaa:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.third_party/IEMPluginSuite.url https://git.iem.at/audioplugins/IEMPluginSuite.git\n"
               "submodule.a3-beat-analyzer.url ../a3-beat-analyzer.git\n" };
    runner.answers[git ("a3-core/third_party/IEMPluginSuite", "describe --tags --always iem")] = { 0, "v1.16.0\n" };
    runner.answers[git ("a3-core/a3-beat-analyzer", "describe --tags --match v* --always bea")] = { 0, "v03.1\n" };
    runner.answers[git ("a3-core/a3-beat-analyzer", "ls-tree -r bea")] = { 0, "160000 commit 9d6127618a5679e9\texternal/BTrack\n" };
    runner.answers[git ("a3-core/a3-beat-analyzer", "config --blob bea:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.external/BTrack.url https://github.com/adamstark/BTrack.git\n" };
    runner.answers[git ("a3-core/a3-beat-analyzer/external/BTrack", "describe --tags --always 9d6127618a5679e9")] = { 0, "1.0.7-1-g9d61276\n" };
    runner.answers[git ("a3-stemdeck", "describe --tags --match v* --always ddd")] = { 0, "v03.1\n" };
    runner.answers[git ("a3-stemdeck", "ls-tree -r ddd")] = { 0, "160000 commit cor\tthird_party/a3-core\n" };
    runner.answers[git ("a3-stemdeck", "config --blob ddd:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.third_party/a3-core.url https://github.com/a3-audio/a3-core\n" };
    runner.answers[git ("a3-stemdeck/third_party/a3-core", "describe --tags --match v* --always cor")] = { 0, "v03.0-5-gc0ffee1\n" };
    // Its IEMPluginSuite is not checked out: the short commit, but the entry is already there with its describe.
    runner.answers[git ("a3-stemdeck/third_party/a3-core", "ls-tree -r cor")] = { 0, "160000 commit d9e0a9aac011ab1a\tthird_party/IEMPluginSuite\n" };
    runner.answers[git ("a3-stemdeck/third_party/a3-core", "config --blob cor:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.third_party/IEMPluginSuite.url https://git.iem.at/audioplugins/IEMPluginSuite.git\n" };
    juce::StringArray rows;
    for (const auto& row : checkout::read (runner, repo).rows)
        rows.add (row.name + "|" + checkout::tagText (row) + "|" + row.licences + "|" + row.url);
    const auto juceVersion = (juce::String (JUCE_MAJOR_VERSION) + "." + juce::String (JUCE_MINOR_VERSION) + "." + juce::String (JUCE_BUILDNUMBER));
    EXPECT_EQ (rows.joinIntoString ("\n"),
               "a3-core|v03.1||https://github.com/a3-audio/a3-core\n"
               "a3-core/a3-beat-analyzer|v03.1||https://github.com/a3-audio/a3-beat-analyzer\n"
               "a3-stemdeck|v03.1||https://github.com/a3-audio/a3-stemdeck\n"
               "third-party|||\n"
               "third-party/Airwindows||MIT|\n"
               "third-party/BTrack|1.0.7+1|GPL-3.0|https://github.com/adamstark/BTrack\n"
               "third-party/IEMPluginSuite|v1.16.0|GPL-3.0|https://git.iem.at/audioplugins/IEMPluginSuite\n"
               "third-party/JUCE|" + juceVersion + "|AGPL-3.0 OR JUCE-9|https://juce.com\n"
               "third-party/kiss_fft|1.3.0|BSD-3-Clause|");
    EXPECT_FALSE (juceVersion.isEmpty()) << "JUCE's version is the one the program is built with";
    juce::StringArray tree;
    const auto facts = checkout::read (runner, repo);
    for (const auto& entry : checkout::treeOf (facts.rows))
        tree.add (entry.prefix + entry.name);
    EXPECT_EQ (tree[3], juce::String::fromUTF8 ("└─ third-party")) << "the last node";
    EXPECT_EQ (tree[tree.size() - 1], juce::String::fromUTF8 ("   └─ kiss_fft"));
    repo.deleteRecursively();
}

// A repository mounted inside a part's folder (a3-kicad-lib in the board's pcb/) is listed once, at the top level
// (maintainer, 2026-10-31), not under the board; ours by its relative url. Its 3D models make no housing of the board.
TEST (SystemCheckout, ASubmoduleInsideAPartsFolderIsThatPartsChild)
{
    const auto repo = juce::File::createTempFile ("a3-part-child");
    const auto touch = [&repo] (const juce::String& path, const juce::String& content = {}) {
        const auto file = repo.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (content);
    };
    touch ("a3-mixer/hardware/pcb/board.kicad_pro");
    touch ("a3-mixer/hardware/pcb/REVISION", "v02\n");
    touch ("a3-mixer/hardware/pcb/a3-kicad-lib/3d/part.stl");
    touch ("a3-mixer/hardware/housing/box.blend");
    touch ("a3-mixer/firmware/src/main.cpp");
    const auto git = [&repo] (const juce::String& dir, const juce::String& rest) {
        return "git -C " + (dir.isEmpty() ? repo : repo.getChildFile (dir)).getFullPathName() + " " + rest;
    };
    ScriptedRunner runner;
    runner.answers[git ("", "ls-tree -r HEAD")] = { 0, "160000 commit bbb\ta3-mixer\n" };
    runner.answers[git ("", "config --blob HEAD:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-mixer.url https://github.com/a3-audio/a3-mixer\n" };
    runner.answers[git ("a3-mixer", "describe --tags --match v* --always bbb")] = { 0, "v03.1\n" };
    tracked (runner, repo.getChildFile ("a3-mixer"), "bbb", { "hardware/pcb", "hardware/housing", "firmware" });
    runner.answers[git ("a3-mixer", "ls-tree -r bbb")] = { 0, "160000 commit kkk\thardware/pcb/a3-kicad-lib\n" };
    runner.answers[git ("a3-mixer", "config --blob bbb:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.hardware/pcb/a3-kicad-lib.url ../a3-kicad-lib.git\n" };
    runner.answers[git ("a3-mixer/hardware/pcb/a3-kicad-lib", "describe --tags --match v* --always kkk")] = { 0, "v03.1\n" };
    const auto facts = checkout::read (runner, repo);
    juce::StringArray rows;
    for (const auto& row : facts.rows)
        rows.add (row.name + "|" + row.url);
    EXPECT_EQ (rows.joinIntoString ("\n"),
               juce::String ("a3-mixer|https://github.com/a3-audio/a3-mixer\n"
                             "a3-mixer pcb|https://github.com/a3-audio/a3-mixer/tree/HEAD/hardware/pcb\n"
                             "a3-mixer housing|https://github.com/a3-audio/a3-mixer/tree/HEAD/hardware/housing\n"
                             "a3-mixer firmware|https://github.com/a3-audio/a3-mixer/tree/HEAD/firmware\n"
                             "a3-kicad-lib|https://github.com/a3-audio/a3-kicad-lib"));
    juce::StringArray tree;
    for (const auto& entry : checkout::treeOf (facts.rows))
        tree.add (entry.prefix + entry.name);
    EXPECT_EQ (tree.joinIntoString ("\n"), juce::String::fromUTF8 ("├─ a3-mixer\n"
                                                                   "│  ├─ pcb\n"
                                                                   "│  ├─ housing\n"
                                                                   "│  └─ firmware\n"
                                                                   "└─ a3-kicad-lib"));
    repo.deleteRecursively();
}

// a3-motion's board folder holds sub-projects (enc_pot, led_but) deeper down: the board is the shallowest project's folder.
TEST (SystemCheckout, ThePcbIsTheShallowestKicadProjectNotASubProject)
{
    const auto repo = juce::File::createTempFile ("a3-nested-pcb");
    const auto touch = [&repo] (const juce::String& path, const juce::String& content = {}) {
        const auto file = repo.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (content);
    };
    touch ("hardware/pcbs/motion_pcb/enc_pot/enc_pot.kicad_pro");
    touch ("hardware/pcbs/motion_pcb/led_but/led_but.kicad_pro");
    touch ("hardware/pcbs/motion_pcb/motion_pcb.kicad_pro");
    touch ("hardware/pcbs/motion_pcb/REVISION", "v03\n");
    const auto parts = checkout::partsOf (repo);
    ASSERT_EQ (parts.size(), 1u);
    EXPECT_EQ (parts[0].name, "pcb");
    EXPECT_EQ (parts[0].folder, "hardware/pcbs/motion_pcb");
    EXPECT_EQ (parts[0].revision, "v03");
    repo.deleteRecursively();
}

// One folder per board revision under hardware/pcb (maintainer, 2026-10-31): pcb is a node, each revision folder a child
// row with its own REVISION; sub-projects inside a revision (enc_pot, led_but) and the shared library are no rows.
TEST (SystemCheckout, RevisionFoldersUnderPcbAreChildRowsOfThePcbNode)
{
    const auto repo = juce::File::createTempFile ("a3-pcb-revisions");
    const auto touch = [&repo] (const juce::String& path, const juce::String& content = {}) {
        const auto file = repo.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (content);
    };
    touch ("hardware/pcb/v3_1/motion_pcb.kicad_pro");
    touch ("hardware/pcb/v3_1/enc_pot/enc_pot.kicad_pro");
    touch ("hardware/pcb/v3_1/led_but/led_but.kicad_pro");
    touch ("hardware/pcb/v3_1/REVISION", "v3.1\n");
    touch ("hardware/pcb/v1/a3motion_mainboard_v01.kicad_pro");
    touch ("hardware/pcb/v1/a3motion_buttonmatrix_v01.kicad_pro");
    touch ("hardware/pcb/v1/REVISION", "v1\n");
    touch ("hardware/pcb/library/part/part.kicad_sym");   // the shared library: no revision
    touch ("hardware/housing/box.FCStd");
    const auto parts = checkout::partsOf (repo);
    juce::StringArray lines;
    for (const auto& part : parts)
        lines.add (part.name + "|" + part.folder + "|" + part.revision);
    EXPECT_EQ (lines.joinIntoString ("\n"),
               juce::String ("pcb|hardware/pcb|\n"
                             "pcb/v1|hardware/pcb/v1|v1\n"
                             "pcb/v3_1|hardware/pcb/v3_1|v3.1\n"
                             "housing|hardware/housing|"));
    repo.deleteRecursively();
}

// A revision folder holding only a REVISION file (no project yet) counts; a repository whose pcb folder holds the project
// itself keeps the single pcb row.
TEST (SystemCheckout, ARevisionFolderNeedsAProjectOrARevisionFileAndAPlainPcbFolderStaysOneRow)
{
    const auto repo = juce::File::createTempFile ("a3-pcb-plain");
    const auto touch = [&repo] (const juce::String& path, const juce::String& content = {}) {
        const auto file = repo.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (content);
    };
    touch ("a/hardware/pcb/v1_0/REVISION", "v1.0\n");
    touch ("a/hardware/pcb/notes/readme.md");
    touch ("b/hardware/pcb/board.kicad_pro");
    touch ("b/hardware/pcb/library/x/x.kicad_pro");
    touch ("b/hardware/pcb/REVISION", "v02\n");
    const auto a = checkout::partsOf (repo.getChildFile ("a"));
    ASSERT_EQ (a.size(), 2u);
    EXPECT_EQ (a[0].name, "pcb");
    EXPECT_EQ (a[1].name, "pcb/v1_0");
    const auto b = checkout::partsOf (repo.getChildFile ("b"));
    ASSERT_EQ (b.size(), 1u);
    EXPECT_EQ (b[0].name, "pcb");
    EXPECT_EQ (b[0].folder, "hardware/pcb");
    EXPECT_EQ (b[0].revision, "v02");
    repo.deleteRecursively();
}

// The rows and the tree for the Mixer's layout: pcb with v0_2 and v3_1 under it, a3-kicad-lib mounted in hardware/pcb stays
// a child of pcb, each revision with its REVISION and its licence.
TEST (SystemCheckout, TheMixerShowsPcbWithOneChildPerRevisionAndTheLibraryBesideThem)
{
    const auto repo = juce::File::createTempFile ("a3-mixer-revisions");
    const auto touch = [&repo] (const juce::String& path, const juce::String& content = {}) {
        const auto file = repo.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (content);
    };
    touch ("a3-mixer/.reuse/dep5", "Format: x\n\nFiles: hardware/*\nCopyright: 2026 Raphael Eismann\nLicense: CERN-OHL-S-2.0\n");
    touch ("a3-mixer/LICENSES/GPL-3.0-or-later.txt");
    touch ("a3-mixer/LICENSES/CERN-OHL-S-2.0.txt");
    touch ("a3-mixer/hardware/pcb/v0_2/a3mix.kicad_pro");
    touch ("a3-mixer/hardware/pcb/v0_2/REVISION", "v0.2\n");
    touch ("a3-mixer/hardware/pcb/v3_1/a3mix_v03.kicad_pro");
    touch ("a3-mixer/hardware/pcb/v3_1/REVISION", "v3.1\n");
    touch ("a3-mixer/hardware/pcb/a3-kicad-lib/3d/part.stl");
    touch ("a3-mixer/hardware/housing/box.blend");
    const auto git = [&repo] (const juce::String& dir, const juce::String& rest) {
        return "git -C " + (dir.isEmpty() ? repo : repo.getChildFile (dir)).getFullPathName() + " " + rest;
    };
    ScriptedRunner runner;
    runner.answers[git ("", "ls-tree -r HEAD")] = { 0, "160000 commit bbb\ta3-mixer\n" };
    runner.answers[git ("", "config --blob HEAD:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-mixer.url https://github.com/a3-audio/a3-mixer\n" };
    runner.answers[git ("a3-mixer", "describe --tags --match v* --always bbb")] = { 0, "v03.1\n" };
    tracked (runner, repo.getChildFile ("a3-mixer"), "bbb", { "hardware/pcb", "hardware/pcb/v0_2", "hardware/pcb/v3_1", "hardware/housing", "firmware" });
    runner.answers[git ("a3-mixer", "ls-tree -r bbb")] = { 0, "160000 commit kkk\thardware/pcb/a3-kicad-lib\n" };
    runner.answers[git ("a3-mixer", "config --blob bbb:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.hardware/pcb/a3-kicad-lib.url ../a3-kicad-lib.git\n" };
    runner.answers[git ("a3-mixer/hardware/pcb/a3-kicad-lib", "describe --tags --match v* --always kkk")] = { 0, "v03.1\n" };
    const auto facts = checkout::read (runner, repo);
    juce::StringArray rows;
    for (const auto& row : facts.rows)
        rows.add (row.name + "|" + row.tag + "|" + row.licences + (row.noVersion ? "|no version" : ""));
    EXPECT_EQ (rows.joinIntoString ("\n"),
               juce::String ("a3-mixer|v03.1|GPL-3.0\n"
                             "a3-mixer pcb||CERN-OHL-S|no version\n"
                             "a3-mixer pcb/v0_2|rev v0.2|CERN-OHL-S\n"
                             "a3-mixer pcb/v3_1|rev v3.1|CERN-OHL-S\n"
                             "a3-mixer housing||CERN-OHL-S|no version\n"
                             "a3-mixer firmware||\n"
                             "a3-kicad-lib|v03.1|"));
    juce::StringArray tree;
    for (const auto& entry : checkout::treeOf (facts.rows))
        tree.add (entry.prefix + entry.name);
    EXPECT_EQ (tree.joinIntoString ("\n"), juce::String::fromUTF8 ("├─ a3-mixer\n"
                                                                   "│  ├─ pcb\n"
                                                                   "│  │  ├─ v0_2\n"
                                                                   "│  │  └─ v3_1\n"
                                                                   "│  ├─ housing\n"
                                                                   "│  └─ firmware\n"
                                                                   "└─ a3-kicad-lib"));
    repo.deleteRecursively();
}

// A ui that is a folder of its repository is a part like the firmware, with the version of its last change; one that is a
// submodule (a3-motion's, a3-mixer's since 2026-10-31) is a row of its own and adds no folder row.
TEST (SystemCheckout, AUiFolderIsAPartAndAUiSubmoduleIsARow)
{
    const auto repo = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("a3-ui-folder-test");
    repo.deleteRecursively();
    repo.getChildFile ("folder/ui").createDirectory();
    repo.getChildFile ("linked/ui").createDirectory();
    repo.getChildFile ("leftover/ui").createDirectory();   // on disk only, not in the commit: no part
    const auto git = [&repo] (const juce::String& dir, const juce::String& rest) {
        return "git -C " + (dir.isEmpty() ? repo : repo.getChildFile (dir)).getFullPathName() + " " + rest;
    };
    ScriptedRunner runner;
    runner.answers[git ("", "ls-tree -r HEAD")] = { 0, "160000 commit aaa\tfolder\n160000 commit bbb\tlinked\n160000 commit lll\tleftover\n" };
    runner.answers[git ("folder", "ls-tree aaa ui")] = { 0, "040000 tree t1\tui\n" };
    runner.answers[git ("leftover", "describe --tags --match v* --always lll")] = { 0, "v03.1\n" };
    runner.answers[git ("folder", "describe --tags --match v* --always aaa")] = { 0, "v03.1\n" };
    runner.answers[git ("folder", "log -1 --format=%H aaa -- ui")] = { 0, "u1\n" };
    runner.answers[git ("folder", "describe --tags --match v* --abbrev=0 aaa")] = { 0, "v03.1\n" };
    runner.answers[git ("folder", "rev-list --count v03.1..aaa -- ui")] = { 0, "0\n" };
    runner.answers[git ("linked", "describe --tags --match v* --always bbb")] = { 0, "v03.1\n" };
    runner.answers[git ("linked", "ls-tree -r bbb")] = { 0, "160000 commit ccc\tui\n" };
    runner.answers[git ("linked/ui", "describe --tags --match v* --always ccc")] = { 0, "v03.1-2-gccccccc\n" };
    juce::StringArray names;
    for (const auto& row : checkout::read (runner, repo).rows)
        names.add (row.name + "|" + row.tag);
    EXPECT_EQ (names.joinIntoString ("\n"), juce::String ("folder|v03.1\nfolder ui|v03.1\nlinked|v03.1\nlinked/ui|v03.1+2\nleftover|v03.1"));
    repo.deleteRecursively();
}

// Every repository at any depth and in any folder (maintainer, 2026-10-31): a3-kicad-lib sits in a3-mixer's hardware/,
// a3-stem-separator's own submodule two levels down. Each is named by its last path component, under its repository.
TEST (SystemCheckout, ReadsSubmodulesAtAnyDepthAndInsideFolders)
{
    const juce::File repo ("/home/someone/a3-system");
    const auto git = [&repo] (const juce::String& dir, const juce::String& rest) {
        return "git -C " + (dir.isEmpty() ? repo : repo.getChildFile (dir)).getFullPathName() + " " + rest;
    };
    ScriptedRunner runner;
    runner.answers[git ("", "ls-tree -r HEAD")] = { 0, "160000 commit bbb\ta3-mixer\n160000 commit ddd\ta3-stemdeck\n" };
    runner.answers[git ("", "config --blob HEAD:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-mixer.url https://github.com/a3-audio/a3-mixer\nsubmodule.a3-stemdeck.url https://github.com/a3-audio/a3-stemdeck\n" };
    runner.answers[git ("a3-mixer", "describe --tags --match v* --always bbb")] = { 0, "v03.1\n" };
    runner.answers[git ("a3-mixer", "ls-tree -r bbb")] = { 0, "100644 blob x1\tREADME.md\n160000 commit kkk\thardware/a3-kicad-lib\n" };
    // A section named otherwise than its path: the url is found through the path.
    runner.answers[git ("a3-mixer", "config --blob bbb:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.kicad.url ../a3-kicad-lib.git\n" };
    runner.answers[git ("a3-mixer", "config --blob bbb:.gitmodules --get-regexp ^submodule\\..*\\.path$")]
        = { 0, "submodule.kicad.path hardware/a3-kicad-lib\n" };
    runner.answers[git ("a3-mixer/hardware/a3-kicad-lib", "describe --tags --match v* --always kkk")] = { 0, "v03.1-4-gabcdef1\n" };
    runner.answers[git ("a3-stemdeck", "describe --tags --match v* --always ddd")] = { 0, "v03.1\n" };
    runner.answers[git ("a3-stemdeck", "ls-tree -r ddd")] = { 0, "160000 commit sep\ta3-stem-separator\n" };
    runner.answers[git ("a3-stemdeck", "config --blob ddd:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-stem-separator.url ../a3-stem-separator.git\n" };
    runner.answers[git ("a3-stemdeck/a3-stem-separator", "describe --tags --match v* --always sep")] = { 0, "v03.1\n" };
    runner.answers[git ("a3-stemdeck/a3-stem-separator", "ls-tree -r sep")] = { 0, "160000 commit msst\tvendor/msst\n" };
    runner.answers[git ("a3-stemdeck/a3-stem-separator", "config --blob sep:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.vendor/msst.url https://github.com/ZFTurbo/Music-Source-Separation-Training\n" };
    // Published outside a3-audio: not a row, an entry of the third-party node (its describe, any tag).
    runner.answers[git ("a3-stemdeck/a3-stem-separator/vendor/msst", "describe --tags --always msst")] = { 0, "abc1234\n" };
    juce::StringArray rows;
    for (const auto& row : checkout::read (runner, repo).rows)
        rows.add (row.name + "|" + row.tag + "|" + row.url);
    EXPECT_EQ (rows.joinIntoString ("\n"),
               juce::String ("a3-mixer|v03.1|https://github.com/a3-audio/a3-mixer\n"
                             "a3-mixer/a3-kicad-lib|v03.1+4|https://github.com/a3-audio/a3-kicad-lib\n"
                             "a3-stemdeck|v03.1|https://github.com/a3-audio/a3-stemdeck\n"
                             "a3-stemdeck/a3-stem-separator|v03.1|https://github.com/a3-audio/a3-stem-separator\n"
                             "third-party||\n"
                             "third-party/msst|abc1234|https://github.com/ZFTurbo/Music-Source-Separation-Training"));
}

// The tree draws every depth: a child under its repository, a grandchild under the child, the connectors carrying on.
TEST (SystemCheckout, TheTreeDrawsEveryDepth)
{
    const std::vector<checkout::Row> rows { { "a3-core", "v1" }, { "a3-core/a3-beat-analyzer", "v1" }, { "a3-mixer", "v1" },
                                            { "a3-mixer firmware", "rev v1" }, { "a3-mixer/a3-kicad-lib", "v1" },
                                            { "a3-stemdeck", "v1" }, { "a3-stemdeck/a3-stem-separator", "v1" },
                                            { "a3-stemdeck/a3-stem-separator/msst", "v1" } };
    juce::StringArray lines;
    for (const auto& entry : checkout::treeOf (rows))
        lines.add (entry.prefix + entry.name + "=" + rows[entry.row].name);
    EXPECT_EQ (lines.joinIntoString ("\n"), juce::String::fromUTF8 (
        "├─ a3-core=a3-core\n"
        "│  └─ a3-beat-analyzer=a3-core/a3-beat-analyzer\n"
        "├─ a3-mixer=a3-mixer\n"
        "│  ├─ firmware=a3-mixer firmware\n"
        "│  └─ a3-kicad-lib=a3-mixer/a3-kicad-lib\n"
        "└─ a3-stemdeck=a3-stemdeck\n"
        "   └─ a3-stem-separator=a3-stemdeck/a3-stem-separator\n"
        "      └─ msst=a3-stemdeck/a3-stem-separator/msst"));
}

TEST (SystemCheckout, ReadsTheUmbrellasPinsAndFirmware)
{
    EXPECT_EQ (checkout::releaseText ("v03.0-413-gabc1234"), "v03.0+413");
    EXPECT_EQ (checkout::releaseText ("v03.0"), "v03.0");
    EXPECT_EQ (checkout::releaseText ("abc1234"), "abc1234");
    EXPECT_EQ (checkout::tagText ({ "stemdeck", "" }), "not checked out");

    const juce::File repo ("/home/someone/a3-system");
    const auto git = [&repo] (const juce::String& dir, const juce::String& rest) {
        return "git -C " + (dir.isEmpty() ? repo : repo.getChildFile (dir)).getFullPathName() + " " + rest;
    };
    ScriptedRunner runner;
    runner.answers[git ("", "ls-tree -r HEAD")] = { 0, "160000 commit aaa\ta3-core\n100644 blob bbb\tREADME.md\n160000 commit ccc\ta3-motion\n"
                                                    "160000 commit ddd\ta3-stemdeck\n" };
    runner.answers[git ("", "describe --tags --match v* --always HEAD")] = { 0, "v03.0-12-g1234567\n" };
    runner.answers[git ("a3-core", "describe --tags --match v* --always aaa")] = { 0, "v03.0-857-gaaaaaaa\n" };
    runner.answers[git ("a3-motion", "describe --tags --match v* --always ccc")] = { 0, "v03.0-855-gccccccc\n" };
    runner.answers[git ("a3-motion", "log -1 --format=%H ccc -- firmware")] = { 0, "fff\n" };
    runner.answers[git ("a3-motion", "describe --tags --match v* --abbrev=0 ccc")] = { 0, "v03.0\n" };
    runner.answers[git ("a3-motion", "rev-list --count v03.0..ccc -- firmware")] = { 0, "2\n" };
    tracked (runner, repo.getChildFile ("a3-motion"), "ccc", { "firmware" });
    runner.answers[git ("a3-motion", "ls-tree -r ccc")] = { 0, "160000 commit eee\ta3-motion-ui\n" };
    runner.answers[git ("a3-motion/a3-motion-ui", "describe --tags --match v* --always eee")] = { 0, "v03.0-900-geeeeee\n" };
    // Submodules of submodules since 2026-10-31: a3-core's a3-beat-analyzer, a3-stemdeck's a3-stem-separator -- one level, as a3-motion's a3-motion-ui.
    runner.answers[git ("a3-core", "ls-tree -r aaa")] = { 0, "040000 tree t1\tthird_party\n160000 commit bea\ta3-beat-analyzer\n" };
    runner.answers[git ("a3-core/a3-beat-analyzer", "describe --tags --match v* --always bea")] = { 0, "v03.1-1-gbeabeab\n" };
    runner.answers[git ("a3-stemdeck", "describe --tags --match v* --always ddd")] = { 0, "v03.1\n" };
    runner.answers[git ("a3-stemdeck", "ls-tree -r ddd")] = { 0, "160000 commit sep\ta3-stem-separator\n" };
    runner.answers[git ("a3-stemdeck/a3-stem-separator", "describe --tags --match v* --always sep")] = { 0, "v03.1\n" };
    // Where each is published: the umbrella's .gitmodules at its HEAD, a submodule's at its pin (a relative url is its sibling).
    runner.answers[git ("", "config --blob HEAD:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-core.url https://github.com/a3-audio/a3-core\nsubmodule.a3-motion.url https://github.com/a3-audio/a3-motion\n"
               "submodule.a3-stemdeck.url https://github.com/a3-audio/a3-stemdeck\n" };
    runner.answers[git ("a3-motion", "config --blob ccc:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-motion-ui.url ../a3-motion-ui.git\n" };
    runner.answers[git ("a3-core", "config --blob aaa:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.third_party/IEMPluginSuite.url https://git.iem.at/audioplugins/IEMPluginSuite.git\n"
               "submodule.a3-beat-analyzer.url ../a3-beat-analyzer.git\n" };
    runner.answers[git ("a3-stemdeck", "config --blob ddd:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-stem-separator.url ../a3-stem-separator.git\n" };
    const auto facts = checkout::read (runner, repo);
    EXPECT_TRUE (facts.found);
    EXPECT_EQ (facts.version, "v03.0+12");
    const std::vector<checkout::Row> expected {
        { "a3-core", "v03.0+857", "https://github.com/a3-audio/a3-core" },
        { "a3-core/a3-beat-analyzer", "v03.1+1", "https://github.com/a3-audio/a3-beat-analyzer" },
        { "a3-motion", "v03.0+855", "https://github.com/a3-audio/a3-motion" },
        { "a3-motion firmware", "rev v03.0+2", "https://github.com/a3-audio/a3-motion/tree/HEAD/firmware" },
        { "a3-motion/a3-motion-ui", "v03.0+900", "https://github.com/a3-audio/a3-motion-ui" },
        { "a3-stemdeck", "v03.1", "https://github.com/a3-audio/a3-stemdeck" },
        { "a3-stemdeck/a3-stem-separator", "v03.1", "https://github.com/a3-audio/a3-stem-separator" } };
    EXPECT_EQ (facts.rows, expected);
    for (const auto& line : runner.ran)
        EXPECT_TRUE (line.startsWith ("git -C ")) << "only reads: " << line;

    ScriptedRunner nothing;
    EXPECT_FALSE (checkout::read (nothing, repo).found);
}

// The licences column (2026-10-31): the SPDX ids of a repository's LICENSES/ folder, the project's own ones, short; a
// firmware's from the REUSE stanza that covers it, else from the source files' SPDX headers.
TEST (CheckoutLicences, AreReadFromTheLicensesFolderAndForTheFirmwareFromReuseData)
{
    const auto root = juce::File::createTempFile ("a3-licences");
    const auto touch = [&root] (const juce::String& path, const juce::String& content = {}) {
        const auto file = root.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (content);
    };
    for (const auto* id : { "GPL-3.0-or-later", "CC0-1.0", "MIT", "CERN-OHL-S-2.0", "CC-BY-SA-4.0", "Apache-2.0", "LicenseRef-SnapMagic" })
        touch ("a3-mixer/LICENSES/" + juce::String (id) + ".txt");
    EXPECT_EQ (checkout::codeLicence (root.getChildFile ("a3-mixer")), "GPL-3.0") << "the code's; CC0, MIT, Apache and LicenseRef are left out";
    touch ("a3-doc/LICENSES/CC-BY-SA-4.0.txt");
    EXPECT_EQ (checkout::codeLicence (root.getChildFile ("a3-doc")), "CC-BY-SA-4.0") << "a repository of documentation says so";
    EXPECT_TRUE (checkout::codeLicence (root.getChildFile ("not-here")).isEmpty()) << "not checked out";
    EXPECT_EQ (checkout::shortLicence ("GPL-3.0-or-later"), "GPL-3.0");
    EXPECT_EQ (checkout::shortLicence ("CERN-OHL-S-2.0"), "CERN-OHL-S");
    EXPECT_TRUE (checkout::shortLicence ("CC0-1.0").isEmpty());

    // From a dep5 stanza: the one that covers the folder, a Markdown and an ini stanza not counting.
    touch ("a3-motion/.reuse/dep5",
           "Format: x\n\nFiles: *\nCopyright: a\nLicense: CC-BY-SA-4.0\n\nFiles: firmware/*\nCopyright: a\nLicense: GPL-3.0-or-later\n\n"
           "Files: firmware/*.md\nCopyright: a\nLicense: CC-BY-SA-4.0\n\nFiles: firmware/platformio.ini\nCopyright: a\nLicense: CC0-1.0\n");
    EXPECT_EQ (checkout::licenceOfFolder (root.getChildFile ("a3-motion"), "firmware"), "GPL-3.0");

    // Without a stanza: the SPDX headers of the source files.
    // REUSE-IgnoreStart (fixture text of other projects' headers)
    touch ("a3-mixer/firmware/src/main.cpp", "// SPDX-FileCopyrightText: 2024 x\n// SPDX-License-Identifier: CERN-OHL-S-2.0\n");
    touch ("a3-mixer/firmware/src/more.h", "// SPDX-License-Identifier: CERN-OHL-S-2.0\n");
    // REUSE-IgnoreEnd
    touch ("a3-mixer/.reuse/dep5", "Format: x\n\nFiles: docs/*\nCopyright: a\nLicense: CC-BY-SA-4.0\n");
    EXPECT_EQ (checkout::licenceOfFolder (root.getChildFile ("a3-mixer"), "firmware"), "CERN-OHL-S");
    root.deleteRecursively();
}

TEST (RigModel, TheProgramsAreTheCanvassRows)
{
    const auto list = rig::programs (4);
    juce::StringArray labels;
    for (const auto& program : list)
        labels.add (program.label);
    EXPECT_EQ (labels, (juce::StringArray { juce::String ("a3-core"), "Deck A", "Deck B", "Deck C", "Deck D",
                                            juce::String::fromUTF8 ("A³ Mixer"), juce::String::fromUTF8 ("A³ Motion"), "Beat analyzer" }));
    EXPECT_EQ (list[0].units, (std::vector<juce::String> { "a3-engine.service", "a3-core.service" })) << "never the window's own unit";
    EXPECT_EQ (list[2].units, (std::vector<juce::String> { "stemdeck@B.service" }));
    const auto show = rig::showCommand (list);
    EXPECT_EQ (show[0], "systemctl");
    EXPECT_EQ (show[1], "--user");
}

// Each row's software, firmware and audio address from what the device reported to Core; "not reported" only where it
// said nothing. Where it runs from Core's word, else the truth's hosts.
TEST (RigModel, RowsSayWhatEachDeviceReports)
{
    const auto list = rig::programs (4);
    const auto facts = coreFacts (true);

    const auto engine = rig::describe (programNamed (list, juce::String ("a3-core")), facts);
    EXPECT_TRUE (engine.here);
    EXPECT_EQ (engine.where, juce::String::fromUTF8 ("local · ") + host ("core"));
    EXPECT_EQ (engine.audio, host ("core-audio"));
    EXPECT_EQ (engine.software, "03.0+857") << "Core's own version, from /api/status";
    EXPECT_EQ (engine.state, "Running");
    EXPECT_TRUE (engine.up);
    EXPECT_TRUE (engine.firmware.isEmpty());

    const auto deckB = rig::describe (programNamed (list, "Deck B"), facts);
    EXPECT_FALSE (deckB.here);
    EXPECT_EQ (deckB.where, host ("deckhost-b"));
    EXPECT_EQ (deckB.software, "03.0+281");
    EXPECT_EQ (deckB.audio, host ("deckhost-b-audio"));
    EXPECT_EQ (deckB.state, "Heard by Core");

    const auto deckA = rig::describe (programNamed (list, "Deck A"), facts);
    EXPECT_TRUE (deckA.here);
    EXPECT_EQ (deckA.software, rig::notReported) << "deck B's report is not deck A's";

    const auto deckD = rig::describe (programNamed (list, "Deck D"), facts);
    EXPECT_EQ (deckD.state, "Stopped");
    EXPECT_FALSE (deckD.up);

    const auto motion = rig::describe (programNamed (list, juce::String::fromUTF8 ("A³ Motion")), facts);
    EXPECT_FALSE (motion.here);
    EXPECT_EQ (motion.where, host ("motion"));
    EXPECT_EQ (motion.software, "03.0+855");
    EXPECT_EQ (motion.firmware, "v03.0+80");
    EXPECT_EQ (motion.audio, host ("motion-audio")) << "the report has none: the truth's";

    const auto mixer = rig::describe (programNamed (list, juce::String::fromUTF8 ("A³ Mixer")), facts);
    EXPECT_EQ (mixer.software, "03.0+90") << "the desk's report";
    EXPECT_EQ (mixer.firmware, "v03.0+12") << "the Pico's, as the mixer script reports it";
    EXPECT_EQ (mixer.state, "Heard by Core");

    const auto silent = coreFacts (false);
    const auto quiet = rig::describe (programNamed (list, juce::String::fromUTF8 ("A³ Motion")), silent);
    EXPECT_EQ (quiet.software, rig::notReported);
    EXPECT_EQ (quiet.firmware, rig::notReported);
    EXPECT_EQ (rig::describe (programNamed (list, "Beat analyzer"), silent).software, rig::notReported);
}

TEST (RigModel, UnitsSayTheStateHere)
{
    const auto list = rig::programs (4);
    auto facts = coreFacts (true);
    facts.units = rig::parseSystemctlShow (unitBlock ("a3-engine.service", "failed") + unitBlock ("a3-core.service", "active"));
    EXPECT_EQ (rig::describe (list[0], facts).light, rig::Light::failed);
    EXPECT_TRUE (rig::describe (list[0], facts).state.startsWith ("a3-engine failed"));
    facts.units = rig::parseSystemctlShow (unitBlock ("a3-engine.service", "activating") + unitBlock ("a3-core.service", "active"));
    EXPECT_EQ (rig::describe (list[0], facts).light, rig::Light::starting);
    facts.units = rig::parseSystemctlShow (unitBlock ("a3-engine.service", "active") + unitBlock ("a3-core.service", "inactive"));
    EXPECT_EQ (rig::describe (list[0], facts).state, "a3-core not running");
    facts.units = rig::parseSystemctlShow (unitBlock ("beat-analyzer.service", "inactive", "not-found"));
    const auto analyzer = rig::describe (programNamed (list, "Beat analyzer"), facts);
    EXPECT_EQ (analyzer.state, "Not installed");
    EXPECT_FALSE (analyzer.installed);

    facts.core = rig::parseCore ({}, {});
    EXPECT_FALSE (facts.core.answers);
    EXPECT_EQ (rig::describe (programNamed (list, "Deck B"), facts).where, host ("deckhost-b")) << "the truth's machine";
    EXPECT_EQ (rig::describe (programNamed (list, "Deck B"), facts).state, "Core not answering");
}

TEST (RigModel, OwnAddressesSkipBridgesAndLoopback)
{
    const auto net = network();
    const auto own = rig::ownAddresses ({ { "lo", "127.0.0.1" }, { "docker0", "172.17.0.1" }, { "enp5s0", host ("core-audio") },
                                          { "eno1", host ("core") } }, net);
    EXPECT_EQ (own, (std::vector<juce::String> { host ("core"), host ("core-audio") })) << "control first";
}

namespace
{
// dpkg-query -L a3-core a3-core-app as on the rig (2026-10-31), cut to the unit files and a few others.
const juce::String rigPackageFiles = "/etc/systemd/system/a3-ptp-state.service\n/etc/systemd/system/a3-ptp-state.timer\n"
                                     "/home/aaa/.local/share/a3-core/config/systemd/user/a3-aes67.service\n"
                                     "/home/aaa/.local/share/a3-core/config/systemd/user/a3-core.service\n"
                                     "/home/aaa/.local/share/a3-core/config/systemd/user/a3-main.service\n"
                                     "/home/aaa/.local/share/a3-core/config/systemd/user/default.target.wants/a3-main.service\n"
                                     "/usr/share/a3/a3-osc.json\n/usr/lib/systemd/user/a3-clock.service\n"
                                     "/usr/lib/systemd/user/a3-core-window.service\n/usr/lib/systemd/user/a3-engine.service\n"
                                     "/usr/lib/systemd/user/a3-core.service\n";
const juce::String rigMainWants = "stemdeck@A.service a3-core.service a3-engine.service a3-motion.service beat-analyzer.service a3-core-window.service\n";
}

// The a3-core card's services (2026-10-31): the a3-core and a3-core-app packages' unit files and what a3-main Wants, less
// the units that are another row's (deck A, Motion); the beat analyzer is the Core's.
TEST (RigModel, TheCoresServicesComeFromThePackagesAndA3Main)
{
    const auto packaged = rig::packageUnits (rigPackageFiles);
    EXPECT_EQ (packaged.size(), 8u) << "a .wants link is no unit of its own, a3-core.service once";
    const auto services = rig::coreServices (packaged, rig::parseWants (rigMainWants), rig::programs (4));
    juce::StringArray names;
    for (const auto& service : services)
        names.add (service.name + (service.system ? " (system)" : ""));
    EXPECT_EQ (names, (juce::StringArray { "a3-aes67.service", "a3-clock.service", "a3-core-window.service", "a3-core.service",
                                           "a3-engine.service", "a3-main.service", "beat-analyzer.service",
                                           "a3-ptp-state.timer (system)" })) << "a service with a timer is read by its timer";
    const auto system = rig::showCommand (services, true);
    EXPECT_EQ (system[1], "show") << "the system's units without --user";
}

// Grey only for a unit that should run and does not (2026-10-31): enabled, static or wanted by a3-main and inactive; a
// disabled one that does not run is fine (no hue), active is green, failed red.
TEST (RigModel, OnlyAUnitThatShouldRunAndDoesNotIsGrey)
{
    rig::Facts facts;
    facts.network = coreMachine();
    facts.coreServices = { { "beat-analyzer.service", false }, { "set_irq_prio.service", true }, { "spare.service", true },
                           { "x11vnc.service", true }, { "broken.service", true } };
    facts.mainWants = { "beat-analyzer.service" };
    facts.units = rig::parseSystemctlShow (unitBlock ("beat-analyzer.service", "inactive").replace ("Result=success", "Result=success\nUnitFileState=static"));
    facts.systemUnits = rig::parseSystemctlShow (
        unitBlock ("set_irq_prio.service", "inactive").replace ("Result=success", "Result=success\nUnitFileState=enabled")
        + unitBlock ("spare.service", "inactive").replace ("Result=success", "Result=success\nUnitFileState=disabled")
        + unitBlock ("x11vnc.service", "active").replace ("Result=success", "Result=success\nUnitFileState=enabled")
        + unitBlock ("broken.service", "failed").replace ("Result=success", "Result=success\nUnitFileState=enabled"));
    const auto row = rig::describe (rig::programs (1)[0], facts);
    ASSERT_EQ (row.services.size(), 5u);
    EXPECT_EQ (row.services[0].light, rig::Light::stopped) << "wanted by a3-main, not running: grey";
    EXPECT_EQ (row.services[1].light, rig::Light::stopped) << "enabled, not running: grey";
    EXPECT_EQ (row.services[2].light, rig::Light::idle) << "disabled and not running: fine";
    EXPECT_EQ (row.services[3].light, rig::Light::running);
    EXPECT_EQ (row.services[4].light, rig::Light::failed);
}

TEST (RigModel, TheServiceSummaryNamesWhatIsWrong)
{
    using L = rig::Light;
    EXPECT_EQ (rig::summarize ({ { "a3-engine.service", "active", L::running }, { "a3-ptp.timer", "active", L::running }, { "off.service", "inactive", L::idle } }).text,
               juce::String::fromUTF8 ("3 services · all running"));
    const auto one = rig::summarize ({ { "a3-engine.service", "active", L::running }, { "a3-aes67.service", "inactive", L::stopped } });
    EXPECT_EQ (one.text, juce::String::fromUTF8 ("1 not running: a3-aes67"));
    EXPECT_EQ (one.worst, L::stopped);
    const auto many = rig::summarize ({ { "a.service", "failed", L::failed }, { "b.service", "x", L::stopped }, { "c.service", "x", L::stopped }, { "d.service", "x", L::running } });
    EXPECT_EQ (many.text, "3 not running: a, b +1");
    EXPECT_EQ (many.worst, L::failed);
    EXPECT_EQ (rig::summarize ({ { "a.service", "not read yet", L::unknown } }).text, juce::String::fromUTF8 ("1 service · not read yet"));
}

TEST (RigPlan, StartAllInTheRigsOrderAndOnlyWhatRunsHere)
{
    const auto list = rig::programs (2);
    const std::vector<rig::Program> here { list[0], list[1], programNamed (list, "Beat analyzer") };
    juce::StringArray lines;
    for (const auto& step : rig::startAll (here))
        lines.add (joined (step.argv));
    EXPECT_EQ (lines, (juce::StringArray { "systemctl --user import-environment DISPLAY XAUTHORITY", "systemctl --user start a3-engine.service",
                                           "systemctl --user start a3-core.service", "systemctl --user start beat-analyzer.service",
                                           "systemctl --user start stemdeck@A.service" }));
    lines.clear();
    for (const auto& step : rig::stopAll (here))
        lines.add (joined (step.argv));
    EXPECT_EQ (lines, (juce::StringArray { "systemctl --user stop stemdeck@A.service", "systemctl --user stop beat-analyzer.service",
                                           "systemctl --user stop a3-core.service", "systemctl --user stop a3-engine.service" }));
    const auto desk = rig::restart (programNamed (list, juce::String::fromUTF8 ("A³ Mixer")));
    EXPECT_EQ (joined (desk.back().argv), "systemd-run --user --unit=a3-desk --collect /usr/bin/a3-desk");
}

TEST (RigPlan, AFailedEngineSkipsTheDecks)
{
    const auto list = rig::programs (1);
    ScriptedRunner runner;
    runner.answers["systemctl --user import-environment DISPLAY XAUTHORITY"] = { 0, {} };
    runner.answers["systemctl --user start a3-engine.service"] = { 0, {} };
    runner.answers["systemctl --user start a3-core.service"] = { 0, {} };
    std::vector<juce::String> log;
    const auto result = rig::execute (rig::startAll ({ list[0], list[1] }), runner,
                                      [] (const juce::String& unit) { return unit == "a3-engine.service" ? "failed" : "active"; },
                                      { 3, [] {} }, [&log] (const juce::String& line) { log.push_back (line); });
    EXPECT_EQ (result.failed, (std::vector<juce::String> { "a3-engine.service" }));
    EXPECT_EQ (result.skipped, (std::vector<juce::String> { "stemdeck@A.service" }));
    EXPECT_EQ (rig::outcome ("Start all", result), "Start all: 1 failed (a3-engine.service), 1 skipped");
    EXPECT_EQ (rig::outcome ("Start all", {}), "Start all: done");
}

namespace
{
a3app::SystemSources fakeSources (std::shared_ptr<ScriptedRunner> runner)
{
    a3app::SystemSources sources;
    sources.runner = runner;
    sources.planRunner = runner;
    sources.askCore = [] { return std::make_pair (rigBody (true), statusBody); };
    sources.interfaces = [] { return std::vector<rig::InterfaceAddress> { { "eno1", host ("core") }, { "enp5s0", host ("core-audio") } }; };
    sources.truth = network();
    sources.checkout = juce::File ("/home/someone/a3-system");
    sources.decks = 4;
    sources.deskInstalled = [] { return false; };
    return sources;
}

std::shared_ptr<ScriptedRunner> rigRunner()
{
    auto runner = std::make_shared<ScriptedRunner>();
    juce::String units;
    for (const auto* unit : { "a3-engine.service", "a3-core.service", "stemdeck@A.service", "beat-analyzer.service" })
        units << unitBlock (unit, "active");
    units << unitBlock ("stemdeck@D.service", "inactive");
    runner->answers[joined (rig::showCommand (rig::programs (4)))] = { 0, units.toStdString() };
    runner->answers[joined (rig::packageUnitsCommand())] = { 0, rigPackageFiles.toStdString() };
    runner->answers[joined (rig::mainWantsCommand())] = { 0, rigMainWants.toStdString() };
    const auto services = rig::coreServices (rig::packageUnits (rigPackageFiles), rig::parseWants (rigMainWants), rig::programs (4));
    juce::String userUnits, systemUnits;
    for (const auto& service : services)
        (service.system ? systemUnits : userUnits)
            << unitBlock (service.name, service.name == "a3-clock.service" ? "failed" : "active").replace ("Result=success", "Result=success\nUnitFileState=enabled");
    runner->answers[joined (rig::showCommand (services, false))] = { 0, userUnits.toStdString() };
    runner->answers[joined (rig::showCommand (services, true))] = { 0, systemUnits.toStdString() };
    const juce::File repo ("/home/someone/a3-system");
    runner->answers["git -C " + repo.getFullPathName() + " ls-tree -r HEAD"] = { 0, "160000 commit aaa\ta3-core\n160000 commit ddd\ta3-stemdeck\n" };
    runner->answers["git -C " + repo.getFullPathName() + " describe --tags --match v* --always HEAD"] = { 0, "v03.0-12-g1234567\n" };
    runner->answers["git -C " + repo.getChildFile ("a3-core").getFullPathName() + " describe --tags --match v* --always aaa"] = { 0, "v03.0-857-gaaaaaaa\n" };
    runner->answers["git -C " + repo.getFullPathName() + " config --blob HEAD:.gitmodules --get-regexp ^submodule\\..*\\.url$"]
        = { 0, "submodule.a3-core.url https://github.com/a3-audio/a3-core\nsubmodule.a3-stemdeck.url https://github.com/a3-audio/a3-stemdeck\n" };
    return runner;
}

struct SystemPageTest : ::testing::Test
{
    juce::MessageManagerLock mm;
    a3app::Look look;
    SystemPageTest() { juce::LookAndFeel::setDefaultLookAndFeel (&look); }
    ~SystemPageTest() override { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }
};
}

TEST_F (SystemPageTest, TheProbeReadsTheMachineOnlyWhenAsked)
{
    auto runner = rigRunner();
    a3app::SystemProbe probe (fakeSources (runner), false);
    EXPECT_FALSE (probe.snapshot().polled);
    EXPECT_TRUE (runner->ran.empty()) << "nothing asked before the page is shown";
    probe.pollNow();
    const auto snapshot = probe.snapshot();
    EXPECT_TRUE (snapshot.polled);
    EXPECT_TRUE (snapshot.facts.core.answers);
    EXPECT_EQ (snapshot.checkout.version, "v03.0+12");
    EXPECT_EQ (snapshot.facts.network.own.front(), host ("core"));
}

TEST_F (SystemPageTest, RigRowsKeysAndPlans)
{
    auto runner = rigRunner();
    a3app::SystemProbe probe (fakeSources (runner), false);
    probe.pollNow();
    std::vector<juce::String> asked;
    std::function<void()> lastYes;
    a3app::SystemRigView rigView (probe, [&] (const juce::String& question, const juce::String&, std::function<void()> yes) {
        asked.push_back (question);
        lastYes = std::move (yes);
    });
    rigView.setSize (a3apptest::portraitWidth, a3apptest::portraitHeight * 3 / 4);
    rigView.refresh();
    const auto engine = juce::String ("a3-core");
    EXPECT_EQ (rigView.stateLine (engine), "Running");
    EXPECT_TRUE (rigView.detailLine (engine).contains ("sw 03.0+857")) << rigView.detailLine (engine);
    EXPECT_TRUE (rigView.detailLine ("Deck B").contains ("sw 03.0+281")) << rigView.detailLine ("Deck B");
    EXPECT_TRUE (rigView.detailLine (juce::String::fromUTF8 ("A³ Motion")).contains ("fw v03.0+80"));
    EXPECT_EQ (rigView.startStopKey ("Deck B"), nullptr) << "another machine's program has no key here";
    ASSERT_NE (rigView.startStopKey (engine), nullptr);
    EXPECT_EQ (rigView.startStopKey (engine)->getButtonText(), "Stop");
    ASSERT_NE (rigView.startStopKey ("Deck D"), nullptr);
    EXPECT_EQ (rigView.startStopKey ("Deck D")->getButtonText(), "Start");
    // The a3-core card lists every unit of the Core here, the beat analyzer among them (no row of its own then).
    const auto services = rigView.serviceLines();
    EXPECT_TRUE (services.contains (juce::String::fromUTF8 ("a3-engine.service  active · enabled"))) << services.joinIntoString (" | ");
    EXPECT_TRUE (services.contains (juce::String::fromUTF8 ("a3-clock.service  failed · enabled"))) << services.joinIntoString (" | ");
    EXPECT_TRUE (services.contains (juce::String::fromUTF8 ("a3-ptp-state.timer  active · enabled · system"))) << services.joinIntoString (" | ");
    EXPECT_TRUE (services.contains (juce::String::fromUTF8 ("beat-analyzer.service  active · enabled"))) << services.joinIntoString (" | ");
    EXPECT_FALSE (rigView.hasOwnRow ("Beat analyzer"));
    EXPECT_TRUE (rigView.hasOwnRow ("Deck A"));
    // 2026-10-31: MAIN, then ENTITIES with a row per program, its name on it.
    EXPECT_EQ (rigView.programRows(), (int) probe.programs().size());
    ASSERT_EQ (rigView.cardAreas().size(), 2u) << "MAIN and ENTITIES";
    EXPECT_TRUE (rigView.cardAreas()[1].contains (rigView.entitiesView())) << "the rows scroll inside ENTITIES";
    for (const auto& program : probe.programs())
    {
        bool named = false;
        for (auto* child : rigView.programList().getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child))
                named = named || label->getText() == program.label;
        EXPECT_TRUE (named) << program.label;
    }
    // The services are one summary line, closed at first; a tap on the key opens the list and another closes it.
    EXPECT_FALSE (rigView.servicesOpen());
    EXPECT_TRUE (rigView.serviceSummary().contains ("not running: a3-clock")) << rigView.serviceSummary() << ": the fault is said while closed";
    a3apptest::expectPainted (a3apptest::snapshotAt (rigView, "system3-rig-services-closed", rigView.getWidth(), rigView.getHeight()));
    rigView.toggleServices();
    EXPECT_TRUE (rigView.servicesOpen());
    a3apptest::expectPainted (a3apptest::snapshotAt (rigView, "system3-rig", rigView.getWidth(), rigView.getHeight()));
    rigView.refresh();
    EXPECT_TRUE (rigView.servicesOpen()) << "kept across refreshes";
    rigView.toggleServices();
    EXPECT_FALSE (rigView.servicesOpen());

    // Stop asks first; only a yes runs it.
    rigView.startStopKey ("Deck A")->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    ASSERT_EQ (asked.size(), 1u);
    EXPECT_EQ (asked.back(), "Stop Deck A?");
    runner->ran.clear();
    runner->answers["systemctl --user stop stemdeck@A.service"] = { 0, {} };
    lastYes();
    probe.waitForPlan();
    EXPECT_EQ (runner->ran, (std::vector<juce::String> { "systemctl --user stop stemdeck@A.service" }));
    EXPECT_EQ (probe.snapshot().planLine, "Stop Deck A: done");

    // Start of a stopped deck runs at once.
    runner->ran.clear();
    rigView.startStopKey ("Deck D")->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    probe.waitForPlan();
    EXPECT_EQ (asked.size(), 1u) << "a start is not asked";
    EXPECT_TRUE (std::find (runner->ran.begin(), runner->ran.end(), "systemctl --user start stemdeck@D.service") != runner->ran.end());
    rigView.refresh();
    EXPECT_TRUE (rigView.planLine().startsWith ("Start Deck D")) << rigView.planLine();
}

// The tree with its three columns: connectors and names, versions, licences (from fixture folders, as on the rig). The
// fixture is the real tree's size of 2026-10-31 with the two a3-kicad-lib rows that come next: 28 lines.
TEST_F (SystemPageTest, AboutShowsTheTreeWithVersionsAndLicences)
{
    const auto repo = juce::File::createTempFile ("a3-about-tree");
    const auto touch = [&repo] (const juce::String& path, const juce::String& content = {}) {
        const auto file = repo.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (content);
    };
    for (const auto* id : { "GPL-3.0-or-later", "CC-BY-SA-4.0", "CC0-1.0", "MIT" })
        touch ("a3-core/LICENSES/" + juce::String (id) + ".txt");
    // What a3-core uses from others, by its REUSE data: the last node of the tree.
    touch ("a3-core/.reuse/dep5", "Format: x\nX-A3-Uses: JUCE; AGPL-3.0-only OR LicenseRef-JUCE-9; https://juce.com\n\n"
                                  "Files: tests/reference/airwindows/*\nCopyright: 2018 Chris Johnson\nLicense: MIT\nX-A3-Name: Airwindows\n\n"
                                  "Files: a/*\nCopyright: Queen Mary University of London\nLicense: GPL-3.0-or-later\nX-A3-Name: BTrack\n\n"
                                  "Files: b/*\nCopyright: IEM\nLicense: GPL-3.0-or-later\nX-A3-Name: IEMPluginSuite\n\n"
                                  "Files: c/*\nCopyright: Mark Borgerding\nLicense: BSD-3-Clause\nX-A3-Name: kiss_fft\nX-A3-Version: 1.3.0\n\n"
                                  "Files: d/*\nCopyright: Benjamin Bernschütz\nLicense: CC-BY-3.0\nX-A3-Name: Neumann KU 100 HRIR\n\n"
                                  "Files: e/*\nCopyright: PlatformIO\nLicense: Apache-2.0\nX-A3-Name: platform-espressif32\n\n"
                                  "Files: f/*\nCopyright: Google\nLicense: Apache-2.0\nX-A3-Name: Roboto\n\n"
                                  "Files: g/*\nCopyright: SnapMagic Search, Inc.\nLicense: LicenseRef-SnapMagic\nX-A3-Name: SnapMagic MCP3208\nX-A3-Version: 2025-11\n");
    touch ("a3-doc/LICENSES/CC-BY-SA-4.0.txt");
    touch ("a3-pro-dj/LICENSES/GPL-3.0-or-later.txt");
    touch ("LICENSES/GPL-3.0-or-later.txt");   // the umbrella's own
    touch ("LICENSES/CC0-1.0.txt");
    for (const auto* id : { "GPL-3.0-or-later", "CC-BY-SA-4.0", "CERN-OHL-S-2.0", "CC0-1.0" })
    {
        touch ("a3-mixer/LICENSES/" + juce::String (id) + ".txt");
        touch ("a3-motion/LICENSES/" + juce::String (id) + ".txt");
    }
    touch ("a3-motion/a3-motion-ui/LICENSES/GPL-3.0-or-later.txt");
    // The Mixer laid out like Motion (2026-10-31): board and housing under hardware/ (CERN), each with its REVISION;
    // the firmware top level, by its stanza.
    touch ("a3-mixer/.reuse/dep5", "Format: x\n\nFiles: hardware/*\nCopyright: 2026 Raphael Eismann\nLicense: CERN-OHL-S-2.0\n\n"
                                   "Files: firmware/*\nCopyright: 2026 Raphael Eismann\nLicense: GPL-3.0-or-later\n");
    touch ("a3-mixer/hardware/pcb/v0_2/board.kicad_pro");
    touch ("a3-mixer/hardware/pcb/v0_2/REVISION", "V0.2\n");   // upper case in the file, lower case on the card
    touch ("a3-mixer/hardware/pcb/v3_1/board.kicad_pro");
    touch ("a3-mixer/hardware/pcb/v3_1/REVISION", "v3.1\n");
    touch ("a3-mixer/hardware/housing/box.blend");
    touch ("a3-mixer/hardware/housing/REVISION", "V02\n");
    // REUSE-IgnoreStart (fixture text)
    touch ("a3-mixer/firmware/src/main.cpp", "// SPDX-License-Identifier: GPL-3.0-or-later\n");
    // REUSE-IgnoreEnd
    // Every submodule path is its repository's name since 2026-10-31: a3-mixer-ui, a3-motion-ui, a3-core's
    // a3-beat-analyzer, a3-stemdeck's a3-stem-separator, each a row with its own licence.
    touch ("a3-mixer/a3-mixer-ui/LICENSES/GPL-3.0-or-later.txt");
    for (const auto* id : { "GPL-3.0-or-later", "BSD-3-Clause", "CC0-1.0" })
        touch ("a3-core/a3-beat-analyzer/LICENSES/" + juce::String (id) + ".txt");
    touch ("a3-stemdeck/LICENSES/GPL-3.0-or-later.txt");
    touch ("a3-stemdeck/a3-stem-separator/LICENSES/GPL-3.0-or-later.txt");
    // Motion: a board with a revision, a housing without one, the firmware by its stanza.
    touch ("a3-motion/.reuse/dep5", "Format: x\n\nFiles: hardware/*\nCopyright: 2026 Raphael Eismann\nLicense: CERN-OHL-S-2.0\n\nFiles: firmware/*\nCopyright: 2026 Raphael Eismann\nLicense: GPL-3.0-or-later\n");
    touch ("a3-motion/hardware/pcb/v1/mainboard.kicad_pro");
    touch ("a3-motion/hardware/pcb/v1/REVISION", "v1\n");
    touch ("a3-motion/hardware/pcb/v3_1/motion.kicad_pro");
    touch ("a3-motion/hardware/pcb/v3_1/REVISION", "v3.1\n");
    touch ("a3-motion/hardware/housing/freecad/box.FCStd");
    touch ("a3-motion/firmware/src/main.cpp");
    auto runner = rigRunner();
    const auto git = [&repo] (const juce::String& dir, const juce::String& rest) {
        return "git -C " + (dir.isEmpty() ? repo : repo.getChildFile (dir)).getFullPathName() + " " + rest;
    };
    runner->answers[git ("", "ls-tree -r HEAD")] = { 0, "160000 commit aaa\ta3-core\n160000 commit doc\ta3-doc\n160000 commit bbb\ta3-mixer\n"
                                                     "160000 commit ccc\ta3-motion\n160000 commit pdj\ta3-pro-dj\n160000 commit ddd\ta3-stemdeck\n" };
    runner->answers[git ("a3-doc", "describe --tags --match v* --always doc")] = { 0, "v03.1-6-gd0cd0c1\n" };
    runner->answers[git ("a3-pro-dj", "describe --tags --match v* --always pdj")] = { 0, "v03.0-2-gabcdef2\n" };
    runner->answers[git ("a3-core", "ls-tree -r aaa")] = { 0, "160000 commit bea\ta3-beat-analyzer\n" };
    runner->answers[git ("a3-core/a3-beat-analyzer", "describe --tags --match v* --always bea")] = { 0, "v03.1-1-gbeabeab\n" };
    tracked (*runner, repo.getChildFile ("a3-mixer"), "bbb", { "hardware/pcb", "hardware/pcb/v0_2", "hardware/pcb/v3_1", "hardware/housing", "firmware" });
    tracked (*runner, repo.getChildFile ("a3-motion"), "ccc", { "hardware/pcb", "hardware/pcb/v1", "hardware/pcb/v3_1", "hardware/housing", "firmware" });
    runner->answers[git ("a3-mixer", "ls-tree -r bbb")] = { 0, "160000 commit uuu\ta3-mixer-ui\n160000 commit kk1\thardware/pcb/a3-kicad-lib\n" };
    // The same library in two boards: one row, by its url.
    runner->answers[git ("a3-mixer", "config --blob bbb:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-mixer-ui.url ../a3-mixer-ui.git\nsubmodule.hardware/pcb/a3-kicad-lib.url ../a3-kicad-lib.git\n" };
    runner->answers[git ("a3-motion", "config --blob ccc:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-motion-ui.url ../a3-motion-ui.git\nsubmodule.hardware/pcb/a3-kicad-lib.url ../a3-kicad-lib.git\n" };
    runner->answers[git ("a3-mixer/hardware/pcb/a3-kicad-lib", "describe --tags --match v* --always kk1")] = { 0, "v03.1\n" };
    runner->answers[git ("a3-mixer/a3-mixer-ui", "describe --tags --match v* --always uuu")] = { 0, "v03.1-2-gabcdef1\n" };
    runner->answers[git ("a3-stemdeck", "describe --tags --match v* --always ddd")] = { 0, "v03.1-1-gddddddd\n" };
    runner->answers[git ("a3-stemdeck", "ls-tree -r ddd")] = { 0, "160000 commit sep\ta3-stem-separator\n160000 commit cor\tthird_party/a3-core\n" };
    runner->answers[git ("a3-stemdeck/third_party/a3-core", "describe --tags --match v* --always cor")] = { 0, "v03.0-758-gc0ffee1\n" };
    // a3-stemdeck's own copy of a3-core is the system's a3-core: not listed again.
    runner->answers[git ("", "config --blob HEAD:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-core.url https://github.com/a3-audio/a3-core\nsubmodule.a3-stemdeck.url https://github.com/a3-audio/a3-stemdeck\n"
               "submodule.a3-mixer.url https://github.com/a3-audio/a3-mixer\nsubmodule.a3-motion.url https://github.com/a3-audio/a3-motion\n" };
    runner->answers[git ("a3-stemdeck", "config --blob ddd:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-stem-separator.url ../a3-stem-separator.git\nsubmodule.third_party/a3-core.url https://github.com/a3-audio/a3-core.git\n" };
    runner->answers[git ("a3-stemdeck/a3-stem-separator", "describe --tags --match v* --always sep")] = { 0, "v03.1\n" };
    runner->answers[git ("", "describe --tags --match v* --always HEAD")] = { 0, "v03.0-12-g1234567\n" };
    runner->answers[git ("a3-core", "describe --tags --match v* --always aaa")] = { 0, "v03.0-857-gaaaaaaa\n" };
    runner->answers[git ("a3-mixer", "describe --tags --match v* --always bbb")] = { 0, "v03.0-90-gbbbbbbb\n" };
    runner->answers[git ("a3-mixer", "log -1 --format=%H bbb -- firmware")] = { 0, "f1\n" };
    runner->answers[git ("a3-mixer", "describe --tags --match v* --abbrev=0 bbb")] = { 0, "v03.0\n" };
    runner->answers[git ("a3-mixer", "rev-list --count v03.0..bbb -- firmware")] = { 0, "0\n" };   // unchanged since the release
    runner->answers[git ("a3-motion", "describe --tags --match v* --always ccc")] = { 0, "v03.0-855-gccccccc\n" };
    runner->answers[git ("a3-motion", "log -1 --format=%H ccc -- firmware")] = { 0, "f2\n" };
    runner->answers[git ("a3-motion", "describe --tags --match v* --abbrev=0 ccc")] = { 0, "v03.0\n" };
    runner->answers[git ("a3-motion", "rev-list --count v03.0..ccc -- firmware")] = { 0, "2\n" };   // changed twice since
    runner->answers[git ("a3-motion", "ls-tree -r ccc")] = { 0, "160000 commit eee\ta3-motion-ui\n160000 commit kk2\thardware/pcb/a3-kicad-lib\n" };
    runner->answers[git ("a3-motion/hardware/pcb/a3-kicad-lib", "describe --tags --match v* --always kk2")] = { 0, "v03.1\n" };
    runner->answers[git ("a3-motion/a3-motion-ui", "describe --tags --match v* --always eee")] = { 0, "v03.0-900-geeeeee\n" };
    auto sources = fakeSources (runner);
    sources.checkout = repo;
    a3app::SystemProbe probe (sources, false);
    probe.pollNow();
    a3app::SystemAboutView view (probe);
    view.setSize (a3apptest::portraitWidth, a3apptest::portraitHeight * 3 / 4);
    view.refresh();
    EXPECT_EQ (view.checkoutShown().licence, "GPL-3.0") << "the umbrella's own";
    juce::StringArray lines;
    for (const auto& row : view.checkoutShown().rows)
        lines.add (row.name + "|" + row.tag + "|" + row.licences + (row.noVersion ? "|no version" : ""));
    EXPECT_EQ (lines.joinIntoString ("\n"),
               juce::String ("a3-core|v03.0+857|GPL-3.0\na3-core/a3-beat-analyzer|v03.1+1|GPL-3.0\n"
                             "a3-doc|v03.1+6|CC-BY-SA-4.0\n"
                             "a3-mixer|v03.0+90|GPL-3.0\na3-mixer pcb||CERN-OHL-S|no version\na3-mixer pcb/v0_2|rev v0.2|CERN-OHL-S\na3-mixer pcb/v3_1|rev v3.1|CERN-OHL-S\na3-mixer housing|rev v02|CERN-OHL-S\n"
                             "a3-mixer firmware|rev v03.0|GPL-3.0\na3-mixer/a3-mixer-ui|v03.1+2|GPL-3.0\n"
                             "a3-motion|v03.0+855|GPL-3.0\na3-motion pcb||CERN-OHL-S|no version\na3-motion pcb/v1|rev v1|CERN-OHL-S\na3-motion pcb/v3_1|rev v3.1|CERN-OHL-S\na3-motion housing||CERN-OHL-S|no version\n"
                             "a3-motion firmware|rev v03.0+2|GPL-3.0\na3-motion/a3-motion-ui|v03.0+900|GPL-3.0\n"
                             "a3-pro-dj|v03.0+2|GPL-3.0\n"
                             "a3-stemdeck|v03.1+1|GPL-3.0\na3-stemdeck/a3-stem-separator|v03.1|GPL-3.0\na3-kicad-lib|v03.1|\n"
                             "third-party|||no version\nthird-party/Airwindows||MIT|no version\nthird-party/BTrack||GPL-3.0|no version\n"
                             "third-party/IEMPluginSuite||GPL-3.0|no version\n"
                             "third-party/JUCE|" + (juce::String (JUCE_MAJOR_VERSION) + "." + juce::String (JUCE_MINOR_VERSION) + "." + juce::String (JUCE_BUILDNUMBER))
                                 + "|AGPL-3.0 OR JUCE-9\nthird-party/kiss_fft|1.3.0|BSD-3-Clause\n"
                             "third-party/Neumann KU 100 HRIR||CC-BY-3.0|no version\nthird-party/platform-espressif32||Apache-2.0|no version\n"
                             "third-party/Roboto||Apache-2.0|no version\nthird-party/SnapMagic MCP3208|2025-11|SnapMagic"));
    ASSERT_EQ (view.checkoutShown().rows.size(), 31u) << "the real tree's size with the two a3-kicad-lib rows and a row per board revision";
    // Every line fits on the card at the rig size (768x1024): each gets an area of its own, inside the card, and the card
    // ends above the link line. A card cut to the space left would give the last lines empty areas and still end there.
    view.setSize (a3apptest::portraitWidth, a3apptest::portraitHeight);
    ASSERT_EQ (view.cardAreas().size(), 1u);
    const auto card = view.cardAreas()[0];
    const auto areas = view.treeLineAreas();
    ASSERT_EQ (areas.size(), 32u) << "the A³ System line and the 31 of the tree";
    for (size_t i = 0; i < areas.size(); ++i)
    {
        EXPECT_FALSE (areas[i].isEmpty()) << "line " << i << " has no room";
        EXPECT_TRUE (card.contains (areas[i])) << "line " << i << " lies outside the card";
    }
    int linksTop = -1;   // the bottom link line's top, by its first link (the tree's names are links too)
    for (auto* child : view.getChildren())
        if (auto* link = dynamic_cast<juce::HyperlinkButton*> (child); link != nullptr && link->getButtonText() == "Documentation")
            linksTop = link->getY();
    EXPECT_LE (card.getBottom(), linksTop) << "card bottom " << card.getBottom() << " links " << linksTop;
    const auto t = a3app::layout::tokens (view);
    // The connectors stand in fixed columns, one step a level: every name starts at its depth's column, whether its
    // ancestors were last children (a blank indent) or not (a bar) -- third-party's entries line up with a3-core's children.
    const auto entries = a3app::checkout::treeOf (view.checkoutShown().rows);
    const auto nameLefts = view.treeNameLefts();
    ASSERT_EQ (nameLefts.size(), entries.size());
    EXPECT_GT (view.treeStep(), 0);
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const int depth = entries[i].prefix.length() / 3;   // "├─ ", "│  ", "   ", "└─ ": one level each
        EXPECT_EQ (nameLefts[i], card.getX() + t.padding + depth * view.treeStep()) << entries[i].name;
    }
    // The tree's text is smaller than the page's and no smaller than the readable minimum.
    EXPECT_LT (view.treeTextHeight(), t.text);
    EXPECT_GE (view.treeTextHeight(), a3app::SystemAboutView::minimumTreeText (t));
    a3apptest::expectPainted (a3apptest::snapshotAt (view, "system3-about-tree", view.getWidth(), view.getHeight()));
    repo.deleteRecursively();
}

TEST_F (SystemPageTest, AboutShowsTheProjectSupportAndThePins)
{
    auto runner = rigRunner();
    a3app::SystemProbe probe (fakeSources (runner), false);
    a3app::SystemAboutView view (probe);
    view.setSize (a3apptest::portraitWidth, a3apptest::portraitHeight * 3 / 4);
    EXPECT_FALSE (view.checkoutShown().found);
    probe.pollNow();
    view.refresh();
    EXPECT_EQ (view.checkoutShown().version, "v03.0+12");
    juce::StringArray linkTexts;
    for (auto* child : view.getChildren())
        if (auto* link = dynamic_cast<juce::HyperlinkButton*> (child))
            linkTexts.add (link->getButtonText());
    EXPECT_EQ (linkTexts, (juce::StringArray { "Documentation", "Website", "Source", juce::String::fromUTF8 ("Support A³"), "a3-core", "a3-stemdeck" }))
        << "the bottom links on one line, then PUBLISHED: each repository a link";
    juce::StringArray headings;
    for (auto* child : view.getChildren())
        if (auto* label = dynamic_cast<juce::Label*> (child))
            headings.add (label->getText());
    EXPECT_TRUE (headings.contains ("PUBLISHED")) << headings.joinIntoString (", ");
    // One card, PUBLISHED: its heading, the system line, a line per repository, the licences; no empty line.
    const auto t = a3app::layout::tokens (view);
    const int line = view.lineHeight();
    EXPECT_LT (line, t.row) << "compact, as STATUS' driver lines";
    const auto& cards = view.cardAreas();
    ASSERT_EQ (cards.size(), 1u);
    EXPECT_EQ (cards[0].getHeight(), 2 * t.padding + t.heading + (1 + 2) * line) << "PUBLISHED: the system line and two repositories";
    // One compact header band (maintainer, 2026-10-31): the logo smaller at the page's left margin, the tagline centred on
    // the page, vertically centred with the logo and clear of it by a gap; the card below the band.
    const auto logo = view.logoBounds(), tagline = view.taglineBounds();
    EXPECT_EQ (logo.getX(), t.margin) << "the logo at the left margin";
    EXPECT_NEAR (tagline.getCentreX(), view.getWidth() / 2, 1) << "the tagline on the page's centre";
    EXPECT_GE (tagline.getX(), logo.getRight() + t.gap) << "clear of the logo";
    EXPECT_NEAR (tagline.getCentreY(), logo.getCentreY(), 1) << "vertically centred with the logo";
    // Narrow enough that the centred tagline would reach the logo: it moves right just enough to clear it.
    view.setSize (view.getHeight() * 2 / 5, view.getHeight());
    EXPECT_EQ (view.taglineBounds().getX(), view.logoBounds().getRight() + t.gap) << "pushed right, no more than needed";
    view.setSize (a3apptest::portraitWidth, a3apptest::portraitHeight * 3 / 4);
    EXPECT_LT (logo.getHeight(), view.getHeight() / 6) << "a band, not the top third";
    EXPECT_GT (view.taglineTextHeight(), view.treeTextHeight()) << "the tagline larger than the tree's text";
    EXPECT_GE (cards[0].getY() - juce::jmax (logo.getBottom(), tagline.getBottom()), t.gap) << "the card below the band";
    // The links sit at the bottom, one line, centred.
    int linkY = -1;
    for (auto* child : view.getChildren())
        if (auto* link = dynamic_cast<juce::HyperlinkButton*> (child); link != nullptr && link->getButtonText() == "Documentation")
            linkY = link->getY();
    EXPECT_GT (linkY, cards[0].getBottom()) << "the links are under the card";
    EXPECT_GT (linkY, view.getHeight() * 2 / 3);
    a3apptest::expectPainted (a3apptest::snapshotAt (view, "system3-about", view.getWidth(), view.getHeight()));
}

// The rig's checkouts of third parties carry no tags, so git describes them as a bare hash; the version then comes from
// the REUSE stanza (X-A3-Version), and only without one the short commit.
TEST (SystemCheckout, ATaglessThirdPartyCheckoutTakesTheStanzasVersion)
{
    const auto repo = juce::File::createTempFile ("a3-tagless");
    const auto touch = [&repo] (const juce::String& path, const juce::String& content) {
        const auto file = repo.getChildFile (path);
        file.getParentDirectory().createDirectory();
        file.replaceWithText (content);
    };
    touch ("a3-core/.reuse/dep5",
           "Format: x\n\nFiles: third_party/IEMPluginSuite/*\nCopyright: 2017 IEM\nLicense: GPL-3.0-or-later\nX-A3-Name: IEMPluginSuite\nX-A3-Version: v1.16.0\n");
    const auto git = [&repo] (const juce::String& dir, const juce::String& rest) {
        return "git -C " + (dir.isEmpty() ? repo : repo.getChildFile (dir)).getFullPathName() + " " + rest;
    };
    ScriptedRunner runner;
    runner.answers[git ("", "ls-tree -r HEAD")] = { 0, "160000 commit aaa\ta3-core\n" };
    runner.answers[git ("", "config --blob HEAD:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.a3-core.url https://github.com/a3-audio/a3-core\n" };
    runner.answers[git ("a3-core", "describe --tags --match v* --always aaa")] = { 0, "v03.1\n" };
    runner.answers[git ("a3-core", "ls-tree -r aaa")] = { 0, "160000 commit d9e0a9aac011ab1a\tthird_party/IEMPluginSuite\n160000 commit 1234567890abcdef\tthird_party/Other\n" };
    runner.answers[git ("a3-core", "config --blob aaa:.gitmodules --get-regexp ^submodule\\..*\\.url$")]
        = { 0, "submodule.third_party/IEMPluginSuite.url https://git.iem.at/audioplugins/IEMPluginSuite.git\n"
               "submodule.third_party/Other.url https://example.org/other.git\n" };
    runner.answers[git ("a3-core/third_party/IEMPluginSuite", "describe --tags --always d9e0a9aac011ab1a")] = { 0, "d9e0a9a\n" };
    runner.answers[git ("a3-core/third_party/Other", "describe --tags --always 1234567890abcdef")] = { 0, "1234567\n" };
    juce::StringArray rows;
    for (const auto& row : checkout::read (runner, repo).rows)
        if (row.name.startsWith ("third-party/"))
            rows.add (row.name + "|" + row.tag);
    EXPECT_EQ (rows.joinIntoString ("\n"), juce::String ("third-party/IEMPluginSuite|v1.16.0\nthird-party/Other|1234567"));
    repo.deleteRecursively();
}
