#pragma once
// runtime/core/haptics.hpp — Thin C++23 Wrapper for ext:haptics (libcfire_haptics.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_haptics_abi.h"

#include <cstdint>

namespace cfire::haptics {

[[nodiscard]] inline auto is_supported() noexcept -> bool {
    return cfire_haptics_is_supported() != 0;
}

inline void init() noexcept {
    cfire_haptics_init();
}

inline void on_lifecycle(bool active) noexcept {
    cfire_haptics_on_lifecycle(active ? 1 : 0);
}

// style: 0=light, 1=medium, 2=heavy, 3=rigid, 4=soft
inline void impact(std::int32_t style = 1) noexcept {
    cfire_haptics_impact(style);
}

inline void selection() noexcept {
    cfire_haptics_selection();
}

// kind: 0=success, 1=warning, 2=error
inline void notify(std::int32_t kind = 0) noexcept {
    cfire_haptics_notify(kind);
}

inline void transient(float intensity = 0.7f, float sharpness = 0.5f) noexcept {
    cfire_haptics_transient(intensity, sharpness);
}

inline void set_continuous(bool active, float intensity = 0.4f, float sharpness = 0.4f) noexcept {
    cfire_haptics_set_continuous(active ? 1 : 0, intensity, sharpness);
}

} // namespace cfire::haptics
