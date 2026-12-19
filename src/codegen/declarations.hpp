// src/codegen/declarations.hpp — Out-of-line Emitter declaration & type lowering shard
namespace cfire::frontend {


    CFIRE_CG_INLINE auto Emitter::emit_cpp() -> std::string {
        emit_file();
        std::string out = buf_.str();
        if (out.contains("cfire::bm::") && !out.contains("#include \"core/builtin_methods.hpp\"")) {
            std::string needle = "#include \"cfire_prelude.hpp\"\n";
            if (auto pos = out.find(needle); pos != std::string::npos) {
                out.insert(pos + needle.size(), "#include \"core/builtin_methods.hpp\"\n");
            }
        }
        return out;
    }


    CFIRE_CG_INLINE void Emitter::init_imports() {
        std::unordered_map<std::string, std::size_t> fn_counts;
        for (const auto& fn : cf_.ast.functions) {
            if (!fn.receiver && !fn.is_static_method) fn_counts[fn.name]++;
        }
        for (const auto& [name, count] : fn_counts) {
            if (count > 1) colliding_fn_names_.insert(name);
        }
        std::unordered_map<std::string, std::size_t> gv_counts;
        for (const auto& gv : cf_.ast.global_vars) {
            gv_counts[gv.name]++;
        }
        for (const auto& [name, count] : gv_counts) {
            if (count > 1) colliding_gv_names_.insert(name);
        }
        for (const auto& imp : cf_.ast.imports) {
            if (imp.is_foreign()) continue;
            auto resolved = cfire::modules::resolve_import(imp.path);
            for (const auto& ck : resolved.core_keys) {
                used_core_.insert(ck);
            }
            if (imp.path == "core:cli") {
                used_core_.insert("cli");
            }
            if (resolved.is_core && !imp.alias.empty()) {
                auto colon = imp.path.rfind(':');
                auto slash = imp.path.rfind('/');
                std::size_t sep = std::string::npos;
                if (colon != std::string::npos && slash != std::string::npos) sep = std::max(colon, slash);
                else if (colon != std::string::npos) sep = colon;
                else sep = slash;
                std::string tail = (sep == std::string::npos) ? imp.path : imp.path.substr(sep + 1);
                core_aliases_[imp.alias] = tail;
            }
            if (resolved.is_vendor) {
                std::string alias = imp.alias.empty() ? resolved.vendor_key : imp.alias;
                used_vendor_[resolved.vendor_key] = alias;
                for (const auto& iv : resolved.implied_vendors) {
                    if (!used_vendor_.contains(iv)) {
                        used_vendor_[iv] = iv;
                    }
                }
            }
        }
    }


