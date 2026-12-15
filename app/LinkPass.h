// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// When JackBackend applies its link map, and with which device. Control thread only (it runs pw-metadata).
#pragma once
#include "CommandRunner.h"
#include "IoMap.h"
#include "SystemDevice.h"
#include <optional>
#include <string>
#include <vector>

namespace a3app
{
// What the JACK callbacks saw since the last service tick. `ports`: a port or a client came or went (a deck host
// booting after the Core, a3-aes67 restarting, the Scarlett returning). `links`: a link was made or removed.
enum class GraphChange
{
    none,
    links,
    ports
};

// Until 2026-12-15 the pass ran every second and each pass started a pw-metadata: one PipeWire client a second
// on the rig, for nothing. The safety pass stays because two things reach no callback: a registration the engine
// missed (a callback is not delivered while the client is busy or reconnecting), and a change of the default
// sink or source with no node coming or going, which is what decides whether "system" is the device. Thirty
// seconds bounds both, at one pw-metadata per half minute instead of thirty.
constexpr double linkSafetySeconds = 30.0;

class LinkPass
{
public:
    explicit LinkPass (CommandRunner&);

    // The map to apply now, without the device's peers while it is absent (SystemDevice.h); nullopt when nothing
    // is due. Due on the first call, on a change, and linkSafetySeconds after the last pass that read the device.
    // `ports` and the safety pass read the device (pw-metadata); `links` keeps the last answer. Never without
    // `connecting` (--no-connect).
    std::optional<IoMap> due (const IoMap&, bool connecting, GraphChange, double nowSeconds);

    // The client closed: the next call is a first call again.
    void reset();

    const std::vector<std::string>& absentPeers() const { return absent; }   // system:* peers the last plan left out
    const DefaultNodes& nodes() const { return watch.nodes(); }
    DevicePresence presence() const { return watch.presence(); }

private:
    SystemDeviceWatch watch;
    std::vector<std::string> absent;
    std::optional<double> lastDeviceRead;   // nullopt: no pass since open
};
}
