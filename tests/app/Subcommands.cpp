// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// `a3-core --render-truth` against B1's a3-osc-render (a3-core 7a7b2441f74e) as tools/parity/
// record_render_cli.py recorded it in temporary homes -- stdout, stderr, exit code and the files left
// behind -- and `a3-core --truth host|port`, which replaces the viewer recipe's Python.
#include <gtest/gtest.h>

#include <map>

#include "FakePlatform.h"
#include "Json.h"
#include "PackagedEngine.h"
#include "Render.h"
#include "Subcommands.h"

namespace
{
const juce::File data (A3_RENDER_CLI_DATA);
const char* const placeholder = "@HOME@";

std::string read (const juce::File& file)
{
    juce::MemoryBlock block;
    EXPECT_TRUE (file.loadFileAsData (block)) << file.getFullPathName();
    return std::string (static_cast<const char*> (block.getData()), block.getSize());
}

void write (const juce::File& file, const std::string& bytes)
{
    ASSERT_TRUE (file.getParentDirectory().createDirectory());
    ASSERT_TRUE (file.replaceWithData (bytes.data(), bytes.size()));
}

std::string replaceAll (std::string text, const std::string& from, const std::string& to)
{
    for (size_t at = text.find (from); at != std::string::npos; at = text.find (from, at + to.size()))
        text.replace (at, from.size(), to);
    return text;
}

// path (relative to `root`) -> bytes, for every file below it
std::map<std::string, std::string> filesBelow (const juce::File& root)
{
    std::map<std::string, std::string> found;
    for (const auto& file : root.findChildFiles (juce::File::findFiles, true))
        found[file.getRelativePathFrom (root).toStdString()] = read (file);
    return found;
}

fake::FakePlatform shippedTruth();

struct Case
{
    std::string name;
    juce::StringArray argv;
    std::map<std::string, std::string> env;
    int exitCode;
};

std::vector<Case> casesNamed (const std::string& prefix)
{
    juce::String error;
    const auto index = a3core::parseJson (data.getChildFile ("cases.json").loadFileAsString(), error);
    EXPECT_EQ (error, juce::String());
    std::vector<Case> found;
    for (const auto& entry : *index.getArray())
    {
        Case one;
        one.name = entry["name"].toString().toStdString();
        if (one.name.rfind (prefix, 0) != 0)
            continue;
        for (const auto& word : *entry["argv"].getArray())
            one.argv.add (word.toString());
        if (auto* env = entry["env"].getDynamicObject())
            for (const auto& property : env->getProperties())
                one.env[property.name.toString().toStdString()] = property.value.toString().toStdString();
        one.exitCode = static_cast<int> (entry["exit"]);
        found.push_back (one);
    }
    return found;
}

// A run of one recorded case in a home of its own.
struct RecordedRun
{
    RecordedRun (const Case& one)
    {
        home = juce::File::createTempFile ("a3-render-cli");
        home.createDirectory();
        platform.homeDir = home;
        platform.host = "a3nuc1";
        platform.env["A3_OSC_TRUTH"] = data.getChildFile ("a3-osc.json").getFullPathName().toStdString();
        for (const auto& [name, value] : one.env)
            platform.env[name] = replaceAll (value, placeholder, home.getFullPathName().toStdString());
        write (platform.packageShare().getChildFile ("pipewire/pipewire-aes67.conf.in"), read (data.getChildFile ("aes67.conf.in")));
        write (platform.packageShare().getChildFile ("pipewire/pipewire-aes67-sink.conf.in"), read (data.getChildFile ("aes67-sink.conf.in")));
        const auto before = data.getChildFile (juce::String (one.name)).getChildFile ("before");
        for (const auto& [relative, bytes] : filesBelow (before))
            write (home.getChildFile (juce::String (relative)), bytes);

        a3app::ProgramArgs args;
        args.role = a3app::Role::renderTruth;
        args.subcommand = one.argv;
        args.engine.packageConfig = packaged.config;   // the layout is read; B0's truth has no table: no sender
        result = a3app::runSubcommand (args, platform);
    }
    ~RecordedRun() { home.deleteRecursively(); }

    std::string out() const { return withoutHome (result.out); }
    std::string err() const { return withoutHome (result.err); }

    std::string withoutHome (const std::string& text) const { return replaceAll (text, home.getFullPathName().toStdString(), placeholder); }

