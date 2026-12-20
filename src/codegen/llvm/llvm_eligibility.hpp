class LlvmEligibilityChecker {
public:
    LlvmEligibilityChecker(
        const ir::IrProgram& hir,
        const ir::MirProgram& mir,
        const build::BuildPlan& plan,
        bool collect_all
    ) : hir_(hir), mir_(mir), plan_(plan), collect_all_(collect_all) {}

    [[nodiscard]] auto run() -> LlvmEligibility {
        auto record = [&](std::string msg) -> bool {
            if (std::find(reasons_.begin(), reasons_.end(), msg) == reasons_.end()) {
                reasons_.push_back(std::move(msg));
            }
            return !collect_all_ || reasons_.size() >= 24;
        };
        auto finish = [&]() -> LlvmEligibility {
            if (reasons_.empty()) return {true, {}, {}};
            return {false, reasons_.front(), std::move(reasons_)};
        };

        if (mir_.has_cpp_interop || plan_.has_cpp_interop) {
            if (record("uses C++ interop (import cpp)")) return finish();
        }
        if (plan_.uses_objc) {
            if (record("uses Objective-C++ interop")) return finish();
        }
        if (mir_.test_mode) {
            for (const auto& td : hir_.tests) {
                if (td.ast.is_fuzz || td.ast.is_bench || !td.param_types.empty() || !td.bench_variations.empty()) {
                    if (record("fuzz/bench/parameterized test harnesses not yet supported on --backend=llvm (Wave 8B-2b)")) return finish();
                    break;
                }
            }
        }
        auto check_import = [&](const auto& imp) -> bool {
            if (imp.is_cpp) {
                return record(std::format("imports C++ header '{}'", imp.path));
            }
            if (imp.is_c) {
                return false;
            }
            if (imp.path == "core:build") {
                return record("imports manifest-only module 'core:build'");
            }
            if (imp.path.starts_with("core:") || imp.path.starts_with("ext:") || imp.path.starts_with("vendor:")) {
                if (!is_llvm_supported_stdlib_module(imp.path)) {
                    return record(std::format("imports stdlib/vendor module '{}' (Wave 8B-2 on --backend=llvm)", imp.path));
                }
            }
            return false;
        };
        if (hir_.cf) {
            for (const auto& imp : hir_.cf->ast.imports) {
                if (check_import(imp)) return finish();
            }
            for (const auto& imp : hir_.cf->ast.file_imports) {
                if (check_import(imp)) return finish();
            }
        }
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.is_extern_c) continue;
            for (const auto& bb : fn.blocks) {
                for (const auto& st : bb.stmts) {
                    if (const auto* asg = std::get_if<ir::MirStmtAssign>(&st)) {
                        if (const auto* mc = std::get_if<ir::MirRvMakeContainer>(&asg->rvalue)) {
                            const auto& tt = mir_.cf_types ? mir_.cf_types->type_table : fallback_tt_;
                            std::string_view th = sync_type_head(tt, mc->target_type);
                            bool is_sync_ctor = (mc->kind == ir::IrMakeKind::UserCtor || mc->kind == ir::IrMakeKind::StdlibCtor) &&
                                (is_sync_channel_type_name(th) || is_sync_mutex_type_name(th) || is_sync_atomic_type_name(th));
                            if (mc->kind == ir::IrMakeKind::StdlibCtor && mc->args.empty() && mc->target_type.is_valid() && !mc->target_type.is_unknown()) {
                                const auto& utd = tt.get(mc->target_type);
                                std::string_view qn = utd.base_name.empty() ? std::string_view(utd.name) : std::string_view(utd.base_name);
                                for (const auto& sm : mir_.structs) {
                                    if (sm.name == qn || sm.name.ends_with("." + std::string(qn)) || sm.name.ends_with("__" + std::string(qn))) {
                                        is_sync_ctor = true;
                                        break;
                                    }
                                }
                            }
                            if (mc->kind != ir::IrMakeKind::Slice && mc->kind != ir::IrMakeKind::Array &&
                                mc->kind != ir::IrMakeKind::Own && mc->kind != ir::IrMakeKind::Shared &&
                                mc->kind != ir::IrMakeKind::Set && mc->kind != ir::IrMakeKind::Map &&
                                mc->kind != ir::IrMakeKind::SortedSet && mc->kind != ir::IrMakeKind::SortedMap &&
                                mc->kind != ir::IrMakeKind::PriorityQueue && mc->kind != ir::IrMakeKind::MinQueue &&
                                mc->kind != ir::IrMakeKind::Deque &&
                                !is_sync_ctor) {
                                if (record("uses non-slice container make(...) (Wave 8B-2c on --backend=llvm)")) return finish();
                            }
                        } else if (std::holds_alternative<ir::MirRvOpaqueForeign>(asg->rvalue)) {
                            if (record("uses foreign expression (Wave 8B-2b on --backend=llvm)")) return finish();
                        }
                    }
                }
                if (const auto* mc = std::get_if<ir::MirTermCall>(&bb.terminator)) {
                    if (const auto* cf = std::get_if<ir::MirCallForeign>(&mc->callee)) {
                        if (!cf->is_c_import) {
                            if (record("calls non-C foreign function (Wave 8B-2b on --backend=llvm)")) return finish();
                        }
                    }
                }
            }
        }
        return finish();
    }

private:
    [[maybe_unused]] const ir::IrProgram& hir_;
    const ir::MirProgram& mir_;
    const build::BuildPlan& plan_;
    frontend::TypeTable fallback_tt_{};
    bool collect_all_ = false;
    std::vector<std::string> reasons_{};
};

// ---------------------------------------------------------------------------
// Direct Opaque-Pointer LLVM IR Emitter
// ---------------------------------------------------------------------------

