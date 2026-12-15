#pragma once

#include "core/performance_profile.hpp"

namespace voxelize::platform {

[[nodiscard]] core::HardwareInfo DetectHardware() noexcept;

} // namespace voxelize::platform
