#pragma once
// runtime/abi/cfire_time_abi.h — Pure C11 ABI Contract for core:time (libcfire_time.a)

#ifndef CFIRE_TIME_ABI_H
#define CFIRE_TIME_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CFIRE_TIME_CALENDAR_DEFINED
#define CFIRE_TIME_CALENDAR_DEFINED 1
typedef struct cfire_time_calendar {
    int32_t year;
    int32_t month;
    int32_t day;
    int32_t hour;
    int32_t minute;
    int32_t second;
    int32_t weekday;
    int32_t day_of_year;
} cfire_time_calendar;
#endif

int64_t             cfire_time_now_ns(void);
int64_t             cfire_time_monotonic_ms(void);
int64_t             cfire_time_monotonic_us(void);
int64_t             cfire_time_unix_seconds(void);
void                cfire_time_sleep_ns(int64_t ns);
int32_t             cfire_time_local_offset_sec(int64_t unix_sec);
cfire_time_calendar cfire_time_calendar_from_utc(int64_t unix_sec, int32_t offset_sec);
cfire_status_t      cfire_time_from_ymd(int32_t year, int32_t month, int32_t day, int64_t* out_ns, cfire_error* out_err);
cfire_status_t      cfire_time_parse_rfc3339(cfire_str_view s, int64_t* out_ns, int32_t* out_offset_sec, int32_t* out_is_local, cfire_error* out_err);
cfire_owned_str     cfire_time_format_rfc3339(int64_t ns, int32_t offset_sec, int32_t is_local);
cfire_owned_str     cfire_time_format_pattern(int64_t ns, int32_t offset_sec, int32_t is_local, cfire_str_view pattern);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_TIME_ABI_H
