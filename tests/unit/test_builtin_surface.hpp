#pragma once
// tests/unit/test_builtin_surface.hpp — Uniform builtin API and listener semantics regression tests.

#include "../test_harness.hpp"
#include "../../src/sema/builtin_methods.hpp"
#include "core/builtin_methods.hpp"
#include "core/math.hpp"

// `cfire fix --only cfire/RETIRED-API` rewrites every retired spelling into the new API, and nothing else.
void test_retired_api_migration_rewrites([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_retired_api_migration_rewrites");
    ScopedTempDir dir("cfire_api_migrate");
    auto file = dir.file("main.cf", R"(package main
import "core:str"
import "core:fs"
import "core:math"
import "core:sort"
import "core:sync"
import "core:net"
import "core:net/http"

type Box struct {
    v: i32
}

fn main() {
    raw := "  a,b,c  "
    t := str.trim(raw)
    parts := str.split(t, ",")
    up := str.to_upper(str.join(parts, "-"))
    joined := parts.join("-")
    out_p := raw.with_ext(".o")
    n := str.parse_i32("12") or 0
    m := "7".parse_i64() or 0
    c := math.clamp_i64(i64(n) + m, 0, 10)
    r := math.sqrt(2.0 * 8.0)
    s := math.checked_add(c, 5) or 0
    mut xs: []i32 = [3, 1, 2]
    sort.slice(mut xs)
    p := math.pi()
    k := xs.len
    e := xs.empty()
    ch := sync.make_channel[i32](4)
    mu := sync.make_mutex(0)
    lk := sync.new_mutex()
    w := make[own[Box]](Box{v: 1})
    mut rt := http.make_router()
    mut ln := net.listen_tcp_addr("127.0.0.1", 0) or { return }
    q := http.get_insecure("https://127.0.0.1:1/") or { return }
}
)");
    auto res = run_cfire(std::format("fix --only cfire/RETIRED-API \"{}\"", file.string()));
    require(res.exit_code == 0, std::format("cfire fix --only cfire/RETIRED-API exits 0, got: {}", res.output));
    auto fixed = cfire::build::read_file_text(file);
    require(fixed.has_value(), "migrated file readable");
    if (!fixed) return;
    const std::string want = R"(package main
import "core:fs"
import "core:math"
import "core:sync"
import "core:net"
import "core:net/http"

type Box struct {
    v: i32
}

fn main() {
    raw := "  a,b,c  "
    t := raw.trim()
    parts := t.split(",")
    up := str.join(parts, "-").to_upper()
    joined := str.join(parts, "-")
    out_p := fs.with_ext(raw, ".o")
    n := i32.parse("12") or 0
    m := i64.parse("7") or 0
    c := (i64(n) + m).clamp(0, 10)
    r := (2.0 * 8.0).sqrt()
    s := c.checked_add(5) or 0
    mut xs: []i32 = [3, 1, 2]
    xs.sort()
    p := math.PI
    k := xs.length()
    e := xs.is_empty()
    ch := make(sync.Channel[i32], 4)
    mu := make(sync.Mutex[i64], 0)
    lk := make(sync.Mutex[void])
    w := make(own[Box], Box{v: 1})
    mut rt := make(http.Router)
    mut ln := net.listen(0, "127.0.0.1") or { return }
    q := http.get("https://127.0.0.1:1/", verify_peer: false) or { return }
}
)";
    require(*fixed == want, std::format("migrated source matches the new API exactly, got:\n{}", *fixed));

    // A second run finds nothing left to migrate, and the result type-checks with no RETIRED-API errors.
    auto again = run_cfire(std::format("fix --only cfire/RETIRED-API \"{}\"", file.string()));
    require(again.output.contains("No fixes needed"), std::format("migration is idempotent, got: {}", again.output));
    auto check = run_cfire(std::format("check \"{}\"", file.string()));
    require(!check.output.contains("cfire/RETIRED-API"), std::format("migrated file has no retired spellings, got: {}", check.output));

    // `--only` leaves other fixes alone: a missing `try` stays an error the user must look at.
    auto neg = dir.file("neg.cf", "package main\nimport \"core:fs\"\nfn main() -> void! {\n    s := fs.read_text(\"a.txt\")\n    t := str.trim(s)\n}\n");
    (void)run_cfire(std::format("fix --only cfire/RETIRED-API \"{}\"", neg.string()));
    auto neg_txt = cfire::build::read_file_text(neg);
    require(neg_txt && neg_txt->contains("    s := fs.read_text(\"a.txt\")\n") && neg_txt->contains("t := s.trim()"),
        "--only applies just the requested codes (no 'try' inserted)");

    // Wrapper & getenv/cli contract migrations (`cli.try_parse`, `os.getenv_opt`, 2-arg `os.getenv`).
    auto wrap_file = dir.file("wrap.cf", R"(package main
import "core:cli"
import "core:os"

type Cfg struct {
    port: i32 = 8080 `cli:"--port,-p"`
}

fn main() {
    cfg := cli.try_parse[Cfg](cli.args()) or Cfg{}
    k := os.getenv_opt("CFIRE_KEY") or ""
    mode := os.getenv("CFIRE_MODE", "dev")
    _ = cfg
    _ = k
    _ = mode
}
)");
    auto wfix = run_cfire(std::format("fix --only cfire/RETIRED-API \"{}\"", wrap_file.string()));
    require(wfix.exit_code == 0, std::format("cfire fix wrapper migrations exit 0, got: {}", wfix.output));
    auto wfixed = cfire::build::read_file_text(wrap_file);
    require(wfixed.has_value(), "migrated wrapper file readable");
    if (wfixed) {
        require(wfixed->contains("cfg := cli.parse[Cfg](cli.args()).ignore_error() or Cfg{}"),
            std::format("cli.try_parse rewritten to cli.parse(...).ignore_error(), got:\n{}", *wfixed));
        require(wfixed->contains("k := os.getenv(\"CFIRE_KEY\") or \"\""),
            std::format("os.getenv_opt rewritten to os.getenv, got:\n{}", *wfixed));
        require(wfixed->contains("mode := (os.getenv(\"CFIRE_MODE\") or \"dev\")"),
            std::format("2-arg os.getenv rewritten to (os.getenv(k) or fb), got:\n{}", *wfixed));
        auto wchk = run_cfire(std::format("check \"{}\"", wrap_file.string()));
        require(wchk.exit_code == 0, std::format("migrated wrapper file type-checks cleanly, got:\n{}", wchk.output));
    }

    // Length & property spelling migrations (`.len()`, `.len`, `.length`, and `collections.Set` `.len()`).
    auto len_file = dir.file("len_forms.cf", R"(package main
import "core:collections"

fn main() {
    s := "abc"
    xs := [1, 2, 3]
    mut m := make(collections.Map[str, i64])
    m["a"] = 1
    mut set := make(collections.Set[i64])
    set.insert(1)
    a := s.len()
    b := s.len
    c := s.length
    d := xs.len()
    e := xs.length
    f := m.len()
    g := set.len()
    _ = a + b + c + d + e + f + g
}
)");
    auto lfix = run_cfire(std::format("fix --only cfire/RETIRED-API \"{}\"", len_file.string()));
    require(lfix.exit_code == 0, std::format("cfire fix length migrations exit 0, got: {}", lfix.output));
    auto lfixed = cfire::build::read_file_text(len_file);
    require(lfixed.has_value(), "migrated length file readable");
    if (lfixed) {
        const std::string want_len = R"(package main
import "core:collections"

fn main() {
    s := "abc"
    xs := [1, 2, 3]
    mut m := make(collections.Map[str, i64])
    m["a"] = 1
    mut set := make(collections.Set[i64])
    set.insert(1)
    a := s.length()
    b := s.length()
    c := s.length()
    d := xs.length()
    e := xs.length()
    f := m.length()
    g := set.length()
    _ = a + b + c + d + e + f + g
}
)";
        require(*lfixed == want_len, std::format("length migrations match expected output, got:\n{}", *lfixed));
        auto lchk = run_cfire(std::format("check \"{}\"", len_file.string()));
        require(lchk.exit_code == 0, std::format("migrated length file type-checks cleanly, got:\n{}", lchk.output));
    }

    // `.rune_count()` -> `.length()` and `.runes()` -> `.chars()` migrations.
    auto rune_file = dir.file("rune_forms.cf", R"(package main
fn main() {
    s := "héllo 🔥"
    n := s.rune_count()
    _ = n
    rs := s.runes()
    _ = rs.length()
}
)");
    auto rfix = run_cfire(std::format("fix --only cfire/RETIRED-API \"{}\"", rune_file.string()));
    require(rfix.exit_code == 0, std::format("cfire fix rune migrations exit 0, got: {}", rfix.output));
    auto rfixed = cfire::build::read_file_text(rune_file);
    require(rfixed.has_value(), "migrated rune file readable");
    if (rfixed) {
        const std::string want_rune = R"(package main
fn main() {
    s := "héllo 🔥"
    n := s.length()
    _ = n
    rs := s.chars()
    _ = rs.length()
}
)";
        require(*rfixed == want_rune, std::format("rune migrations match expected output, got:\n{}", *rfixed));
        auto rchk = run_cfire(std::format("check \"{}\"", rune_file.string()));
        require(rchk.exit_code == 0, std::format("migrated rune file type-checks cleanly, got:\n{}", rchk.output));
    }
    std::println("--- PASS: test_retired_api_migration_rewrites");
}

