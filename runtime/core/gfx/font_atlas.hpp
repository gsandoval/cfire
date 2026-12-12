#pragma once

#include "draw_cmd.hpp"
#include "../fs.hpp"
#include "../../vendor/stb/stb_cfire.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cfire::gfx {

enum class FontRole : std::int32_t {
    Sans = 0,
    Mono = 1,
    Bold = 2,
    MonoBold = 3
};

[[nodiscard]] constexpr inline auto font_role_id(FontRole role) noexcept -> std::int32_t {
    const auto r = static_cast<std::int32_t>(role);
    return (r >= 0 && r <= 3) ? r : 0;
}

struct TextMetrics {
    float width = 0.0f;
    float height = 0.0f;
    float ascent = 0.0f;
    float descent = 0.0f;
};

namespace detail {

[[nodiscard]] inline auto decode_utf8_next(std::string_view s, std::size_t& pos) noexcept -> std::uint32_t {
    if (pos >= s.size()) return 0u;
    const auto b0 = static_cast<std::uint8_t>(s[pos]);
    if (b0 < 0x80u) {
        ++pos;
        return static_cast<std::uint32_t>(b0);
    }
    auto is_cont = [&](std::size_t idx) noexcept -> bool {
        return idx < s.size() && (static_cast<std::uint8_t>(s[idx]) & 0xC0u) == 0x80u;
    };
    if ((b0 & 0xE0u) == 0xC0u && is_cont(pos + 1)) {
        std::uint32_t cp = (static_cast<std::uint32_t>(b0 & 0x1Fu) << 6) |
                           static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[pos + 1]) & 0x3Fu);
        pos += 2;
        return cp >= 0x80u ? cp : 0xFFFDu;
    }
    if ((b0 & 0xF0u) == 0xE0u && is_cont(pos + 1) && is_cont(pos + 2)) {
        std::uint32_t cp = (static_cast<std::uint32_t>(b0 & 0x0Fu) << 12) |
                           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[pos + 1]) & 0x3Fu) << 6) |
                           static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[pos + 2]) & 0x3Fu);
        pos += 3;
        return cp >= 0x800u ? cp : 0xFFFDu;
    }
    if ((b0 & 0xF8u) == 0xF0u && is_cont(pos + 1) && is_cont(pos + 2) && is_cont(pos + 3)) {
        std::uint32_t cp = (static_cast<std::uint32_t>(b0 & 0x07u) << 18) |
                           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[pos + 1]) & 0x3Fu) << 12) |
                           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[pos + 2]) & 0x3Fu) << 6) |
                           static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[pos + 3]) & 0x3Fu);
        pos += 4;
        return (cp >= 0x10000u && cp <= 0x10FFFFu) ? cp : 0xFFFDu;
    }
    ++pos;
    return 0xFFFDu;
}