    // The files the command left, the package's templates, the truth and the streams' signature (not
    // the Python renderer's; tests/core/Render.cpp) aside.
    std::map<std::string, std::string> left() const
    {
        auto all = filesBelow (home);
        all.erase (".local/share/a3-core/pipewire/pipewire-aes67.conf.in");
        all.erase (".local/share/a3-core/pipewire/pipewire-aes67-sink.conf.in");
        all.erase (a3core::aes67SignaturePath);
        return all;
    }

    a3apptest::PackagedEngine packaged;
    fake::FakePlatform platform;
    juce::File home;
    a3app::SubcommandResult result;
};

void expectAsPython (const std::string& prefix, size_t expectedCases)
{
    const auto cases = casesNamed (prefix);
    EXPECT_EQ (cases.size(), expectedCases);
    for (const auto& one : cases)
    {
        const RecordedRun run (one);
        const auto recorded = data.getChildFile (juce::String (one.name));
        EXPECT_EQ (run.out(), read (recorded.getChildFile ("stdout"))) << one.name;
        EXPECT_EQ (run.err(), read (recorded.getChildFile ("stderr"))) << one.name;
        EXPECT_EQ (run.result.exitCode, one.exitCode) << one.name;
        EXPECT_EQ (run.left(), filesBelow (recorded.getChildFile ("after"))) << one.name;
    }
}
}

TEST (Subcommands, RenderUserAsPython)
{
    expectAsPython ("user-", 5);
}

TEST (Subcommands, NetworkFileOnlyOnce)
{
    expectAsPython ("network-file-", 3);
}

TEST (Subcommands, NetworkAsPython)
{
    // "network-file-*" is the cases above; these print the defaults and write nothing
    const auto cases = casesNamed ("network-");
    ASSERT_EQ (cases.size(), 8u);
    for (const auto& one : cases)
    {
        if (one.name.rfind ("network-file-", 0) == 0)
            continue;
        const RecordedRun run (one);
        const auto recorded = data.getChildFile (juce::String (one.name));
        EXPECT_EQ (run.out(), read (recorded.getChildFile ("stdout"))) << one.name;
        EXPECT_EQ (run.err(), read (recorded.getChildFile ("stderr"))) << one.name;
        EXPECT_EQ (run.result.exitCode, 0) << one.name;
        EXPECT_EQ (run.left(), filesBelow (recorded.getChildFile ("after"))) << one.name;
    }
}

// What the binary does with a wrong word: the argument parser refuses it before any subcommand runs
// (Main prints "a3-core: <reason>" and the one usage text, exit 2 -- B1's exit code for it). So the
// recorded usage cases are pinned at the parser, and the subcommand itself, handed a word it does not
// know, refuses with that same usage text and 2.
TEST (Subcommands, UnknownIsUsage)
{
    const auto cases = casesNamed ("usage-");
    ASSERT_EQ (cases.size(), 3u);
    for (const auto& one : cases)
    {
        juce::StringArray commandLine ("--render-truth");
        commandLine.addArray (one.argv);
        juce::String error;
        EXPECT_FALSE (a3app::parseProgramArgs (commandLine, error).has_value()) << one.name;
        EXPECT_TRUE (error.isNotEmpty()) << one.name;
        EXPECT_EQ (one.exitCode, 2) << one.name;   // B1's, which Main's refusal of a command line keeps
    }

    auto platform = shippedTruth();
    a3app::ProgramArgs args;
    args.role = a3app::Role::renderTruth;
    args.subcommand = juce::StringArray ("bogus");
    const auto result = a3app::runSubcommand (args, platform);
    EXPECT_EQ (result.exitCode, 2);
    EXPECT_EQ (result.out, "");
    EXPECT_EQ (result.err, std::string (a3app::usage));
}

namespace
{
a3app::SubcommandResult ask (fake::FakePlatform& platform, std::initializer_list<const char*> words)
{
    a3app::ProgramArgs args;
    args.role = a3app::Role::truthQuery;
    for (const auto* word : words)
        args.subcommand.add (word);
    return a3app::runSubcommand (args, platform);
}


fake::FakePlatform shippedTruth()
{
    fake::FakePlatform platform;
    platform.env["A3_OSC_TRUTH"] = data.getChildFile ("a3-osc.json").getFullPathName().toStdString();
    return platform;
}
}

