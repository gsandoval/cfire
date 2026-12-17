// runtime/src/regex.cpp — core:regex C-ABI Implementation (libcfire_regex.a)

#include "../abi/cfire_regex_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <format>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

struct cfire_regex_s {
    std::string pattern;
    std::regex re;
};

extern "C" {

cfire_status_t cfire_regex_compile(cfire_str_view pattern, cfire_regex_t* out_re, cfire_error* out_err) {
    if (!out_re) return 1;
    *out_re = nullptr;
    std::string pat(cfire::abi::to_sv(pattern));
    try {
        *out_re = new cfire_regex_s{pat, std::regex(pat, std::regex::ECMAScript)};
        return CFIRE_OK;
    } catch (const std::regex_error& e) {
        cfire::abi::set_err(out_err, std::format("invalid regex pattern '{}': {}", pat, e.what()), 1);
        return 1;
    }
}

void cfire_regex_free(cfire_regex_t re) {
    delete re;
}

bool cfire_regex_is_match(cfire_regex_t re, cfire_str_view text) {
    if (!re) return false;
    std::string_view sv = cfire::abi::to_sv(text);
    return std::regex_search(sv.begin(), sv.end(), re->re);
}

bool cfire_regex_find(cfire_regex_t re, cfire_str_view text, cfire_owned_str* out_match) {
    if (out_match) *out_match = cfire_owned_str{nullptr, 0, 0};
    if (!re) return false;
    std::string_view sv = cfire::abi::to_sv(text);
    std::match_results<std::string_view::const_iterator> match;
    if (std::regex_search(sv.begin(), sv.end(), match, re->re)) {
        if (out_match) {
            std::string found(match[0].first, match[0].second);
            *out_match = cfire_owned_str_copy(found.data(), found.size());
        }
        return true;
    }
    return false;
}

cfire_status_t cfire_regex_find_all(cfire_regex_t re, cfire_str_view text, cfire_owned_str** out_items, size_t* out_count) {
    if (!out_items || !out_count) return 1;
    *out_items = nullptr;
    *out_count = 0;
    if (!re) return CFIRE_OK;
    std::string_view sv = cfire::abi::to_sv(text);
    std::vector<std::string> hits;
    auto it = std::regex_iterator<std::string_view::const_iterator>(sv.begin(), sv.end(), re->re);
    auto end = std::regex_iterator<std::string_view::const_iterator>();
    for (; it != end; ++it) {
        hits.push_back(it->str());
    }
    if (!hits.empty()) {
        cfire_owned_str* arr = static_cast<cfire_owned_str*>(
            cfire_alloc(hits.size() * sizeof(cfire_owned_str), alignof(cfire_owned_str)));
        for (std::size_t i = 0; i < hits.size(); ++i) {
            arr[i] = cfire_owned_str_copy(hits[i].data(), hits[i].size());
        }
        *out_items = arr;
        *out_count = hits.size();
    }
    return CFIRE_OK;
}

void cfire_regex_str_list_free(cfire_owned_str* items, size_t count) {
    if (!items) return;
    for (std::size_t i = 0; i < count; ++i) {
        cfire_owned_str_free(&items[i]);
    }
    cfire_free(items, count * sizeof(cfire_owned_str), alignof(cfire_owned_str));
}

cfire_owned_str cfire_regex_replace_all(cfire_regex_t re, cfire_str_view text, cfire_str_view repl) {
    if (!re) return cfire_owned_str{nullptr, 0, 0};
    std::string s(cfire::abi::to_sv(text));
    std::string r(cfire::abi::to_sv(repl));
    std::string out = std::regex_replace(s, re->re, r);
    return cfire_owned_str_copy(out.data(), out.size());
}

cfire_str_view cfire_regex_pattern(cfire_regex_t re) {
    if (!re) return cfire_str_view{nullptr, 0};
    return cfire::abi::view(re->pattern);
}

} // extern "C"