// Compact 5x7 fallback bitmap glyphs for zero-font headless/WASM environments
// Covers printable ASCII 32..126 + common punctuation ('—', '–', '×', '·', '°', '→', '←', '↑', '↓', '•', '…', 'é')
[[nodiscard]] inline auto fallback_glyph_rows(std::uint32_t cp) noexcept -> std::array<std::uint8_t, 7> {
    switch (cp) {
        case 0x20: return {0x00,0x00,0x00,0x00,0x00,0x00,0x00}; // ' '
        case '!':  return {0x04,0x04,0x04,0x04,0x04,0x00,0x04};
        case '"':  return {0x0A,0x0A,0x0A,0x00,0x00,0x00,0x00};
        case '#':  return {0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00};
        case '$':  return {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04};
        case '%':  return {0x19,0x19,0x02,0x04,0x08,0x13,0x13};
        case '&':  return {0x08,0x14,0x14,0x08,0x15,0x12,0x0D};
        case '\'': return {0x04,0x04,0x08,0x00,0x00,0x00,0x00};
        case '(':  return {0x02,0x04,0x08,0x08,0x08,0x04,0x02};
        case ')':  return {0x08,0x04,0x02,0x02,0x02,0x04,0x08};
        case '*':  return {0x00,0x0A,0x04,0x1F,0x04,0x0A,0x00};
        case '+':  return {0x00,0x04,0x04,0x1F,0x04,0x04,0x00};
        case ',':  return {0x00,0x00,0x00,0x00,0x00,0x04,0x08};
        case '-':  return {0x00,0x00,0x00,0x1F,0x00,0x00,0x00};
        case '.':  return {0x00,0x00,0x00,0x00,0x00,0x06,0x06};
        case '/':  return {0x01,0x01,0x02,0x04,0x08,0x10,0x10};
        case '0':  return {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E};
        case '1':  return {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E};
        case '2':  return {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F};
        case '3':  return {0x0E,0x11,0x01,0x06,0x01,0x11,0x0E};
        case '4':  return {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02};
        case '5':  return {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E};
        case '6':  return {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E};
        case '7':  return {0x1F,0x01,0x02,0x04,0x08,0x08,0x08};
        case '8':  return {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E};
        case '9':  return {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C};
        case ':':  return {0x00,0x06,0x06,0x00,0x06,0x06,0x00};
        case ';':  return {0x00,0x06,0x06,0x00,0x06,0x04,0x08};
        case '<':  return {0x02,0x04,0x08,0x10,0x08,0x04,0x02};
        case '=':  return {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00};
        case '>':  return {0x08,0x04,0x02,0x01,0x02,0x04,0x08};
        case '?':  return {0x0E,0x11,0x01,0x02,0x04,0x00,0x04};
        case '@':  return {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E};
        case 'A':  return {0x04,0x0A,0x11,0x11,0x1F,0x11,0x11};
        case 'B':  return {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E};
        case 'C':  return {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E};
        case 'D':  return {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E};
        case 'E':  return {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F};
        case 'F':  return {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10};
        case 'G':  return {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F};
        case 'H':  return {0x11,0x11,0x11,0x1F,0x11,0x11,0x11};
        case 'I':  return {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E};
        case 'J':  return {0x07,0x02,0x02,0x02,0x02,0x12,0x0C};
        case 'K':  return {0x11,0x12,0x14,0x18,0x14,0x12,0x11};
        case 'L':  return {0x10,0x10,0x10,0x10,0x10,0x10,0x1F};
        case 'M':  return {0x11,0x1B,0x15,0x15,0x11,0x11,0x11};
        case 'N':  return {0x11,0x19,0x15,0x13,0x11,0x11,0x11};
        case 'O':  return {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E};
        case 'P':  return {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10};
        case 'Q':  return {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D};
        case 'R':  return {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11};
        case 'S':  return {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E};
        case 'T':  return {0x1F,0x04,0x04,0x04,0x04,0x04,0x04};
        case 'U':  return {0x11,0x11,0x11,0x11,0x11,0x11,0x0E};
        case 'V':  return {0x11,0x11,0x11,0x11,0x11,0x0A,0x04};
        case 'W':  return {0x11,0x11,0x11,0x15,0x15,0x1B,0x11};
        case 'X':  return {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11};
        case 'Y':  return {0x11,0x11,0x0A,0x04,0x04,0x04,0x04};
        case 'Z':  return {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F};
        case '[':  return {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E};
        case '\\': return {0x10,0x10,0x08,0x04,0x02,0x01,0x01};
        case ']':  return {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E};
        case '^':  return {0x04,0x0A,0x11,0x00,0x00,0x00,0x00};
        case '_':  return {0x00,0x00,0x00,0x00,0x00,0x00,0x1F};
        case '`':  return {0x08,0x04,0x02,0x00,0x00,0x00,0x00};
        case 'a':  return {0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F};
        case 'b':  return {0x10,0x10,0x1E,0x11,0x11,0x11,0x1E};
        case 'c':  return {0x00,0x00,0x0E,0x10,0x10,0x11,0x0E};
        case 'd':  return {0x01,0x01,0x0F,0x11,0x11,0x11,0x0F};
        case 'e':  return {0x00,0x00,0x0E,0x11,0x1F,0x10,0x0E};
        case 'f':  return {0x06,0x08,0x08,0x1E,0x08,0x08,0x08};
        case 'g':  return {0x00,0x00,0x0F,0x11,0x0F,0x01,0x0E};
        case 'h':  return {0x10,0x10,0x1E,0x11,0x11,0x11,0x11};
        case 'i':  return {0x04,0x00,0x0C,0x04,0x04,0x04,0x0E};
        case 'j':  return {0x02,0x00,0x06,0x02,0x02,0x12,0x0C};
        case 'k':  return {0x10,0x10,0x12,0x14,0x18,0x14,0x12};
        case 'l':  return {0x0C,0x04,0x04,0x04,0x04,0x04,0x0E};
        case 'm':  return {0x00,0x00,0x1A,0x15,0x15,0x15,0x15};
        case 'n':  return {0x00,0x00,0x1E,0x11,0x11,0x11,0x11};
        case 'o':  return {0x00,0x00,0x0E,0x11,0x11,0x11,0x0E};
        case 'p':  return {0x00,0x00,0x1E,0x11,0x1E,0x10,0x10};
        case 'q':  return {0x00,0x00,0x0F,0x11,0x0F,0x01,0x01};
        case 'r':  return {0x00,0x00,0x16,0x18,0x10,0x10,0x10};
        case 's':  return {0x00,0x00,0x0F,0x10,0x0E,0x01,0x1E};
        case 't':  return {0x08,0x08,0x1E,0x08,0x08,0x09,0x06};
        case 'u':  return {0x00,0x00,0x11,0x11,0x11,0x13,0x0D};
        case 'v':  return {0x00,0x00,0x11,0x11,0x11,0x0A,0x04};
        case 'w':  return {0x00,0x00,0x11,0x11,0x15,0x15,0x0A};
        case 'x':  return {0x00,0x00,0x11,0x0A,0x04,0x0A,0x11};
        case 'y':  return {0x00,0x00,0x11,0x11,0x0F,0x01,0x0E};
        case 'z':  return {0x00,0x00,0x1F,0x02,0x04,0x08,0x1F};
        case '{':  return {0x06,0x08,0x08,0x10,0x08,0x08,0x06};
        case '|':  return {0x04,0x04,0x04,0x04,0x04,0x04,0x04};
        case '}':  return {0x0C,0x02,0x02,0x01,0x02,0x02,0x0C};
        case '~':  return {0x00,0x00,0x0D,0x12,0x00,0x00,0x00};
        case 0x2014: // em-dash
        case 0x2013: return {0x00,0x00,0x00,0x1F,0x00,0x00,0x00};
        case 0x00D7: return {0x00,0x11,0x0A,0x04,0x0A,0x11,0x00}; // multiply '×'
        case 0x00B7:
        case 0x2022: return {0x00,0x00,0x04,0x0E,0x04,0x00,0x00}; // middot / bullet
        case 0x00B0: return {0x06,0x09,0x09,0x06,0x00,0x00,0x00}; // degree
        case 0x00E9: return {0x02,0x04,0x0E,0x11,0x1F,0x10,0x0E}; // e-acute
        case 0x2192: return {0x00,0x04,0x02,0x1F,0x02,0x04,0x00}; // right arrow
        case 0x2190: return {0x00,0x04,0x08,0x1F,0x08,0x04,0x00}; // left arrow
        case 0x2191: return {0x04,0x0E,0x15,0x04,0x04,0x04,0x00}; // up arrow
        case 0x2193: return {0x00,0x04,0x04,0x04,0x15,0x0E,0x04}; // down arrow
        case 0x2026: return {0x00,0x00,0x00,0x00,0x00,0x00,0x15}; // ellipsis
        default:     return {0x1F,0x11,0x15,0x15,0x15,0x11,0x1F}; // tofu box
    }
}

} // namespace detail