TEST (Subcommands, TruthHostAndPort)
{
    auto platform = shippedTruth();
    const auto host = ask (platform, { "host", "core" });
    EXPECT_EQ (host.exitCode, 0);
    EXPECT_EQ (host.out, "192.168.8.10\n");   // one value, and a newline: `read -r` takes it
    EXPECT_EQ (host.err, "");

    const auto port = ask (platform, { "port", "x11vnc", "vnc" });
    EXPECT_EQ (port.exitCode, 0);
    EXPECT_EQ (port.out, "5901\n");
    EXPECT_EQ (port.err, "");

    // the viewer recipe's two values from two questions
    EXPECT_EQ (ask (platform, { "port", "core", "osc" }).out, "9000\n");
}

TEST (Subcommands, AMissingValueIsOneAndSaysWhy)
{
    auto platform = shippedTruth();
    const auto host = ask (platform, { "host", "nobody" });
    EXPECT_EQ (host.exitCode, 1);
    EXPECT_EQ (host.out, "");
    EXPECT_EQ (host.err, "a3-core: no host 'nobody' in the truth\n");

    const auto port = ask (platform, { "port", "nobody", "osc" });
    EXPECT_EQ (port.exitCode, 1);
    EXPECT_EQ (port.out, "");
    EXPECT_EQ (port.err.rfind ("a3-core: ", 0), 0u);
    EXPECT_GT (port.err.size(), 10u);

    fake::FakePlatform nowhere;
    nowhere.env["A3_OSC_TRUTH"] = "/nonexistent/a3-osc.json";
    const auto none = ask (nowhere, { "host", "core" });
    EXPECT_EQ (none.exitCode, 1);
    EXPECT_EQ (none.out, "");
    EXPECT_EQ (none.err.rfind ("a3-core: ", 0), 0u);
}

// `render user` with the package's truth and templates (2026-11-06): one rtp-sink block per stream of the
// table, resolved against the engine's layout; without a readable layout the ones that need none, said.
namespace
{
struct ShippedRender
{
    explicit ShippedRender (const juce::File& packageConfig)
    {
        home = juce::File::createTempFile ("a3-render-shipped");
        home.createDirectory();
        platform.homeDir = home;
        platform.host = "a3nuc1";
        platform.env["A3_OSC_TRUTH"] = A3_PACKAGE_TRUTH;
        const juce::File share (A3_PACKAGE_SHARE);
        for (const char* name : { "pipewire/pipewire-aes67.conf.in", "pipewire/pipewire-aes67-sink.conf.in", "pipewire/pipewire-aes67-source.conf.in" })
            write (platform.packageShare().getChildFile (name), read (share.getChildFile (name)));
        a3app::ProgramArgs args;
        args.role = a3app::Role::renderTruth;
        args.subcommand = juce::StringArray ("user");
        args.engine.packageConfig = packageConfig;
        result = a3app::runSubcommand (args, platform);
    }
    ~ShippedRender() { home.deleteRecursively(); }

    size_t blocksOf (const std::string& module) const
    {
        const auto text = read (home.getChildFile (".config/pipewire/pipewire-aes67.conf"));
        size_t count = 0;
        for (auto at = text.find (module); at != std::string::npos; at = text.find (module, at + 1))
            ++count;
        return count;
    }
    size_t sinkBlocks() const { return blocksOf ("libpipewire-module-rtp-sink"); }
    size_t sourceBlocks() const { return blocksOf ("libpipewire-module-rtp-source"); }

    fake::FakePlatform platform;
    juce::File home;
    a3app::SubcommandResult result;
};
}

TEST (Subcommands, RenderUserWritesOneSenderPerStreamForTheShippedData)
{
    const a3apptest::PackagedEngine packaged;
    const ShippedRender run (packaged.config);
    EXPECT_EQ (run.result.exitCode, 0) << run.result.err;
    EXPECT_EQ (run.result.out, "a3-osc-render: rendered ~/.config/pipewire/pipewire-aes67.conf\n");
    EXPECT_EQ (run.sinkBlocks(), 4u);
    EXPECT_EQ (run.sourceBlocks(), 16u) << "four decks, four deck rows each";
}

TEST (Subcommands, RenderUserSaysWhenItSendsOnlyTheStreamsThatNeedNoLayout)
{
    const a3apptest::PackagedEngine packaged;
    const ShippedRender run (packaged.dir.getChildFile ("missing.json"));
    EXPECT_EQ (run.result.exitCode, 0) << run.result.err;
    EXPECT_EQ (run.result.out.rfind ("a3-osc-render: rendered ~/.config/pipewire/pipewire-aes67.conf (only the streams that need no layout: ", 0), 0u)
        << run.result.out;
    EXPECT_EQ (run.sinkBlocks(), 2u);
    EXPECT_EQ (run.sourceBlocks(), 16u) << "the deck sources need no layout";
}
