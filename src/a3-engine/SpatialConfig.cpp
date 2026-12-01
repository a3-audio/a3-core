// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpatialConfig.h"
#include <cmath>

namespace a3
{
namespace
{
class SpatialConfigReader
{
public:
    SpatialConfigReader (const juce::File& directory, juce::String& errorOut) : files (directory, errorOut) {}

    std::optional<SpatialConfig> read()
    {
        SpatialConfig config;
        auto encoder = files.readParameters ("encoder.parameters.json");
        auto rec = files.readParameters ("rec.parameters.json");
        auto fx = files.readParameters ("fx.parameters.json");
        auto phones = files.readParameters ("phones.parameters.json");
        if (! encoder || ! rec || ! fx || ! phones)
            return std::nullopt;
        config.encoderParameters = withOrder (*encoder, "orderSetting", iemOrderThree);
        config.recParameters = withOrder (*rec, "inputOrderSetting", iemOrderSetting (headphoneAndDelayOrder));
        config.fxParameters = withOrder (*fx, "orderSetting", iemOrderSetting (headphoneAndDelayOrder));
        config.phonesParameters = withOrder (*phones, "inputOrderSetting", iemOrderSetting (headphoneAndDelayOrder));

        auto main = readZone ("main");
        auto booth = readZone ("booth");
        if (! main || ! booth)
            return std::nullopt;
        config.main = std::move (*main);
        config.booth = std::move (*booth);

        if (! readEncoderInputs ("encoder.inputs.json", config.sources))
            return std::nullopt;
        return config;
    }

private:
    bool fail (const juce::String& file, const juce::String& reason) { return files.fail (file, reason); }

    // Sums the dB of every stage of one kind; false (with the reason) for a kind that is neither.
    bool readStages (const juce::String& name, const juce::var& stages, float& fixedDb, float& plan4Db)
    {
        if (! stages.isArray())
            return fail (name, "\"stages\" must be an array");
        for (const auto& stage : *stages.getArray())
        {
            const auto kind = stage.getProperty ("kind", {}).toString();
            const auto db = stage.getProperty ("db", {});
            if (! (db.isInt() || db.isDouble()))
                return fail (name, "stage \"" + stage.getProperty ("name", {}).toString() + "\" has no numeric \"db\"");
            if (kind == "fixed")
                fixedDb += (float) (double) db;
            else if (kind == "plan4")
                plan4Db += (float) (double) db;
            else
                return fail (name, "unknown stage kind \"" + kind + "\" (fixed or plan4)");
        }
        return true;
    }

    bool readDirections (const juce::String& name, const juce::var& directions, size_t expected,
                         std::vector<std::pair<float, float>>& out)
    {
        if (! directions.isArray() || (size_t) directions.size() != expected)
            return fail (name, "\"topDirections\" needs one [azimuth, elevation] per top ("
                                   + juce::String ((int) expected) + ")");
        for (const auto& pair : *directions.getArray())
        {
            if (! pair.isArray() || pair.size() != 2)
                return fail (name, "every \"topDirections\" entry must be [azimuth, elevation]");
            out.emplace_back ((float) (double) pair[0], (float) (double) pair[1]);
        }
        return true;
    }

    bool readEncoderInput (const juce::String& name, const juce::var& entry, int source, EncoderInput& out)
    {
        const auto where = "source " + juce::String (source) + ": ";
        const auto strip = entry.getProperty ("strip", {});
        if (! strip.isInt() || (int) strip < 1 || (int) strip > 4)
            return fail (name, where + "\"strip\" must be 1..4, not " + strip.toString());
        const auto tap = entry.getProperty ("tap", {}).toString();
        if (tap != "moving" && tap != "steady")
            return fail (name, where + "unknown tap \"" + tap + "\" (moving or steady)");
        const auto side = entry.getProperty ("side", {}).toString();
        if (side != "L" && side != "R")
            return fail (name, where + "unknown side \"" + side + "\" (L or R)");
        const auto gain = entry.getProperty ("gain", {});
        if (! (gain.isInt() || gain.isDouble()) || ! std::isfinite ((double) gain))
            return fail (name, where + "\"gain\" must be a finite number, not " + gain.toString());

        out = { (int) strip - 1, tap == "moving" ? Tap::moving : Tap::steady, side == "L" ? 0 : 1, (float) (double) gain };
        return true;
    }

    bool readEncoderInputs (const juce::String& name, std::array<std::vector<EncoderInput>, numEncoderSources>& sources)
    {
        const auto parsed = files.readJson (name);
        if (! parsed)
            return false;
        const auto lists = parsed->getProperty ("sources", {});
        if (! lists.isArray() || lists.size() != numEncoderSources)
            return fail (name, "\"sources\" must be an array of " + juce::String (numEncoderSources) + " lists");
        for (int source = 0; source < numEncoderSources; ++source)
        {
            const auto& entries = lists[source];
            if (! entries.isArray())
                return fail (name, "source " + juce::String (source) + " must be a list of taps");
            for (const auto& entry : *entries.getArray())
            {
                EncoderInput input {};
                if (! readEncoderInput (name, entry, source, input))
                    return false;
                sources[(size_t) source].push_back (input);
            }
        }
        return true;
    }

    // The decoder and its parameters as a3-library reads them for every program, then the engine's own
    // <zone>.zone.json. All three files are read before any is judged: the last refusal to read is reported.
    std::optional<ZoneConfig> readZone (const juce::String& zoneName)
    {
        const auto zoneFileName = zoneName + ".zone.json";
        auto design = readZoneDesign (files, zoneName);
        const auto zoneFile = files.readJson (zoneFileName);
        if (! design || ! zoneFile)
            return std::nullopt;

        ZoneConfig zone;
        static_cast<ZoneDesign&> (zone) = std::move (*design);
        if (! readStages (zoneFileName, zoneFile->getProperty ("stages", {}), zone.fixedGainDb, zone.absorbedGainDb)
            || ! readDirections (zoneFileName, zoneFile->getProperty ("topDirections", {}),
                                 zone.layout.topChannels.size(), zone.topDirections))
            return std::nullopt;
        return zone;
    }

    ConfigDirectoryReader files;
};
}

std::optional<SpatialConfig> loadSpatialConfig (const juce::File& directory, juce::String& error)
{
    return SpatialConfigReader (directory, error).read();
}

std::optional<SpatialConfig> loadSpatialConfig (const juce::File& mainDirectory, const juce::File& boothDirectory, juce::String& error)
{
    auto config = loadSpatialConfig (mainDirectory, error);
    if (! config || boothDirectory == mainDirectory)
        return config;
    const auto booth = loadSpatialConfig (boothDirectory, error);
    if (! booth)
    {
        error = "booth (" + boothDirectory.getFullPathName() + "): " + error;
        return std::nullopt;
    }
    config->booth = booth->booth;
    return config;
}

std::array<BedSource, numBedSources> bedFrom (const SpatialConfig& config)
{
    const auto parameter = [&] (const char* name, int source)
    { return (float) config.encoderParameters.getProperty (juce::Identifier (name + juce::String (source)), 0.0f); };

    std::array<BedSource, numBedSources> bed {};
    for (int k = 0; k < numBedSources; ++k)
    {
        const int source = firstBedSourceInFile + k;
        const auto& inputs = config.sources[(size_t) source];
        bed[(size_t) k] = { parameter ("azimuth", source), parameter ("elevation", source), parameter ("gain", source),
                            inputs.empty() ? 0 : inputs.front().side };
    }
    return bed;
}
}