struct Wave3TrackAlloc {
    inline static std::size_t allocs = 0;
};
template <typename T>
struct Wave3CountingAlloc {
    using value_type = T;
    Wave3CountingAlloc() = default;
    template <typename U>
    constexpr Wave3CountingAlloc(const Wave3CountingAlloc<U>&) noexcept {}
    [[nodiscard]] T* allocate(std::size_t n) {
        ++Wave3TrackAlloc::allocs;
        return std::allocator<T>{}.allocate(n);
    }
    void deallocate(T* p, std::size_t n) noexcept { std::allocator<T>{}.deallocate(p, n); }
    template <typename U>
    bool operator==(const Wave3CountingAlloc<U>&) const noexcept { return true; }
};

// The table is the single source: runtime overloads behave as documented, including the UB-free edges.
void test_builtin_runtime_semantics([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_builtin_runtime_semantics ");
    namespace bm = cfire::bm;
    // Integers: checked/wrapping/saturating at the edges, euclidean division.
    constexpr auto i32min = std::numeric_limits<std::int32_t>::min();
    require(!bm::checked_abs(i32min).has_value() && bm::wrapping_abs(i32min) == i32min, "abs at MIN");
    require(!bm::checked_div(i32min, -1).has_value() && bm::saturating_div(i32min, -1) == std::numeric_limits<std::int32_t>::max(), "MIN / -1");
    require(bm::rem_euclid(-7, 3) == 2 && bm::div_euclid(-7, 3) == -3 && bm::rem_euclid(7, -3) == 1, "euclidean division");
    require(bm::rem_euclid(std::numeric_limits<std::int64_t>::min(), std::int64_t{-1}) == 0, "rem_euclid(MIN, -1) is 0, not UB");
    require(bm::saturating_add(std::uint8_t{250}, 10) == 255 && bm::saturating_sub(std::uint8_t{3}, 10) == 0, "saturating unsigned");
    require(bm::wrapping_mul(std::uint16_t{65535}, std::uint16_t{65535}) == 1, "wrapping_mul does not overflow through int promotion");
    require(bm::count_ones(std::uint32_t{0xF0}) == 4 && bm::leading_zeros(std::uint8_t{1}) == 7 && !bm::is_power_of_two(0) && bm::is_power_of_two(64), "bit queries");
    require(bm::pow(std::int64_t{2}, 10) == 1024, "integer pow");
    // Floats: NaN-aware min/max, signum of -0.0, fract.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    require(bm::min(nan, 3.0) == 3.0 && bm::max(2.0, nan) == 2.0 && std::signbit(bm::signum(-0.0)) && bm::fract(-2.75) == -0.75, "float edges");
    require(cfire::mod(5.5, 2.0) == 1.5 && std::isnan(cfire::mod(1.0, 0.0)), "float % is fmod");
    // str: views, optional code-point positions, UTF-8, SWAR/SIMD fast paths, and char methods.
    std::string s = "  héllo  ";
    require(bm::trim(s) == "héllo" && bm::index_of(s, std::string_view("l")) == std::optional<std::int64_t>{4} && !bm::index_of(s, std::string_view("z")), "trim / index_of");
    require(bm::index_of(std::string_view("abcabc"), std::string_view("b"), 2) == std::optional<std::int64_t>{4} && !bm::index_of(std::string_view("ab"), std::string_view("a"), 9), "index_of start");
    require(bm::length(std::string_view("héllo")) == 5 && bm::chars("hé") == std::vector<cfire::Char>{cfire::Char{'h'}, cfire::Char{0xE9u}}, "utf8 length & chars");
    require(bm::rune_count("héllo") == 5 && bm::runes("\xff" "a") == std::vector<std::uint32_t>{0xFFFD, 'a'}, "runes decode with U+FFFD");
    std::string long_ascii(129, 'a');
    require(cfire::utf8::is_ascii(long_ascii) && bm::length(long_ascii) == 129, "long SIMD/SWAR ASCII length");
    std::string long_u8 = long_ascii + "é🦀";
    require(!cfire::utf8::is_ascii(long_u8) && bm::length(long_u8) == 131, "long mixed ASCII + UTF-8 length");
    require(cfire::utf8::char_at(long_u8, 129, "t", 1) == cfire::Char{0xE9u} &&
            cfire::utf8::char_at(long_u8, 130, "t", 1) == cfire::Char{0x1F980u}, "long UTF-8 indexing");
    std::string mut_u8 = "hé🦀";
    cfire::str_set_at(mut_u8, 1, cfire::Char{'a'}, "t", 1);
    require(mut_u8 == "ha🦀" && bm::pop(mut_u8) == std::optional<cfire::Char>{cfire::Char{0x1F980u}} && mut_u8 == "ha", "in-place str_set_at & pop");
    bm::replace_range(mut_u8, 1, 2, "éllo");
    require(mut_u8 == "héllo" && bm::is_digit(cfire::Char{'7'}) && bm::len_utf8(cfire::Char{0x1F980u}) == 4, "replace_range & char helpers");
    require(bm::split_n("a=b=c", "=", 2) == std::vector<std::string>{"a", "b=c"} && bm::split("", ",") == std::vector<std::string>{""}, "split edges");
    require(bm::lines("a\r\nb\n") == std::vector<std::string>{"a", "b"}, "lines drops \\r and the final empty line");
    require(bm::strip_prefix(std::string_view("--x"), "--") == std::optional<std::string_view>{"x"} && !bm::strip_suffix(std::string_view("a.c"), ".cf"), "strip_*");
    require(bm::replace("a.b.c", ".", "-") == "a-b.c" && bm::replace_all("a.b.c", ".", "-") == "a-b-c" && bm::replace_all("x", "", "y") == "x", "replace");
    require(!cfire::bm::parse<std::uint8_t>("300", "u8").has_value() &&
            cfire::bm::parse<std::int32_t>(" -4 ", "i32").value_or(0) == -4 &&
            cfire::bm::parse<bool>("TRUE", "bool").value_or(false) == true, "T.parse");
    // Slices and maps.
    std::vector<int> xs{3, 1, 2};
    bm::sort(xs);
    require(bm::reversed(xs) == std::vector<int>{3, 2, 1}, "reversed copy");
    require(xs == std::vector<int>{1, 2, 3}, "reversed leaves receiver unchanged");
    require(bm::sorted(std::vector<int>{5, 2, 4}) == std::vector<int>{2, 4, 5}, "sorted rvalue fast path");
    require(bm::sorted_by(std::vector<int>{1, 3, 2}, [](int a, int b) { return a > b; }) == std::vector<int>{3, 2, 1}, "sorted_by rvalue");
    std::array<int, 3> arr{9, 1, 5};
    require(bm::sorted(arr) == std::vector<int>{1, 5, 9}, "sorted on fixed array");
    cfire::slice_ref<int> view(arr);
    require(bm::reversed(view) == std::vector<int>{5, 1, 9}, "reversed on slice_ref view");
    bm::extend(xs, xs);
    require(xs == std::vector<int>{1, 2, 3, 1, 2, 3}, "extend with itself copies first");
    require(bm::swap_remove(xs, 0) == 1 && xs.front() == 3 && bm::pop(xs) == std::optional<int>{2}, "swap_remove / pop");
    cfire::Map<std::string, int> m;
    require(!bm::insert(m, std::string("k"), 1) && bm::insert(m, std::string("k"), 2) == std::optional<int>{1} &&
            bm::remove(m, std::string("k")) == std::optional<int>{2} && !bm::remove(m, std::string("k")), "map insert/remove return previous");
    // Wave 3 (CF-277): .get, sort_by_key, sorted_by_key, map.entries, and zero-alloc lazy pipelines & reducers.
    {
        std::vector<int, Wave3CountingAlloc<int>> tracked_nums{{1, 2, 3, 4, 5, 6}};
        Wave3TrackAlloc::allocs = 0;
        auto pipe_res = bm::max(bm::map(bm::filter(tracked_nums, [](int x) { return x % 2 == 0; }), [](int x) { return x * 10; }));
        int loop_acc = 0;
        for (int y : bm::filter(tracked_nums, [](int x) { return x > 3; })) loop_acc += y;
        require(pipe_res == std::optional<int>{60} && loop_acc == 15 && Wave3TrackAlloc::allocs == 0,
                "lazy pipeline allocates zero vectors at runtime");
        struct Item { int id = 0; int score = 0; };
        std::vector<Item> items{{1, 30}, {2, 10}, {3, 20}};
        auto by_score = bm::sorted_by_key(items, [](const Item& it) { return it.score; });
        require(by_score[0].id == 2 && items[0].id == 1, "sorted_by_key preserves receiver");
        bm::sort_by_key(items, [](const Item& it) { return it.score; });
        require(items[0].id == 2 && items[2].id == 1, "sort_by_key sorts in place");
        require(bm::get(items, 1).has_value() && bm::get(items, 1)->id == 3 && !bm::get(items, -1).has_value() && !bm::get(items, 99).has_value(), "seq get");
        require(bm::get(std::string_view("a🦀b"), 1) == std::optional<cfire::Char>{cfire::Char{0x1F980u}} &&
                !bm::get(std::string_view("a🦀b"), -1).has_value() && !bm::get(std::string_view("a🦀b"), 3).has_value(), "str UTF-8 get");
        cfire::Map<std::string, int> hm;
        hm["b"] = 2;
        hm["a"] = 1;
        auto ents = bm::entries(hm);
        bm::sort_by_key(ents, [](const cfire::MapEntry<std::string, int>& e) { return e.key; });
        require(ents.size() == 2 && ents[0].key == "a" && ents[0].value == 1 && ents[1].key == "b" && ents[1].value == 2, "map entries");

        std::vector<int> nums{1, 2, 3, 4, 5, 6};
        std::size_t map_evals = 0;
        auto pipe = bm::filter(bm::map(nums, [&](int x) { ++map_evals; return x * 10; }), [](int y) { return y >= 40; });
        int loop_sum = 0;
        for (int y : pipe) loop_sum += y;
        require(loop_sum == 150 && map_evals == 6, "map().filter() evaluates map once per element");
        require(bm::sum(bm::filter(nums, [](int x) { return x % 2 == 0; })) == 12, "fused sum");
        require(bm::fold(bm::map(nums, [](int x) { return x * 2; }), 0, [](int a, int b) { return a + b; }) == 42, "fused fold");
        require(bm::min(bm::filter(nums, [](int x) { return x > 3; })) == std::optional<int>{4} &&
                bm::max(bm::filter(nums, [](int x) { return x < 5; })) == std::optional<int>{4} &&
                bm::count(bm::filter(nums, [](int x) { return x % 2 == 1; })) == 3 &&
                bm::any(nums, [](int x) { return x == 5; }) &&
                bm::all(nums, [](int x) { return x > 0; }) &&
                bm::first(bm::filter(nums, [](int x) { return x > 4; })) == std::optional<int>{5}, "fused reducers");

        // Zero intermediate heap allocation check in emitted C++ for chained lazy pipelines
        const std::string src = R"(package main
fn run_pipe(xs: []i64) -> i64 {
    a := xs.filter(|x| x > 1).map(|x| x * 2).max() or 0
    b := xs.filter(|x| x % 2 == 0).sum()
    c := xs.map(|x| x + 1).fold(0, |acc, x| acc + x)
    mut d: i64 = 0
    for v in xs.filter(|x| x > 2) {
        d += v
    }
    return a + b + c + d
}
)";
        auto pr = cfire::frontend::parse_source("zero_alloc_pipe.cf", src);
        require(pr.has_value(), "zero_alloc_pipe parses");
        if (pr) {
            auto ar = cfire::frontend::analyze(std::move(*pr));
            require(ar.has_value(), std::format("zero_alloc_pipe analyzes: {}", ar ? "" : ar.error()));
            if (ar) {
                std::string cpp = cfire::frontend::emit_cpp(*ar, false);
                require(!cpp.contains("cfire::bm::collect"), "chained lazy pipeline + reducers emit zero collect() calls");
                require(!cpp.contains("std::vector<"), "chained lazy pipeline emits zero intermediate std::vector types");
            }
        }
    }
    // math module.
    require(cfire::math::gcd(12, 18) == 6 && cfire::math::lcm(4, 6) == 12 && cfire::math::gcd(0, 0) == 0, "gcd / lcm");
    // Every table row that names a receiver kind has a summary and an example (the reference is generated from it),
    // and every example must parse cleanly and round-trip through the formatter (preventing doc-syntax drift).
    for (const auto& m2 : cfire::frontend::kBuiltinMethods) {
        require(!m2.summary.empty() && !m2.example.empty() && m2.recv != 0, std::format("table row '{}' is documented", m2.name));
        std::string ex(m2.example);
        for (std::size_t pos = 0; (pos = ex.find("{ ... }", pos)) != std::string::npos;) {
            ex.replace(pos, 7, "{}");
        }
        std::string stub = "package main\nfn _() {\n    " + ex + "\n}\n";
        auto parsed = cfire::frontend::parse_source("bm_example.cf", stub);
        require(parsed.has_value(), std::format("builtin example for '{}' parses: {}", m2.name, parsed ? "" : parsed.error().text()));
        auto f1 = cfire::fmt::format_source(stub, "bm_example.cf");
        require(f1.has_value(), std::format("builtin example for '{}' formats: {}", m2.name, f1 ? "" : f1.error()));
        if (f1) {
            auto f2 = cfire::fmt::format_source(*f1, "bm_example.cf");
            require(f2.has_value() && *f2 == *f1, std::format("builtin example for '{}' fmt is idempotent", m2.name));
            auto reparsed = cfire::frontend::parse_source("bm_example_fmt.cf", *f1);
            require(reparsed.has_value(), std::format("formatted builtin example for '{}' re-parses", m2.name));
        }
    }
    for (const auto& af : cfire::frontend::kBuiltinAssocFns) {
        require(!af.summary.empty() && !af.example.empty(), std::format("assoc row '{}.{}' is documented", af.owner, af.name));
        std::string stub = "package main\nfn _() {\n    " + std::string(af.example) + "\n}\n";
        auto parsed = cfire::frontend::parse_source("ba_example.cf", stub);
        require(parsed.has_value(), std::format("assoc example for '{}.{}' parses: {}", af.owner, af.name, parsed ? "" : parsed.error().text()));
        auto f1 = cfire::fmt::format_source(stub, "ba_example.cf");
        require(f1.has_value(), std::format("assoc example for '{}.{}' formats: {}", af.owner, af.name, f1 ? "" : f1.error()));
        if (f1) {
            auto f2 = cfire::fmt::format_source(*f1, "ba_example.cf");
            require(f2.has_value() && *f2 == *f1, std::format("assoc example for '{}.{}' fmt is idempotent", af.owner, af.name));
        }
    }
    std::println("--- PASS: test_builtin_runtime_semantics ");
}