struct FontAtlas {
    static constexpr std::int32_t kInitialSize = 1024;
    static constexpr std::int32_t kMaxSize = 2048;

    struct GlyphEntry {
        float u0 = 0.0f;
        float v0 = 0.0f;
        float u1 = 0.0f;
        float v1 = 0.0f;
        float xoff_norm = 0.0f; // normalized to px_height == 1.0
        float yoff_norm = 0.0f; // top of glyph relative to top of ascent (ascent + y0) / px_height
        float w_norm = 0.0f;
        float h_norm = 0.0f;
        float adv_norm = 0.0f;
        bool visible = false;
    };

    struct FontSlot {
        std::vector<std::uint8_t> ttf_bytes{};
        stbtt_fontinfo info{};
        bool valid_ttf = false;
        int raw_ascent = 800;
        int raw_descent = -200;
        int raw_line_gap = 0;
        float ascent_norm = 0.8f;
        float descent_norm = 0.2f;
    };

    std::int32_t atlas_size = kInitialSize;
    std::vector<std::uint8_t> pixels{};
    std::int32_t pen_x = 2;
    std::int32_t pen_y = 2;
    std::int32_t shelf_h = 0;

    bool dirty = false;
    bool reallocated = false;
    std::uint64_t generation = 1;
    std::int32_t dirty_x0 = 0;
    std::int32_t dirty_y0 = 0;
    std::int32_t dirty_x1 = 0;
    std::int32_t dirty_y1 = 0;

    static constexpr std::int32_t kRoleCount = 4;

    std::vector<FontSlot> slots{};
    std::array<bool, 4> role_attempted{};
    std::unordered_map<std::uint64_t, GlyphEntry> cache{};
    bool default_initialized = false;

    FontAtlas() {
        pixels.assign(static_cast<std::size_t>(atlas_size * atlas_size), 0u);
    }

    void clear_dirty() noexcept {
        dirty = false;
        reallocated = false;
        dirty_x0 = atlas_size;
        dirty_y0 = atlas_size;
        dirty_x1 = 0;
        dirty_y1 = 0;
    }