    [[nodiscard]] inline auto sanitize_pkg_unit_id(std::string_view pkg) -> std::string {
        if (pkg.empty()) return "main";
        std::string out;
        out.reserve(pkg.size());
        for (unsigned char c : pkg) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
                out.push_back(static_cast<char>(c));
            } else {
                out += std::format("_{:02x}", static_cast<unsigned int>(c));
            }
        }
        return out;
    }

    struct CppHeaderMeta {
        std::string path;
    };

    struct CollectedImportMeta {
        std::vector<std::string> link_tags;
        std::vector<std::string> defines;
        std::vector<CppHeaderMeta> cpp_headers;
        bool has_cpp_impl_define = false;
    };

    inline auto collect_import_meta(Emitter& em) -> CollectedImportMeta {
        CollectedImportMeta meta;
        auto add_unique = [](std::vector<std::string>& vec, std::string val) {
            if (std::find(vec.begin(), vec.end(), val) == vec.end()) {
                vec.push_back(std::move(val));
            }
        };

        for (const auto& imp : em.cf_.ast.imports) {
            if (imp.is_foreign()) {
                CppHeaderMeta header;
                header.path = imp.path;
                meta.cpp_headers.push_back(std::move(header));
                continue;
            }
            auto resolved = cfire::modules::resolve_import(imp.path);
            for (const auto& ck : resolved.core_keys) {
                em.used_core_.insert(ck);
            }
            if (imp.path == "core:cli") {
                em.used_core_.insert("cli");
            }
            for (const auto& def : resolved.defines) {
                if (def.contains("IMPLEMENTATION")) {
                    meta.has_cpp_impl_define = true;
                }
                add_unique(meta.defines, def);
            }
            for (const auto& lt : resolved.link_tags) {
                add_unique(meta.link_tags, lt);
            }
            if (resolved.is_core && !imp.alias.empty()) {
                auto colon = imp.path.rfind(':');
                auto slash = imp.path.rfind('/');
                std::size_t sep = std::string::npos;
                if (colon != std::string::npos && slash != std::string::npos) sep = std::max(colon, slash);
                else if (colon != std::string::npos) sep = colon;
                else sep = slash;
                std::string tail = (sep == std::string::npos) ? imp.path : imp.path.substr(sep + 1);
                em.core_aliases_[imp.alias] = tail;
            }
            if (resolved.is_vendor) {
                std::string alias = imp.alias.empty() ? resolved.vendor_key : imp.alias;
                em.used_vendor_[resolved.vendor_key] = alias;
                for (const auto& iv : resolved.implied_vendors) {
                    if (!em.used_vendor_.contains(iv)) {
                        em.used_vendor_[iv] = iv;
                    }
                }
            }
        }

        bool any_json_tag = false;
        for (const auto& [sname, tags] : em.cf_.struct_tags) {
            for (const auto& t : tags) {
                if (!t.json_key.empty()) { any_json_tag = true; break; }
            }
            if (any_json_tag) break;
        }
        if (any_json_tag && !em.used_core_.contains("json")) {
            em.used_core_.insert("json");
        }
        if (em.used_core_.contains("ai") || em.used_core_.contains("webui") || em.used_core_.contains("tako")) {
            em.used_core_.insert("json");
        }
        if (em.used_core_.contains("json")) {
            if (std::find(meta.defines.begin(), meta.defines.end(), "#define CFIRE_USE_SIMDJSON 1") == meta.defines.end()) {
                meta.defines.push_back("#define CFIRE_USE_SIMDJSON 1");
            }
            if (std::find(meta.link_tags.begin(), meta.link_tags.end(), "-lsimdjson") == meta.link_tags.end()) {
                meta.link_tags.push_back("-lsimdjson");
            }
        }
        return meta;
    }

    inline void emit_decls_types_and_globals(Emitter& em) {
        const auto& prog = *em.prog_;

        // 1. Emit Interfaces as C++20 `concept`s
        for (const auto& iface : prog.interfaces) {
            em.emit_interface(iface);
            em.writeln();
        }

        // Forward declare all structs & enums so recursive shared_ptr/pointers work
        for (const auto& ir_en : prog.enums) {
            const auto& en = ir_en.ast;
            if (!en.type_params.empty()) {
                em.writeln(std::format("{} struct {};", em.format_template_clause(en.type_params), en.name));
            } else {
                em.writeln(std::format("struct {};", en.name));
            }
        }
        for (const auto& ir_st : prog.structs) {
            const auto& st = ir_st.ast;
            if (!st.type_params.empty()) {
                em.writeln(std::format("{} struct {};", em.format_template_clause(st.type_params), st.name));
            } else {
                em.writeln(std::format("struct {};", st.name));
            }
        }
        if (!prog.structs.empty() || !prog.enums.empty()) em.writeln();

        // Emit Type Aliases after struct/enum forward declarations
        for (const auto& ir_ta : prog.type_aliases) {
            const auto& ta = ir_ta.ast;
            em.cur_pkg_ = ta.package_name;
            em.set_source_path(ta.source_path);
            if (ta.line > 0) em.emit_line_directive(ta.line);
            if (!ta.type_params.empty()) {
                em.writeln(em.format_template_clause(ta.type_params));
            }
            em.writeln(std::format("using {} = {};", ta.name, em.lower_owning_type(ta.target)));
            em.cur_pkg_.clear();
        }
        if (!prog.type_aliases.empty()) em.writeln();

        // Emit Structs & Enums in dependency-resolved topological order (preserving source order when independent)
        struct TypeItem {
            int line;
            bool is_enum;
            std::size_t idx;
            std::string name;
        };
        std::vector<TypeItem> items;
        for (std::size_t i = 0; i < prog.enums.size(); ++i) {
            items.push_back(TypeItem{prog.enums[i].ast.line, true, i, prog.enums[i].ast.name});
        }
        for (std::size_t i = 0; i < prog.structs.size(); ++i) {
            items.push_back(TypeItem{prog.structs[i].ast.line, false, i, prog.structs[i].ast.name});
        }
        std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) {
            return a.line < b.line;
        });

        std::unordered_map<std::string, std::size_t> name_to_item;
        for (std::size_t i = 0; i < items.size(); ++i) {
            name_to_item[items[i].name] = i;
        }
        std::unordered_map<std::string, const cfire::frontend::TypeRef*> alias_targets;
        for (const auto& ir_ta : prog.type_aliases) {
            alias_targets[ir_ta.ast.name] = &ir_ta.ast.target;
            if (auto p = ir_ta.ast.name.rfind('.'); p != std::string::npos) {
                alias_targets.try_emplace(ir_ta.ast.name.substr(p + 1), &ir_ta.ast.target);
            }
        }
        auto collect_type_deps = [&](const auto& self, const TypeRef& tr, std::vector<std::size_t>& deps, int depth) -> void {
            if (tr.is_ptr || tr.is_mut_ptr || !tr.smart_wrap.empty()) {
                return;
            }
            std::string clean = tr.name;
            if (auto dot_pos = clean.rfind('.'); dot_pos != std::string::npos) clean = clean.substr(dot_pos + 1);
            if (auto col_pos = clean.rfind("::"); col_pos != std::string::npos) clean = clean.substr(col_pos + 2);
            if (auto it = name_to_item.find(clean); it != name_to_item.end()) {
                deps.push_back(it->second);
            } else if (depth < 8) {
                auto ait = alias_targets.find(tr.name);
                if (ait == alias_targets.end()) ait = alias_targets.find(clean);
                if (ait != alias_targets.end()) {
                    self(self, *ait->second, deps, depth + 1);
                }
            }
            if (tr.elem_type) self(self, *tr.elem_type, deps, depth);
            if (tr.key_type) self(self, *tr.key_type, deps, depth);
            for (const auto& ta : tr.type_args) self(self, ta, deps, depth);
            for (const auto& tt : tr.tuple_types) self(self, tt, deps, depth);
        };

        std::vector<int> visit_state(items.size(), 0); // 0 = unvisited, 1 = visiting, 2 = emitted
        auto emit_item_dfs = [&](const auto& self, std::size_t k) -> void {
            if (visit_state[k] != 0) return;
            visit_state[k] = 1;
            std::vector<std::size_t> deps;
            if (items[k].is_enum) {
                for (const auto& v : prog.enums[items[k].idx].ast.variants) {
                    for (const auto& pt : v.payload_types) collect_type_deps(collect_type_deps, pt, deps, 0);
                }
            } else {
                for (const auto& fld : prog.structs[items[k].idx].ast.fields) {
                    collect_type_deps(collect_type_deps, fld.type, deps, 0);
                }
            }
            for (std::size_t d : deps) {
                if (d != k && visit_state[d] == 0) {
                    self(self, d);
                }
            }
            visit_state[k] = 2;
            if (items[k].is_enum) {
                em.emit_enum(prog.enums[items[k].idx]);
            } else {
                em.emit_struct(prog.structs[items[k].idx]);
            }
            em.writeln();
        };

        for (std::size_t k = 0; k < items.size(); ++k) {
            emit_item_dfs(emit_item_dfs, k);
        }

        // 4. Forward Declarations for Functions & Receiver Methods (before global vars so globals can reference functions)
        std::set<std::string> emitted_method_fallbacks;
        for (const auto& ir_fn : prog.functions) {
            const auto& fn = ir_fn.ast;
            if (fn.receiver && !emitted_method_fallbacks.contains(fn.name)) {
                emitted_method_fallbacks.insert(fn.name);
                em.writeln(std::format(
                    "template <typename Self, typename... Args> requires requires(Self&& s, Args&&... a) {{ std::forward<Self>(s).{0}(std::forward<Args>(a)...); }} inline auto cfire_method_{0}(Self&& s, Args&&... a) -> decltype(auto) {{ return std::forward<Self>(s).{0}(std::forward<Args>(a)...); }}",
                    fn.name));
                if (fn.name == "push") {
                    em.writeln("template <typename T, typename Arg> inline void cfire_method_push(std::vector<T>& s, Arg&& a) { cfire::vec_push(s, std::forward<Arg>(a)); }");
                } else if (fn.name == "pop") {
                    em.writeln("template <typename T> inline void cfire_method_pop(std::vector<T>& s) { s.pop_back(); }");
                }
            }
            em.emit_function_forward_decl(ir_fn);
        }
        for (const auto& mname : emitted_method_fallbacks) {
            em.writeln(std::format(
                "template <typename T, typename... Args> inline auto cfire_method_{0}(const std::shared_ptr<T>& s, Args&&... a) -> decltype(auto) {{ return cfire_method_{0}(*s, std::forward<Args>(a)...); }}",
                mname));
            em.writeln(std::format(
                "template <typename T, typename... Args> inline auto cfire_method_{0}(const std::unique_ptr<T>& s, Args&&... a) -> decltype(auto) {{ return cfire_method_{0}(*s, std::forward<Args>(a)...); }}",
                mname));
        }
        if (!prog.functions.empty()) em.writeln();

        // 5a. Emit Global / Package-level Variables
        for (const auto& ir_gv : prog.globals) {
            const auto& gv = ir_gv.ast;
            em.set_source_path(gv.source_path);
            if (gv.line > 0) em.emit_line_directive(gv.line);
            em.cur_pkg_ = gv.package_name;
            const cfire::ir::IrExprPtr* ir_val = ir_gv.value ? &ir_gv.value : nullptr;
            std::string type_str = gv.type ? em.lower_owning_type(*gv.type) : "";
            if (type_str.empty() && (!ir_val || !std::holds_alternative<cfire::ir::IrClosureExpr>((*ir_val)->node))) {
                if (auto lowered = em.lower_type_id(TypeId{gv.resolved_type_id}, Emitter::LowerContext::Value)) {
                    type_str = std::move(*lowered);
                }
            }
            if (type_str.empty() && ir_val) {
                if (const auto* arr_lit = std::get_if<cfire::ir::IrArrayLit>(&(*ir_val)->node); arr_lit && !arr_lit->elements.empty()) {
                    std::string inferred = em.infer_array_lit_cpp_type(*arr_lit);
                    if (!inferred.empty()) type_str = std::move(inferred);
                }
            }
            if (type_str.empty()) type_str = "auto";
            std::string mut_str = gv.is_mut ? "" : "const ";
            std::string gname;
            if (gv.is_stdlib && !gv.package_name.empty()) {
                gname = std::format("cfire_std_{}__{}", gv.package_name, em.sanitize_cpp_ident(gv.name));
            } else if (!gv.package_name.empty() && em.colliding_gv_names_.contains(gv.name)) {
                gname = std::format("cfire_pkg_{}__{}", gv.package_name, em.sanitize_cpp_ident(gv.name));
            } else {
                gname = em.sanitize_cpp_ident(gv.name);
            }
            if (ir_val) {
                em.writeln(std::format("inline {}{} {} = {};", mut_str, type_str, gname, em.emit_expr(*ir_val)));
            } else {
                em.writeln(std::format("inline {}{} {}{{}};", mut_str, type_str, gname));
            }
            em.cur_pkg_.clear();
        }
        if (!prog.globals.empty()) em.writeln();
    }

    template <typename EmitFn>
    inline void emit_guarded_define_with(std::string_view def, EmitFn&& emit_line) {
        std::string_view rest = def;
        if (rest.starts_with("#define")) {
            rest.remove_prefix(7);
            while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) {
                rest.remove_prefix(1);
            }
            std::size_t end = 0;
            while (end < rest.size() && rest[end] != ' ' && rest[end] != '\t' && rest[end] != '(') {
                ++end;
            }
            std::string_view macro = rest.substr(0, end);
            if (!macro.empty()) {
                emit_line(std::format("#ifndef {}", macro));
                emit_line(def);
                emit_line("#endif");
                return;
            }
        }
        emit_line(def);
    }

    inline void emit_pkg_decls_types_and_globals(Emitter& em, const std::string& target_pkg, const std::string& default_pkg) {
        const auto& ast = em.cf_.ast;
        const auto& prog = *em.prog_;
        auto item_pkg = [&](const std::string& p) -> std::string {
            return p.empty() ? default_pkg : p;
        };

        // 1. Interfaces as C++20 `concept`s
        for (const auto& iface : prog.interfaces) {
            if (item_pkg(iface.ast.package_name) != target_pkg) continue;
            em.emit_interface(iface);
            em.writeln();
        }

        // 2. Forward declare structs & enums in this package
        bool any_fwd = false;
        for (const auto& ir_en : prog.enums) {
            const auto& en = ir_en.ast;
            if (item_pkg(en.package_name) != target_pkg) continue;
            any_fwd = true;
            if (!en.type_params.empty()) {
                em.writeln(std::format("{} struct {};", em.format_template_clause(en.type_params), en.name));
            } else {
                em.writeln(std::format("struct {};", en.name));
            }
        }
        for (const auto& ir_st : prog.structs) {
            const auto& st = ir_st.ast;
            if (item_pkg(st.package_name) != target_pkg) continue;
            any_fwd = true;
            if (!st.type_params.empty()) {
                em.writeln(std::format("{} struct {};", em.format_template_clause(st.type_params), st.name));
            } else {
                em.writeln(std::format("struct {};", st.name));
            }
        }
        if (any_fwd) em.writeln();

        // 2b. Type aliases in this package
        bool any_ta = false;
        for (const auto& ir_ta : prog.type_aliases) {
            const auto& ta = ir_ta.ast;
            if (item_pkg(ta.package_name) != target_pkg) continue;
            any_ta = true;
            em.cur_pkg_ = ta.package_name;
            em.set_source_path(ta.source_path);
            if (ta.line > 0) em.emit_line_directive(ta.line);
            if (!ta.type_params.empty()) {
                em.writeln(em.format_template_clause(ta.type_params));
            }
            em.writeln(std::format("using {} = {};", ta.name, em.lower_owning_type(ta.target)));
            em.cur_pkg_.clear();
        }
        if (any_ta) em.writeln();

        // 3. Emit structs & enums in dependency-resolved topological order within this package
        auto norm_decl_src = [&](const std::string& s) -> std::string {
            const std::string& raw = s.empty() ? ast.path : s;
            if (raw.empty()) return {};
            std::error_code ec;
            auto canon = std::filesystem::weakly_canonical(std::filesystem::path(raw), ec);
            return (!ec && !canon.empty())
                ? canon.generic_string()
                : std::filesystem::path(raw).lexically_normal().generic_string();
        };
        struct TypeItem {
            std::string norm_src;
            int line;
            bool is_enum;
            std::size_t idx;
            std::string name;
        };
        std::vector<TypeItem> items;
        for (std::size_t i = 0; i < prog.enums.size(); ++i) {
            const auto& en = prog.enums[i].ast;
            if (item_pkg(en.package_name) != target_pkg) continue;
            items.push_back(TypeItem{norm_decl_src(en.source_path), en.line, true, i, en.name});
        }
        for (std::size_t i = 0; i < prog.structs.size(); ++i) {
            const auto& st = prog.structs[i].ast;
            if (item_pkg(st.package_name) != target_pkg) continue;
            items.push_back(TypeItem{norm_decl_src(st.source_path), st.line, false, i, st.name});
        }
        std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) {
            if (a.norm_src != b.norm_src) return a.norm_src < b.norm_src;
            return a.line < b.line;
        });

        std::unordered_map<std::string, std::size_t> name_to_item;
        for (std::size_t i = 0; i < items.size(); ++i) {
            name_to_item[items[i].name] = i;
        }
        std::unordered_map<std::string, const cfire::frontend::TypeRef*> alias_targets;
        for (const auto& ir_ta : prog.type_aliases) {
            alias_targets[ir_ta.ast.name] = &ir_ta.ast.target;
            if (auto p = ir_ta.ast.name.rfind('.'); p != std::string::npos) {
                alias_targets.try_emplace(ir_ta.ast.name.substr(p + 1), &ir_ta.ast.target);
            }
        }
        auto collect_type_deps = [&](const auto& self, const TypeRef& tr, std::vector<std::size_t>& deps, int depth) -> void {
            if (tr.is_ptr || tr.is_mut_ptr || !tr.smart_wrap.empty()) {
                return;
            }
            std::string clean = tr.name;
            if (auto dot_pos = clean.rfind('.'); dot_pos != std::string::npos) clean = clean.substr(dot_pos + 1);
            if (auto col_pos = clean.rfind("::"); col_pos != std::string::npos) clean = clean.substr(col_pos + 2);
            if (auto it = name_to_item.find(clean); it != name_to_item.end()) {
                deps.push_back(it->second);
            } else if (depth < 8) {
                auto ait = alias_targets.find(tr.name);
                if (ait == alias_targets.end()) ait = alias_targets.find(clean);
                if (ait != alias_targets.end()) {
                    self(self, *ait->second, deps, depth + 1);
                }
            }
            if (tr.elem_type) self(self, *tr.elem_type, deps, depth);
            if (tr.key_type) self(self, *tr.key_type, deps, depth);
            for (const auto& ta : tr.type_args) self(self, ta, deps, depth);
            for (const auto& tt : tr.tuple_types) self(self, tt, deps, depth);
        };

        std::vector<int> visit_state(items.size(), 0);
        auto emit_item_dfs = [&](const auto& self, std::size_t k) -> void {
            if (visit_state[k] != 0) return;
            visit_state[k] = 1;
            std::vector<std::size_t> deps;
            if (items[k].is_enum) {
                for (const auto& v : prog.enums[items[k].idx].ast.variants) {
                    for (const auto& pt : v.payload_types) collect_type_deps(collect_type_deps, pt, deps, 0);
                }
            } else {
                for (const auto& fld : prog.structs[items[k].idx].ast.fields) {
                    collect_type_deps(collect_type_deps, fld.type, deps, 0);
                }
            }
            for (std::size_t d : deps) {
                if (d != k && visit_state[d] == 0) {
                    self(self, d);
                }
            }
            visit_state[k] = 2;
            if (items[k].is_enum) {
                em.emit_enum(prog.enums[items[k].idx]);
            } else {
                em.emit_struct(prog.structs[items[k].idx]);
            }
            em.writeln();
        };

        for (std::size_t k = 0; k < items.size(); ++k) {
            emit_item_dfs(emit_item_dfs, k);
        }

        // 4. Forward declarations for functions & receiver methods in this package (ODR-guarded fallbacks)
        std::set<std::string> emitted_method_fallbacks;
        bool any_fn = false;
        for (const auto& ir_fn : prog.functions) {
            const auto& fn = ir_fn.ast;
            if (item_pkg(fn.package_name) != target_pkg) continue;
            if (fn.is_extern_c && !fn.is_pub) continue;
            any_fn = true;
            if (fn.receiver && !emitted_method_fallbacks.contains(fn.name)) {
                emitted_method_fallbacks.insert(fn.name);
                const std::string fb_guard = "CFIRE_METHOD_FALLBACK_" + sanitize_pkg_unit_id(fn.name);
                em.writeln(std::format("#ifndef {}", fb_guard));
                em.writeln(std::format("#define {} 1", fb_guard));
                em.writeln(std::format(
                    "template <typename Self, typename... Args> requires requires(Self&& s, Args&&... a) {{ std::forward<Self>(s).{0}(std::forward<Args>(a)...); }} inline auto cfire_method_{0}(Self&& s, Args&&... a) -> decltype(auto) {{ return std::forward<Self>(s).{0}(std::forward<Args>(a)...); }}",
                    fn.name));
                if (fn.name == "push") {
                    em.writeln("template <typename T, typename Arg> inline void cfire_method_push(std::vector<T>& s, Arg&& a) { cfire::vec_push(s, std::forward<Arg>(a)); }");
                } else if (fn.name == "pop") {
                    em.writeln("template <typename T> inline void cfire_method_pop(std::vector<T>& s) { s.pop_back(); }");
                }
                em.writeln("#endif");
            }
            em.emit_function_forward_decl(ir_fn);
        }
        for (const auto& mname : emitted_method_fallbacks) {
            const std::string ptr_guard = "CFIRE_METHOD_PTR_FALLBACK_" + sanitize_pkg_unit_id(mname);
            em.writeln(std::format("#ifndef {}", ptr_guard));
            em.writeln(std::format("#define {} 1", ptr_guard));
            em.writeln(std::format(
                "template <typename T, typename... Args> inline auto cfire_method_{0}(const std::shared_ptr<T>& s, Args&&... a) -> decltype(auto) {{ return cfire_method_{0}(*s, std::forward<Args>(a)...); }}",
                mname));
            em.writeln(std::format(
                "template <typename T, typename... Args> inline auto cfire_method_{0}(const std::unique_ptr<T>& s, Args&&... a) -> decltype(auto) {{ return cfire_method_{0}(*s, std::forward<Args>(a)...); }}",
                mname));
            em.writeln("#endif");
        }
        if (any_fn) em.writeln();

        // 5. Global / Package-level variables in this package
        bool any_gv = false;
        for (const auto& ir_gv : prog.globals) {
            const auto& gv = ir_gv.ast;
            if (item_pkg(gv.package_name) != target_pkg) continue;
            any_gv = true;
            em.set_source_path(gv.source_path);
            if (gv.line > 0) em.emit_line_directive(gv.line);
            em.cur_pkg_ = gv.package_name;
            const cfire::ir::IrExprPtr* ir_val = ir_gv.value ? &ir_gv.value : nullptr;
            std::string type_str = gv.type ? em.lower_owning_type(*gv.type) : "";
            if (type_str.empty() && (!ir_val || !std::holds_alternative<cfire::ir::IrClosureExpr>((*ir_val)->node))) {
                if (auto lowered = em.lower_type_id(TypeId{gv.resolved_type_id}, Emitter::LowerContext::Value)) {
                    type_str = std::move(*lowered);
                }
            }
            if (type_str.empty() && ir_val) {
                if (const auto* arr_lit = std::get_if<cfire::ir::IrArrayLit>(&(*ir_val)->node); arr_lit && !arr_lit->elements.empty()) {
                    std::string inferred = em.infer_array_lit_cpp_type(*arr_lit);
                    if (!inferred.empty()) type_str = std::move(inferred);
                }
            }
            if (type_str.empty()) type_str = "auto";
            std::string mut_str = gv.is_mut ? "" : "const ";
            std::string gname;
            if (gv.is_stdlib && !gv.package_name.empty()) {
                gname = std::format("cfire_std_{}__{}", gv.package_name, em.sanitize_cpp_ident(gv.name));
            } else if (!gv.package_name.empty() && em.colliding_gv_names_.contains(gv.name)) {
                gname = std::format("cfire_pkg_{}__{}", gv.package_name, em.sanitize_cpp_ident(gv.name));
            } else {
                gname = em.sanitize_cpp_ident(gv.name);
            }
            if (ir_val) {
                em.writeln(std::format("inline {}{} {} = {};", mut_str, type_str, gname, em.emit_expr(*ir_val)));
            } else {
                em.writeln(std::format("inline {}{} {}{{}};", mut_str, type_str, gname));
            }
            em.cur_pkg_.clear();
        }
        if (any_gv) em.writeln();

        // 6. Generic function & generic method bodies in this package
        for (const auto& ir_fn : prog.functions) {
            const auto& fn = ir_fn.ast;
            if (item_pkg(fn.package_name) != target_pkg) continue;
            if (!em.effective_type_params(fn).empty()) {
                em.emit_function(ir_fn);
                em.writeln();
            }
        }
    }

    CFIRE_CG_INLINE auto Emitter::emit_sharded() -> ShardedEmission {
        const auto& ast = cf_.ast;
        ShardedEmission sharded;
        CollectedImportMeta meta = collect_import_meta(*this);
        sharded.has_cpp_impl_define = meta.has_cpp_impl_define;

        struct ShardedStateGuard {
            Emitter& em;
            bool prev_non_inline;
            bool prev_suppress_lines;
            bool prev_emit_arb;
            ReflectEmitMode prev_refl_mode;
            std::optional<std::unordered_set<std::string>> prev_json_needed;
            explicit ShardedStateGuard(Emitter& e)
                : em(e),
                  prev_non_inline(e.sharded_non_inline_),
                  prev_suppress_lines(e.suppress_line_directives_),
                  prev_emit_arb(e.emit_arbitrary_reflection_),
                  prev_refl_mode(e.reflect_emit_mode_),
                  prev_json_needed(e.json_needed_types_) {}
            ~ShardedStateGuard() {
                em.sharded_non_inline_ = prev_non_inline;
                em.suppress_line_directives_ = prev_suppress_lines;
                em.emit_arbitrary_reflection_ = prev_emit_arb;
                em.reflect_emit_mode_ = prev_refl_mode;
                em.json_needed_types_ = std::move(prev_json_needed);
            }
        } state_guard(*this);

        const std::string default_pkg = ast.package_name.empty() ? std::string("main") : ast.package_name;
        auto item_pkg = [&](const std::string& p) -> std::string {
            return p.empty() ? default_pkg : p;
        };
        auto item_src = [&](const std::string& s) -> std::string {
            return s.empty() ? ast.path : s;
        };
        auto norm_src = [&](const std::string& s) -> std::string {
            std::string raw = item_src(s);
            if (raw.empty()) return {};
            std::error_code ec;
            auto canon = std::filesystem::weakly_canonical(std::filesystem::path(raw), ec);
            return (!ec && !canon.empty())
                ? canon.generic_string()
                : std::filesystem::path(raw).lexically_normal().generic_string();
        };

        bool has_user_main = false;
        std::string entry_pkg = default_pkg;
        std::string entry_src = norm_src(ast.path);
        for (const auto& fn : ast.functions) {
            if (fn.name == "main" && !fn.receiver) {
                has_user_main = true;
                entry_pkg = item_pkg(fn.package_name);
                entry_src = norm_src(fn.source_path);
                break;
            }
        }

        // Discover all packages in topological import order (dependencies first)
        std::vector<std::string> pkg_header_order;
        std::unordered_set<std::string> seen_pkgs;
        auto add_pkg_dfs = [&](const auto& self, const std::string& p) -> void {
            if (p.empty() || seen_pkgs.contains(p)) return;
            seen_pkgs.insert(p);
            if (auto it = ast.pkg_imports.find(p); it != ast.pkg_imports.end()) {
                std::vector<std::string> sorted_deps = it->second;
                std::sort(sorted_deps.begin(), sorted_deps.end());
                for (const auto& dep : sorted_deps) {
                    self(self, dep);
                }
            }
            pkg_header_order.push_back(p);
        };
        {
            std::vector<std::string> sorted_pkg_keys;
            sorted_pkg_keys.reserve(ast.pkg_imports.size());
            for (const auto& [p, _] : ast.pkg_imports) sorted_pkg_keys.push_back(p);
            std::sort(sorted_pkg_keys.begin(), sorted_pkg_keys.end());
            for (const auto& p : sorted_pkg_keys) add_pkg_dfs(add_pkg_dfs, p);
        }
        for (const auto& st : prog_->structs) add_pkg_dfs(add_pkg_dfs, item_pkg(st.ast.package_name));
        for (const auto& en : prog_->enums) add_pkg_dfs(add_pkg_dfs, item_pkg(en.ast.package_name));
        for (const auto& ifc : prog_->interfaces) add_pkg_dfs(add_pkg_dfs, item_pkg(ifc.ast.package_name));
        for (const auto& ta : prog_->type_aliases) add_pkg_dfs(add_pkg_dfs, item_pkg(ta.ast.package_name));
        for (const auto& gv : prog_->globals) add_pkg_dfs(add_pkg_dfs, item_pkg(gv.ast.package_name));
        std::unordered_set<std::string> stdlib_pkgs;
        for (const auto& st : prog_->structs) if (st.ast.is_stdlib) stdlib_pkgs.insert(item_pkg(st.ast.package_name));
        for (const auto& en : prog_->enums) if (en.ast.is_stdlib) stdlib_pkgs.insert(item_pkg(en.ast.package_name));
        for (const auto& ta : prog_->type_aliases) if (ta.ast.is_stdlib) stdlib_pkgs.insert(item_pkg(ta.ast.package_name));
        for (const auto& gv : prog_->globals) if (gv.ast.is_stdlib) stdlib_pkgs.insert(item_pkg(gv.ast.package_name));
        for (const auto& fn : prog_->functions) if (fn.ast.is_stdlib) stdlib_pkgs.insert(item_pkg(fn.ast.package_name));
        for (const auto& fn : prog_->functions) add_pkg_dfs(add_pkg_dfs, item_pkg(fn.ast.package_name));
        for (const auto& td : prog_->tests) add_pkg_dfs(add_pkg_dfs, item_pkg(td.ast.package_name));
        if (test_mode_ || !ast.tests.empty() || has_user_main) add_pkg_dfs(add_pkg_dfs, entry_pkg);
        if (pkg_header_order.empty()) add_pkg_dfs(add_pkg_dfs, default_pkg);

        // Compute per-package direct core modules, preprocessor defines, and C++ headers
        std::unordered_map<std::string, std::set<std::string>> pkg_core;
        std::unordered_map<std::string, std::vector<std::string>> pkg_defines;
        std::unordered_map<std::string, std::set<std::string>> pkg_cpp_hdrs;
        auto add_unique_vec = [](std::vector<std::string>& v, const std::string& s) {
            if (!s.empty() && std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
        };
        auto clean_cpp_inc = [](std::string s) {
            while (!s.empty() && (s.front() == '<' || s.front() == '"')) s.erase(s.begin());
            while (!s.empty() && (s.back() == '>' || s.back() == '"')) s.pop_back();
            return s;
        };
        for (const auto& [raw_p, paths] : ast.pkg_nonlocal_imports) {
            std::string p = item_pkg(raw_p);
            for (const auto& imp_path : paths) {
                auto resolved = cfire::modules::resolve_import(imp_path);
                for (const auto& ck : resolved.core_keys) {
                    if (ck != "str" && ck != "builtin_methods") pkg_core[p].insert(ck);
                }
                for (const auto& def : resolved.defines) {
                    add_unique_vec(pkg_defines[p], def);
                }
            }
        }
        for (const auto& [raw_p, paths] : ast.pkg_cpp_imports) {
            std::string p = item_pkg(raw_p);
            for (const auto& ch : paths) {
                std::string c = clean_cpp_inc(ch);
                if (!c.empty()) pkg_cpp_hdrs[p].insert(std::move(c));
            }
        }
        if (ast.pkg_nonlocal_imports.empty() && ast.pkg_cpp_imports.empty()) {
            // Fallback when AST was populated without `resolve_local_cf_imports`
            for (const auto& imp : ast.imports) {
                std::string p = item_pkg(imp.package_name);
                if (imp.is_foreign()) {
                    std::string c = clean_cpp_inc(imp.path);
                    if (!c.empty()) pkg_cpp_hdrs[p].insert(std::move(c));
                    continue;
                }
                auto resolved = cfire::modules::resolve_import(imp.path);
                for (const auto& ck : resolved.core_keys) {
                    if (ck != "str" && ck != "builtin_methods") pkg_core[p].insert(ck);
                }
                for (const auto& def : resolved.defines) {
                    add_unique_vec(pkg_defines[p], def);
                }
            }
        }

        // Group concrete functions AND tests 1:1 by (package, normalized source file path)
        struct UnitGroup {
            std::string pkg;
            std::string norm_source;
            std::string raw_source;
            std::vector<std::size_t> fn_indices;
            std::vector<std::size_t> test_indices;
            std::string uid;
            std::string body_cpp;
        };
        std::vector<UnitGroup> unit_groups;
        std::unordered_map<std::string, std::size_t> unit_group_map;
        auto ensure_unit_group = [&](const std::string& p, const std::string& src_raw) -> std::size_t {
            std::string src_n = norm_src(src_raw);
            std::string key = p + "\n" + src_n;
            if (auto it = unit_group_map.find(key); it != unit_group_map.end()) {
                return it->second;
            }
            std::size_t idx = unit_groups.size();
            unit_group_map[key] = idx;
            unit_groups.push_back(UnitGroup{p, std::move(src_n), item_src(src_raw), {}, {}, {}, {}});
            return idx;
        };

        for (std::size_t i = 0; i < ast.functions.size(); ++i) {
            const auto& fn = ast.functions[i];
            if (fn.name == "main" && !fn.receiver && test_mode_) {
                continue;
            }
            if (!effective_type_params(fn).empty()) {
                continue; // Generic functions & methods live inline in pkg_<id>.hpp
            }
            std::size_t gidx = ensure_unit_group(item_pkg(fn.package_name), fn.source_path);
            unit_groups[gidx].fn_indices.push_back(i);
        }
        for (std::size_t i = 0; i < ast.tests.size(); ++i) {
            const auto& td = ast.tests[i];
            std::size_t gidx = ensure_unit_group(item_pkg(td.package_name), td.source_path);
            unit_groups[gidx].test_indices.push_back(i);
        }
        if (has_user_main && !test_mode_) {
            (void)ensure_unit_group(entry_pkg, entry_src);
        }

        auto reset_buffer = [&]() {
            buf_.str("");
            buf_.clear();
            indent_ = 0;
            last_source_line_ = -1;
            source_path_ = cf_.ast.path;
            try_count_ = 0;
            defer_count_ = 0;
            hoisted_tries_.clear();
        };

        auto collect_dep_pkgs_dfs = [&](const std::string& upkg) -> std::vector<std::string> {
            std::unordered_set<std::string> visited_deps;
            std::vector<std::string> dep_pkgs;
            auto dfs = [&](const auto& self, const std::string& p) -> void {
                if (p.empty() || !visited_deps.insert(p).second) return;
                if (auto it = ast.pkg_imports.find(p); it != ast.pkg_imports.end()) {
                    std::vector<std::string> sorted_deps = it->second;
                    std::sort(sorted_deps.begin(), sorted_deps.end());
                    for (const auto& d : sorted_deps) {
                        self(self, d);
                    }
                }
                dep_pkgs.push_back(p);
            };
            dfs(dfs, upkg);
            return dep_pkgs;
        };

        auto short_path_hash = [](std::string_view s) -> std::string {
            std::uint64_t h = 0xcbf29ce484222325ULL;
            for (unsigned char c : s) {
                h ^= c;
                h *= 0x100000001b3ULL;
            }
            return std::format("{:08x}", static_cast<std::uint32_t>(h ^ (h >> 32)));
        };

        auto absorb_implicit_core = [&](const std::string& pkg, const std::string& code) {
            for (const auto& mod : used_core_) {
                if (mod == "str" || mod == "builtin_methods") continue;
                if (code.contains(std::format("cfire::{}::", mod))) {
                    pkg_core[pkg].insert(mod);
                }
            }
        };

        sharded_non_inline_ = true;
        emit_arbitrary_reflection_ = (test_mode_ || !ast.tests.empty());
        json_needed_types_ = json_support::compute_json_needed_types(cf_);

        // Step 2: Emit 1:1 per-file concrete translation unit bodies (and per-file test runners) first
        // so `used_core_` and `pkg_core` capture any implicit stdlib usages before emitting headers.
        std::vector<ShardedTestEntry> sharded_test_entries(ast.tests.size());
        std::unordered_set<std::string> used_unit_ids;
        suppress_line_directives_ = false;
        for (std::size_t gidx = 0; gidx < unit_groups.size(); ++gidx) {
            auto& ug = unit_groups[gidx];
            const std::string pkg_id = sanitize_pkg_unit_id(ug.pkg);
            std::string file_stem = ug.norm_source.empty()
                ? std::string("unit")
                : std::filesystem::path(ug.norm_source).stem().string();
            std::string uid = pkg_id + "__" + sanitize_pkg_unit_id(file_stem);
            if (!used_unit_ids.insert(uid).second) {
                uid = uid + "_" + short_path_hash(ug.norm_source);
                used_unit_ids.insert(uid);
            }
            ug.uid = uid;

            reset_buffer();
            const auto& idxs = ug.fn_indices;
            for (std::size_t k = 0; k < idxs.size(); ++k) {
                emit_function(prog_->functions[idxs[k]]);
                if (k + 1 < idxs.size() || !ug.test_indices.empty()) {
                    writeln();
                }
            }
            for (std::size_t lk = 0; lk < ug.test_indices.size(); ++lk) {
                const std::size_t ast_idx = ug.test_indices[lk];
                const std::string suffix = std::format("{}_{}", uid, lk);
                sharded_test_entries[ast_idx] = ShardedTestEntry{ast_idx, suffix};
                emit_test_decl(prog_->tests[ast_idx], suffix, true);
                if (lk + 1 < ug.test_indices.size()) {
                    writeln();
                }
            }
            ug.body_cpp = buf_.str();
            absorb_implicit_core(ug.pkg, ug.body_cpp);
            if (ug.body_cpp.contains("cfire::cli::")) pkg_core[ug.pkg].insert("cli");
        }

        // Step 3A: Generate `pkg_<id>.hpp` declarations without `#line` directives and with MetaOnly reflection.
        std::unordered_map<std::string, std::string> pkg_decl_bodies;
        suppress_line_directives_ = true;
        reflect_emit_mode_ = ReflectEmitMode::MetaOnly;
        for (const auto& pkg : pkg_header_order) {
            reset_buffer();
            emit_pkg_decls_types_and_globals(*this, pkg, default_pkg);
            std::string body = buf_.str();
            absorb_implicit_core(pkg, body);
            pkg_decl_bodies[pkg] = std::move(body);
        }

        // Step 3B: Emit `pkg_<id>.hpp` headers with package-scoped core:* and cpp headers.
        std::vector<CppHeader> pkg_headers;
        pkg_headers.reserve(pkg_header_order.size());
        for (const auto& pkg : pkg_header_order) {
            const std::string pkg_id = sanitize_pkg_unit_id(pkg);
            const std::string hdr_name = std::format("pkg_{}.hpp", pkg_id);
            reset_buffer();
            writeln("#pragma once");
            writeln("#include \"preamble.hpp\"");
            if (auto it = ast.pkg_imports.find(pkg); it != ast.pkg_imports.end()) {
                std::vector<std::string> sorted_deps = it->second;
                std::sort(sorted_deps.begin(), sorted_deps.end());
                for (const auto& dep : sorted_deps) {
                    if (dep == pkg) continue;
                    writeln(std::format("#include \"pkg_{}.hpp\"", sanitize_pkg_unit_id(dep)));
                }
            }
            {
                std::vector<std::string> sorted_defs = pkg_defines[pkg];
                std::sort(sorted_defs.begin(), sorted_defs.end());
                for (const auto& def : sorted_defs) {
                    emit_guarded_define_with(def, [&](std::string_view line) { writeln(line); });
                }
            }
            {
                std::set<std::string> core_hdrs;
                for (const auto& mod : pkg_core[pkg]) {
                    if (std::string hdr = cfire::modules::core_module_header(mod);
                        !hdr.empty() && hdr != "core/builtin_methods.hpp") {
                        core_hdrs.insert(std::move(hdr));
                    }
                }
                for (const auto& hdr : core_hdrs) {
                    writeln(std::format("#include \"{}\"", hdr));
                }
            }
            for (const auto& ch : pkg_cpp_hdrs[pkg]) {
                writeln(std::format("#include <{}>", ch));
            }
            if (pkg_decl_bodies[pkg].contains("std::variant<")) {
                writeln("#include <variant>");
            }
            if (pkg_decl_bodies[pkg].contains("std::filesystem::")) {
                writeln("#include <filesystem>");
            }
            if (pkg_decl_bodies[pkg].contains("cfire::async::")) {
                writeln("#include \"detail/cfire_async.hpp\"");
            }
            if (pkg_decl_bodies[pkg].contains("cfire::abi::") ||
                pkg_decl_bodies[pkg].contains("cfire_str_view") ||
                pkg_decl_bodies[pkg].contains("cfire_bytes_view") ||
                pkg_decl_bodies[pkg].contains("cfire_owned_") ||
                pkg_decl_bodies[pkg].contains("cfire_error") ||
                pkg_decl_bodies[pkg].contains("cfire_status_t") ||
                pkg_decl_bodies[pkg].contains("cfire_handle_t")) {
                writeln("#ifndef CFIRE_ABI_NO_SUBSYSTEM_HEADERS\n#define CFIRE_ABI_NO_SUBSYSTEM_HEADERS 1\n#endif");
                writeln("#include \"abi/cfire_abi_cpp.hpp\"");
            }
            writeln();
            buf_ << pkg_decl_bodies[pkg];
            pkg_headers.push_back(CppHeader{
                .id = "pkg_" + pkg_id,
                .pkg_name = pkg,
                .filename = hdr_name,
                .hpp = buf_.str(),
            });
        }

        // Step 3C: Generate per-package out-of-line heavy reflection headers (`pkg_<id>_reflect.hpp`)
        // and compilation units (`unit_<id>__reflect.cpp`) ONLY when non-empty.
        std::unordered_set<std::string> pkg_has_reflect;
        std::vector<CppHeader> reflect_headers;
        struct PkgReflectMeta {
            bool needs_json = false;
            bool needs_cli = false;
            bool needs_sqlite = false;
        };
        std::unordered_map<std::string, PkgReflectMeta> pkg_reflect_meta;

        for (const auto& pkg : pkg_header_order) {
            struct TypeDeclItem {
                std::string norm_s;
                int line;
                bool is_enum;
                std::size_t idx;
            };
            std::vector<TypeDeclItem> pkg_types;
            for (std::size_t i = 0; i < ast.enums.size(); ++i) {
                if (item_pkg(ast.enums[i].package_name) != pkg) continue;
                pkg_types.push_back(TypeDeclItem{norm_src(ast.enums[i].source_path), ast.enums[i].line, true, i});
            }
            for (std::size_t i = 0; i < ast.structs.size(); ++i) {
                if (item_pkg(ast.structs[i].package_name) != pkg) continue;
                pkg_types.push_back(TypeDeclItem{norm_src(ast.structs[i].source_path), ast.structs[i].line, false, i});
            }
            std::stable_sort(pkg_types.begin(), pkg_types.end(), [](const auto& a, const auto& b) {
                if (a.norm_s != b.norm_s) return a.norm_s < b.norm_s;
                return a.line < b.line;
            });
            if (pkg_types.empty()) continue;

            reflect_emit_mode_ = ReflectEmitMode::HeaderDeclsOnly;
            reset_buffer();
            for (const auto& ti : pkg_types) {
                if (ti.is_enum) emit_enum_reflection(prog_->enums[ti.idx]);
                else emit_struct_reflection(prog_->structs[ti.idx]);
            }
            std::string decl_body = buf_.str();
            if (decl_body.empty()) continue;

            reflect_emit_mode_ = ReflectEmitMode::UnitDefsOnly;
            reset_buffer();
            for (const auto& ti : pkg_types) {
                if (ti.is_enum) emit_enum_reflection(prog_->enums[ti.idx]);
                else emit_struct_reflection(prog_->structs[ti.idx]);
            }
            std::string def_body = buf_.str();
            if (def_body.empty()) continue;

            PkgReflectMeta rmeta;
            rmeta.needs_json = decl_body.contains("cfire::json::");
            rmeta.needs_cli = decl_body.contains("cfire::cli::");
            rmeta.needs_sqlite = decl_body.contains("cfire::sqlite::");
            pkg_reflect_meta[pkg] = rmeta;
            pkg_has_reflect.insert(pkg);

            const std::string pkg_id = sanitize_pkg_unit_id(pkg);
            const std::string reflect_hdr = std::format("pkg_{}_reflect.hpp", pkg_id);

            reset_buffer();
            writeln("#pragma once");
            writeln(std::format("#include \"pkg_{}.hpp\"", pkg_id));
            if (auto it = ast.pkg_imports.find(pkg); it != ast.pkg_imports.end()) {
                std::vector<std::string> sorted_deps = it->second;
                std::sort(sorted_deps.begin(), sorted_deps.end());
                for (const auto& dep : sorted_deps) {
                    if (dep != pkg && pkg_has_reflect.contains(dep)) {
                        writeln(std::format("#include \"pkg_{}_reflect.hpp\"", sanitize_pkg_unit_id(dep)));
                    }
                }
            }
            if (rmeta.needs_json) {
                emit_guarded_define_with("#define CFIRE_USE_SIMDJSON 1", [&](std::string_view line) { writeln(line); });
                writeln("#include \"core/json.hpp\"");
            }
            if (rmeta.needs_cli) writeln("#include \"core/cli.hpp\"");
            if (rmeta.needs_sqlite) writeln("#include \"core/sqlite.hpp\"");
            if (decl_body.contains("cfire::testing_detail::")) {
                writeln("#include \"cfire_test_runtime.hpp\"");
            }
            buf_ << decl_body;

            reflect_headers.push_back(CppHeader{
                .id = "pkg_" + pkg_id + "_reflect",
                .pkg_name = pkg,
                .filename = reflect_hdr,
                .hpp = buf_.str(),
            });

            // Collect transitive headers & PCH metadata for `unit_<pkg>__reflect.cpp`
            std::vector<std::string> dep_pkgs = collect_dep_pkgs_dfs(pkg);
            std::vector<std::string> r_dep_headers;
            r_dep_headers.push_back("preamble.hpp");
            std::set<std::string> r_mods;
            std::vector<std::string> r_defs;
            bool r_uses_cpp = false;
            for (const auto& dp : dep_pkgs) {
                r_dep_headers.push_back(std::format("pkg_{}.hpp", sanitize_pkg_unit_id(dp)));
                if (pkg_has_reflect.contains(dp)) {
                    r_dep_headers.push_back(std::format("pkg_{}_reflect.hpp", sanitize_pkg_unit_id(dp)));
                    const auto& dm = pkg_reflect_meta[dp];
                    if (dm.needs_json) {
                        r_mods.insert("json");
                        add_unique_vec(r_defs, "#define CFIRE_USE_SIMDJSON 1");
                    }
                    if (dm.needs_cli) r_mods.insert("cli");
                    if (dm.needs_sqlite) r_mods.insert("sqlite");
                }
                for (const auto& ck : pkg_core[dp]) r_mods.insert(ck);
                for (const auto& df : pkg_defines[dp]) add_unique_vec(r_defs, df);
                if (!pkg_cpp_hdrs[dp].empty()) r_uses_cpp = true;
            }
            std::sort(r_defs.begin(), r_defs.end());

            std::string r_cpp = std::format(
                "// Generated by cfire sharded reflection TU\n#include \"{}\"\n{}",
                reflect_hdr, def_body);
            std::string refl_uid = pkg_id + "__reflect";
            if (!used_unit_ids.insert(refl_uid).second) {
                refl_uid = pkg_id + "__reflect_" + short_path_hash(pkg);
                used_unit_ids.insert(refl_uid);
            }
            sharded.units.push_back(CppUnit{
                .id = refl_uid,
                .pkg_name = pkg,
                .source_path = "",
                .filename = std::format("unit_{}.cpp", refl_uid),
                .header_file = reflect_hdr,
                .dep_headers = std::move(r_dep_headers),
                .core_modules = std::vector<std::string>(r_mods.begin(), r_mods.end()),
                .defines = std::move(r_defs),
                .uses_cpp_headers = r_uses_cpp,
                .cpp = std::move(r_cpp),
            });
        }

        // Step 3D: Materialize regular 1:1 per-file CppUnits with minimal includes and exact dep metadata.
        for (auto& ug : unit_groups) {
            const std::string pkg_id = sanitize_pkg_unit_id(ug.pkg);
            const std::string pkg_hdr = std::format("pkg_{}.hpp", pkg_id);
            const std::vector<std::string> dep_pkgs = collect_dep_pkgs_dfs(ug.pkg);

            std::set<std::string> u_mods;
            std::vector<std::string> u_defs;
            bool u_uses_cpp = false;
            for (const auto& dp : dep_pkgs) {
                for (const auto& ck : pkg_core[dp]) u_mods.insert(ck);
                for (const auto& df : pkg_defines[dp]) add_unique_vec(u_defs, df);
                if (!pkg_cpp_hdrs[dp].empty()) u_uses_cpp = true;
            }
            const bool needs_refl =
                !ug.test_indices.empty() ||
                u_mods.contains("json") ||
                u_mods.contains("cli") ||
                u_mods.contains("sqlite") ||
                u_mods.contains("ai") ||
                u_mods.contains("webui") ||
                u_mods.contains("tako");

            std::vector<std::string> u_dep_headers;
            u_dep_headers.push_back("preamble.hpp");
            for (const auto& dp : dep_pkgs) {
                u_dep_headers.push_back(std::format("pkg_{}.hpp", sanitize_pkg_unit_id(dp)));
            }

            std::ostringstream hdr_inc;
            hdr_inc << "// Generated by cfire sharded codegen (1:1 per-file TU)\n";
            hdr_inc << std::format("#include \"{}\"\n", pkg_hdr);
            if (needs_refl) {
                for (const auto& dp : dep_pkgs) {
                    if (!pkg_has_reflect.contains(dp)) continue;
                    const std::string rh = std::format("pkg_{}_reflect.hpp", sanitize_pkg_unit_id(dp));
                    hdr_inc << std::format("#include \"{}\"\n", rh);
                    u_dep_headers.push_back(rh);
                    const auto& dm = pkg_reflect_meta[dp];
                    if (dm.needs_json) {
                        u_mods.insert("json");
                        add_unique_vec(u_defs, "#define CFIRE_USE_SIMDJSON 1");
                    }
                    if (dm.needs_cli) u_mods.insert("cli");
                    if (dm.needs_sqlite) u_mods.insert("sqlite");
                }
            }
            if (ug.body_cpp.contains("cfire::detail::run_main_guarded")) {
                hdr_inc << "#include \"detail/cfire_main.hpp\"\n";
            }
            if (ug.body_cpp.contains("cfire::async::")) {
                hdr_inc << "#include \"detail/cfire_async.hpp\"\n";
            }
            if (ug.body_cpp.contains("cfire::abi::") ||
                ug.body_cpp.contains("cfire_str_view") ||
                ug.body_cpp.contains("cfire_bytes_view") ||
                ug.body_cpp.contains("cfire_owned_") ||
                ug.body_cpp.contains("cfire_error") ||
                ug.body_cpp.contains("cfire_status_t") ||
                ug.body_cpp.contains("cfire_handle_t")) {
                hdr_inc << "#ifndef CFIRE_ABI_NO_SUBSYSTEM_HEADERS\n#define CFIRE_ABI_NO_SUBSYSTEM_HEADERS 1\n#endif\n";
                hdr_inc << "#include \"abi/cfire_abi_cpp.hpp\"\n";
            }
            {
                bool any_priv_ext = false;
                std::string prev_buf = buf_.str();
                reset_buffer();
                for (std::size_t idx : ug.fn_indices) {
                    const auto& fn_decl = prog_->functions[idx].ast;
                    if (fn_decl.is_extern_c && !fn_decl.is_pub) {
                        any_priv_ext = true;
                        emit_function_forward_decl(prog_->functions[idx]);
                    }
                }
                if (any_priv_ext) hdr_inc << "\n" << buf_.str();
                buf_.str(prev_buf);
            }
            if (ug.body_cpp.contains("cfire::cli::")) {
                hdr_inc << "#include \"core/cli.hpp\"\n";
            }
            if (!ug.test_indices.empty() || ug.body_cpp.contains("cfire::testing_detail::")) {
                hdr_inc << "#include \"cfire_test_runtime.hpp\"\n";
            }
            hdr_inc << "#if defined(_WIN32)\n#include \"detail/win32_clean_macros.hpp\"\n#ifdef interface\n#undef interface\n#endif\n#endif\n";
            hdr_inc << "\n";
            std::sort(u_defs.begin(), u_defs.end());

            sharded.units.push_back(CppUnit{
                .id = ug.uid,
                .pkg_name = ug.pkg,
                .source_path = ug.raw_source,
                .filename = std::format("unit_{}.cpp", ug.uid),
                .header_file = pkg_hdr,
                .dep_headers = std::move(u_dep_headers),
                .core_modules = std::vector<std::string>(u_mods.begin(), u_mods.end()),
                .defines = std::move(u_defs),
                .uses_cpp_headers = u_uses_cpp,
                .is_stdlib = (stdlib_pkgs.contains(ug.pkg) && ug.test_indices.empty()),
                .cpp = hdr_inc.str() + ug.body_cpp,
            });
        }

        // Step 3E: Emit dedicated lightweight `unit___test_main.cpp` when tests or `[auto]` checks run.
        suppress_line_directives_ = false;
        const auto auto_json_structs = collect_auto_json_structs(*prog_);
        if ((test_mode_ || !has_user_main) && (!prog_->tests.empty() || !auto_json_structs.empty())) {
            reset_buffer();
            set_source_path(ast.path);
            writeln("// Generated by cfire sharded test main TU");
            writeln("#include \"decls.hpp\"");
            writeln("#include \"detail/cfire_main.hpp\"");
            writeln("#include \"cfire_test_runtime.hpp\"");
            if (used_core_.contains("json")) {
                writeln("#ifndef CFIRE_USE_SIMDJSON\n#define CFIRE_USE_SIMDJSON 1\n#endif");
                writeln("#include \"core/json.hpp\"");
            }
            if (used_core_.contains("sqlite")) writeln("#include \"core/sqlite.hpp\"");
            if (used_core_.contains("sodium")) writeln("#include \"core/sodium.hpp\"");
            writeln("#if defined(_WIN32)");
            writeln("#include \"detail/win32_clean_macros.hpp\"");
            writeln("#ifdef interface");
            writeln("#undef interface");
            writeln("#endif");
            writeln("#endif");
            writeln();
            emit_sharded_test_main(*prog_, has_user_main, sharded_test_entries);

            std::vector<std::string> tm_dep_headers;
            tm_dep_headers.push_back("preamble.hpp");
            for (const auto& ph : pkg_headers) tm_dep_headers.push_back(ph.filename);
            for (const auto& rh : reflect_headers) tm_dep_headers.push_back(rh.filename);

            std::set<std::string> tm_mods;
            for (const auto& m : used_core_) {
                if (m != "str" && m != "builtin_methods") tm_mods.insert(m);
            }
            std::vector<std::string> tm_defs = meta.defines;
            std::sort(tm_defs.begin(), tm_defs.end());

            const std::string entry_norm = norm_src(ast.path);
            std::string runner_uid = std::format("__test_main_{}_{}",
                sanitize_pkg_unit_id(entry_pkg),
                short_path_hash(entry_norm.empty() ? entry_pkg : entry_norm));
            if (!used_unit_ids.insert(runner_uid).second) {
                runner_uid += "_" + short_path_hash(entry_pkg + "\n" + entry_norm);
                used_unit_ids.insert(runner_uid);
            }

            sharded.units.push_back(CppUnit{
                .id = runner_uid,
                .pkg_name = entry_pkg,
                .source_path = ast.path,
                .filename = "unit___test_main.cpp",
                .header_file = "decls.hpp",
                .dep_headers = std::move(tm_dep_headers),
                .core_modules = std::vector<std::string>(tm_mods.begin(), tm_mods.end()),
                .defines = std::move(tm_defs),
                .uses_cpp_headers = !meta.cpp_headers.empty(),
                .cpp = buf_.str(),
            });
        }

        reset_buffer();

        // Step 4: Build minimal, stable `preamble.hpp` (base runtime + builtin_methods only).
        std::ostringstream pre;
        if (!meta.link_tags.empty()) {
            std::string joined;
            for (std::size_t i = 0; i < meta.link_tags.size(); ++i) {
                if (i > 0) joined += " ";
                joined += meta.link_tags[i];
            }
            pre << std::format("// @cfire-link: {}\n", joined);
        }
        pre << "#pragma once\n";
        pre << "#include \"cfire_prelude.hpp\"\n";
        pre << "#include \"core/builtin_methods.hpp\"\n";
        pre << "#if defined(_WIN32)\n#include \"detail/win32_clean_macros.hpp\"\n#ifdef interface\n#undef interface\n#endif\n#endif\n";

        sharded.preamble_hpp = pre.str();
        sharded.headers.push_back(CppHeader{
            .id = "preamble",
            .pkg_name = "",
            .filename = "preamble.hpp",
            .hpp = sharded.preamble_hpp,
        });
        std::ostringstream umbrella;
        umbrella << "#pragma once\n#include \"preamble.hpp\"\n";
        for (auto& ph : pkg_headers) {
            umbrella << std::format("#include \"{}\"\n", ph.filename);
            sharded.headers.push_back(std::move(ph));
        }
        for (auto& rh : reflect_headers) {
            umbrella << std::format("#include \"{}\"\n", rh.filename);
            sharded.headers.push_back(std::move(rh));
        }
        sharded.decls_hpp = umbrella.str();
        return sharded;
    }

    CFIRE_CG_INLINE void Emitter::emit_file() {
        CollectedImportMeta meta = collect_import_meta(*this);
        emit_arbitrary_reflection_ = (test_mode_ || !prog_->tests.empty());

        bool has_user_main = false;
        for (const auto& ir_fn : prog_->functions) {
            if (ir_fn.ast.name == "main" && !ir_fn.ast.receiver) {
                has_user_main = true;
                break;
            }
        }

        const std::string saved_prefix = buf_.str();
        buf_.str("");
        buf_.clear();

        emit_decls_types_and_globals(*this);

        // 5b. Emit Functions & Receiver Methods
        for (std::size_t i = 0; i < prog_->functions.size(); ++i) {
            const auto& ir_fn = prog_->functions[i];
            if (ir_fn.ast.name == "main" && !ir_fn.ast.receiver && test_mode_) {
                continue; // Omit user main when compiling in `cfire test` mode
            }
            emit_function(ir_fn);
            if (i + 1 < prog_->functions.size() || !prog_->tests.empty()) writeln();
        }

        // 5. Emit `test "..."`, `fuzz "..."`, `bench "..."`, and `[auto]` Invariant Blocks & Test Harness Runner
        emit_test_runner(*prog_, has_user_main);

        const std::string body = buf_.str();
        buf_.str("");
        buf_.clear();
        buf_ << saved_prefix;

        if (!meta.link_tags.empty()) {
            std::string joined;
            for (std::size_t i = 0; i < meta.link_tags.size(); ++i) {
                if (i > 0) joined += " ";
                joined += meta.link_tags[i];
            }
            writeln(std::format("// @cfire-link: {}", joined));
        }
        for (const auto& d : meta.defines) writeln(d);
        writeln("#include \"cfire_prelude.hpp\"");
        if (!prog_->enums.empty() || body.contains("std::variant<")) {
            writeln("#include <variant>");
        }
        if (body.contains("cfire::async::")) {
            writeln("#include \"detail/cfire_async.hpp\"");
        }
        if (body.contains("cfire::abi::") ||
            body.contains("cfire_str_view") ||
            body.contains("cfire_bytes_view") ||
            body.contains("cfire_owned_") ||
            body.contains("cfire_error") ||
            body.contains("cfire_status_t") ||
            body.contains("cfire_handle_t")) {
            writeln("#ifndef CFIRE_ABI_NO_SUBSYSTEM_HEADERS\n#define CFIRE_ABI_NO_SUBSYSTEM_HEADERS 1\n#endif");
            writeln("#include \"abi/cfire_abi_cpp.hpp\"");
        }
        if (body.contains("cfire::detail::run_main_guarded") || body.contains("cfire::detail::set_filtered_process_args")) {
            writeln("#include \"detail/cfire_main.hpp\"");
        }
        if (test_mode_ || !prog_->tests.empty() || body.contains("cfire::testing_detail::")) {
            writeln("#include \"cfire_test_runtime.hpp\"");
        }
        if (!used_core_.empty() || body.contains("cfire::cli::")) {
            std::set<std::string> core_headers;
            for (const auto& mod : used_core_) {
                if (std::string hdr = cfire::modules::core_module_header(mod); !hdr.empty()) {
                    core_headers.insert(std::move(hdr));
                }
            }
            if (body.contains("cfire::cli::")) {
                core_headers.insert("core/cli.hpp");
            }
            for (const auto& hdr : core_headers) {
                writeln(std::format("#include \"{}\"", hdr));
            }
        }
        for (const auto& h : meta.cpp_headers) {
            std::string clean = h.path;
            while (!clean.empty() && (clean.front() == '<' || clean.front() == '"')) clean.erase(clean.begin());
            while (!clean.empty() && (clean.back() == '>' || clean.back() == '"')) clean.pop_back();
            writeln(std::format("#include <{}>", clean));
        }
        writeln("#if defined(_WIN32)");
        writeln("#include \"detail/win32_clean_macros.hpp\"");
        writeln("#ifdef interface");
        writeln("#undef interface");
        writeln("#endif");
        writeln("#endif");
        writeln();

        buf_ << body;
    }


    CFIRE_CG_INLINE void Emitter::emit_interface(const cfire::ir::IrInterfaceDecl& ir_iface) {
        const auto& iface = ir_iface.ast;
        writeln(std::format("// Interface '{}' -> C++20 concept", iface.name));
        writeln(std::format("template <typename T>"));
        writeln(std::format("concept {} = true;", iface.name));
    }


    CFIRE_CG_INLINE void Emitter::emit_enum(const cfire::ir::IrEnumDecl& ir_en) {
        const auto& en = ir_en.ast;
        set_source_path(en.source_path);
        if (en.line > 0) emit_line_directive(en.line);
        if (!en.type_params.empty()) {
            writeln(format_template_clause(en.type_params));
        }
        writeln(std::format("struct {} {{", en.name));
        ++indent_;
        const std::string self = en.type_params.empty() ? en.name : en.name + "<" + [&] {
            std::string a;
            for (std::size_t i = 0; i < en.type_params.size(); ++i) a += (i ? ", " : "") + en.type_params[i].name;
            return a;
        }() + ">";
        const TypeCapabilities& ecaps = ir_en.caps;
        std::vector<std::string> var_types;
        for (const auto& v : en.variants) {
            writeln(std::format("struct _{} {{", v.name));
            ++indent_;
            std::string ctor_params;
            std::string ctor_inits;
            std::string def_inits;
            for (std::size_t i = 0; i < v.payload_types.size(); ++i) {
                std::string ptype = lower_owning_type(v.payload_types[i]);
                writeln(std::format("{} _{};", ptype, i));
                if (i > 0) {
                    ctor_params += ", ";
                    ctor_inits += ", ";
                    def_inits += ", ";
                }
                ctor_params += std::format("{} a{}", ptype, i);
                ctor_inits += std::format("_{0}(std::move(a{0}))", i);
                def_inits += std::format("_{}{{}}", i);
            }
            if (!v.payload_types.empty()) {
                writeln(std::format("_{}() : {} {{}}", v.name, def_inits));
                writeln(std::format("explicit _{}({}) : {} {{}}", v.name, ctor_params, ctor_inits));
            }
            if (ecaps.equatable) {
                writeln(std::format("bool operator==(const _{}&) const = default;", v.name));
            }
            if (ecaps.ordered) {
                writeln(std::format("auto operator<=>(const _{}&) const = default;", v.name));
            }
            --indent_;
            writeln("};");
            var_types.push_back("_" + v.name);
        }

        std::string vlist;
        for (std::size_t i = 0; i < var_types.size(); ++i) {
            if (i > 0) vlist += ", ";
            vlist += var_types[i];
        }
        writeln(std::format("std::variant<{}> _v;", vlist));
        if (ecaps.equatable) {
            writeln(std::format("bool operator==(const {}&) const = default;", en.name));
        }
        if (ecaps.ordered) {
            writeln(std::format("auto operator<=>(const {}&) const = default;", en.name));
        }
        if (ecaps.hashable) {
            std::string reqs = "true";
            std::string body;
            bool first_payload = true;
            for (const auto& v : en.variants) {
                if (v.payload_types.empty()) continue;
                for (std::size_t i = 0; i < v.payload_types.size(); ++i) {
                    reqs += std::format(" && cfire::detail::key_hashable<std::remove_cvref_t<decltype(std::declval<const typename S::_{}&>()._{})>>", v.name, i);
                }
                body += std::format(" {} (const auto* _p = std::get_if<_{}>(&_v)) {{", first_payload ? "if" : "else if", v.name);
                first_payload = false;
                for (std::size_t i = 0; i < v.payload_types.size(); ++i) {
                    body += std::format(" cfire::detail::hash_field(seed, _p->_{});", i);
                }
                body += " }";
            }
            writeln(std::format("template <typename S = {}> requires({}) [[nodiscard]] auto cfire_hash() const -> std::size_t {{ std::size_t seed = _v.index();{} return seed; }}",
                                self, reqs, body));
        }

        // Explicit integer conversion operators
        writeln("explicit operator std::int8_t() const noexcept { return static_cast<std::int8_t>(_v.index()); }");
        writeln("explicit operator std::int16_t() const noexcept { return static_cast<std::int16_t>(_v.index()); }");
        writeln("explicit operator std::int32_t() const noexcept { return static_cast<std::int32_t>(_v.index()); }");
        writeln("explicit operator std::int64_t() const noexcept { return static_cast<std::int64_t>(_v.index()); }");
        writeln("explicit operator std::uint8_t() const noexcept { return static_cast<std::uint8_t>(_v.index()); }");
        writeln("explicit operator std::uint16_t() const noexcept { return static_cast<std::uint16_t>(_v.index()); }");
        writeln("explicit operator std::uint32_t() const noexcept { return static_cast<std::uint32_t>(_v.index()); }");
        writeln("explicit operator std::uint64_t() const noexcept { return static_cast<std::uint64_t>(_v.index()); }");
        writeln("template <typename T> requires (std::is_integral_v<T> && !std::is_same_v<T, bool> && !std::is_same_v<T, std::int8_t> && !std::is_same_v<T, std::int16_t> && !std::is_same_v<T, std::int32_t> && !std::is_same_v<T, std::int64_t> && !std::is_same_v<T, std::uint8_t> && !std::is_same_v<T, std::uint16_t> && !std::is_same_v<T, std::uint32_t> && !std::is_same_v<T, std::uint64_t>)");
        writeln("explicit operator T() const noexcept { return static_cast<T>(_v.index()); }");
        writeln("[[nodiscard]] auto to_i32() const noexcept -> std::int32_t { return static_cast<std::int32_t>(_v.index()); }");
        writeln("[[nodiscard]] auto to_i64() const noexcept -> std::int64_t { return static_cast<std::int64_t>(_v.index()); }");

        // String representation
        writeln("[[nodiscard]] auto to_string() const -> std::string_view {");
        ++indent_;
        writeln("switch (_v.index()) {");
        for (std::size_t i = 0; i < en.variants.size(); ++i) {
            writeln(std::format("case {}: return \"{}\";", i, en.variants[i].name));
        }
        writeln("default: return \"\";");
        writeln("}");
        --indent_;
        writeln("}");

        // Emit static variant constructors (`Shape::Circle(r)`, `Shape::Empty()`)
        for (const auto& v : en.variants) {
            std::string params, args;
            for (std::size_t i = 0; i < v.payload_types.size(); ++i) {
                if (i > 0) {
                    params += ", ";
                    args += ", ";
                }
                params += std::format("{} a{}", lower_owning_type(v.payload_types[i]), i);
                args += std::format("std::move(a{})", i);
            }
            writeln(std::format("[[nodiscard]] static auto {}({}) -> {} {{ return {}{{_{}{{{}}}}}; }}",
                v.name, params, en.name, en.name, v.name, args));
        }

        // Static factory from integer
        writeln(std::format("[[nodiscard]] static auto from_i32(std::int32_t val) -> std::optional<{}> {{", en.name));
        ++indent_;
        writeln("switch (val) {");
        for (std::size_t i = 0; i < en.variants.size(); ++i) {
            if (en.variants[i].payload_types.empty()) {
                writeln(std::format("case {}: return {}();", i, en.variants[i].name));
            }
        }
        writeln("default: return std::nullopt;");
        writeln("}");
        --indent_;
        writeln("}");

        writeln(std::format("[[nodiscard]] static auto from_i64(std::int64_t val) -> std::optional<{}> {{", en.name));
        writeln(std::format("    return from_i32(static_cast<std::int32_t>(val));"));
        writeln("}");

        // Static factory from string
        writeln(std::format("[[nodiscard]] static auto from_string(std::string_view s) -> std::optional<{}> {{", en.name));
        ++indent_;
        for (const auto& v : en.variants) {
            if (v.payload_types.empty()) {
                writeln(std::format("if (s == \"{}\") return {}();", v.name, v.name));
            }
        }
        writeln("return std::nullopt;");
        --indent_;
        writeln("}");

        --indent_;
        writeln("};");

        writeln();
        std::string tparams;
        std::string targs;
        std::string full_name = en.name;
        if (!en.type_params.empty()) {
            for (std::size_t i = 0; i < en.type_params.size(); ++i) {
                if (i > 0) {
                    tparams += ", ";
                    targs += ", ";
                }
                tparams += std::format("typename {}", en.type_params[i].name);
                targs += en.type_params[i].name;
            }
            full_name = std::format("{}<{}>", en.name, targs);
        }
        const std::string q_full_name = full_name.contains("::") ? full_name : ("::" + full_name);
        const TypeCapabilities& caps = ir_en.caps;
        std::string to_str_sym;
        if (caps.has_custom_to_string && caps.to_string_fn) {
            const FnDecl& ts = *caps.to_string_fn;
            to_str_sym = emitted_fn_symbol(ts);
            set_generic_params(ts);
            const auto ts_tparams = effective_type_params(ts);
            if (!ts_tparams.empty()) {
                writeln(format_template_clause(ts_tparams));
            }
            const std::string ts_inline = (sharded_non_inline_ && ts_tparams.empty()) ? "" : "inline ";
            writeln(std::format("[[nodiscard]] {}auto {}({}) -> {};",
                ts_inline,
                to_str_sym,
                lower_param_type(ts.receiver->intent, ts.receiver->type),
                lower_return_type(ts.return_type)));
            generic_params_.clear();
        }
        const bool has_payload = std::any_of(en.variants.begin(), en.variants.end(),
            [](const EnumVariant& v) { return !v.payload_types.empty(); });
        if (caps.has_custom_to_string && !to_str_sym.empty()) {
            if (!en.type_params.empty()) {
                writeln(std::format("template <{}>", tparams));
            } else {
                writeln("template <>");
            }
            writeln(std::format("struct cfire::rt_fmt::Writer<{}> {{", q_full_name));
            writeln("    static constexpr bool enabled = true;");
            writeln("    static constexpr bool quote_in_range = false;");
            writeln(std::format("    static void write(cfire::rt_fmt::Buf& b, const {}& e) {{", q_full_name));
            writeln(std::format("        b.lit({}(e));", to_str_sym));
            writeln("    }");
            writeln("};");
        } else if (!has_payload) {
            if (!en.type_params.empty()) {
                writeln(std::format("template <{}>", tparams));
            } else {
                writeln("template <>");
            }
            writeln(std::format("struct cfire::rt_fmt::Writer<{}> {{", q_full_name));
            writeln("    static constexpr bool enabled = true;");
            writeln("    static constexpr bool quote_in_range = true;");
            writeln(std::format("    static void write(cfire::rt_fmt::Buf& b, const {}& e) {{", q_full_name));
            writeln("        b.lit(e.to_string());");
            writeln("    }");
            writeln("};");
        } else {
            const std::string tn = en.type_params.empty() ? "" : "typename ";
            if (!en.type_params.empty()) {
                writeln(std::format("template <{}>", tparams));
            } else {
                writeln("template <>");
            }
            writeln(std::format("struct cfire::rt_fmt::Writer<{}> {{", q_full_name));
            writeln("    static constexpr bool enabled = true;");
            writeln("    static constexpr bool quote_in_range = false;");
            writeln(std::format("    static void write(cfire::rt_fmt::Buf& b, const {}& e) {{", q_full_name));
            for (std::size_t vi = 0; vi < en.variants.size(); ++vi) {
                const auto& v = en.variants[vi];
                std::string kw = (vi == 0) ? "if" : "} else if";
                if (v.payload_types.empty()) {
                    writeln(std::format("        {} (std::holds_alternative<{}{}::_{}>(e._v)) {{", kw, tn, q_full_name, v.name));
                    writeln(std::format("            b.lit(\"{}\");", v.name));
                } else {
                    writeln(std::format("        {} (const auto* _p = std::get_if<{}{}::_{}>(&e._v)) {{", kw, tn, q_full_name, v.name));
                    writeln(std::format("            b.lit(\"{}(\");", v.name));
                    for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                        if (pi > 0) writeln("            b.lit(\", \");");
                        writeln(std::format("            cfire::rt_fmt::write_value(b, _p->_{});", pi));
                    }
                    writeln("            b.push(')');");
                }
            }
            if (!en.variants.empty()) writeln("        }");
            writeln("    }");
            writeln("};");
        }

        emit_enum_reflection(ir_en);
    }


    CFIRE_CG_INLINE void Emitter::emit_struct(const cfire::ir::IrStructDecl& ir_st) {
        const auto& st = ir_st.ast;
        set_source_path(st.source_path);
        if (st.line > 0) emit_line_directive(st.line);
        if (st.has_drop || st.has_custom_eq || st.has_custom_cmp) {
            const std::string tclause = !st.type_params.empty() ? format_template_clause(st.type_params) : "";
            const std::string self_ty = st.type_params.empty() ? st.name : st.name + "<" + [&] {
                std::string a;
                for (std::size_t i = 0; i < st.type_params.size(); ++i) a += (i ? ", " : "") + st.type_params[i].name;
                return a;
            }() + ">";
            const std::string inline_kw = (sharded_non_inline_ && st.type_params.empty()) ? "" : "inline ";
            if (!tclause.empty()) writeln(tclause);
            writeln(std::format("struct {};", st.name));
            if (st.has_drop) {
                if (!tclause.empty()) writeln(tclause);
                writeln(std::format("{}auto cfire_method_drop({}&) -> void;", inline_kw, self_ty));
            }
            if (st.has_custom_eq) {
                if (!tclause.empty()) writeln(tclause);
                writeln(std::format("[[nodiscard]] {}auto cfire_method__eq(const {}&, const {}&) -> bool;", inline_kw, self_ty, self_ty));
            }
            if (st.has_custom_cmp) {
                if (!tclause.empty()) writeln(tclause);
                writeln(std::format("[[nodiscard]] {}auto cfire_method__cmp(const {}&, const {}&) -> std::int32_t;", inline_kw, self_ty, self_ty));
            }
        }
        if (!st.type_params.empty()) {
            writeln(format_template_clause(st.type_params));
        }
        writeln(std::format("struct {} {{", st.name));
        ++indent_;
        for (std::size_t fi = 0; fi < st.fields.size(); ++fi) {
            const auto& fld = st.fields[fi];
            std::string cpp_type = lower_owning_type(fld.type);
            std::string fname = sanitize_cpp_ident(fld.name);
            const cfire::ir::IrExprPtr* ir_def = (fi < ir_st.field_defaults.size() && ir_st.field_defaults[fi])
                ? &ir_st.field_defaults[fi]
                : nullptr;
            if (ir_def) {
                std::string dval = emit_expr(*ir_def);
                if ((fld.type.is_ptr || fld.type.is_mut_ptr) && dval == "std::nullopt") {
                    dval = "nullptr";
                }
                writeln(std::format("{} {} = {};", cpp_type, fname, dval));
            } else {
                writeln(std::format("{} {}{{}};", cpp_type, fname));
            }
        }
        const std::string self = st.type_params.empty() ? st.name : st.name + "<" + [&] {
            std::string a;
            for (std::size_t i = 0; i < st.type_params.size(); ++i) a += (i ? ", " : "") + st.type_params[i].name;
            return a;
        }() + ">";
        if (st.has_drop || st.is_move_only) {
            auto is_zeroed_abi_field = [](const TypeRef& tr) -> bool {
                if (tr.is_ptr || tr.is_mut_ptr) return true;
                return tr.name.starts_with("abi.") || tr.name.starts_with("abi::") ||
                       tr.raw_name.starts_with("abi.") || tr.raw_name.starts_with("abi::");
            };
            auto is_primitive_reset_field = [](const TypeRef& tr) -> bool {
                if (tr.is_slice || tr.is_optional || tr.is_fallible || tr.is_fn || !tr.smart_wrap.empty()) {
                    return false;
                }
                return tr.name == "bool" || tr.name == "i8" || tr.name == "i16" || tr.name == "i32" || tr.name == "i64" ||
                       tr.name == "u8" || tr.name == "u16" || tr.name == "u32" || tr.name == "u64" ||
                       tr.name == "isize" || tr.name == "usize" || tr.name == "byte" ||
                       tr.name == "f32" || tr.name == "f64" || tr.name == "char";
            };
            auto emit_reset_moved_from = [&](std::size_t fi, std::string_view pad) {
                const auto& fld = st.fields[fi];
                std::string fname = sanitize_cpp_ident(fld.name);
                if (is_zeroed_abi_field(fld.type)) {
                    writeln(std::format("{}o.{} = {{}};", pad, fname));
                } else if (st.has_drop && is_primitive_reset_field(fld.type)) {
                    if (fi < ir_st.field_defaults.size() && ir_st.field_defaults[fi]) {
                        writeln(std::format("{}o.{} = {};", pad, fname, emit_expr(ir_st.field_defaults[fi])));
                    } else {
                        writeln(std::format("{}o.{} = {{}};", pad, fname));
                    }
                }
            };
            writeln(std::format("{}() = default;", st.name));
            writeln(std::format("{}(const {}&) = delete;", st.name, st.name));
            writeln(std::format("auto operator=(const {}&) -> {}& = delete;", st.name, st.name));
            if (st.fields.empty()) {
                writeln(std::format("{}({}&&) noexcept = default;", st.name, st.name));
                writeln(std::format("auto operator=({}&& o) noexcept -> {}& {{", st.name, st.name));
                if (st.has_drop) {
                    writeln("    if (this != &o) { cfire_method_drop(*this); }");
                } else {
                    writeln("    (void)o;");
                }
                writeln("    return *this;");
                writeln("}");
            } else {
                std::string init_list;
                for (std::size_t fi = 0; fi < st.fields.size(); ++fi) {
                    std::string fname = sanitize_cpp_ident(st.fields[fi].name);
                    if (fi > 0) init_list += ", ";
                    init_list += std::format("{}(std::move(o.{}))", fname, fname);
                }
                writeln(std::format("{}({}&& o) noexcept : {} {{", st.name, st.name, init_list));
                for (std::size_t fi = 0; fi < st.fields.size(); ++fi) {
                    emit_reset_moved_from(fi, "    ");
                }
                writeln("}");
                writeln(std::format("auto operator=({}&& o) noexcept -> {}& {{", st.name, st.name));
                writeln("    if (this != &o) {");
                if (st.has_drop) {
                    writeln("        cfire_method_drop(*this);");
                }
                for (std::size_t fi = 0; fi < st.fields.size(); ++fi) {
                    std::string fname = sanitize_cpp_ident(st.fields[fi].name);
                    writeln(std::format("        {} = std::move(o.{});", fname, fname));
                    emit_reset_moved_from(fi, "        ");
                }
                writeln("    }");
                writeln("    return *this;");
                writeln("}");
            }
            if (st.has_drop) {
                writeln(std::format("~{}() {{ cfire_method_drop(*this); }}", st.name));
            } else {
                writeln(std::format("~{}() = default;", st.name));
            }
        }
        // Pure value structs derive equality (`==`) and hashing (`cfire_hash()`), but never implicit `<=>` ordering.
        // Ordering structs in `SortedSet`/`SortedMap`/`PriorityQueue`/`MinQueue` requires explicit `by:` or `less:`.
        const TypeCapabilities& caps = ir_st.caps;
        if (st.has_custom_eq) {
            writeln(std::format("friend auto operator==(const {0}& a, const {0}& b) -> bool {{ return cfire_method__eq(a, b); }}", self));
        } else if (caps.equatable) {
            writeln(std::format("friend auto operator==(const {0}&, const {0}&) -> bool = default;", self));
        }
        if (st.has_custom_cmp) {
            writeln(std::format("friend auto operator<=>(const {0}& a, const {0}& b) -> std::strong_ordering {{ const std::int32_t c = cfire_method__cmp(a, b); return c < 0 ? std::strong_ordering::less : (c > 0 ? std::strong_ordering::greater : std::strong_ordering::equal); }}", self));
        }
        if (caps.hashable) {
            std::string reqs = "true";
            std::string body;
            for (const auto& fld : st.fields) {
                std::string fname = sanitize_cpp_ident(fld.name);
                reqs += std::format(" && cfire::detail::key_hashable<std::remove_cvref_t<decltype(std::declval<const S&>().{})>>", fname);
                body += std::format(" cfire::detail::hash_field(seed, {});", fname);
            }
            writeln(std::format("template <typename S = {}> requires({}) [[nodiscard]] auto cfire_hash() const -> std::size_t {{ std::size_t seed = {};{} return seed; }}",
                                self, reqs, st.fields.size(), body));
        }
        --indent_;
        writeln("};");

        // Universal cfire::rt_fmt::Writer for every user struct (honoring custom `to_string() -> str` when defined).
        {
            std::string tparams;
            for (std::size_t i = 0; i < st.type_params.size(); ++i) {
                if (i > 0) tparams += ", ";
                tparams += std::format("typename {}", st.type_params[i].name);
            }
            std::string to_str_sym;
            if (caps.has_custom_to_string && caps.to_string_fn) {
                const FnDecl& ts = *caps.to_string_fn;
                to_str_sym = emitted_fn_symbol(ts);
                set_generic_params(ts);
                const auto ts_tparams = effective_type_params(ts);
                if (!ts_tparams.empty()) {
                    writeln(format_template_clause(ts_tparams));
                }
                const std::string ts_inline = (sharded_non_inline_ && ts_tparams.empty()) ? "" : "inline ";
                writeln(std::format("[[nodiscard]] {}auto {}({}) -> {};",
                    ts_inline,
                    to_str_sym,
                    lower_param_type(ts.receiver->intent, ts.receiver->type),
                    lower_return_type(ts.return_type)));
                generic_params_.clear();
            }
            const std::string q_self = self.contains("::") ? self : ("::" + self);
            writeln();
            if (!st.type_params.empty()) {
                writeln(std::format("template <{}>", tparams));
            } else {
                writeln("template <>");
            }
            writeln(std::format("struct cfire::rt_fmt::Writer<{}> {{", q_self));
            writeln("    static constexpr bool enabled = true;");
            writeln("    static constexpr bool quote_in_range = false;");
            writeln(std::format("    static void write(cfire::rt_fmt::Buf& b, const {}& s) {{", q_self));
            if (caps.has_custom_to_string && !to_str_sym.empty()) {
                writeln(std::format("        b.lit({}(s));", to_str_sym));
            } else {
                std::string disp = std::string(json_support::strip_pkg_mangle(st.name));
                if (st.fields.empty()) {
                    writeln(std::format("        b.lit(\"{}{{}}\");", disp));
                } else {
                    auto is_abi_fmt_field = [](const TypeRef& tr) {
                        return tr.name.starts_with("abi.") || tr.name.starts_with("abi::") ||
                               tr.raw_name.starts_with("abi.") || tr.raw_name.starts_with("abi::");
                    };
                    writeln(std::format("        b.lit(\"{}{{{}: \");", disp, st.fields[0].name));
                    if (is_abi_fmt_field(st.fields[0].type)) {
                        writeln("        b.lit(\"<abi>\");");
                    } else {
                        writeln(std::format("        cfire::rt_fmt::write_value(b, s.{});", sanitize_cpp_ident(st.fields[0].name)));
                    }
                    for (std::size_t fi = 1; fi < st.fields.size(); ++fi) {
                        const auto& fld = st.fields[fi];
                        writeln(std::format("        b.lit(\", {}: \");", fld.name));
                        if (is_abi_fmt_field(fld.type)) {
                            writeln("        b.lit(\"<abi>\");");
                        } else {
                            writeln(std::format("        cfire::rt_fmt::write_value(b, s.{});", sanitize_cpp_ident(fld.name)));
                        }
                    }
                    writeln("        b.push('}');");
                }
            }
            writeln("    }");
            writeln("};");
        }

        emit_struct_reflection(ir_st);
    }


    CFIRE_CG_INLINE void Emitter::emit_function_forward_decl(const cfire::ir::IrFnDecl& ir_fn) {
        const auto& fn = ir_fn.ast;
        if (fn.name == "main" && !fn.receiver) return;
        std::string cur_fn = emitted_fn_symbol(fn);
        set_generic_params(fn);

        const auto eff_tparams = effective_type_params(fn);
        if (!eff_tparams.empty()) {
            writeln(format_template_clause(eff_tparams));
        }

        std::string param_list;
        if (fn.receiver) {
            std::string rname = (fn.receiver->name == "_") ? std::string("_cf_discard_recv") : sanitize_cpp_ident(fn.receiver->name);
            param_list += std::format("{} {}", lower_param_type(fn.receiver->intent, fn.receiver->type), rname);
        }
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            if (!param_list.empty()) param_list += ", ";
            std::string pname = (fn.params[i].name == "_") ? std::format("_cf_discard_p{}", i) : sanitize_cpp_ident(fn.params[i].name);
            const TypeRef eff_tr = effective_param_typeref(fn.params[i]);
            param_list += std::format("{} {}",
                fn.is_extern_c ? lower_owning_type(eff_tr) : lower_param_type(fn.params[i].intent, eff_tr),
                pname);
        }
        std::string ret_str = lower_return_type(fn.return_type);
        if (fn.is_extern_c) {
            writeln(std::format("extern \"C\" {} {}({});", ret_str, cur_fn, param_list));
            return;
        }
        std::string prefix = (ret_str == "void") ? "" : "[[nodiscard]] ";
        const std::string inline_kw = (sharded_non_inline_ && eff_tparams.empty()) ? "" : "inline ";
        if (fn.receiver) {
            writeln(std::format("{}{}auto cfire_method_{}({}) -> {};", prefix, inline_kw, fn.name, param_list, ret_str));
            if (!eff_tparams.empty()) writeln(format_template_clause(eff_tparams));
            writeln(std::format("{}{}auto {}({}) -> {};", prefix, inline_kw, cur_fn, param_list, ret_str));
        } else {
            writeln(std::format("{}{}auto {}({}) -> {};", prefix, inline_kw, cur_fn, param_list, ret_str));
        }
    }


    CFIRE_CG_INLINE void Emitter::emit_function(const cfire::ir::IrFnDecl& ir_fn) {
        const auto& fn = ir_fn.ast;
        if (fn.is_extern_c && ir_fn.body.empty()) return;
        set_generic_params(fn);
        set_source_path(fn.source_path);
        if (fn.line > 0) emit_line_directive(fn.line);
        cur_pkg_ = fn.package_name;
        cur_fn_ = emitted_fn_symbol(fn);
        defer_count_ = 0;
        view_params_.clear();
        for (const auto& p : fn.params) {
            if (p.name == "_") continue;
            if (p.intent != "mut" && p.intent != "out" && p.intent != "move") {
                const TypeRef eff_tr = effective_param_typeref(p);
                const std::string lowered = lower_param_type(p.intent, eff_tr);
                if (lowered == "cfire::str_ref") view_params_.emplace_back(p.name, "std::string");
                else if (lowered.starts_with("cfire::slice_ref<")) view_params_.emplace_back(p.name, lower_owning_type(eff_tr));
            }
        }

        if (fn.name == "main" && !fn.receiver) {
            in_main_ = true;
            cur_fn_is_fallible_ = false;
            in_fallible_void_ = false;
            in_ptr_return_ = false;
            cur_fn_display_name_ = "main";
            writeln("auto main(int argc, char** argv) -> int {");
            ++indent_;
            writeln("return cfire::detail::run_main_guarded(argc, argv, [&]() -> int {");
            ++indent_;
            emit_register_display_path_prefixes();
            for (const auto& st : ir_fn.body) emit_stmt(st, true);
            writeln("return 0;");
            --indent_;
            writeln("});");
            --indent_;
            writeln("}");
            in_main_ = false;
            cur_fn_is_fallible_ = false;
            cur_fn_display_name_.clear();
            return;
        }
        in_main_ = false;
        cur_fn_is_fallible_ = fn.return_type.is_fallible;
        in_fallible_void_ = (fn.return_type.name == "void" && fn.return_type.is_fallible);
        in_ptr_return_ = (fn.return_type.is_ptr || fn.return_type.is_mut_ptr);
        cur_fn_display_name_ = fn.receiver
            ? std::format("{}.{}", fn.receiver->type.name, fn.name)
            : (cur_pkg_.empty() ? fn.name : std::format("{}.{}", cur_pkg_, fn.name));
        cur_fn_raw_return_type_ = (fn.return_type.is_fallible || fn.return_type.is_optional)
            ? lower_raw_owning_type(fn.return_type)
            : "";
        cur_fn_return_typeref_ = fn.return_type;
        cur_fn_return_typeref_.is_fallible = false;
        cur_fn_return_typeref_.is_optional = false;
        has_cur_fn_return_typeref_ = true;

        const auto eff_tparams = effective_type_params(fn);
        if (!eff_tparams.empty()) {
            writeln(format_template_clause(eff_tparams));
        }

        std::string param_list;
        std::string pass_args;
        if (fn.receiver) {
            std::string rname = (fn.receiver->name == "_") ? std::string("_cf_discard_recv") : sanitize_cpp_ident(fn.receiver->name);
            param_list += std::format("{} {}", lower_param_type(fn.receiver->intent, fn.receiver->type), rname);
            pass_args += rname;
        }
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            std::string pname = (fn.params[i].name == "_") ? std::format("_cf_discard_p{}", i) : sanitize_cpp_ident(fn.params[i].name);
            if (!param_list.empty()) param_list += ", ";
            param_list += std::format("{} {}", lower_param_type(fn.params[i].intent, effective_param_typeref(fn.params[i])), pname);
            if (!pass_args.empty()) pass_args += ", ";
            pass_args += (fn.params[i].intent == "move") ? std::format("std::move({})", pname) : pname;
        }
        std::string ret_str = lower_return_type(fn.return_type);
        std::string prefix = (ret_str == "void") ? "" : "[[nodiscard]] ";
        const std::string inline_kw = (sharded_non_inline_ && eff_tparams.empty()) ? "" : "inline ";
        std::string method_fn = fn.receiver ? std::format("cfire_method_{}", fn.name) : cur_fn_;
        writeln(std::format("{}{}auto {}({}) -> {} {{", prefix, inline_kw, method_fn, param_list, ret_str));
        ++indent_;
        for (const auto& st : ir_fn.body) emit_stmt(st, false);
        if (fn.return_type.name == "void" && fn.return_type.is_fallible) {
            bool has_ret = !ir_fn.body.empty() && std::holds_alternative<cfire::ir::IrReturn>(ir_fn.body.back()->node);
            if (!has_ret) writeln("return {};");
        }
        --indent_;
        writeln("}");
        cur_fn_is_fallible_ = false;
        in_fallible_void_ = false;
        in_ptr_return_ = false;
        cur_fn_raw_return_type_.clear();
        cur_fn_display_name_.clear();
        has_cur_fn_return_typeref_ = false;
        cur_fn_return_typeref_ = TypeRef{};
        cur_pkg_.clear();

        if (fn.receiver) {
            if (!eff_tparams.empty()) {
                std::string targs;
                for (std::size_t i = 0; i < eff_tparams.size(); ++i) {
                    if (i > 0) targs += ", ";
                    targs += eff_tparams[i].name;
                }
                writeln(format_template_clause(eff_tparams));
                writeln(std::format("{}inline auto {}({}) -> {} {{", prefix, cur_fn_, param_list, ret_str));
                ++indent_;
                if (ret_str == "void") {
                    writeln(std::format("cfire_method_{}<{}>({});", fn.name, targs, pass_args));
                } else {
                    writeln(std::format("return cfire_method_{}<{}>({});", fn.name, targs, pass_args));
                }
                --indent_;
                writeln("}");
            } else {
                const std::string wrap_inline_kw = sharded_non_inline_ ? "" : "inline ";
                writeln(std::format("{}{}auto {}({}) -> {} {{", prefix, wrap_inline_kw, cur_fn_, param_list, ret_str));
                ++indent_;
                if (ret_str == "void") {
                    writeln(std::format("cfire_method_{}({});", fn.name, pass_args));
                } else {
                    writeln(std::format("return cfire_method_{}({});", fn.name, pass_args));
                }
                --indent_;
                writeln("}");
            }
        }
    }


    CFIRE_CG_INLINE auto Emitter::stmt_contains_try_or_block_or(const cfire::ir::IrStmtPtr& s) const -> bool {
        if (!s) return false;
        return std::visit([&](const auto& st) -> bool {
            using T = std::decay_t<decltype(st)>;
            if constexpr (std::is_same_v<T, cfire::ir::IrVarDecl>) return expr_contains_try_or_block_or(st.init);
            if constexpr (std::is_same_v<T, cfire::ir::IrDestructureDecl>) return expr_contains_try_or_block_or(st.init);
            if constexpr (std::is_same_v<T, cfire::ir::IrDestructureAssign>) {
                for (const auto& t : st.targets) if (expr_contains_try_or_block_or(t.expr)) return true;
                return expr_contains_try_or_block_or(st.value);
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrAssign>) {
                return expr_contains_try_or_block_or(st.target) || expr_contains_try_or_block_or(st.value);
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrExprStmt>) return expr_contains_try_or_block_or(st.expr);
            if constexpr (std::is_same_v<T, cfire::ir::IrReturn>) return expr_contains_try_or_block_or(st.value);
            if constexpr (std::is_same_v<T, cfire::ir::IrDefer>) {
                if (expr_contains_try_or_block_or(st.call)) return true;
                for (const auto& b : st.body) if (stmt_contains_try_or_block_or(b)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrIf>) {
                if (expr_contains_try_or_block_or(st.unwrap_init) || expr_contains_try_or_block_or(st.cond)) return true;
                for (const auto& b : st.then_body) if (stmt_contains_try_or_block_or(b)) return true;
                for (const auto& b : st.else_body) if (stmt_contains_try_or_block_or(b)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrFor>) {
                if (expr_contains_try_or_block_or(st.iter_expr) || expr_contains_try_or_block_or(st.range_end)) return true;
                for (const auto& b : st.body) if (stmt_contains_try_or_block_or(b)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrMatch>) {
                if (expr_contains_try_or_block_or(st.target)) return true;
                for (const auto& a : st.arms) {
                    if (expr_contains_try_or_block_or(a.guard)) return true;
                    for (const auto& b : a.body) if (stmt_contains_try_or_block_or(b)) return true;
                }
                return false;
            }
            return false;
        }, s->node);
    }

    CFIRE_CG_INLINE auto Emitter::expr_contains_try_or_block_or(const cfire::ir::IrExprPtr& e) const -> bool {
        if (!e) return false;
        return std::visit([&](const auto& ex) -> bool {
            using T = std::decay_t<decltype(ex)>;
            if constexpr (std::is_same_v<T, cfire::ir::IrTry>) return true;
            if constexpr (std::is_same_v<T, cfire::ir::IrOr>) {
                if (!ex.handler_body.empty()) return true;
                return expr_contains_try_or_block_or(ex.inner) || expr_contains_try_or_block_or(ex.fallback_val);
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrUnary>) return expr_contains_try_or_block_or(ex.operand);
            if constexpr (std::is_same_v<T, cfire::ir::IrBinary>) {
                return expr_contains_try_or_block_or(ex.left) || expr_contains_try_or_block_or(ex.right);
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrFieldAccess>) return expr_contains_try_or_block_or(ex.object);
            if constexpr (std::is_same_v<T, cfire::ir::IrIndex>) {
                return expr_contains_try_or_block_or(ex.object) || expr_contains_try_or_block_or(ex.index);
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrSliceRange>) {
                return expr_contains_try_or_block_or(ex.object) || expr_contains_try_or_block_or(ex.start) ||
                       expr_contains_try_or_block_or(ex.end);
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrStructLit>) {
                for (const auto& f : ex.fields) if (expr_contains_try_or_block_or(f.value)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrArrayLit> || std::is_same_v<T, cfire::ir::IrTupleLit>) {
                for (const auto& el : ex.elements) if (expr_contains_try_or_block_or(el)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrFormatString>) {
                for (const auto& sn : ex.snippets) if (expr_contains_try_or_block_or(sn.expr)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrOwnCopy> || std::is_same_v<T, cfire::ir::IrDeref> ||
                          std::is_same_v<T, cfire::ir::IrSeqCollect> || std::is_same_v<T, cfire::ir::IrMove>) {
                return expr_contains_try_or_block_or(ex.inner);
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrForeignExpr>) return expr_contains_try_or_block_or(ex.object);
            if constexpr (std::is_same_v<T, cfire::ir::IrMatchExpr>) {
                if (expr_contains_try_or_block_or(ex.target)) return true;
                for (const auto& arm : ex.arms) {
                    if (expr_contains_try_or_block_or(arm.guard)) return true;
                    for (const auto& b : arm.body) if (stmt_contains_try_or_block_or(b)) return true;
                }
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrBuiltinCall>) {
                if (expr_contains_try_or_block_or(ex.receiver)) return true;
                for (const auto& a : ex.args) if (expr_contains_try_or_block_or(a)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrEnumVariantCtor>) {
                for (const auto& a : ex.args) if (expr_contains_try_or_block_or(a)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrMake> || std::is_same_v<T, cfire::ir::IrFnCall>) {
                for (const auto& a : ex.args) if (expr_contains_try_or_block_or(a.value)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrMethodCall>) {
                if (expr_contains_try_or_block_or(ex.receiver)) return true;
                for (const auto& a : ex.args) if (expr_contains_try_or_block_or(a.value)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrForeignCall>) {
                if (expr_contains_try_or_block_or(ex.raw_callee)) return true;
                for (const auto& a : ex.args) if (expr_contains_try_or_block_or(a.value)) return true;
                return false;
            }
            if constexpr (std::is_same_v<T, cfire::ir::IrClosureCall>) {
                if (expr_contains_try_or_block_or(ex.callee)) return true;
                for (const auto& a : ex.args) if (expr_contains_try_or_block_or(a.value)) return true;
                return false;
            }
            return false;
        }, e->node);
    }

    CFIRE_CG_INLINE void Emitter::hoist_subexpr_tries(const cfire::ir::IrExprPtr& e, bool in_main, int stmt_line, bool is_top_handled) {
        if (!e || hoisted_tries_.contains(e.get())) return;
        std::visit([&](const auto& ex) {
            using T = std::decay_t<decltype(ex)>;
            if constexpr (std::is_same_v<T, cfire::ir::IrUnary>) {
                hoist_subexpr_tries(ex.operand, in_main, stmt_line, false);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrBinary>) {
                hoist_subexpr_tries(ex.left, in_main, stmt_line, false);
                if ((ex.op == "&&" || ex.op == "||") && expr_contains_try_or_block_or(ex.right)) {
                    int id = ++try_count_;
                    std::string sc = std::format("_sc_{}", id);
                    writeln(std::format("bool {} = static_cast<bool>({});", sc, emit_expr(ex.left)));
                    writeln(ex.op == "&&" ? std::format("if ({}) {{", sc) : std::format("if (!{}) {{", sc));
                    ++indent_;
                    hoist_subexpr_tries(ex.right, in_main, stmt_line, false);
                    writeln(std::format("{} = static_cast<bool>({});", sc, emit_expr(ex.right)));
                    --indent_;
                    writeln("}");
                    hoisted_tries_[e.get()] = std::move(sc);
                    last_source_line_ = -1;
                } else {
                    hoist_subexpr_tries(ex.right, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrFieldAccess>) {
                hoist_subexpr_tries(ex.object, in_main, stmt_line, false);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrIndex>) {
                hoist_subexpr_tries(ex.object, in_main, stmt_line, false);
                hoist_subexpr_tries(ex.index, in_main, stmt_line, false);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrSliceRange>) {
                hoist_subexpr_tries(ex.object, in_main, stmt_line, false);
                hoist_subexpr_tries(ex.start, in_main, stmt_line, false);
                hoist_subexpr_tries(ex.end, in_main, stmt_line, false);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrStructLit>) {
                for (const auto& f : ex.fields) {
                    hoist_subexpr_tries(f.value, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrArrayLit> || std::is_same_v<T, cfire::ir::IrTupleLit>) {
                for (const auto& el : ex.elements) {
                    hoist_subexpr_tries(el, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrFormatString>) {
                for (const auto& sn : ex.snippets) {
                    hoist_subexpr_tries(sn.expr, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrOwnCopy> ||
                                 std::is_same_v<T, cfire::ir::IrDeref> ||
                                 std::is_same_v<T, cfire::ir::IrSeqCollect> ||
                                 std::is_same_v<T, cfire::ir::IrMove>) {
                hoist_subexpr_tries(ex.inner, in_main, stmt_line, false);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrForeignExpr>) {
                hoist_subexpr_tries(ex.object, in_main, stmt_line, false);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrOr>) {
                hoist_subexpr_tries(ex.inner, in_main, stmt_line, false);
                if (!ex.handler_body.empty()) {
                    hoist_subexpr_tries(ex.fallback_val, in_main, stmt_line, false);
                    if (!is_top_handled) {
                        int id = ++try_count_;
                        std::string tmp = std::format("_res_{}", id);
                        std::string tmp_t = lower_type_id(ex.inner ? ex.inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                        writeln(std::format("{} {} = {};", tmp_t, tmp, emit_expr(ex.inner)));
                        writeln(std::format("if (!{}.has_value()) {{", tmp));
                        ++indent_;
                        emit_or_handler_body(ex, tmp, in_main);
                        --indent_;
                        writeln("}");
                        hoisted_tries_[e.get()] = std::format("cfire::unwrap_val(std::move({}))", tmp);
                        last_source_line_ = -1;
                    }
                } else if (ex.fallback_val && expr_contains_try_or_block_or(ex.fallback_val) && !is_top_handled) {
                    int id = ++try_count_;
                    std::string in_tmp = std::format("_or_in_{}", id);
                    std::string out_tmp = std::format("_or_val_{}", id);
                    std::string in_t = lower_type_id(ex.inner ? ex.inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                    std::string out_t = lower_type_id(e->type, LowerContext::Return).value_or("auto");
                    writeln(std::format("{} {} = {};", in_t, in_tmp, emit_expr(ex.inner)));
                    writeln(std::format("std::optional<{}> {};", out_t, out_tmp));
                    writeln(std::format("if ({}.has_value()) {{", in_tmp));
                    ++indent_;
                    writeln(std::format("{}.emplace(cfire::unwrap_val(std::move({})));", out_tmp, in_tmp));
                    --indent_;
                    writeln("} else {");
                    ++indent_;
                    hoist_subexpr_tries(ex.fallback_val, in_main, stmt_line, false);
                    writeln(std::format("{}.emplace({});", out_tmp, emit_expr(ex.fallback_val)));
                    --indent_;
                    writeln("}");
                    hoisted_tries_[e.get()] = std::format("std::move(*{})", out_tmp);
                    last_source_line_ = -1;
                } else {
                    hoist_subexpr_tries(ex.fallback_val, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrMatchExpr>) {
                hoist_subexpr_tries(ex.target, in_main, stmt_line, false);
                bool arms_have_try = false;
                for (const auto& arm : ex.arms) {
                    if (expr_contains_try_or_block_or(arm.guard)) { arms_have_try = true; break; }
                    for (const auto& b : arm.body) {
                        if (stmt_contains_try_or_block_or(b)) { arms_have_try = true; break; }
                    }
                    if (arms_have_try) break;
                }
                if (arms_have_try) {
                    auto ret_opt = lower_type_id(ex.result_type, LowerContext::Return);
                    const bool is_void_res = (ret_opt && *ret_opt == "void") ||
                                             ex.result_type.is_void() || ex.result_type.is_never();
                    int id = ++try_count_;
                    std::string res_var = std::format("_mres_{}", id);
                    if (!is_void_res) {
                        std::string rt = ret_opt.value_or("auto");
                        writeln(std::format("std::optional<{}> {};", rt, res_var));
                    }
                    std::string saved_dest = std::exchange(hoisted_match_dest_, is_void_res ? std::string("__VOID__") : res_var);
                    TypeId saved_tid = std::exchange(match_expr_result_tid_, ex.result_type);
                    std::ostringstream dummy;
                    emit_match_common(ex.target, ex.target_type, ex.kind, ex.enum_name, ex.is_move, ex.arms, false, in_main, dummy);
                    match_expr_result_tid_ = saved_tid;
                    hoisted_match_dest_ = std::move(saved_dest);
                    hoisted_tries_[e.get()] = is_void_res ? std::string("(void)0") : std::format("std::move(*{})", res_var);
                    last_source_line_ = -1;
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrBuiltinCall>) {
                hoist_subexpr_tries(ex.receiver, in_main, stmt_line, false);
                for (const auto& a : ex.args) {
                    hoist_subexpr_tries(a, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrEnumVariantCtor>) {
                for (const auto& a : ex.args) {
                    hoist_subexpr_tries(a, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrMake> ||
                                 std::is_same_v<T, cfire::ir::IrFnCall>) {
                for (const auto& a : ex.args) {
                    hoist_subexpr_tries(a.value, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrMethodCall>) {
                hoist_subexpr_tries(ex.receiver, in_main, stmt_line, false);
                for (const auto& a : ex.args) {
                    hoist_subexpr_tries(a.value, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrForeignCall>) {
                hoist_subexpr_tries(ex.raw_callee, in_main, stmt_line, false);
                for (const auto& a : ex.args) {
                    hoist_subexpr_tries(a.value, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrClosureCall>) {
                hoist_subexpr_tries(ex.callee, in_main, stmt_line, false);
                for (const auto& a : ex.args) {
                    hoist_subexpr_tries(a.value, in_main, stmt_line, false);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrTry>) {
                hoist_subexpr_tries(ex.inner, in_main, stmt_line, false);
                if (!is_top_handled) {
                    int id = ++try_count_;
                    std::string tmp = std::format("_try_{}", id);
                    std::string tmp_t = lower_type_id(ex.inner ? ex.inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                    writeln(std::format("{} {} = {};", tmp_t, tmp, emit_expr(ex.inner)));
                    emit_try_unwrap_check(tmp, stmt_line, in_main);
                    hoisted_tries_[e.get()] = std::format("cfire::unwrap_val(std::move({}))", tmp);
                    last_source_line_ = -1;
                }
            }
        }, e->node);
    }


    CFIRE_CG_INLINE auto Emitter::lower_named_cpp_type(std::string_view raw_name, bool has_type_args) const -> std::string {
        std::string name(raw_name);
        if (name.starts_with("abi.") || name.starts_with("abi::")) {
            std::string_view field = name.starts_with("abi::") ? std::string_view(name).substr(5) : std::string_view(name).substr(4);
            if (field == "StrView") return "cfire_str_view";
            if (field == "OwnedStr") return "cfire_owned_str";
            if (field == "BytesView") return "cfire_bytes_view";
            if (field == "OwnedBytes") return "cfire_owned_bytes";
            if (field == "Error") return "cfire_error";
            if (field == "Status") return "cfire_status_t";
            if (field == "Handle") return "void*";
            if (field == "Ptr") return "const void*";
            if (field == "MutPtr") return "void*";
            if (field == "OwnedStrPtr") return "cfire_owned_str*";
            if (field == "ByteMutPtr") return "std::uint8_t*";
            if (field == "F32Ptr") return "const float*";
            if (field == "F32MutPtr") return "float*";
            if (field == "StrViews") return "std::vector<cfire_str_view>";
            if (field == "StrViewsPtr") return "const cfire_str_view*";
        }
        if (!cur_pkg_.empty()) {
            std::string std_cur = std::format("cfire_std_{}__{}", cur_pkg_, name);
            if (is_local_type(std_cur)) return std_cur;
        }
        if (!is_local_type(name)) {
            if (auto sp = name.find_first_of(".:"); sp != std::string::npos) {
                const bool is_dc = (name[sp] == ':' && sp + 1 < name.size() && name[sp + 1] == ':');
                std::string mod = name.substr(0, sp);
                std::string rest = name.substr(sp + (is_dc ? 2 : 1));
                auto check_pkg_alias = [&](const std::string& scope_pkg) -> std::optional<std::string> {
                    if (auto it = cf_.ast.pkg_import_aliases.find(scope_pkg); it != cf_.ast.pkg_import_aliases.end()) {
                        if (auto ait = it->second.find(mod); ait != it->second.end()) {
                            std::string s = std::format("cfire_std_{}__{}", ait->second, rest);
                            if (is_local_type(s)) return s;
                            std::string p = std::format("cfire_pkg_{}__{}", ait->second, rest);
                            if (is_local_type(p)) return p;
                        }
                    }
                    return std::nullopt;
                };
                if (!cur_pkg_.empty()) {
                    if (auto res = check_pkg_alias(cur_pkg_)) return *res;
                }
                const std::string root_pkg = cf_.ast.package_name.empty() ? std::string("main") : cf_.ast.package_name;
                if (auto res = check_pkg_alias(root_pkg)) return *res;
                if (auto res = check_pkg_alias("")) return *res;
                std::string direct_std = std::format("cfire_std_{}__{}", mod, rest);
                if (is_local_type(direct_std)) return direct_std;
            }
            if (name == "Error") return "cfire::Error";
            if (name == "MapEntry") return "cfire::MapEntry";
            if (name == "sqlite::Conn" || name == "sqlite.Conn") return "cfire::sqlite::Conn";
            if (name == "ipc::Conn" || name == "ipc.Conn" ||
                (name == "Conn" && used_core_.contains("ipc") && !used_core_.contains("websocket") && !used_core_.contains("sqlite"))) {
                return "cfire::ipc::Conn";
            }
            if (name == "ipc::Listener" || name == "ipc.Listener" || (name == "Listener" && used_core_.contains("ipc"))) {
                return "cfire::ipc::Listener";
            }
            if (name == "ipc::PeerCred" || name == "ipc.PeerCred" || (name == "PeerCred" && used_core_.contains("ipc"))) {
                return "cfire::ipc::PeerCred";
            }
            if (name == "fs::FileInfo" || name == "fs.FileInfo" || (name == "FileInfo" && used_core_.contains("fs"))) {
                return "cfire::fs::FileInfo";
            }
            if (name == "context::Context" || name == "context.Context" || name == "Context") return "cfire::sync::context::Context";
            if (name == "websocket::Conn" || name == "websocket.Conn" || name == "Conn" || name == "websocket::WebSocket" || name == "websocket.WebSocket" || name == "WebSocket") return "cfire::websocket::Conn";
            if (name == "websocket::Server" || name == "websocket.Server") return "cfire::websocket::Server";
            if (name == "websocket::TlsConfig" || name == "websocket.TlsConfig") return "cfire::http::TlsConfig";
            if (name == "http::Request" || name == "http.Request" || name == "Request") return "cfire::http::Request";
            if (name == "http::Response" || name == "http.Response" || name == "Response") return "cfire::http::Response";
            if (name == "http::Router" || name == "http.Router" || name == "Router") return "cfire::http::Router";
            if (name == "http::HttpServer" || name == "http.HttpServer" || name == "HttpServer") return "cfire::http::HttpServer";
            // the names `.cf` code uses for these differ from the C++ class or namespace.
            if (name == "http::Server" || name == "http.Server") return "cfire::http::HttpServer";
            if (name == "sync::Context" || name == "sync.Context") return "cfire::sync::context::Context";
            if (name == "sync::MutexGuard" || name == "sync.MutexGuard") return "cfire::sync::MutexGuard";
            if (name == "url::Url" || name == "url.Url" || name == "Url") return "cfire::url::Url";
            if (name == "tls::ServerContext" || name == "tls.ServerContext" || name == "ServerContext") return "cfire::tls::ServerContext";
            if (name == "tls::CertKeyPair" || name == "tls.CertKeyPair" || name == "CertKeyPair") return "cfire::tls::CertKeyPair";
            if (name == "fs::File" || name == "fs.File" || (name == "File" && used_core_.contains("fs"))) return "cfire::fs::File";
            if (name == "net::TcpConn" || name == "net.TcpConn" || name == "TcpConn") return "cfire::net::TcpConn";
            if (name == "net::TcpListener" || name == "net.TcpListener" || name == "TcpListener") return "cfire::net::TcpListener";
            if (name == "ssh::Channel" || name == "ssh.Channel") return "cfire::ssh::Channel";
            if (name == "ssh::Session" || name == "ssh.Session") return "cfire::ssh::Session";
            if (name == "audio::Wave" || name == "audio.Wave") return "cfire::audio::Wave";
            if (name == "audio::Sound" || name == "audio.Sound") return "cfire::audio::Sound";
            if (name == "audio::Stream" || name == "audio.Stream") return "cfire::audio::Stream";
            if (name == "audio::Waveform" || name == "audio.Waveform") return "cfire::audio::Waveform";
            if (name == "audio::SfxPreset" || name == "audio.SfxPreset") return "cfire::audio::SfxPreset";
            if (name == "audio::SessionMode" || name == "audio.SessionMode") return "cfire::audio::SessionMode";
            if (name == "raster::Color" || name == "raster.Color") return "cfire::raster::Color";
            if (name == "raster::Image" || name == "raster.Image") return "cfire::raster::Image";
            if (name == "raster::TextMetrics" || name == "raster.TextMetrics") return "cfire::raster::TextMetrics";
            if (name == "raster::Align" || name == "raster.Align") return "cfire::raster::Align";
            if (name == "raster::Icon" || name == "raster.Icon") return "cfire::raster::Icon";
            if (name == "raster::FontRole" || name == "raster.FontRole") return "cfire::raster::FontRole";
            if (name == "surface::Color" || name == "surface.Color") return "cfire::surface::Color";
            if (name == "surface::Align" || name == "surface.Align") return "cfire::surface::Align";
            if (name == "surface::Icon" || name == "surface.Icon") return "cfire::surface::Icon";
            if (name == "surface::FontRole" || name == "surface.FontRole") return "cfire::surface::FontRole";
            if (name == "surface::CustomEvalCtx" || name == "surface.CustomEvalCtx") return "cfire::surface::CustomEvalCtx";
            if (name == "surface::TextMetrics" || name == "surface.TextMetrics") return "cfire::surface::TextMetrics";
            if (name == "surface::Image" || name == "surface.Image") return "cfire::surface::Image";
            if (name == "surface::Rect" || name == "surface.Rect") return "cfire::surface::Rect";
            if (name == "surface::Spring" || name == "surface.Spring") return "cfire::surface::Spring";
            if (name == "surface::MomentumScroll" || name == "surface.MomentumScroll") return "cfire::surface::MomentumScroll";
            if (name == "surface::FrameMode" || name == "surface.FrameMode") return "cfire::surface::FrameMode";
            if (name == "surface::TouchKind" || name == "surface.TouchKind") return "cfire::surface::TouchKind";
            if (name == "surface::InputEvent" || name == "surface.InputEvent") return "cfire::surface::InputEvent";
            if (name == "surface::Metrics" || name == "surface.Metrics") return "cfire::surface::Metrics";
            if (name == "rand::Rng" || name == "rand.Rng") return "cfire::rand::Rng";
            if (name == "http::SseEvent" || name == "http.SseEvent" || name == "SseEvent") return "cfire::http::SseEvent";
            if (name == "ai::Provider" || name == "ai.Provider") return "cfire::ai::Provider";
            if (name == "ai::Client" || name == "ai.Client") return "cfire::ai::Client";
            if (name == "ai::Message" || name == "ai.Message") return "cfire::ai::Message";
            if (name == "ai::Tool" || name == "ai.Tool") return "cfire::ai::Tool";
            if (name == "ai::ToolCall" || name == "ai.ToolCall") return "cfire::ai::ToolCall";
            if (name == "ai::ChatResponse" || name == "ai.ChatResponse") return "cfire::ai::ChatResponse";
            if (name == "ai::McpServer" || name == "ai.McpServer") return "cfire::ai::McpServer";
            if (name == "ai::Agent" || name == "ai.Agent") return "cfire::ai::Agent";
            if (name == "webui::App" || name == "webui.App" || (name == "App" && used_core_.contains("webui"))) return "cfire::webui::App";
        }
        std::string clean = std::move(name);
        if (clean.starts_with("cpp.")) clean.erase(0, 4);
        else if (clean.starts_with("cpp::")) clean.erase(0, 5);
        else if (clean.starts_with("c.")) clean.erase(0, 2);
        else if (clean.starts_with("c::")) clean.erase(0, 3);
        for (const auto& q : cf_.cpp_qualifiers) {
            if (clean.starts_with(q + ".")) {
                clean.erase(0, q.size() + 1);
                break;
            }
            if (clean.starts_with(q + "::")) {
                clean.erase(0, q.size() + 2);
                break;
            }
        }
        for (const auto& q : cf_.c_qualifiers) {
            if (clean.starts_with(q + ".")) {
                clean.erase(0, q.size() + 1);
                break;
            }
            if (clean.starts_with(q + "::")) {
                clean.erase(0, q.size() + 2);
                break;
            }
        }
        auto sep_pos = clean.find_first_of(".:");
        if (sep_pos != std::string::npos) {
            bool is_dcolon = (clean[sep_pos] == ':' && sep_pos + 1 < clean.size() && clean[sep_pos + 1] == ':');
            std::string mod = clean.substr(0, sep_pos);
            std::string orig_mod = mod;
            std::string rest = clean.substr(sep_pos + (is_dcolon ? 2 : 1));
            if (!cf_.local_package_names.contains(orig_mod) || core_aliases_.contains(orig_mod)) {
                if (auto it = core_aliases_.find(mod); it != core_aliases_.end()) {
                    mod = it->second;
                } else if (auto it2 = cf_.core_aliases.find(mod); it2 != cf_.core_aliases.end()) {
                    mod = it2->second;
                }
            }
            std::string mangled = std::format("cfire_pkg_{}__{}", mod, rest);
            if (mod == orig_mod && is_local_type(mangled)) {
                clean = std::move(mangled);
            } else if (mod == orig_mod && cf_.local_package_names.contains(orig_mod) && is_local_type(rest)) {
                clean = rest;
            } else if (used_core_.contains(mod)) {
                clean = std::format("cfire::{}::{}", mod, rest);
            } else if (is_local_type(mangled)) {
                clean = std::move(mangled);
            } else if (is_local_type(rest) || is_vendor_alias(mod) || is_cpp_qualifier(mod)) {
                clean = rest;
            } else if (cfire::frontend::StdlibCatalogIndex::instance().has_namespace(mod)) {
                // every stdlib module's types live in `cfire::<ns>` (`aes.GcmResult`, `http.ServerLimits`),
                // including modules whose core key differs from their namespace (`core:net/http`, `core:crypto/aes`).
                clean = std::format("cfire::{}::{}", mod, rest);
            }
        } else {
            if (clean == "Channel" && used_core_.contains("sync")) {
                clean = "cfire::sync::Channel";
            } else if (clean == "Mutex" && used_core_.contains("sync")) {
                clean = has_type_args ? "cfire::sync::MutexT" : "cfire::sync::Mutex";
            } else if (clean == "Atomic" && used_core_.contains("sync")) {
                clean = "cfire::sync::Atomic";
            } else if (clean == "Task" && used_core_.contains("async")) {
                clean = "cfire::async::Task";
            } else if ((clean == "Set" || clean == "Map" || clean == "SortedSet" || clean == "SortedMap" ||
                        clean == "PriorityQueue" || clean == "MinQueue" || clean == "Deque" ||
                        clean == "BTreeMap" || clean == "BitSet") && used_core_.contains("collections")) {
                clean = std::format("cfire::collections::{}", clean);
            }
        }
        if (has_type_args && (clean == "cfire::sync::Mutex" || clean == "sync.Mutex" || clean == "sync::Mutex")) {
            clean = "cfire::sync::MutexT";
        }
        return clean;
    }

    CFIRE_CG_INLINE auto Emitter::lower_type_id(TypeId tid, LowerContext ctx) const -> std::optional<std::string> {
        if (!tid.is_valid() || tid.is_unknown() || tid.is_error() || tid.is_foreign() || tid.is_never()) {
            return std::nullopt;
        }
        if (cf_.type_table.contains_unknown(tid) || cf_.type_table.contains_error(tid) || cf_.type_table.contains_foreign(tid)) {
            return std::nullopt;
        }
        if (ctx == LowerContext::Value && cf_.type_table.contains_type_param(tid)) {
            return std::nullopt;
        }
        const TypeDesc& d = cf_.type_table.get(tid);
        auto wrap_param = [ctx](std::string base, bool by_val_param_in = false) -> std::string {
            switch (ctx) {
                case LowerContext::ParamMut: return base + "&";
                case LowerContext::ParamMove: return base + "&&";
                case LowerContext::ParamIn: return by_val_param_in ? base : ("const " + base + "&");
                case LowerContext::Value:
                case LowerContext::Return:
                case LowerContext::RangeIndex: return base;
            }
            return base;
        };
        auto is_scalar_prim = [this](TypeId t) -> bool {
            const TypeDesc& td = cf_.type_table.get(t);
            switch (td.kind) {
                case TypeKind::Bool:
                case TypeKind::Int8:
                case TypeKind::Int16:
                case TypeKind::Int32:
                case TypeKind::Int64:
                case TypeKind::Uint8:
                case TypeKind::Uint16:
                case TypeKind::Uint32:
                case TypeKind::Uint64:
                case TypeKind::Isize:
                case TypeKind::Usize:
                case TypeKind::Float32:
                case TypeKind::Float64:
                case TypeKind::Byte:
                case TypeKind::Char:
                    return true;
                default:
                    return td.kind == TypeKind::NominalStruct && td.name == "c_char";
            }
        };
        switch (d.kind) {
            case TypeKind::Unknown:
            case TypeKind::Never:
            case TypeKind::Error:
            case TypeKind::Foreign:
            case TypeKind::Interface:
                return std::nullopt;
            case TypeKind::Void:
                return ctx == LowerContext::Return ? std::optional<std::string>{"void"} : std::nullopt;
            case TypeKind::TypeParam: {
                if (!generic_params_.contains(d.name)) return std::nullopt;
                if (ctx == LowerContext::ParamMut) return d.name + "&";
                if (ctx == LowerContext::ParamMove) return d.name + "&&";
                if (ctx == LowerContext::ParamIn) return "const " + d.name + "&";
                return d.name;
            }
            case TypeKind::Bool: return wrap_param("bool", true);
            case TypeKind::Int8: return wrap_param("std::int8_t", true);
            case TypeKind::Int16: return wrap_param("std::int16_t", true);
            case TypeKind::Int32: return wrap_param("std::int32_t", true);
            case TypeKind::Int64: return wrap_param("std::int64_t", true);
            case TypeKind::Uint8:
            case TypeKind::Byte: return wrap_param("std::uint8_t", true);
            case TypeKind::Char: return wrap_param("cfire::Char", true);
            case TypeKind::Uint16: return wrap_param("std::uint16_t", true);
            case TypeKind::Uint32: return wrap_param("std::uint32_t", true);
            case TypeKind::Uint64: return wrap_param("std::uint64_t", true);
            case TypeKind::Isize: return wrap_param("std::ptrdiff_t", true);
            case TypeKind::Usize: return wrap_param("std::size_t", true);
            case TypeKind::Float32: return wrap_param("float", true);
            case TypeKind::Float64: return wrap_param("double", true);
            case TypeKind::Str:
                if (ctx == LowerContext::ParamIn) return std::string("cfire::str_ref");
                return wrap_param("std::string", false);
            case TypeKind::Borrow: {
                if (d.elem_type == TypeId::Str()) {
                    if (ctx == LowerContext::ParamIn) return std::string("cfire::str_ref");
                    return std::string("std::string");
                }
                const auto& ed = cf_.type_table.get(d.elem_type);
                if (ed.kind == TypeKind::Slice) {
                    auto elem = lower_type_id(ed.elem_type, LowerContext::Return);
                    if (!elem) return std::nullopt;
                    return std::format("std::span<const {}>", *elem);
                }
                auto elem = lower_type_id(d.elem_type, LowerContext::Return);
                if (!elem) return std::nullopt;
                return std::format("const {}&", *elem);
            }
            case TypeKind::MutBorrow: {
                if (d.elem_type == TypeId::Str()) return std::string("std::string&");
                const auto& ed = cf_.type_table.get(d.elem_type);
                if (ed.kind == TypeKind::Slice) {
                    auto elem = lower_type_id(ed.elem_type, LowerContext::Return);
                    if (!elem) return std::nullopt;
                    return std::format("std::span<{}>", *elem);
                }
                auto elem = lower_type_id(d.elem_type, LowerContext::Return);
                if (!elem) return std::nullopt;
                return std::format("{}&", *elem);
            }
            case TypeKind::RawPtr: {
                const auto& ed = cf_.type_table.get(d.elem_type);
                if (ed.name == "c_void") return std::string("const void*");
                auto elem = lower_type_id(d.elem_type, LowerContext::Return);
                if (!elem) return std::nullopt;
                return std::format("const {}*", *elem);
            }
            case TypeKind::MutPtr: {
                const auto& ed = cf_.type_table.get(d.elem_type);
                if (ed.name == "c_void") return std::string("void*");
                auto elem = lower_type_id(d.elem_type, LowerContext::Return);
                if (!elem) return std::nullopt;
                return std::format("{}*", *elem);
            }
            case TypeKind::Own: {
                auto elem = lower_type_id(d.elem_type, LowerContext::Return);
                if (!elem) return std::nullopt;
                return wrap_param(std::format("std::unique_ptr<{}>", *elem), false);
            }
            case TypeKind::Shared: {
                auto elem = lower_type_id(d.elem_type, LowerContext::Return);
                if (!elem) return std::nullopt;
                return wrap_param(std::format("std::shared_ptr<{}>", *elem), false);
            }
            case TypeKind::Slice: {
                auto elem = lower_type_id(d.elem_type, LowerContext::Return);
                if (!elem) return std::nullopt;
                if (ctx == LowerContext::ParamIn && *elem != "bool" && !cf_.type_table.contains_type_param(d.elem_type)) {
                    return std::format("cfire::slice_ref<{}>", *elem);
                }
                return wrap_param(std::format("std::vector<{}>", *elem), false);
            }
            case TypeKind::SeqView:
                return std::nullopt;
            case TypeKind::Array: {
                auto elem = lower_type_id(d.elem_type, LowerContext::Return);
                if (!elem) return std::nullopt;
                return wrap_param(std::format("std::array<{}, {}>", *elem, d.array_len), false);
            }
            case TypeKind::Map: {
                auto k = lower_type_id(d.key_type, LowerContext::Return);
                auto v = lower_type_id(d.elem_type, LowerContext::Return);
                if (!k || !v) return std::nullopt;
                return wrap_param(std::format("cfire::Map<{}, {}>", *k, *v), false);
            }
            case TypeKind::Optional: {
                std::optional<std::string> elem;
                const auto& ed = cf_.type_table.get(d.elem_type);
                if (ed.kind == TypeKind::Borrow && ed.elem_type == TypeId::Str()) {
                    elem = std::string("std::string");
                } else {
                    elem = lower_type_id(d.elem_type, LowerContext::Return);
                }
                if (!elem) return std::nullopt;
                return wrap_param(std::format("std::optional<{}>", *elem), is_scalar_prim(d.elem_type));
            }
            case TypeKind::Fallible: {
                auto elem = lower_type_id(d.elem_type, LowerContext::Return);
                if (!elem) return std::nullopt;
                return wrap_param(std::format("std::expected<{}, cfire::Error>", *elem), is_scalar_prim(d.elem_type));
            }
            case TypeKind::Tuple: {
                if (d.param_types.empty()) return std::nullopt;
                std::string inner;
                for (std::size_t i = 0; i < d.param_types.size(); ++i) {
                    if (i > 0) inner += ", ";
                    auto pt = lower_type_id(d.param_types[i], LowerContext::Return);
                    if (!pt) return std::nullopt;
                    inner += *pt;
                }
                return wrap_param(std::format("std::tuple<{}>", inner), false);
            }
            case TypeKind::Function: {
                auto ret = lower_type_id(d.ret_type, LowerContext::Return);
                if (!ret) return std::nullopt;
                std::string params;
                for (std::size_t i = 0; i < d.param_types.size(); ++i) {
                    if (i > 0) params += ", ";
                    auto pt = lower_type_id(d.param_types[i], LowerContext::ParamIn);
                    if (!pt) return std::nullopt;
                    params += *pt;
                }
                return wrap_param(std::format("std::function<{}({})>", *ret, params), false);
            }
            case TypeKind::GenericInst: {
                std::string base = lower_named_cpp_type(d.base_name, !d.type_args.empty());
                if (!base.starts_with("cfire::") && !is_local_type(base) &&
                    !cf_.struct_defs.contains(base) && !cf_.enums.contains(base) &&
                    !cf_.declared_type_names.contains(base)) {
                    return std::nullopt;
                }
                if (d.type_args.empty()) return wrap_param(base, false);
                std::string args;
                for (std::size_t i = 0; i < d.type_args.size(); ++i) {
                    if (i > 0) args += ", ";
                    auto at = lower_type_id(d.type_args[i], LowerContext::Return);
                    if (!at) return std::nullopt;
                    args += *at;
                }
                return wrap_param(std::format("{}<{}>", base, args), false);
            }
            case TypeKind::NominalStruct:
            case TypeKind::NominalEnum: {
                if (d.name.empty() || d.name == "any" || d.name == "Self" || d.name == "Fn" ||
                    d.name == "unknown" || d.name == "<error>" || d.name == "<foreign>") {
                    return std::nullopt;
                }
                if (d.name == "c_void") {
                    return ctx == LowerContext::Return ? std::optional<std::string>{"void"} : std::nullopt;
                }
                if (d.name == "c_char" || d.name == "char") return wrap_param("char", true);
                if (d.name == "path") {
                    if (ctx == LowerContext::ParamIn) return std::string("const std::filesystem::path&");
                    return wrap_param("std::filesystem::path", false);
                }
                if (d.name == "Error" && !is_local_type("Error")) return wrap_param("cfire::Error", false);
                if (d.name.starts_with("abi.") || d.name.starts_with("abi::")) {
                    std::string mapped = lower_named_cpp_type(d.name, false);
                    return wrap_param(mapped, true);
                }
                std::string mapped = lower_named_cpp_type(d.name, false);
                if (auto sdit = cf_.struct_defs.find(mapped);
                    sdit != cf_.struct_defs.end() && !sdit->second.type_params.empty()) {
                    return std::nullopt;
                }
                if (auto edit = cf_.enums.find(mapped);
                    edit != cf_.enums.end() && !edit->second.type_params.empty()) {
                    return std::nullopt;
                }
                if (!mapped.starts_with("cfire::") && !is_local_type(mapped) &&
                    !cf_.struct_defs.contains(mapped) && !cf_.enums.contains(mapped) &&
                    !cf_.declared_type_names.contains(mapped)) {
                    return std::nullopt;
                }
                return wrap_param(mapped, false);
            }
        }
        return std::nullopt;
    }

    CFIRE_CG_INLINE auto Emitter::lower_raw_owning_type(const TypeRef& tr) const -> std::string {
        if (tr.is_mut_borrow) {
            if (tr.is_slice && tr.elem_type) {
                return std::format("std::span<{}>", lower_owning_type(*tr.elem_type));
            }
            if (tr.name == "str") return "std::string&";
            return (tr.elem_type ? lower_owning_type(*tr.elem_type) : tr.name) + "&";
        }
        if (tr.is_borrow) {
            if (tr.is_slice && tr.elem_type) {
                return std::format("std::span<const {}>", lower_owning_type(*tr.elem_type));
            }
            if (tr.name == "str") return "cfire::str_ref";
            return "const " + (tr.elem_type ? lower_owning_type(*tr.elem_type) : tr.name) + "&";
        }
        if (tr.smart_wrap == "own" && tr.elem_type) {
            return std::format("std::unique_ptr<{}>", lower_owning_type(*tr.elem_type));
        }
        if (tr.smart_wrap == "shared" && tr.elem_type) {
            return std::format("std::shared_ptr<{}>", lower_owning_type(*tr.elem_type));
        }
        if (tr.is_tuple) {
            std::string s = "std::tuple<";
            for (std::size_t i = 0; i < tr.tuple_types.size(); ++i) {
                if (i > 0) s += ", ";
                s += lower_owning_type(tr.tuple_types[i]);
            }
            s += ">";
            return s;
        }
        if (tr.is_fn) {
            std::string ret_s = tr.fn_ret ? lower_return_type(*tr.fn_ret) : "void";
            std::string params_s;
            for (std::size_t i = 0; i < tr.fn_params.size(); ++i) {
                if (i > 0) params_s += ", ";
                params_s += lower_param_type("in", tr.fn_params[i]);
            }
            return std::format("std::function<{}({})>", ret_s, params_s);
        }
        if (tr.is_mut_ptr && tr.elem_type) return lower_owning_type(*tr.elem_type) + "*";
        if (tr.is_ptr && tr.elem_type) return "const " + lower_owning_type(*tr.elem_type) + "*";
        if (tr.is_map && tr.key_type && tr.elem_type) {
            return std::format("cfire::Map<{}, {}>", lower_owning_type(*tr.key_type), lower_owning_type(*tr.elem_type));
        }
        if (tr.is_array && tr.elem_type) {
            return std::format("std::array<{}, {}>", lower_owning_type(*tr.elem_type), lower_cpp_int_literal(tr.array_len));
        }
        if (tr.is_slice && tr.elem_type) {
            return std::format("std::vector<{}>", lower_owning_type(*tr.elem_type));
        }
        if (tr.name == "str") return "std::string";
        if (tr.name == "path") return "std::filesystem::path";
        if (tr.name == "i8") return "std::int8_t";
        if (tr.name == "i16") return "std::int16_t";
        if (tr.name == "i32") return "std::int32_t";
        if (tr.name == "i64") return "std::int64_t";
        if (tr.name == "u8") return "std::uint8_t";
        if (tr.name == "byte") return "std::uint8_t";  // `byte` is `u8`
        if (tr.name == "char") return "cfire::Char";
        if (tr.name == "c_char") return "char";
        if (tr.name == "u16") return "std::uint16_t";
        if (tr.name == "u32") return "std::uint32_t";
        if (tr.name == "u64") return "std::uint64_t";
        if (tr.name == "usize") return "std::size_t";
        if (tr.name == "isize") return "std::ptrdiff_t";
        if (tr.name == "f32") return "float";
        if (tr.name == "f64") return "double";
        if (tr.name == "bool") return "bool";
        if (tr.name == "void") return "void";
        std::string clean = lower_named_cpp_type(tr.name, !tr.type_args.empty());
        if (!tr.type_args.empty()) {
            std::string args;
            for (std::size_t i = 0; i < tr.type_args.size(); ++i) {
                if (i > 0) args += ", ";
                args += lower_owning_type(tr.type_args[i]);
            }
            return std::format("{}<{}>", clean, args);
        }
        if (tr.elem_type) {
            return std::format("{}<{}>", clean, lower_owning_type(*tr.elem_type));
        }
        return clean;
    }

} // namespace cfire::frontend
