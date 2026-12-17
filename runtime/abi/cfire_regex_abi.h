#pragma once
// runtime/abi/cfire_regex_abi.h — Pure C11 ABI Contract for core:regex (libcfire_regex.a)

#ifndef CFIRE_REGEX_ABI_H
#define CFIRE_REGEX_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_regex_s* cfire_regex_t;

cfire_status_t  cfire_regex_compile(cfire_str_view pattern, cfire_regex_t* out_re, cfire_error* out_err);
void            cfire_regex_free(cfire_regex_t re);
bool            cfire_regex_is_match(cfire_regex_t re, cfire_str_view text);
bool            cfire_regex_find(cfire_regex_t re, cfire_str_view text, cfire_owned_str* out_match);
cfire_status_t  cfire_regex_find_all(cfire_regex_t re, cfire_str_view text, cfire_owned_str** out_items, size_t* out_count);
void            cfire_regex_str_list_free(cfire_owned_str* items, size_t count);
cfire_owned_str cfire_regex_replace_all(cfire_regex_t re, cfire_str_view text, cfire_str_view repl);
cfire_str_view  cfire_regex_pattern(cfire_regex_t re);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_REGEX_ABI_H