    void invalidate_atlas_cache() noexcept {
        cache.clear();
        pen_x = 2;
        pen_y = 2;
        shelf_h = 0;
        std::fill(pixels.begin(), pixels.end(), std::uint8_t{0});
        dirty = true;
        reallocated = true;
        ++generation;
        dirty_x0 = 0;
        dirty_y0 = 0;
        dirty_x1 = atlas_size;
        dirty_y1 = atlas_size;
    }

    [[nodiscard]] static auto extract_ascii_name(
        const stbtt_fontinfo& info,
        int platform_id, int encoding_id, int language_id, int name_id
    ) -> std::string {
        int len = 0;
        const char* raw = stbtt_GetFontNameString(&info, &len, platform_id, encoding_id, language_id, name_id);
        if (!raw || len <= 0) return {};
        std::string out;
        if (platform_id == 3) {
            for (int i = 1; i < len; i += 2) {
                char c = raw[i];
                if (c != 0) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }
        } else {
            for (int i = 0; i < len; ++i) {
                out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(raw[i]))));
            }
        }
        return out;
    }

    [[nodiscard]] static auto pick_ttc_face_index(const std::vector<std::uint8_t>& bytes, bool want_bold) noexcept -> int {
        if (!want_bold) return 0;
        const int count = stbtt_GetNumberOfFonts(bytes.data());
        if (count <= 1) return 0;
        int fallback_bold = -1;
        for (int i = 0; i < count; ++i) {
            const int off = stbtt_GetFontOffsetForIndex(bytes.data(), i);
            if (off < 0) continue;
            stbtt_fontinfo info{};
            if (!stbtt_InitFont(&info, bytes.data(), off)) continue;
            std::string sub = extract_ascii_name(info, 3, 1, 0x0409, 2);
            if (sub.empty()) sub = extract_ascii_name(info, 1, 0, 0, 2);
            if (sub.find("bold") == std::string::npos) continue;
            if (sub.find("italic") != std::string::npos || sub.find("oblique") != std::string::npos) continue;
            if (sub.find("condensed") == std::string::npos &&
                sub.find("light") == std::string::npos &&
                sub.find("black") == std::string::npos) {
                return i;
            }
            if (fallback_bold < 0) fallback_bold = i;
        }
        return fallback_bold >= 0 ? fallback_bold : 0;
    }

    [[nodiscard]] static auto parse_font_slot(
        std::vector<std::uint8_t> bytes,
        bool want_bold = false
    ) -> std::expected<FontSlot, cfire::Error> {
        if (bytes.size() < 16) {
            return cfire::make_error("font data is too small to be a valid TrueType/OpenType file");
        }
        const int face_idx = pick_ttc_face_index(bytes, want_bold);
        const int offset = stbtt_GetFontOffsetForIndex(bytes.data(), face_idx);
        FontSlot slot{};
        slot.ttf_bytes = std::move(bytes);
        if (offset < 0 || !stbtt_InitFont(&slot.info, slot.ttf_bytes.data(), offset)) {
            return cfire::make_error("failed to parse TrueType/OpenType font data");
        }
        slot.valid_ttf = true;
        stbtt_GetFontVMetrics(&slot.info, &slot.raw_ascent, &slot.raw_descent, &slot.raw_line_gap);
        const float em = static_cast<float>(std::max(1, slot.raw_ascent - slot.raw_descent));
        slot.ascent_norm = static_cast<float>(slot.raw_ascent) / em;
        slot.descent_norm = static_cast<float>(-slot.raw_descent) / em;
        return slot;
    }

    [[nodiscard]] auto load_font_bytes(std::vector<std::uint8_t> bytes) -> std::expected<std::int32_t, cfire::Error> {
        ensure_default_slot();
        auto slot = parse_font_slot(std::move(bytes), false);
        if (!slot) return std::unexpected(slot.error());
        std::int32_t id = static_cast<std::int32_t>(slots.size());
        slots.push_back(std::move(*slot));
        return id;
    }

    [[nodiscard]] auto load_font(const std::filesystem::path& path) -> std::expected<std::int32_t, cfire::Error> {
        auto bytes = cfire::fs::read_bytes(path);
        if (!bytes) return std::unexpected(bytes.error());
        return load_font_bytes(std::move(*bytes));
    }

    [[nodiscard]] auto set_role_font_bytes(FontRole role, std::vector<std::uint8_t> bytes) -> std::expected<void, cfire::Error> {
        ensure_role_table_allocated();
        const bool want_bold = (role == FontRole::Bold || role == FontRole::MonoBold);
        auto slot = parse_font_slot(std::move(bytes), want_bold);
        if (!slot) return std::unexpected(slot.error());
        const auto idx = static_cast<std::size_t>(font_role_id(role));
        slots[idx] = std::move(*slot);
        role_attempted[idx] = true;
        if (idx == 0) default_initialized = true;
        invalidate_atlas_cache();
        return {};
    }

    [[nodiscard]] auto set_role_font(FontRole role, const std::filesystem::path& path) -> std::expected<void, cfire::Error> {
        auto bytes = cfire::fs::read_bytes(path);
        if (!bytes) return std::unexpected(bytes.error());
        return set_role_font_bytes(role, std::move(*bytes));
    }

    void ensure_role_table_allocated() {
        if (slots.size() < static_cast<std::size_t>(kRoleCount)) {
            slots.resize(static_cast<std::size_t>(kRoleCount));
        }
    }

    void ensure_role_slot(std::int32_t role_idx) {
        ensure_role_table_allocated();
        if (role_idx < 0 || role_idx >= kRoleCount) role_idx = 0;
        const auto r = static_cast<std::size_t>(role_idx);
        if (role_attempted[r]) return;
        role_attempted[r] = true;
        if (r == 0) default_initialized = true;

        static constexpr std::array<std::array<const char*, 8>, 4> kRoleCandidates = {{
#if defined(__APPLE__)
            // 0 = Sans
            {"/System/Library/Fonts/SFNS.ttf", "/System/Library/Fonts/HelveticaNeue.ttc", "/System/Library/Fonts/Helvetica.ttc", "/Library/Fonts/Arial.ttf", "/System/Library/Fonts/Supplemental/Arial.ttf", nullptr, nullptr, nullptr},
            // 1 = Mono
            {"/System/Library/Fonts/SFNSMono.ttf", "/System/Library/Fonts/Menlo.ttc", "/System/Library/Fonts/Courier.ttc", "/System/Library/Fonts/Supplemental/Courier New.ttf", nullptr, nullptr, nullptr, nullptr},
            // 2 = Bold
            {"/System/Library/Fonts/HelveticaNeue.ttc", "/System/Library/Fonts/Helvetica.ttc", "/System/Library/Fonts/Supplemental/Arial Bold.ttf", "/System/Library/Fonts/SFNS.ttf", nullptr, nullptr, nullptr, nullptr},
            // 3 = MonoBold
            {"/System/Library/Fonts/Menlo.ttc", "/System/Library/Fonts/Supplemental/Courier New Bold.ttf", "/System/Library/Fonts/Courier.ttc", "/System/Library/Fonts/SFNSMono.ttf", nullptr, nullptr, nullptr, nullptr}
#elif defined(_WIN32)
            {"C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr},
            {"C:\\Windows\\Fonts\\consola.ttf", "C:\\Windows\\Fonts\\lucon.ttf", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr},
            {"C:\\Windows\\Fonts\\segoeuib.ttf", "C:\\Windows\\Fonts\\arialbd.ttf", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr},
            {"C:\\Windows\\Fonts\\consolab.ttf", "C:\\Windows\\Fonts\\courbd.ttf", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr}
#elif defined(__linux__)
            {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/truetype/freefont/FreeSans.ttf", nullptr, nullptr, nullptr},
            {"/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", "/usr/share/fonts/TTF/DejaVuSansMono.ttf", "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf", "/usr/share/fonts/truetype/ubuntu/UbuntuMono-R.ttf", "/usr/share/fonts/truetype/freefont/FreeMono.ttf", nullptr, nullptr, nullptr},
            {"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf", "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf", nullptr, nullptr, nullptr},
            {"/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSansMono-Bold.ttf", "/usr/share/fonts/truetype/liberation/LiberationMono-Bold.ttf", "/usr/share/fonts/truetype/ubuntu/UbuntuMono-B.ttf", "/usr/share/fonts/truetype/freefont/FreeMonoBold.ttf", nullptr, nullptr, nullptr}
#else
            {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr},
            {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr},
            {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr},
            {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr}
#endif
        }};

        const bool want_bold = (role_idx == 2 || role_idx == 3);
        std::error_code ec;
        for (const char* p : kRoleCandidates[r]) {
            if (!p) continue;
            if (!std::filesystem::is_regular_file(p, ec)) continue;
            auto b = cfire::fs::read_bytes(p);
            if (!b || b->size() < 16) continue;
            auto parsed = parse_font_slot(std::move(*b), want_bold);
            if (parsed) {
                slots[r] = std::move(*parsed);
                return;
            }
        }
    }

    void ensure_default_slot() {
        ensure_role_slot(0);
    }

    [[nodiscard]] auto resolve_slot_id(std::int32_t font_id) -> std::int32_t {
        ensure_role_slot(0);
        if (font_id >= 0 && font_id < kRoleCount) {
            ensure_role_slot(font_id);
            if (slots[static_cast<std::size_t>(font_id)].valid_ttf) {
                return font_id;
            }
            return 0;
        }
        if (font_id >= kRoleCount && static_cast<std::size_t>(font_id) < slots.size() &&
            slots[static_cast<std::size_t>(font_id)].valid_ttf) {
            return font_id;
        }
        return 0;
    }

    [[nodiscard]] auto measure_text(std::string_view text, float size_pt, std::int32_t font_id = 0) -> TextMetrics {
        const std::int32_t safe_fid = resolve_slot_id(font_id);
        const FontSlot& slot = get_slot(safe_fid);
        const float sz = std::max(1.0f, size_pt);
        TextMetrics tm{};
        tm.ascent = slot.ascent_norm * sz;
        tm.descent = slot.descent_norm * sz;
        tm.height = (slot.ascent_norm + slot.descent_norm) * sz;
        if (text.empty()) return tm;

        const std::int32_t px_bucket = quantize_px(sz);
        std::size_t pos = 0;
        std::uint32_t prev_cp = 0;
        float w = 0.0f;
        const float ttf_scale = slot.valid_ttf
            ? stbtt_ScaleForPixelHeight(&slot.info, sz)
            : 0.0f;
        while (pos < text.size()) {
            const std::uint32_t cp = detail::decode_utf8_next(text, pos);
            if (prev_cp != 0 && slot.valid_ttf) {
                w += static_cast<float>(stbtt_GetCodepointKernAdvance(&slot.info, static_cast<int>(prev_cp), static_cast<int>(cp))) * ttf_scale;
            }
            const GlyphEntry& g = ensure_glyph(safe_fid, px_bucket, cp);
            w += g.adv_norm * sz;
            prev_cp = cp;
        }
        tm.width = w;
        return tm;
    }

    [[nodiscard]] auto wrap_text(std::string_view text, float max_width, float size_pt, std::int32_t font_id = 0)
        -> std::vector<std::string>
    {
        std::vector<std::string> lines;
        if (text.empty()) {
            lines.emplace_back("");
            return lines;
        }
        const float limit = std::max(1.0f, max_width);
        std::string cur;
        std::size_t i = 0;
        while (i < text.size()) {
            if (text[i] == '\n') {
                lines.push_back(cur);
                cur.clear();
                ++i;
                continue;
            }
            while (i < text.size() && text[i] == ' ') ++i;
            std::size_t w_start = i;
            while (i < text.size() && text[i] != ' ' && text[i] != '\n') ++i;
            std::string word(text.substr(w_start, i - w_start));
            if (word.empty()) continue;
            if (cur.empty()) {
                cur = std::move(word);
            } else {
                std::string cand = cur + " " + word;
                if (measure_text(cand, size_pt, font_id).width <= limit) {
                    cur = std::move(cand);
                } else {
                    lines.push_back(std::move(cur));
                    cur = std::move(word);
                }
            }
        }
        if (!cur.empty() || lines.empty()) {
            lines.push_back(std::move(cur));
        }
        return lines;
    }

    void layout_glyphs(
        float x, float y, float size_pt, Align align, std::int32_t font_id,
        std::string_view text, const std::array<float, 4>& clip, Color col,
        std::vector<DrawCmd>& out_cmds
    ) {
        if (text.empty() || col.a <= 0.001f) return;
        const std::int32_t safe_fid = resolve_slot_id(font_id);
        const FontSlot& slot = get_slot(safe_fid);
        const float sz = std::max(1.0f, size_pt);
        const std::int32_t px_bucket = quantize_px(sz);
        const TextMetrics tm = measure_text(text, sz, safe_fid);

        float pen_x_pt = x;
        if (align == Align::Center) pen_x_pt -= tm.width * 0.5f;
        else if (align == Align::Right) pen_x_pt -= tm.width;

        const float ttf_scale = slot.valid_ttf
            ? stbtt_ScaleForPixelHeight(&slot.info, sz)
            : 0.0f;

        std::size_t pos = 0;
        std::uint32_t prev_cp = 0;
        while (pos < text.size()) {
            const std::uint32_t cp = detail::decode_utf8_next(text, pos);
            if (prev_cp != 0 && slot.valid_ttf) {
                pen_x_pt += static_cast<float>(stbtt_GetCodepointKernAdvance(&slot.info, static_cast<int>(prev_cp), static_cast<int>(cp))) * ttf_scale;
            }
            const GlyphEntry& g = ensure_glyph(safe_fid, px_bucket, cp);
            if (g.visible && g.w_norm > 0.0f && g.h_norm > 0.0f) {
                const float gx = pen_x_pt + g.xoff_norm * sz;
                const float gy = y + g.yoff_norm * sz;
                const float gw = g.w_norm * sz;
                const float gh = g.h_norm * sz;
                DrawCmd cmd = make_glyph_cmd(gx, gy, gw, gh, g.u0, g.v0, g.u1, g.v1, col, clip);
                if (clip_intersects(cmd)) {
                    out_cmds.push_back(cmd);
                }
            }
            pen_x_pt += g.adv_norm * sz;
            prev_cp = cp;
        }
    }

private:
    [[nodiscard]] auto get_slot(std::int32_t font_id) const -> const FontSlot& {
        if (font_id >= 0 && static_cast<std::size_t>(font_id) < slots.size()) {
            return slots[static_cast<std::size_t>(font_id)];
        }
        return slots[0];
    }

    [[nodiscard]] static auto quantize_px(float size_pt) noexcept -> std::int32_t {
        return std::clamp(static_cast<std::int32_t>(std::round(size_pt * 2.0f)), 14, 160);
    }

    [[nodiscard]] static auto make_key(std::int32_t font_id, std::int32_t px_h, std::uint32_t cp) noexcept -> std::uint64_t {
        std::uint64_t fid = static_cast<std::uint64_t>(std::max<std::int32_t>(0, font_id) & 0xFF);
        std::uint64_t px = static_cast<std::uint64_t>(px_h & 0xFFF);
        return (fid << 52) | (px << 40) | static_cast<std::uint64_t>(cp & 0xFFFFFFFFu);
    }

    void mark_dirty_rect(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) noexcept {
        if (!dirty) {
            dirty = true;
            dirty_x0 = x0;
            dirty_y0 = y0;
            dirty_x1 = x1;
            dirty_y1 = y1;
        } else {
            dirty_x0 = std::min(dirty_x0, x0);
            dirty_y0 = std::min(dirty_y0, y0);
            dirty_x1 = std::max(dirty_x1, x1);
            dirty_y1 = std::max(dirty_y1, y1);
        }
    }

    auto grow_atlas() -> bool {
        if (atlas_size >= kMaxSize) return false;
        const std::int32_t old_sz = atlas_size;
        const std::int32_t new_sz = kMaxSize;
        std::vector<std::uint8_t> next_px(static_cast<std::size_t>(new_sz * new_sz), 0u);
        for (std::int32_t y = 0; y < old_sz; ++y) {
            std::copy_n(
                pixels.data() + static_cast<std::size_t>(y * old_sz),
                static_cast<std::size_t>(old_sz),
                next_px.data() + static_cast<std::size_t>(y * new_sz)
            );
        }
        pixels = std::move(next_px);
        atlas_size = new_sz;
        for (auto& [k, entry] : cache) {
            (void)k;
            entry.u0 *= 0.5f;
            entry.v0 *= 0.5f;
            entry.u1 *= 0.5f;
            entry.v1 *= 0.5f;
        }
        reallocated = true;
        dirty = true;
        dirty_x0 = 0;
        dirty_y0 = 0;
        dirty_x1 = new_sz;
        dirty_y1 = new_sz;
        ++generation;
        return true;
    }

    auto allocate_region(std::int32_t w, std::int32_t h, std::int32_t& out_x, std::int32_t& out_y) -> bool {
        const std::int32_t pad = 2;
        if (pen_x + w + pad >= atlas_size) {
            pen_x = 2;
            pen_y += shelf_h + pad;
            shelf_h = 0;
        }
        if (pen_y + h + pad >= atlas_size) {
            if (!grow_atlas()) return false;
            if (pen_x + w + pad >= atlas_size) {
                pen_x = 2;
                pen_y += shelf_h + pad;
                shelf_h = 0;
            }
            if (pen_y + h + pad >= atlas_size) return false;
        }
        out_x = pen_x;
        out_y = pen_y;
        pen_x += w + pad;
        shelf_h = std::max(shelf_h, h);
        return true;
    }

    auto ensure_glyph(std::int32_t font_id, std::int32_t px_h, std::uint32_t cp) -> const GlyphEntry& {
        const std::int32_t safe_fid = resolve_slot_id(font_id);
        const std::uint64_t key = make_key(safe_fid, px_h, cp);
        if (auto it = cache.find(key); it != cache.end()) {
            return it->second;
        }

        const FontSlot& slot = slots[static_cast<std::size_t>(safe_fid)];
        const float px_f = static_cast<float>(px_h);
        GlyphEntry entry{};

        bool used_ttf = false;
        if (slot.valid_ttf) {
            const int gi = stbtt_FindGlyphIndex(&slot.info, static_cast<int>(cp));
            if (gi != 0 || cp == 0x20u) {
                used_ttf = true;
                const float scale = stbtt_ScaleForPixelHeight(&slot.info, px_f);
                int adv_raw = 0, lsb_raw = 0;
                stbtt_GetGlyphHMetrics(&slot.info, gi, &adv_raw, &lsb_raw);
                entry.adv_norm = (static_cast<float>(adv_raw) * scale) / px_f;

                int gx0 = 0, gy0 = 0, gx1 = 0, gy1 = 0;
                stbtt_GetGlyphBitmapBox(&slot.info, gi, scale, scale, &gx0, &gy0, &gx1, &gy1);
                const std::int32_t gw = gx1 - gx0;
                const std::int32_t gh = gy1 - gy0;
                if (gw > 0 && gh > 0) {
                    const std::int32_t cell_w = gw + 2;
                    const std::int32_t cell_h = gh + 2;
                    std::int32_t ax = 0, ay = 0;
                    if (allocate_region(cell_w, cell_h, ax, ay)) {
                        std::vector<std::uint8_t> bmp(static_cast<std::size_t>(gw * gh), 0u);
                        stbtt_MakeGlyphBitmap(&slot.info, bmp.data(), gw, gh, gw, scale, scale, gi);
                        for (std::int32_t r = 0; r < gh; ++r) {
                            std::copy_n(
                                bmp.data() + static_cast<std::size_t>(r * gw),
                                static_cast<std::size_t>(gw),
                                pixels.data() + static_cast<std::size_t>((ay + 1 + r) * atlas_size + (ax + 1))
                            );
                        }
                        const float inv_sz = 1.0f / static_cast<float>(atlas_size);
                        entry.u0 = static_cast<float>(ax) * inv_sz;
                        entry.v0 = static_cast<float>(ay) * inv_sz;
                        entry.u1 = static_cast<float>(ax + cell_w) * inv_sz;
                        entry.v1 = static_cast<float>(ay + cell_h) * inv_sz;
                        entry.xoff_norm = static_cast<float>(gx0 - 1) / px_f;
                        entry.yoff_norm = slot.ascent_norm + static_cast<float>(gy0 - 1) / px_f;
                        entry.w_norm = static_cast<float>(cell_w) / px_f;
                        entry.h_norm = static_cast<float>(cell_h) / px_f;
                        entry.visible = true;
                        mark_dirty_rect(ax, ay, ax + cell_w, ay + cell_h);
                    }
                }
            }
        }

        if (!used_ttf) {
            entry.adv_norm = 0.60f;
            if (cp != 0x20u && cp != '\t') {
                const auto rows = detail::fallback_glyph_rows(cp);
                const std::int32_t scale_up = std::max<std::int32_t>(1, px_h / 9);
                const std::int32_t gw = 5 * scale_up;
                const std::int32_t gh = 7 * scale_up;
                const std::int32_t cell_w = gw + 2;
                const std::int32_t cell_h = gh + 2;
                std::int32_t ax = 0, ay = 0;
                if (allocate_region(cell_w, cell_h, ax, ay)) {
                    for (std::int32_t ry = 0; ry < 7; ++ry) {
                        const std::uint8_t bits = rows[static_cast<std::size_t>(ry)];
                        for (std::int32_t rx = 0; rx < 5; ++rx) {
                            const bool on = ((bits >> (4 - rx)) & 1u) != 0u;
                            if (!on) continue;
                            for (std::int32_t dy = 0; dy < scale_up; ++dy) {
                                for (std::int32_t dx = 0; dx < scale_up; ++dx) {
                                    pixels[static_cast<std::size_t>((ay + 1 + ry * scale_up + dy) * atlas_size + (ax + 1 + rx * scale_up + dx))] = 255u;
                                }
                            }
                        }
                    }
                    const float inv_sz = 1.0f / static_cast<float>(atlas_size);
                    entry.u0 = static_cast<float>(ax) * inv_sz;
                    entry.v0 = static_cast<float>(ay) * inv_sz;
                    entry.u1 = static_cast<float>(ax + cell_w) * inv_sz;
                    entry.v1 = static_cast<float>(ay + cell_h) * inv_sz;
                    entry.xoff_norm = 0.04f;
                    entry.yoff_norm = 0.12f;
                    entry.w_norm = static_cast<float>(cell_w) / px_f;
                    entry.h_norm = static_cast<float>(cell_h) / px_f;
                    entry.visible = true;
                    mark_dirty_rect(ax, ay, ax + cell_w, ay + cell_h);
                }
            }
        }

        auto [ins, _] = cache.emplace(key, entry);
        return ins->second;
    }
};

} // namespace cfire::gfx
