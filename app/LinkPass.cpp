// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LinkPass.h"

namespace a3app
{
LinkPass::LinkPass (CommandRunner& runner) : watch (runner) {}

std::optional<IoMap> LinkPass::due (const IoMap& map, bool connecting, GraphChange change, double nowSeconds)
{
    if (! connecting)
        return std::nullopt;
    const bool safetyDue = ! lastDeviceRead || nowSeconds - *lastDeviceRead >= linkSafetySeconds;
    const bool readDevice = safetyDue || change == GraphChange::ports;
    if (! readDevice && change == GraphChange::none)
        return std::nullopt;
    if (readDevice)
    {
        watch.read();
        lastDeviceRead = nowSeconds;
    }
    return withoutAbsentDevice (map, watch.presence(), absent);
}

void LinkPass::reset()
{
    lastDeviceRead.reset();
    absent.clear();
}
}
