// runtime/src/haptics.cpp — ext:haptics C-ABI Implementation (libcfire_haptics.a)

#include "../abi/cfire_haptics_abi.h"

#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
extern "C" {
    int32_t cfire_apple_haptics_supported(void);
    void    cfire_apple_haptics_init(void);
    void    cfire_apple_haptics_lifecycle(int32_t active);
    void    cfire_apple_haptics_impact(int32_t style);
    void    cfire_apple_haptics_selection(void);
    void    cfire_apple_haptics_notify(int32_t kind);
    void    cfire_apple_haptics_transient(float intensity, float sharpness);
    void    cfire_apple_haptics_set_continuous(int32_t active, float intensity, float sharpness);
}
#endif

extern "C" {

int32_t cfire_haptics_is_supported(void) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    return cfire_apple_haptics_supported();
#else
    return 0;
#endif
}

void cfire_haptics_init(void) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_init();
#endif
}

void cfire_haptics_on_lifecycle(int32_t active) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_lifecycle(active);
#else
    (void)active;
#endif
}

void cfire_haptics_impact(int32_t style) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_impact(style);
#else
    (void)style;
#endif
}

void cfire_haptics_selection(void) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_selection();
#endif
}

void cfire_haptics_notify(int32_t kind) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_notify(kind);
#else
    (void)kind;
#endif
}

void cfire_haptics_transient(float intensity, float sharpness) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_transient(intensity, sharpness);
#else
    (void)intensity;
    (void)sharpness;
#endif
}

void cfire_haptics_set_continuous(int32_t active, float intensity, float sharpness) {
#if defined(__APPLE__) && defined(CFIRE_APPLE_HAPTICS_SWIFT)
    cfire_apple_haptics_set_continuous(active, intensity, sharpness);
#else
    (void)active;
    (void)intensity;
    (void)sharpness;
#endif
}

} // extern "C"
