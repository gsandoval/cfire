#pragma once
#include "../cfire_prelude.hpp"

#include <cstdint>

namespace cfire::haptics {

#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
extern "C" {
    std::int32_t cfire_apple_haptics_supported(void);
    void cfire_apple_haptics_init(void);
    void cfire_apple_haptics_lifecycle(std::int32_t active);
    void cfire_apple_haptics_impact(std::int32_t style);
    void cfire_apple_haptics_selection(void);
    void cfire_apple_haptics_notify(std::int32_t kind);
    void cfire_apple_haptics_transient(float intensity, float sharpness);
    void cfire_apple_haptics_set_continuous(std::int32_t active, float intensity, float sharpness);
}
#endif

[[nodiscard]] inline auto is_supported() noexcept -> bool {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    return cfire_apple_haptics_supported() != 0;
#else
    return false;
#endif
}

inline void init() noexcept {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_init();
#endif
}

inline void on_lifecycle(bool active) noexcept {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_lifecycle(active ? 1 : 0);
#else
    (void)active;
#endif
}

// style: 0=light, 1=medium, 2=heavy, 3=rigid, 4=soft
inline void impact(std::int32_t style = 1) noexcept {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_impact(style);
#else
    (void)style;
#endif
}

inline void selection() noexcept {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_selection();
#endif
}

// kind: 0=success, 1=warning, 2=error
inline void notify(std::int32_t kind = 0) noexcept {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_notify(kind);
#else
    (void)kind;
#endif
}

inline void transient(float intensity = 0.7f, float sharpness = 0.5f) noexcept {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_transient(intensity, sharpness);
#else
    (void)intensity; (void)sharpness;
#endif
}

inline void set_continuous(bool active, float intensity = 0.4f, float sharpness = 0.4f) noexcept {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_set_continuous(active ? 1 : 0, intensity, sharpness);
#else
    (void)active; (void)intensity; (void)sharpness;
#endif
}

} // namespace cfire::haptics