void test_expr_closures_and_sequence_guards(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_expr_closures_and_sequence_guards");
    // 1. Parser + formatter round-trip matrix: expression-bodied closures vs bitwise `|`, logical `||`, match or-patterns.
    struct Case { const char* name; const char* src; };
    const Case matrix[] = {
        {"sort_by_expr", "package main\nfn main() {\n    xs.sort_by(|a,b|a.b>b.b)\n}\n"},
        {"zero_arg_expr", "package main\nfn main() {\n    f:=||42\n    g:=apply(||1+2)\n}\n"},
        {"typed_param_expr", "package main\nfn main() {\n    inc:=|x:i64|x+1\n    neg:=|x:i64|-x\n}\n"},
        {"nested_expr_closure", "package main\nfn main() {\n    add:=|a| |b|a+b\n}\n"},
        {"containers_and_return", "package main\nfn mk()->fn(i64)->i64{\n    arr:=[|x|x+1,|x|x*2]\n    s:=Pair{cmp:|a,b|a<b}\n    return |x|x+10\n}\n"},
        {"bitwise_and_logical_or", "package main\nfn main() {\n    m:=a|b|c\n    n:=(a)|b|c\n    ok:=p||q\n    match k {\n        A|B|C=>1\n        _=>|y|y+1\n    }\n}\n"},
        {"trailing_block_remains_block", "package main\nfn main() {\n    for_each(xs)|x|{\n        println(\"{}\",x)\n    }\n    scope.spawn()||{\n        println(\"hi\")\n    }\n}\n"},
    };
    for (const auto& c : matrix) {
        auto p1 = cfire::frontend::parse_source(c.name, c.src);
        require(p1.has_value(), std::format("parse '{}': {}", c.name, p1 ? "" : p1.error().text()));
        auto f1 = cfire::fmt::format_source(c.src, c.name);
        require(f1.has_value(), std::format("format '{}': {}", c.name, f1 ? "" : f1.error()));
        if (f1) {
            auto f2 = cfire::fmt::format_source(*f1, c.name);
            require(f2.has_value() && *f2 == *f1, std::format("format idempotent '{}'", c.name));
            auto p2 = cfire::frontend::parse_source(c.name, *f1);
            require(p2.has_value(), std::format("re-parse formatted '{}': {}", c.name, p2 ? "" : p2.error().text()));
        }
    }

    // `-> Ret` without `{ ... }` must still be rejected by the parser.
    auto bad_ret = cfire::frontend::parse_source("bad_ret_expr.cf",
        "package main\nfn main() {\n    f := |x: i32| -> i32 x + 1\n}\n");
    require(!bad_ret.has_value(), "expression closure with explicit -> Ret requires { ... } block");

    // 2. End-to-end execution of sorted(), sorted_by(), reversed(), and expression-bodied closures.
    std::string_view src = R"CF(package main
import "core:collections"
type Pair struct {
    a i64
    b i64
}
fn apply[T, U](x: T, f: fn(T) -> U) -> U {
    return f(x)
}
fn main() {
    mut freq := make(collections.Map[i64, Pair])
    freq[10] = Pair{a: 10, b: 1}
    freq[20] = Pair{a: 20, b: 5}
    freq[30] = Pair{a: 30, b: 3}
    top := freq.values().sorted_by(|a, b| a.b > b.b)
    assert(top.length() == 3 && top[0].a == 20 && top[1].a == 30 && top[2].a == 10, "sorted_by on rvalue")

    mut orig: []i64 = [4, 1, 3, 2]
    asc := orig.sorted()
    rev := orig.reversed()
    assert(orig[0] == 4 && asc[0] == 1 && asc[3] == 4 && rev[0] == 2 && rev[3] == 4, "sorted/reversed non-mutating")

    arr: [3]i64 = [9, 2, 7]
    arr_sorted := arr.sorted()
    assert(arr_sorted[0] == 2 && arr_sorted[2] == 9, "sorted on fixed array")

    v := apply[Pair, i64](Pair{a: 7, b: 42}, |p| p.b)
    assert(v == 42, "generic apply with expr closure")

    mut side: []i64 = []
    bump := |d: i64| side.push(d)
    bump(11)
    assert(side.length() == 1 && side[0] == 11, "void expr closure")
    println("ok:{}:{}:{}", top[0].a, asc[0], v)
}
)CF";
    auto ast = cfire::frontend::parse_source("expr_closures_e2e.cf", src);
    require(ast.has_value(), ast.has_value() ? "parse expr_closures_e2e.cf" : ast.error().text());
    if (ast) {
        auto chk = cfire::frontend::analyze(std::move(*ast));
        require(chk.has_value(), chk.has_value() ? "analyze expr_closures_e2e.cf" : chk.error());
        if (chk) {
            std::string cpp = cfire::frontend::emit_cpp(*chk);
            auto res = compile_and_run_cpp(cpp, rt_dir, "cfire_expr_closures_e2e");
            res.assert_ok("expr_closures_e2e execution");
            res.assert_contains("ok:20:1:42", "expr_closures_e2e stdout");
        }
    }
    std::println("--- PASS: test_expr_closures_and_sequence_guards");
}

// dual-stack listener, IPv6 peers, and invalid listen addresses are errors (not a bind to every interface).
void test_dual_stack_tcp_listener([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_dual_stack_tcp_listener");
    auto bad = cfire::net::listen(0, "not-an-ip");
    require(!bad.has_value(), "an invalid listen address is an error");
    auto ln = cfire::net::listen(0);
    require(ln.has_value() && ln->port() != 0, "wildcard listener binds");
    if (ln && ln->port() != 0) {
        auto c4 = cfire::net::connect("127.0.0.1", ln->port());
        auto s4 = ln->accept();
        require(c4.has_value() && s4.has_value() && s4->remote_addr() == "127.0.0.1", "IPv4 client is reported as plain IPv4");
        auto c6 = cfire::net::connect("::1", ln->port());
        if (c6) {  // hosts without an IPv6 loopback skip this half
            auto s6 = ln->accept();
            require(s6.has_value() && s6->remote_addr() == "::1", "IPv6 client address is reported");
        }
    }
    std::println("--- PASS: test_dual_stack_tcp_listener");
}
