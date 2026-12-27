/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <sys/types.h>
#include <sys/sysctl.h>

namespace common_fps::ps5::stable_sampler {

/* the console's system version, 0x13600000 for 13.60 */
inline std::uint32_t firmware_sdk_version() noexcept {
    std::uint32_t sdk = 0;
    std::size_t len = sizeof(sdk);
    if (sysctlbyname("kern.sdk_version", &sdk, &len, nullptr, 0) != 0 || len != sizeof(sdk))
        return 0;
    return sdk;
}

} // namespace common_fps::ps5::stable_sampler
