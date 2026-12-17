#pragma once
// runtime/abi/cfire_haptics_abi.h — Pure C11 ABI Contract for ext:haptics (libcfire_haptics.a)

#ifndef CFIRE_HAPTICS_ABI_H
#define CFIRE_HAPTICS_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

int32_t cfire_haptics_is_supported(void);
void    cfire_haptics_init(void);
void    cfire_haptics_on_lifecycle(int32_t active);
void    cfire_haptics_impact(int32_t style);
void    cfire_haptics_selection(void);
void    cfire_haptics_notify(int32_t kind);
void    cfire_haptics_transient(float intensity, float sharpness);
void    cfire_haptics_set_continuous(int32_t active, float intensity, float sharpness);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_HAPTICS_ABI_H
