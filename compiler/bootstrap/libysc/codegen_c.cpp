#include "codegen_c.hpp"

#include <algorithm>
#include <cstdio>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ysc {

static std::string escape_line_path(const std::string& path) {
    std::string out;
    out.reserve(path.size());
    for (char c : path) {
        if (c == '\\') out += '/';
        else if (c == '"') out += "\\\"";
        else out += c;
    }
    return out;
}

static bool is_res(const std::string& t) {
    return t.find('!') != std::string::npos;
}

static std::string res_ok(const std::string& t) {
    return t.substr(0, t.find('!'));
}

static std::string res_err(const std::string& t) {
    return t.substr(t.find('!') + 1);
}

static bool is_ptr_type(const std::string& t) {
    return t.size() > 5 && t.compare(0, 4, "ptr<") == 0 && t.back() == '>';
}

static std::string ptr_inner(const std::string& t) {
    return t.substr(4, t.size() - 5);
}

static bool is_list_type(const std::string& t) {
    return t.size() > 6 && t.compare(0, 5, "List<") == 0 && t.back() == '>';
}

static std::string list_elem(const std::string& t) {
    return t.substr(5, t.size() - 6);
}

static bool is_task_type(const std::string& t) {
    return t.size() > 6 && t.compare(0, 5, "Task<") == 0 && t.back() == '>';
}

static std::string task_inner(const std::string& t) {
    return t.substr(5, t.size() - 6);
}

static bool is_channel_type(const std::string& t) {
    return t.size() > 9 && t.compare(0, 8, "Channel<") == 0 && t.back() == '>';
}

static std::string channel_inner(const std::string& t) {
    return t.substr(8, t.size() - 9);
}

static bool is_pool_type(const std::string& t) {
    return t.size() > 6 && t.compare(0, 5, "Pool<") == 0 && t.back() == '>';
}

static std::string pool_inner(const std::string& t) {
    return t.substr(5, t.size() - 6);
}

static bool is_handle_type(const std::string& t) {
    return t.size() > 8 && t.compare(0, 7, "Handle<") == 0 && t.back() == '>';
}

static std::string handle_inner(const std::string& t) {
    return t.substr(7, t.size() - 8);
}

static bool is_map_type(const std::string& t) {
    return t.size() > 6 && t.compare(0, 4, "Map<") == 0 && t.back() == '>';
}

static bool map_kv(const std::string& t, std::string& k, std::string& v) {
    if (!is_map_type(t)) return false;
    std::string inner = t.substr(4, t.size() - 5);
    int depth = 0;
    for (size_t i = 0; i < inner.size(); ++i) {
        if (inner[i] == '<') ++depth;
        else if (inner[i] == '>') --depth;
        else if (inner[i] == ',' && depth == 0) {
            k = inner.substr(0, i);
            v = inner.substr(i + 1);
            return true;
        }
    }
    return false;
}

static std::string type_slug(const std::string& t) {
    if (is_res(t)) return "res_" + type_slug(res_ok(t)) + "_" + type_slug(res_err(t));
    if (!t.empty() && t.back() == '?') return "opt_" + type_slug(t.substr(0, t.size() - 1));
    if (is_ptr_type(t)) return "ptr_" + type_slug(ptr_inner(t));
    if (is_list_type(t)) return "List_" + type_slug(list_elem(t));
    if (is_task_type(t)) return "Task_" + type_slug(task_inner(t));
    if (is_channel_type(t)) return "Channel_" + type_slug(channel_inner(t));
    if (is_pool_type(t)) return "Pool_" + type_slug(pool_inner(t));
    if (is_handle_type(t)) return "Handle_" + type_slug(handle_inner(t));
    if (is_map_type(t)) {
        std::string k, v;
        if (map_kv(t, k, v)) return "Map_" + type_slug(k) + "_" + type_slug(v);
    }
    return t;
}

static std::string map_type(const std::string& t) {
    if (is_res(t)) return "ys_" + type_slug(t);
    if (!t.empty() && t.back() == '?') return "ys_opt_" + type_slug(t.substr(0, t.size() - 1));
    if (is_ptr_type(t)) return map_type(ptr_inner(t)) + "*";
    if (is_list_type(t)) return "ys_list_t";
    if (is_task_type(t)) return "ys_task_t";
    if (is_channel_type(t)) return "ys_channel_t";
    if (is_pool_type(t)) return "ys_pool_t";
    if (is_handle_type(t)) return "ys_handle_t";
    if (is_map_type(t)) return "ys_map_t";
    if (t == "Arena") return "ys_arena_t";
    if (t == "int" || t == "int32") return "int32_t";
    if (t == "int8") return "int8_t";
    if (t == "int16") return "int16_t";
    if (t == "int64") return "int64_t";
    if (t == "uint8") return "uint8_t";
    if (t == "uint16") return "uint16_t";
    if (t == "uint32") return "uint32_t";
    if (t == "uint64") return "uint64_t";
    if (t == "usize") return "size_t";
    if (t == "float" || t == "float32") return "float";
    if (t == "float64") return "double";
    if (t == "string" || t == "str") return "ys_string";
    if (t == "bool") return "bool";
    if (t == "void") return "void";
    return "ys_" + t;
}

static const char* checked_bin_helper(const std::string& op, const std::string& type) {
    if (type == "int" || type == "int32" || type.empty()) {
        if (op == "+") return "ys_add_i32";
        if (op == "-") return "ys_sub_i32";
        if (op == "*") return "ys_mul_i32";
        if (op == "/") return "ys_div_i32";
        if (op == "%") return "ys_mod_i32";
    } else if (type == "int64") {
        if (op == "+") return "ys_add_i64";
        if (op == "-") return "ys_sub_i64";
        if (op == "*") return "ys_mul_i64";
        if (op == "/") return "ys_div_i64";
        if (op == "%") return "ys_mod_i64";
    }
    return nullptr;
}

static const char* checked_assign_helper(const std::string& op, const std::string& type) {
    if (type == "int" || type == "int32" || type.empty()) {
        if (op == "+=") return "ys_add_i32";
        if (op == "-=") return "ys_sub_i32";
        if (op == "*=") return "ys_mul_i32";
        if (op == "/=") return "ys_div_i32";
    } else if (type == "int64") {
        if (op == "+=") return "ys_add_i64";
        if (op == "-=") return "ys_sub_i64";
        if (op == "*=") return "ys_mul_i64";
        if (op == "/=") return "ys_div_i64";
    }
    return nullptr;
}

static bool is_droppable_type(const std::string& t) {
    return t == "Arena" || t == "string" || t == "str" ||
           is_list_type(t) || is_channel_type(t) || is_pool_type(t) || is_map_type(t);
}

struct DropVar {
    std::string name;
    std::string type;
};

// Tracks `mut` parameters, droppable locals for scope-exit cleanup,
// and hoisted pre-statements (for `try`, `else |e|`, and `take` moves).
struct EmitCtx {
    std::unordered_set<std::string> mut_params;
    const std::unordered_map<std::string, const EnumDecl*>* enums = nullptr;
    int tmp_counter = 0;
    std::string current_ret;
    std::ostringstream* pre = nullptr;
    int depth = 1;
    std::vector<std::vector<DropVar>> drop_scopes;
    std::vector<size_t> loop_scope_depths;
    std::ostringstream* task_defs = nullptr;
    const std::unordered_map<std::string, const FnDecl*>* fn_decls = nullptr;

    bool has_drop_vars() const {
        for (const auto& sc : drop_scopes) {
            if (!sc.empty()) return true;
        }
        return false;
    }

    std::string find_drop_type(const std::string& name) const {
        for (size_t i = drop_scopes.size(); i-- > 0;) {
            const auto& sc = drop_scopes[i];
            for (size_t j = sc.size(); j-- > 0;) {
                if (sc[j].name == name) return sc[j].type;
            }
        }
        return "";
    }
};

static void emit_indent(std::ostringstream& out, int depth);
static void emit_expr_raw(std::ostringstream& out, const Expr& e, EmitCtx& ctx);

static void emit_drop_var(std::ostringstream& out, const DropVar& v, int depth) {
    emit_indent(out, depth);
    if (v.type == "Arena") out << "ys_arena_free(&" << v.name << ");\n";
    else if (v.type == "string" || v.type == "str") out << "ys_string_free(&" << v.name << ");\n";
    else if (is_channel_type(v.type)) out << "ys_channel_free(&" << v.name << ");\n";
    else if (is_pool_type(v.type)) out << "ys_pool_free(&" << v.name << ");\n";
    else if (is_map_type(v.type)) out << "ys_map_free(&" << v.name << ");\n";
    else out << "ys_list_free(&" << v.name << ");\n";
}

static void emit_drops_from(std::ostringstream& out, const EmitCtx& ctx,
                            size_t from_scope, int depth,
                            const std::string& skip_var = "") {
    for (size_t i = ctx.drop_scopes.size(); i-- > from_scope;) {
        const auto& sc = ctx.drop_scopes[i];
        for (size_t j = sc.size(); j-- > 0;) {
            if (!skip_var.empty() && sc[j].name == skip_var) continue;
            emit_drop_var(out, sc[j], depth);
        }
    }
}

static std::string emit_take_move_if_droppable(const Expr& val, EmitCtx& ctx) {
    if (ctx.pre && val.kind == Expr::Kind::Var) {
        std::string dt = ctx.find_drop_type(val.name);
        if (!dt.empty()) {
            std::string mtmp = "_ys_mv" + std::to_string(ctx.tmp_counter++);
            emit_indent(*ctx.pre, ctx.depth);
            *ctx.pre << map_type(dt) << " " << mtmp << " = " << val.name << ";\n";
            emit_indent(*ctx.pre, ctx.depth);
            *ctx.pre << val.name << " = (" << map_type(dt) << "){ 0 };\n";
            return mtmp;
        }
    }
    return "";
}

static std::string escape_c_string(const std::string& raw) {
    std::string out;
    out.reserve(raw.size() + 2);
    for (unsigned char c : raw) {
        switch (c) {
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            case '\0': out += "\\0"; break;
            default:
                if (c < 0x20) {
                    char buf[5];
                    snprintf(buf, sizeof(buf), "\\x%02x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
                break;
        }
    }
    return out;
}

static void emit_expr(std::ostringstream& out, const Expr& e, EmitCtx& ctx) {
    if (!e.wrap_res_type.empty() && e.kind != Expr::Kind::Try) {
        out << "(" << map_type(e.wrap_res_type) << "){ .is_ok = true, .data.ok = ";
        if (!e.wrap_opt_type.empty()) {
            out << "(ys_opt_" << type_slug(e.wrap_opt_type) << "){ .has_value = true, .value = ";
            emit_expr_raw(out, e, ctx);
            out << " }";
        } else {
            emit_expr_raw(out, e, ctx);
        }
        out << " }";
        return;
    }
    if (!e.wrap_opt_type.empty()) {
        out << "(ys_opt_" << type_slug(e.wrap_opt_type) << "){ .has_value = true, .value = ";
        emit_expr_raw(out, e, ctx);
        out << " }";
        return;
    }
    if (!e.wrap_res_type.empty() && e.kind == Expr::Kind::Try && is_res(ctx.current_ret) &&
        res_ok(ctx.current_ret) != "void" && ctx.pre == nullptr) {
        emit_expr_raw(out, e, ctx);
        return;
    }
    emit_expr_raw(out, e, ctx);
}

static void emit_expr_raw(std::ostringstream& out, const Expr& e, EmitCtx& ctx) {
    switch (e.kind) {
        case Expr::Kind::IntLit:
            if (e.resolved_type == "int64") out << "(int64_t)" << e.int_val;
            else if (e.resolved_type == "uint64") out << "(uint64_t)" << e.int_val;
            else if (e.resolved_type == "uint32") out << "(uint32_t)" << e.int_val;
            else if (e.resolved_type == "usize") out << "(size_t)" << e.int_val;
            else if (e.resolved_type == "int8" || e.resolved_type == "int16" ||
                     e.resolved_type == "uint8" || e.resolved_type == "uint16") {
                out << "(" << map_type(e.resolved_type) << ")" << e.int_val;
            } else {
                out << e.int_val;
            }
            break;
        case Expr::Kind::FloatLit:
            if (e.resolved_type == "float64") out << e.raw_lit;
            else out << "((float)" << e.raw_lit << ")";
            break;
        case Expr::Kind::StringLit:
            out << "ys_str_lit(\"" << escape_c_string(e.raw_lit) << "\", " << e.raw_lit.size() << ")";
            break;
        case Expr::Kind::BoolLit:
            out << (e.bool_val ? "true" : "false");
            break;
        case Expr::Kind::NoneLit:
            out << "(ys_opt_" << type_slug(e.name) << "){ .has_value = false }";
            break;
        case Expr::Kind::OptElse:
            if (is_res(e.name) && ctx.pre) {
                std::string rtmp = "_ys_r" + std::to_string(ctx.tmp_counter++);
                std::string vtmp = "_ys_v" + std::to_string(ctx.tmp_counter++);
                std::string ok_t = res_ok(e.name);
                std::string err_t = res_err(e.name);

                std::ostringstream lhs_ss;
                emit_expr(lhs_ss, *e.lhs, ctx);
                emit_indent(*ctx.pre, ctx.depth);
                *ctx.pre << map_type(e.name) << " " << rtmp << " = " << lhs_ss.str() << ";\n";
                if (ok_t == "void") {
                    emit_indent(*ctx.pre, ctx.depth);
                    *ctx.pre << "if (!" << rtmp << ".is_ok) {\n";
                    if (!e.err_binding.empty()) {
                        emit_indent(*ctx.pre, ctx.depth + 1);
                        *ctx.pre << "const " << map_type(err_t) << " " << e.err_binding
                                 << " = " << rtmp << ".data.err;\n";
                        emit_indent(*ctx.pre, ctx.depth + 1);
                        *ctx.pre << "(void)" << e.err_binding << ";\n";
                    }
                    std::ostringstream rhs_ss;
                    emit_expr(rhs_ss, *e.rhs, ctx);
                    emit_indent(*ctx.pre, ctx.depth + 1);
                    *ctx.pre << rhs_ss.str() << ";\n";
                    emit_indent(*ctx.pre, ctx.depth);
                    *ctx.pre << "}\n";
                } else {
                    emit_indent(*ctx.pre, ctx.depth);
                    *ctx.pre << map_type(ok_t) << " " << vtmp << ";\n";
                    emit_indent(*ctx.pre, ctx.depth);
                    *ctx.pre << "if (" << rtmp << ".is_ok) {\n";
                    emit_indent(*ctx.pre, ctx.depth + 1);
                    *ctx.pre << vtmp << " = " << rtmp << ".data.ok;\n";
                    emit_indent(*ctx.pre, ctx.depth);
                    *ctx.pre << "} else {\n";
                    if (!e.err_binding.empty()) {
                        emit_indent(*ctx.pre, ctx.depth + 1);
                        *ctx.pre << "const " << map_type(err_t) << " " << e.err_binding
                                 << " = " << rtmp << ".data.err;\n";
                        emit_indent(*ctx.pre, ctx.depth + 1);
                        *ctx.pre << "(void)" << e.err_binding << ";\n";
                    }
                    std::ostringstream rhs_ss;
                    emit_expr(rhs_ss, *e.rhs, ctx);
                    emit_indent(*ctx.pre, ctx.depth + 1);
                    *ctx.pre << vtmp << " = " << rhs_ss.str() << ";\n";
                    emit_indent(*ctx.pre, ctx.depth);
                    *ctx.pre << "}\n";
                    out << vtmp;
                }
                break;
            }
            out << "ys_opt_else_" << type_slug(e.name) << "(";
            emit_expr(out, *e.lhs, ctx);
            out << ", ";
            emit_expr(out, *e.rhs, ctx);
            out << ")";
            break;
        case Expr::Kind::Try: {
            std::string rtmp = "_ys_r" + std::to_string(ctx.tmp_counter++);
            std::string ok_t = res_ok(e.name);
            std::ostringstream rhs_ss;
            emit_expr(rhs_ss, *e.rhs, ctx);
            if (ctx.pre) {
                emit_indent(*ctx.pre, ctx.depth);
                *ctx.pre << map_type(e.name) << " " << rtmp << " = " << rhs_ss.str() << ";\n";
                emit_indent(*ctx.pre, ctx.depth);
                *ctx.pre << "if (!" << rtmp << ".is_ok) {\n";
                emit_drops_from(*ctx.pre, ctx, 0, ctx.depth + 1);
                emit_indent(*ctx.pre, ctx.depth + 1);
                *ctx.pre << "return (" << map_type(ctx.current_ret)
                         << "){ .is_ok = false, .data.err = " << rtmp << ".data.err };\n";
                emit_indent(*ctx.pre, ctx.depth);
                *ctx.pre << "}\n";
            }
            if (ok_t != "void") {
                out << rtmp << ".data.ok";
            }
            break;
        }
        case Expr::Kind::Var:
            if (ctx.mut_params.count(e.name)) out << "(*" << e.name << ")";
            else out << e.name;
            break;
        case Expr::Kind::ArrayLit:
            out << "{ ";
            for (size_t i = 0; i < e.elems.size(); ++i) {
                if (i > 0) out << ", ";
                emit_expr(out, *e.elems[i], ctx);
            }
            out << " }";
            break;
        case Expr::Kind::Index:
            if (is_list_type(e.resolved_type) && e.lhs && e.lhs->kind == Expr::Kind::Var) {
                std::string recv = e.lhs->name;
                if (!ctx.mut_params.count(recv)) recv = "&(" + recv + ")";
                out << "(*ys_" << type_slug(e.resolved_type) << "_get_ptr(" << recv << ", (size_t)(";
                emit_expr(out, *e.rhs, ctx);
                out << "), \"" << escape_line_path(e.span.file) << "\", " << e.span.line << "))";
                break;
            }
            emit_expr(out, *e.lhs, ctx);
            if (e.int_val < 0) {
                out << "[";
                emit_expr(out, *e.rhs, ctx);
                out << "]";
            } else {
                out << "[ys_bounds_check((size_t)(";
                emit_expr(out, *e.rhs, ctx);
                out << "), " << e.int_val << ", \""
                    << escape_line_path(e.span.file) << "\", " << e.span.line << ")]";
            }
            break;
        case Expr::Kind::FieldAccess:
            if (e.lhs->kind == Expr::Kind::Var && ctx.mut_params.count(e.lhs->name)) {
                out << e.lhs->name << "->" << e.name;
            } else {
                emit_expr(out, *e.lhs, ctx);
                out << "." << e.name;
            }
            break;
        case Expr::Kind::StructLit:
            out << "(ys_" << e.name << "){ ";
            for (size_t i = 0; i < e.fields.size(); ++i) {
                if (i > 0) out << ", ";
                out << "." << e.fields[i].name << " = ";
                emit_expr(out, *e.fields[i].value, ctx);
            }
            out << " }";
            break;
        case Expr::Kind::EnumInit:
            out << "(ys_" << e.name << "){ .tag = ys_" << e.name << "_" << e.variant;
            if (!e.args.empty()) {
                out << ", .data." << e.variant << " = { ";
                for (size_t i = 0; i < e.args.size(); ++i) {
                    if (i > 0) out << ", ";
                    out << "._" << i << " = ";
                    emit_expr(out, *e.args[i].value, ctx);
                }
                out << " }";
            }
            out << " }";
            break;
        case Expr::Kind::Cast:
            out << "((" << map_type(e.name) << ")(";
            emit_expr(out, *e.rhs, ctx);
            out << "))";
            break;
        case Expr::Kind::Unary:
            if (e.op == "-" && (e.resolved_type == "int8" || e.resolved_type == "int16")) {
                out << "(" << map_type(e.resolved_type) << ")";
            }
            out << "(" << e.op;
            emit_expr(out, *e.rhs, ctx);
            out << ")";
            break;
        case Expr::Kind::Binary:
            if ((e.op == "==" || e.op == "!=") && e.resolved_type == "string") {
                if (e.op == "!=") out << "(!";
                out << "ys_str_eq(";
                emit_expr(out, *e.lhs, ctx);
                out << ", ";
                emit_expr(out, *e.rhs, ctx);
                out << ")";
                if (e.op == "!=") out << ")";
            } else if (e.op == "%" && (e.resolved_type == "float" || e.resolved_type == "float32" ||
                                       e.resolved_type == "float64")) {
                out << ((e.resolved_type == "float64") ? "fmod(" : "fmodf(");
                emit_expr(out, *e.lhs, ctx);
                out << ", ";
                emit_expr(out, *e.rhs, ctx);
                out << ")";
            } else if (const char* helper = checked_bin_helper(e.op, e.resolved_type)) {
                out << helper << "(";
                emit_expr(out, *e.lhs, ctx);
                out << ", ";
                emit_expr(out, *e.rhs, ctx);
                out << ", \"" << escape_line_path(e.span.file) << "\", " << e.span.line << ")";
            } else {
                bool need_cast = (e.resolved_type == "int8" || e.resolved_type == "int16" ||
                                  e.resolved_type == "uint8" || e.resolved_type == "uint16");
                if (need_cast) out << "(" << map_type(e.resolved_type) << ")";
                out << "(";
                emit_expr(out, *e.lhs, ctx);
                out << " " << e.op << " ";
                emit_expr(out, *e.rhs, ctx);
                out << ")";
            }
            break;
        case Expr::Kind::Spawn: {
            const Expr& call = *e.rhs;
            std::string inner = task_inner(e.resolved_type);
            int tid = ctx.tmp_counter++;
            std::string ctx_name = "_ys_task_ctx_" + std::to_string(tid);
            std::string run_name = "_ys_task_run_" + std::to_string(tid);
            if (ctx.task_defs && ctx.fn_decls) {
                auto fit = ctx.fn_decls->find(call.name);
                *ctx.task_defs << "typedef struct " << ctx_name << " {\n";
                if (inner != "void") {
                    *ctx.task_defs << "    " << map_type(inner) << " result;\n";
                }
                if (fit != ctx.fn_decls->end()) {
                    for (size_t i = 0; i < fit->second->params.size(); ++i) {
                        *ctx.task_defs << "    " << map_type(fit->second->params[i].type)
                                       << " a" << i << ";\n";
                    }
                }
                *ctx.task_defs << "} " << ctx_name << ";\n";
                *ctx.task_defs << "static void " << run_name << "(void* raw) {\n";
                *ctx.task_defs << "    " << ctx_name << "* c = (" << ctx_name << "*)raw;\n";
                *ctx.task_defs << "    ";
                if (inner != "void") *ctx.task_defs << "c->result = ";
                *ctx.task_defs << "ys_" << call.name << "(";
                if (fit != ctx.fn_decls->end()) {
                    for (size_t i = 0; i < fit->second->params.size(); ++i) {
                        if (i > 0) *ctx.task_defs << ", ";
                        *ctx.task_defs << "c->a" << i;
                    }
                }
                *ctx.task_defs << ");\n}\n\n";
            }
            if (ctx.pre) {
                std::string ptmp = "_ys_tp" + std::to_string(tid);
                emit_indent(*ctx.pre, ctx.depth);
                *ctx.pre << ctx_name << "* " << ptmp << " = (" << ctx_name << "*)ys_alloc(sizeof(" << ctx_name << "));\n";
                for (size_t i = 0; i < call.args.size(); ++i) {
                    emit_indent(*ctx.pre, ctx.depth);
                    *ctx.pre << ptmp << "->a" << i << " = ";
                    emit_expr(*ctx.pre, *call.args[i].value, ctx);
                    *ctx.pre << ";\n";
                }
                out << "ys_task_spawn(" << run_name << ", " << ptmp << ")";
            }
            break;
        }
        case Expr::Kind::AddrOf:
            out << "(&";
            emit_expr(out, *e.rhs, ctx);
            out << ")";
            break;
        case Expr::Kind::Deref:
            out << "(*";
            emit_expr(out, *e.rhs, ctx);
            out << ")";
            break;
        case Expr::Kind::AssocCall: {
            out << "ys_" << type_slug(e.name) << "_" << e.variant << "(";
            for (size_t i = 0; i < e.args.size(); ++i) {
                if (i > 0) out << ", ";
                const CallArg& arg = e.args[i];
                if (arg.mode == PassMode::Mut) {
                    if (arg.value->kind == Expr::Kind::Var && ctx.mut_params.count(arg.value->name)) {
                        out << arg.value->name;
                    } else {
                        out << "&(";
                        emit_expr(out, *arg.value, ctx);
                        out << ")";
                    }
                } else {
                    emit_expr(out, *arg.value, ctx);
                }
            }
            out << ")";
            break;
        }
        case Expr::Kind::MethodCall: {
            if (is_task_type(e.resolved_type) && e.name == "wait") {
                std::string inner = task_inner(e.resolved_type);
                std::string ttmp = "_ys_tw" + std::to_string(ctx.tmp_counter++);
                if (ctx.pre) {
                    emit_indent(*ctx.pre, ctx.depth);
                    *ctx.pre << "ys_task_t " << ttmp << " = ";
                    emit_expr(*ctx.pre, *e.lhs, ctx);
                    *ctx.pre << ";\n";
                    if (inner == "void") {
                        emit_indent(*ctx.pre, ctx.depth);
                        *ctx.pre << "free(ys_task_join(&" << ttmp << "));\n";
                        out << "(void)0";
                    } else {
                        std::string vtmp = "_ys_tv" + std::to_string(ctx.tmp_counter++);
                        emit_indent(*ctx.pre, ctx.depth);
                        *ctx.pre << map_type(inner) << "* " << ttmp << "_p = (" << map_type(inner)
                                 << "*)ys_task_join(&" << ttmp << ");\n";
                        emit_indent(*ctx.pre, ctx.depth);
                        *ctx.pre << map_type(inner) << " " << vtmp << " = *" << ttmp << "_p;\n";
                        emit_indent(*ctx.pre, ctx.depth);
                        *ctx.pre << "free(" << ttmp << "_p);\n";
                        out << vtmp;
                    }
                }
                break;
            }
            PassMode self_mode = static_cast<PassMode>(e.int_val);
            out << "ys_" << type_slug(e.resolved_type) << "_" << e.name << "(";
            if (self_mode == PassMode::Mut) {
                if (e.lhs->kind == Expr::Kind::Var && ctx.mut_params.count(e.lhs->name)) {
                    out << e.lhs->name;
                } else {
                    out << "&(";
                    emit_expr(out, *e.lhs, ctx);
                    out << ")";
                }
            } else {
                emit_expr(out, *e.lhs, ctx);
            }
            for (size_t i = 0; i < e.args.size(); ++i) {
                out << ", ";
                const CallArg& arg = e.args[i];
                if (arg.mode == PassMode::Mut) {
                    if (arg.value->kind == Expr::Kind::Var && ctx.mut_params.count(arg.value->name)) {
                        out << arg.value->name;
                    } else {
                        out << "&(";
                        emit_expr(out, *arg.value, ctx);
                        out << ")";
                    }
                } else if (arg.mode == PassMode::Take) {
                    std::string mtmp = emit_take_move_if_droppable(*arg.value, ctx);
                    if (!mtmp.empty()) out << mtmp;
                    else emit_expr(out, *arg.value, ctx);
                } else {
                    emit_expr(out, *arg.value, ctx);
                }
            }
            if (is_list_type(e.resolved_type) && e.name == "set") {
                out << ", \"" << escape_line_path(e.span.file) << "\", " << e.span.line;
            }
            out << ")";
            break;
        }
        case Expr::Kind::CCall:
            out << e.variant << "(";
            for (size_t i = 0; i < e.args.size(); ++i) {
                if (i > 0) out << ", ";
                emit_expr(out, *e.args[i].value, ctx);
            }
            out << ")";
            break;
        case Expr::Kind::Call:
            if (e.name == "print" || e.name == "println" || e.name == "eprint") {
                const std::string& at = e.resolved_type;
                if (e.name == "eprint") {
                    out << "ys_eprint_str(";
                } else {
                    std::string prefix = (e.name == "println") ? "ys_println_" : "ys_print_";
                    if (at == "string") out << prefix << "str(";
                    else if (at == "bool") out << prefix << "bool(";
                    else if (at == "float" || at == "float32" || at == "float64") out << prefix << "f64((double)(";
                    else if (at == "uint8" || at == "uint16" || at == "uint32" ||
                             at == "uint64" || at == "usize") out << prefix << "u64((uint64_t)(";
                    else out << prefix << "i64((int64_t)(";
                }
                emit_expr(out, *e.args[0].value, ctx);
                if (e.name != "eprint" && at != "string" && at != "bool") out << ")";
                out << ")";
                break;
            }
            out << "ys_" << e.name << "(";
            for (size_t i = 0; i < e.args.size(); ++i) {
                if (i > 0) out << ", ";
                const CallArg& arg = e.args[i];
                if (arg.mode == PassMode::Mut) {
                    if (arg.value->kind == Expr::Kind::Var && ctx.mut_params.count(arg.value->name)) {
                        out << arg.value->name;
                    } else {
                        out << "&(";
                        emit_expr(out, *arg.value, ctx);
                        out << ")";
                    }
                } else if (arg.mode == PassMode::Take) {
                    std::string mtmp = emit_take_move_if_droppable(*arg.value, ctx);
                    if (!mtmp.empty()) out << mtmp;
                    else emit_expr(out, *arg.value, ctx);
                } else {
                    emit_expr(out, *arg.value, ctx);
                }
            }
            out << ")";
            break;
    }
}

static void emit_indent(std::ostringstream& out, int depth) {
    for (int i = 0; i < depth; ++i) out << "    ";
}

static void emit_stmt(std::ostringstream& out, const Stmt& s, int depth, EmitCtx& ctx);

static bool block_always_exits(const std::vector<std::unique_ptr<Stmt>>& stmts) {
    if (stmts.empty()) return false;
    Stmt::Kind k = stmts.back()->kind;
    return k == Stmt::Kind::Return || k == Stmt::Kind::Fail ||
           k == Stmt::Kind::Break || k == Stmt::Kind::Continue;
}

static void emit_scoped_block(std::ostringstream& out,
                              const std::vector<std::unique_ptr<Stmt>>& stmts,
                              int depth, EmitCtx& ctx, bool is_loop = false) {
    size_t idx = ctx.drop_scopes.size();
    ctx.drop_scopes.emplace_back();
    if (is_loop) ctx.loop_scope_depths.push_back(idx);
    for (const auto& child : stmts) emit_stmt(out, *child, depth, ctx);
    if (is_loop) ctx.loop_scope_depths.pop_back();
    if (!block_always_exits(stmts)) emit_drops_from(out, ctx, idx, depth);
    ctx.drop_scopes.pop_back();
}

static void emit_stmt(std::ostringstream& out, const Stmt& s, int depth, EmitCtx& ctx) {
    std::ostringstream pre;
    std::ostringstream body;
    std::ostringstream* prev_pre = ctx.pre;
    int prev_depth = ctx.depth;
    ctx.pre = &pre;
    ctx.depth = depth;

    auto flush = [&]() {
        ctx.pre = prev_pre;
        ctx.depth = prev_depth;
        out << "#line " << s.span.line << " \"" << escape_line_path(s.span.file) << "\"\n";
        if (!pre.str().empty()) out << pre.str();
        out << body.str();
    };

    emit_indent(body, depth);

    switch (s.kind) {
        case Stmt::Kind::VarDecl:
            if (s.is_const) body << "const ";
            body << map_type(s.type) << " " << s.name;
            if (s.array_len >= 0) body << "[" << s.array_len << "]";
            if (s.expr) {
                body << " = ";
                emit_expr(body, *s.expr, ctx);
            } else if (!s.type.empty() && s.type.back() == '?') {
                body << " = { .has_value = false }";
            }
            body << ";\n";
            if (!s.is_const && is_droppable_type(s.type)) {
                if (s.expr && s.expr->kind == Expr::Kind::Var && s.expr->name != s.name) {
                    std::string dt = ctx.find_drop_type(s.expr->name);
                    if (!dt.empty()) {
                        emit_indent(body, depth);
                        body << s.expr->name << " = (" << map_type(dt) << "){ 0 };\n";
                    }
                }
                if (!ctx.drop_scopes.empty()) {
                    ctx.drop_scopes.back().push_back({s.name, s.type});
                }
            }
            break;
        case Stmt::Kind::Assign: {
            bool is_mut_param = ctx.mut_params.count(s.name) > 0;
            std::string lhs;
            if (s.index_expr) {
                std::ostringstream idx_ss;
                if (s.array_len == -2) {
                    std::string recv = is_mut_param ? s.name : ("&(" + s.name + ")");
                    idx_ss << "(*ys_" << type_slug(s.list_type) << "_at(" << recv << ", (size_t)(";
                    emit_expr(idx_ss, *s.index_expr, ctx);
                    idx_ss << "), \"" << escape_line_path(s.span.file) << "\", " << s.span.line << "))";
                } else {
                    idx_ss << s.name << "[ys_bounds_check((size_t)(";
                    emit_expr(idx_ss, *s.index_expr, ctx);
                    idx_ss << "), " << s.array_len << ", \""
                           << escape_line_path(s.span.file) << "\", " << s.span.line << ")]";
                }
                lhs = idx_ss.str();
            } else if (!s.field.empty()) {
                lhs = s.name + (is_mut_param ? "->" : ".") + s.field;
            } else {
                lhs = is_mut_param ? ("(*" + s.name + ")") : s.name;
            }
            if (const char* helper = checked_assign_helper(s.op, s.type)) {
                body << lhs << " = " << helper << "(" << lhs << ", ";
                emit_expr(body, *s.expr, ctx);
                body << ", \"" << escape_line_path(s.span.file) << "\", " << s.span.line << ");\n";
            } else if (s.op != "=") {
                body << lhs << " " << s.op << " ";
                emit_expr(body, *s.expr, ctx);
                body << ";\n";
            } else {
                body << lhs << " = ";
                emit_expr(body, *s.expr, ctx);
                body << ";\n";
            }
            break;
        }
        case Stmt::Kind::If:
            if (!s.unwrap_binding.empty()) {
                std::string tmp = "_ys_o" + std::to_string(ctx.tmp_counter++);
                body << "{\n";
                emit_indent(body, depth + 1);
                body << "ys_opt_" << type_slug(s.unwrap_type) << " " << tmp << " = ";
                emit_expr(body, *s.expr, ctx);
                body << ";\n";
                emit_indent(body, depth + 1);
                body << "if (" << tmp << ".has_value) {\n";
                emit_indent(body, depth + 2);
                body << "const " << map_type(s.unwrap_type) << " " << s.unwrap_binding
                     << " = " << tmp << ".value;\n";
                emit_scoped_block(body, s.body, depth + 2, ctx);
                emit_indent(body, depth + 1);
                body << "}";
                if (!s.else_body.empty()) {
                    body << " else {\n";
                    emit_scoped_block(body, s.else_body, depth + 2, ctx);
                    emit_indent(body, depth + 1);
                    body << "}";
                }
                body << "\n";
                emit_indent(body, depth);
                body << "}\n";
                break;
            }
            body << "if (";
            emit_expr(body, *s.expr, ctx);
            body << ") {\n";
            emit_scoped_block(body, s.body, depth + 1, ctx);
            emit_indent(body, depth);
            body << "}";
            if (!s.else_body.empty()) {
                body << " else {\n";
                emit_scoped_block(body, s.else_body, depth + 1, ctx);
                emit_indent(body, depth);
                body << "}";
            }
            body << "\n";
            break;
        case Stmt::Kind::Match: {
            std::string tmp = "_ys_m" + std::to_string(ctx.tmp_counter++);
            body << "{\n";
            emit_indent(body, depth + 1);
            body << "ys_" << s.name << " " << tmp << " = ";
            emit_expr(body, *s.expr, ctx);
            body << ";\n";
            emit_indent(body, depth + 1);
            body << "switch (" << tmp << ".tag) {\n";

            const EnumDecl* ed = nullptr;
            if (ctx.enums) {
                auto it = ctx.enums->find(s.name);
                if (it != ctx.enums->end()) ed = it->second;
            }

            bool has_wildcard = false;
            for (const auto& arm : s.arms) {
                emit_indent(body, depth + 2);
                if (arm.is_wildcard) {
                    has_wildcard = true;
                    body << "default: {\n";
                } else {
                    body << "case ys_" << s.name << "_" << arm.variant << ": {\n";
                    if (ed) {
                        for (const auto& v : ed->variants) {
                            if (v.name != arm.variant) continue;
                            for (size_t i = 0; i < arm.bindings.size(); ++i) {
                                emit_indent(body, depth + 3);
                                body << "const " << map_type(v.payload_types[i]) << " "
                                     << arm.bindings[i] << " = " << tmp << ".data."
                                     << arm.variant << "._" << i << ";\n";
                            }
                            break;
                        }
                    }
                }
                emit_scoped_block(body, arm.body, depth + 3, ctx);
                emit_indent(body, depth + 3);
                body << "break;\n";
                emit_indent(body, depth + 2);
                body << "}\n";
            }
            if (!has_wildcard) {
                emit_indent(body, depth + 2);
                body << "default: ys_panic(\"unreachable match arm\", \""
                     << escape_line_path(s.span.file) << "\", " << s.span.line << ");\n";
            }
            emit_indent(body, depth + 1);
            body << "}\n";
            emit_indent(body, depth);
            body << "}\n";
            break;
        }
        case Stmt::Kind::While:
            body << "while (";
            emit_expr(body, *s.expr, ctx);
            body << ") {\n";
            emit_scoped_block(body, s.body, depth + 1, ctx, true);
            emit_indent(body, depth);
            body << "}\n";
            break;
        case Stmt::Kind::ForRange:
            body << "for (int32_t " << s.name << " = ";
            emit_expr(body, *s.expr, ctx);
            body << "; " << s.name << " < ";
            emit_expr(body, *s.end_expr, ctx);
            body << "; ++" << s.name << ") {\n";
            emit_scoped_block(body, s.body, depth + 1, ctx, true);
            emit_indent(body, depth);
            body << "}\n";
            break;
        case Stmt::Kind::ForIn: {
            std::string ct = map_type(list_elem(s.list_type));
            std::string slug = type_slug(s.list_type);
            std::string loc = "\"" + escape_line_path(s.span.file) + "\", " + std::to_string(s.span.line);
            std::string ltmp = "_ys_l" + std::to_string(ctx.tmp_counter++);
            std::string itmp = "_ys_i" + std::to_string(ctx.tmp_counter++);
            body << "{\n";
            if (s.is_mut) {
                bool was_mut = ctx.mut_params.count(s.name) > 0;
                emit_indent(body, depth + 1);
                body << "ys_list_t* " << ltmp << " = ";
                if (ctx.mut_params.count(s.expr->name)) body << s.expr->name;
                else body << "&(" << s.expr->name << ")";
                body << ";\n";
                emit_indent(body, depth + 1);
                body << "for (size_t " << itmp << " = 0; " << itmp << " < " << ltmp << "->len; ++" << itmp << ") {\n";
                emit_indent(body, depth + 2);
                body << ct << "* " << s.name << " = ys_" << slug << "_at(" << ltmp << ", " << itmp << ", " << loc << ");\n";
                ctx.mut_params.insert(s.name);
                emit_scoped_block(body, s.body, depth + 2, ctx, true);
                if (!was_mut) ctx.mut_params.erase(s.name);
                emit_indent(body, depth + 1);
                body << "}\n";
            } else {
                emit_indent(body, depth + 1);
                body << "ys_list_t " << ltmp << " = ";
                emit_expr(body, *s.expr, ctx);
                body << ";\n";
                emit_indent(body, depth + 1);
                body << "for (size_t " << itmp << " = 0; " << itmp << " < ys_list_len(&" << ltmp << "); ++" << itmp << ") {\n";
                emit_indent(body, depth + 2);
                body << "const " << ct << " " << s.name << " = *ys_" << slug << "_get_ptr(&" << ltmp << ", " << itmp << ", " << loc << ");\n";
                emit_scoped_block(body, s.body, depth + 2, ctx, true);
                emit_indent(body, depth + 1);
                body << "}\n";
            }
            emit_indent(body, depth);
            body << "}\n";
            break;
        }
        case Stmt::Kind::Return: {
            bool has_drops = ctx.has_drop_vars();
            if (!s.expr && is_res(ctx.current_ret)) {
                if (has_drops) {
                    emit_drops_from(body, ctx, 0, depth);
                    emit_indent(body, depth);
                }
                body << "return (" << map_type(ctx.current_ret) << "){ .is_ok = true };\n";
                break;
            }
            if (s.expr && s.expr->kind == Expr::Kind::Try && is_res(ctx.current_ret)) {
                std::ostringstream val_ss;
                emit_expr_raw(val_ss, *s.expr, ctx);
                if (res_ok(ctx.current_ret) == "void") {
                    if (has_drops) {
                        emit_drops_from(body, ctx, 0, depth);
                        emit_indent(body, depth);
                    }
                    body << "return (" << map_type(ctx.current_ret) << "){ .is_ok = true };\n";
                } else if (has_drops) {
                    std::string rtmp = "_ys_ret" + std::to_string(ctx.tmp_counter++);
                    body << map_type(res_ok(ctx.current_ret)) << " " << rtmp << " = " << val_ss.str() << ";\n";
                    emit_drops_from(body, ctx, 0, depth);
                    emit_indent(body, depth);
                    body << "return (" << map_type(ctx.current_ret)
                         << "){ .is_ok = true, .data.ok = " << rtmp << " };\n";
                } else {
                    body << "return (" << map_type(ctx.current_ret)
                         << "){ .is_ok = true, .data.ok = " << val_ss.str() << " };\n";
                }
                break;
            }
            if (!s.expr) {
                if (has_drops) {
                    emit_drops_from(body, ctx, 0, depth);
                    emit_indent(body, depth);
                }
                body << "return;\n";
                break;
            }
            if (has_drops) {
                if (s.expr->kind == Expr::Kind::Var && is_droppable_type(ctx.current_ret)) {
                    emit_drops_from(body, ctx, 0, depth, s.expr->name);
                    emit_indent(body, depth);
                    body << "return " << s.expr->name << ";\n";
                } else {
                    std::string rtmp = "_ys_ret" + std::to_string(ctx.tmp_counter++);
                    body << map_type(ctx.current_ret) << " " << rtmp << " = ";
                    emit_expr(body, *s.expr, ctx);
                    body << ";\n";
                    emit_drops_from(body, ctx, 0, depth);
                    emit_indent(body, depth);
                    body << "return " << rtmp << ";\n";
                }
                break;
            }
            body << "return ";
            emit_expr(body, *s.expr, ctx);
            body << ";\n";
            break;
        }
        case Stmt::Kind::Fail:
            if (ctx.has_drop_vars()) {
                std::string etmp = "_ys_err" + std::to_string(ctx.tmp_counter++);
                body << map_type(res_err(s.type)) << " " << etmp << " = ";
                emit_expr(body, *s.expr, ctx);
                body << ";\n";
                emit_drops_from(body, ctx, 0, depth);
                emit_indent(body, depth);
                body << "return (" << map_type(s.type) << "){ .is_ok = false, .data.err = " << etmp << " };\n";
            } else {
                body << "return (" << map_type(s.type) << "){ .is_ok = false, .data.err = ";
                emit_expr(body, *s.expr, ctx);
                body << " };\n";
            }
            break;
        case Stmt::Kind::Break:
            if (!ctx.loop_scope_depths.empty()) {
                emit_drops_from(body, ctx, ctx.loop_scope_depths.back(), depth);
                emit_indent(body, depth);
            }
            body << "break;\n";
            break;
        case Stmt::Kind::Continue:
            if (!ctx.loop_scope_depths.empty()) {
                emit_drops_from(body, ctx, ctx.loop_scope_depths.back(), depth);
                emit_indent(body, depth);
            }
            body << "continue;\n";
            break;
        case Stmt::Kind::Unsafe:
            body << "{\n";
            emit_scoped_block(body, s.body, depth + 1, ctx);
            emit_indent(body, depth);
            body << "}\n";
            break;
        case Stmt::Kind::DerefAssign:
            body << "(*";
            emit_expr(body, *s.expr, ctx);
            body << ") = ";
            emit_expr(body, *s.value, ctx);
            body << ";\n";
            break;
        case Stmt::Kind::ExprStmt:
            if (s.expr && s.expr->kind == Expr::Kind::Try && res_ok(s.expr->name) == "void") {
                std::ostringstream dummy;
                emit_expr_raw(dummy, *s.expr, ctx);
                break;
            }
            emit_expr(body, *s.expr, ctx);
            body << ";\n";
            break;
    }

    flush();
}

// Non-main functions use a ys_ prefix to avoid colliding with C keywords or libc symbols.
static void emit_fn_sig(std::ostringstream& out, const FnDecl& fn) {
    if (fn.owner_type.empty() && fn.name == "main") {
        out << "int main(void)";
        return;
    }
    if (!fn.owner_type.empty()) {
        out << map_type(fn.return_type) << " ys_" << fn.owner_type << "_" << fn.name << "(";
    } else {
        out << map_type(fn.return_type) << " ys_" << fn.name << "(";
    }
    if (fn.params.empty()) {
        out << "void";
    } else {
        for (size_t i = 0; i < fn.params.size(); ++i) {
            if (i > 0) out << ", ";
            out << map_type(fn.params[i].type);
            if (fn.params[i].mode == PassMode::Mut) out << "*";
            out << " " << fn.params[i].name;
        }
    }
    out << ")";
}

static void collect_type_ref(const std::string& t, std::unordered_set<std::string>& opts,
                             std::unordered_set<std::string>& results,
                             std::unordered_set<std::string>& lists) {
    if (t.empty()) return;
    if (is_res(t)) {
        results.insert(t);
        collect_type_ref(res_ok(t), opts, results, lists);
        collect_type_ref(res_err(t), opts, results, lists);
    } else if (t.back() == '?') {
        std::string inner = t.substr(0, t.size() - 1);
        opts.insert(inner);
        collect_type_ref(inner, opts, results, lists);
    } else if (is_map_type(t)) {
        std::string k, v;
        if (map_kv(t, k, v)) {
            lists.insert(t);
            collect_type_ref(k, opts, results, lists);
            collect_type_ref(v, opts, results, lists);
        }
    } else if (is_pool_type(t)) {
        lists.insert(t);
        collect_type_ref(pool_inner(t), opts, results, lists);
    } else if (is_channel_type(t)) {
        lists.insert(t);
        collect_type_ref(channel_inner(t), opts, results, lists);
    } else if (is_list_type(t)) {
        lists.insert(t);
        collect_type_ref(list_elem(t), opts, results, lists);
    }
}

static void collect_types_expr(const Expr& e, std::unordered_set<std::string>& opts,
                               std::unordered_set<std::string>& results,
                               std::unordered_set<std::string>& lists) {
    if (!e.wrap_opt_type.empty()) opts.insert(e.wrap_opt_type);
    if (!e.wrap_res_type.empty()) results.insert(e.wrap_res_type);
    collect_type_ref(e.resolved_type, opts, results, lists);
    collect_type_ref(e.wrap_opt_type, opts, results, lists);
    collect_type_ref(e.wrap_res_type, opts, results, lists);
    if (is_list_type(e.name)) {
        lists.insert(e.name);
        collect_type_ref(list_elem(e.name), opts, results, lists);
    }
    if (e.kind == Expr::Kind::NoneLit && !e.name.empty()) opts.insert(e.name);
    if (e.kind == Expr::Kind::OptElse && !e.name.empty()) {
        if (is_res(e.name)) results.insert(e.name);
        else opts.insert(e.name);
        collect_type_ref(e.name, opts, results, lists);
    }
    if (e.kind == Expr::Kind::Try && !e.name.empty()) results.insert(e.name);
    if (e.lhs) collect_types_expr(*e.lhs, opts, results, lists);
    if (e.rhs) collect_types_expr(*e.rhs, opts, results, lists);
    for (const auto& a : e.args) if (a.value) collect_types_expr(*a.value, opts, results, lists);
    for (const auto& f : e.fields) if (f.value) collect_types_expr(*f.value, opts, results, lists);
    for (const auto& el : e.elems) if (el) collect_types_expr(*el, opts, results, lists);
}

static void collect_types_stmt(const Stmt& s, std::unordered_set<std::string>& opts,
                               std::unordered_set<std::string>& results,
                               std::unordered_set<std::string>& lists) {
    if (is_res(s.type)) results.insert(s.type);
    else if (!s.type.empty() && s.type.back() == '?') opts.insert(s.type.substr(0, s.type.size() - 1));
    collect_type_ref(s.type, opts, results, lists);
    if (!s.unwrap_type.empty()) opts.insert(s.unwrap_type);
    collect_type_ref(s.unwrap_type, opts, results, lists);
    if (s.expr) collect_types_expr(*s.expr, opts, results, lists);
    if (s.index_expr) collect_types_expr(*s.index_expr, opts, results, lists);
    if (s.end_expr) collect_types_expr(*s.end_expr, opts, results, lists);
    if (s.value) collect_types_expr(*s.value, opts, results, lists);
    for (const auto& c : s.body) collect_types_stmt(*c, opts, results, lists);
    for (const auto& c : s.else_body) collect_types_stmt(*c, opts, results, lists);
    for (const auto& a : s.arms) for (const auto& c : a.body) collect_types_stmt(*c, opts, results, lists);
}

static void emit_list_wrappers(std::ostringstream& out, const std::string& elem) {
    std::string list_type = "List<" + elem + ">";
    std::string ct = map_type(elem);
    std::string slug = type_slug(list_type);
    std::string opt = "ys_opt_" + type_slug(elem);
    out << "static inline ys_list_t ys_" << slug << "_new(void) { return ys_list_new(sizeof(" << ct << ")); }\n";
    out << "static inline ys_list_t ys_" << slug << "_in(ys_arena_t* arena) { return ys_list_in(arena, sizeof(" << ct << ")); }\n";
    out << "static inline void ys_" << slug << "_push(ys_list_t* self, " << ct << " item) { ys_list_push(self, &item); }\n";
    out << "static inline " << opt << " ys_" << slug << "_pop(ys_list_t* self) {\n";
    out << "    " << opt << " o = {0};\n";
    out << "    o.has_value = ys_list_pop(self, &o.value);\n";
    out << "    return o;\n}\n";
    out << "static inline " << opt << " ys_" << slug << "_get(ys_list_t self, size_t idx) {\n";
    out << "    " << opt << " o = {0};\n";
    out << "    o.has_value = ys_list_get(&self, idx, &o.value);\n";
    out << "    return o;\n}\n";
    out << "static inline void ys_" << slug << "_set(ys_list_t* self, size_t idx, " << ct << " item, const char* file, int32_t line) { ys_list_set(self, idx, &item, file, line); }\n";
    out << "static inline " << ct << "* ys_" << slug << "_at(ys_list_t* self, size_t idx, const char* file, int32_t line) {\n";
    out << "    if (idx >= self->len) ys_panic(\"index out of bounds\", file, line);\n";
    out << "    return (" << ct << "*)(self->data + idx * self->elem_size);\n}\n";
    out << "static inline " << ct << "* ys_" << slug << "_get_ptr(const ys_list_t* self, size_t idx, const char* file, int32_t line) {\n";
    out << "    if (idx >= self->len) ys_panic(\"index out of bounds\", file, line);\n";
    out << "    return (" << ct << "*)(self->data + idx * self->elem_size);\n}\n";
    out << "static inline size_t ys_" << slug << "_len(ys_list_t self) { return ys_list_len(&self); }\n";
    out << "static inline bool ys_" << slug << "_is_empty(ys_list_t self) { return ys_list_len(&self) == 0; }\n";
    out << "static inline void ys_" << slug << "_clear(ys_list_t* self) { ys_list_clear(self); }\n";
    out << "static inline void ys_" << slug << "_free(ys_list_t* self) { ys_list_free(self); }\n\n";
}

std::string emit_c17(const Program& prog) {
    std::ostringstream out;
    out << "#include \"ys_runtime.h\"\n";
    for (const auto& imp : prog.c_imports) {
        if (imp.is_system) out << "#include <" << imp.header << ">\n";
        else out << "#include \"" << imp.header << "\"\n";
    }
    out << "\n";

    std::unordered_set<std::string> opt_types;
    std::unordered_set<std::string> res_types;
    std::unordered_set<std::string> list_types;
    for (const auto& imp : prog.impls) {
        for (const auto& m : imp.methods) {
            if (is_res(m.return_type)) {
                res_types.insert(m.return_type);
            } else if (!m.return_type.empty() && m.return_type.back() == '?') {
                opt_types.insert(m.return_type.substr(0, m.return_type.size() - 1));
            }
            collect_type_ref(m.return_type, opt_types, res_types, list_types);
            for (const auto& p : m.params) {
                if (!p.type.empty() && p.type.back() == '?') {
                    opt_types.insert(p.type.substr(0, p.type.size() - 1));
                }
                collect_type_ref(p.type, opt_types, res_types, list_types);
            }
            for (const auto& s : m.body) collect_types_stmt(*s, opt_types, res_types, list_types);
        }
    }
    for (const auto& fn : prog.functions) {
        if (!fn.type_params.empty()) continue;
        if (is_res(fn.return_type)) {
            res_types.insert(fn.return_type);
        } else if (!fn.return_type.empty() && fn.return_type.back() == '?') {
            opt_types.insert(fn.return_type.substr(0, fn.return_type.size() - 1));
        }
        collect_type_ref(fn.return_type, opt_types, res_types, list_types);
        for (const auto& p : fn.params) {
            if (!p.type.empty() && p.type.back() == '?') {
                opt_types.insert(p.type.substr(0, p.type.size() - 1));
            }
            collect_type_ref(p.type, opt_types, res_types, list_types);
        }
        for (const auto& s : fn.body) collect_types_stmt(*s, opt_types, res_types, list_types);
    }
    for (const auto& sd : prog.structs) {
        if (!sd.type_params.empty()) continue;
        for (const auto& f : sd.fields) collect_type_ref(f.type, opt_types, res_types, list_types);
    }
    for (const auto& ed : prog.enums) {
        for (const auto& v : ed.variants) {
            for (const auto& pt : v.payload_types) collect_type_ref(pt, opt_types, res_types, list_types);
        }
    }
    for (const auto& g : prog.globals) {
        collect_type_ref(g.type, opt_types, res_types, list_types);
    }

    // Ensure optional inner types inside results are also declared first.
    for (const auto& rt : res_types) {
        std::string ok_t = res_ok(rt);
        std::string err_t = res_err(rt);
        if (!ok_t.empty() && ok_t.back() == '?') opt_types.insert(ok_t.substr(0, ok_t.size() - 1));
        if (!err_t.empty() && err_t.back() == '?') opt_types.insert(err_t.substr(0, err_t.size() - 1));
    }
    // List<T> pop/get and Channel<T> recv/try_recv return T?, so declare optional wrappers.
    for (const auto& lt : list_types) {
        std::string k, v;
        std::string el = map_kv(lt, k, v) ? v
                       : is_channel_type(lt) ? channel_inner(lt)
                       : is_pool_type(lt) ? pool_inner(lt)
                       : list_elem(lt);
        if (el != "void") opt_types.insert(el);
    }

    for (const auto& sd : prog.structs) {
        if (!sd.type_params.empty()) continue;
        out << "typedef struct ys_" << sd.name << " {\n";
        for (const auto& f : sd.fields) {
            out << "    " << map_type(f.type) << " " << f.name << ";\n";
        }
        out << "} ys_" << sd.name << ";\n\n";
    }

    std::unordered_map<std::string, const EnumDecl*> enum_map;
    for (const auto& ed : prog.enums) {
        enum_map[ed.name] = &ed;
        out << "typedef enum {\n";
        for (size_t i = 0; i < ed.variants.size(); ++i) {
            out << "    ys_" << ed.name << "_" << ed.variants[i].name << " = " << i << ",\n";
        }
        out << "} ys_" << ed.name << "_Tag;\n\n";

        out << "typedef struct ys_" << ed.name << " {\n";
        out << "    ys_" << ed.name << "_Tag tag;\n";
        bool has_payload = false;
        for (const auto& v : ed.variants) {
            if (!v.payload_types.empty()) { has_payload = true; break; }
        }
        if (has_payload) {
            out << "    union {\n";
            for (const auto& v : ed.variants) {
                if (v.payload_types.empty()) continue;
                out << "        struct { ";
                for (size_t i = 0; i < v.payload_types.size(); ++i) {
                    out << map_type(v.payload_types[i]) << " _" << i << "; ";
                }
                out << "} " << v.name << ";\n";
            }
            out << "    } data;\n";
        }
        out << "} ys_" << ed.name << ";\n\n";
    }

    for (const auto& t : opt_types) {
        std::string ct = map_type(t);
        std::string slug = type_slug(t);
        out << "typedef struct ys_opt_" << slug << " {\n";
        out << "    bool has_value;\n";
        out << "    " << ct << " value;\n";
        out << "} ys_opt_" << slug << ";\n\n";
        out << "static inline " << ct << " ys_opt_else_" << slug << "(ys_opt_" << slug << " o, " << ct << " fb) {\n";
        out << "    return o.has_value ? o.value : fb;\n";
        out << "}\n\n";
    }

    for (const auto& rt : res_types) {
        std::string ok_t = res_ok(rt);
        std::string err_t = res_err(rt);
        std::string name = map_type(rt);
        out << "typedef struct " << name << " {\n";
        out << "    bool is_ok;\n";
        out << "    union {\n";
        if (ok_t != "void") {
            out << "        " << map_type(ok_t) << " ok;\n";
        }
        out << "        " << map_type(err_t) << " err;\n";
        out << "    } data;\n";
        out << "} " << name << ";\n\n";
    }

    std::vector<std::string> list_vec(list_types.begin(), list_types.end());
    std::sort(list_vec.begin(), list_vec.end());
    for (const auto& lt : list_vec) {
        if (is_map_type(lt)) {
            std::string k, v;
            map_kv(lt, k, v);
            std::string slug = "Map_" + type_slug(k) + "_" + type_slug(v);
            std::string ck = map_type(k);
            std::string cv = map_type(v);
            std::string opt = "ys_opt_" + type_slug(v);
            const char* hfn = (k == "string" || k == "str") ? "ys_hash_str"
                            : (k == "int64") ? "ys_hash_i64" : "ys_hash_i32";
            const char* efn = (k == "string" || k == "str") ? "ys_eq_str"
                            : (k == "int64") ? "ys_eq_i64" : "ys_eq_i32";
            out << "static inline ys_map_t ys_" << slug << "_new(void) { return ys_map_new(sizeof(" << ck << "), sizeof(" << cv << "), " << hfn << ", " << efn << "); }\n";
            out << "static inline void ys_" << slug << "_insert(ys_map_t* self, " << ck << " k, " << cv << " v) { ys_map_insert(self, &k, &v); }\n";
            out << "static inline " << opt << " ys_" << slug << "_get(ys_map_t self, " << ck << " k) {\n";
            out << "    " << opt << " o = { .has_value = false };\n";
            out << "    o.has_value = ys_map_get(&self, &k, &o.value);\n";
            out << "    return o;\n}\n";
            out << "static inline bool ys_" << slug << "_contains(ys_map_t self, " << ck << " k) { return ys_map_get(&self, &k, NULL); }\n";
            out << "static inline bool ys_" << slug << "_remove(ys_map_t* self, " << ck << " k) { return ys_map_remove(self, &k); }\n";
            out << "static inline size_t ys_" << slug << "_len(ys_map_t self) { return ys_map_len(&self); }\n";
            out << "static inline void ys_" << slug << "_clear(ys_map_t* self) { ys_map_clear(self); }\n";
            out << "static inline void ys_" << slug << "_free(ys_map_t* self) { ys_map_free(self); }\n\n";
        } else if (is_pool_type(lt)) {
            std::string elem = pool_inner(lt);
            std::string slug = "Pool_" + type_slug(elem);
            std::string ct = map_type(elem);
            std::string opt = "ys_opt_" + type_slug(elem);
            out << "static inline ys_pool_t ys_" << slug << "_new(void) { return ys_pool_new(sizeof(" << ct << ")); }\n";
            out << "static inline ys_handle_t ys_" << slug << "_insert(ys_pool_t* self, " << ct << " item) { return ys_pool_insert(self, &item); }\n";
            out << "static inline " << opt << " ys_" << slug << "_get(ys_pool_t self, ys_handle_t h) {\n";
            out << "    " << opt << " o = { .has_value = false };\n";
            out << "    o.has_value = ys_pool_get(&self, h, &o.value);\n";
            out << "    return o;\n}\n";
            out << "static inline bool ys_" << slug << "_remove(ys_pool_t* self, ys_handle_t h) { return ys_pool_remove(self, h); }\n";
            out << "static inline size_t ys_" << slug << "_len(ys_pool_t self) { return ys_pool_len(&self); }\n";
            out << "static inline void ys_" << slug << "_free(ys_pool_t* self) { ys_pool_free(self); }\n\n";
        } else if (is_channel_type(lt)) {
            std::string elem = channel_inner(lt);
            std::string slug = "Channel_" + type_slug(elem);
            std::string ct = map_type(elem);
            std::string opt = "ys_opt_" + type_slug(elem);
            out << "static inline ys_channel_t ys_" << slug << "_bounded(size_t cap) { return ys_channel_bounded(sizeof(" << ct << "), cap); }\n";
            out << "static inline bool ys_" << slug << "_send(ys_channel_t* self, " << ct << " item) { return ys_channel_send(self, &item); }\n";
            out << "static inline " << opt << " ys_" << slug << "_recv(ys_channel_t* self) {\n";
            out << "    " << opt << " o = { .has_value = false };\n";
            out << "    o.has_value = ys_channel_recv(self, &o.value);\n";
            out << "    return o;\n}\n";
            out << "static inline " << opt << " ys_" << slug << "_try_recv(ys_channel_t* self) {\n";
            out << "    " << opt << " o = { .has_value = false };\n";
            out << "    o.has_value = ys_channel_try_recv(self, &o.value);\n";
            out << "    return o;\n}\n";
            out << "static inline void ys_" << slug << "_close(ys_channel_t* self) { ys_channel_close(self); }\n";
            out << "static inline void ys_" << slug << "_free(ys_channel_t* self) { ys_channel_free(self); }\n\n";
        } else {
            emit_list_wrappers(out, list_elem(lt));
        }
    }

    for (const auto& g : prog.globals) {
        if (!g.is_const || !g.init) continue;
        out << "static const " << map_type(g.type) << " " << g.name << " = ";
        if (g.init->kind == Expr::Kind::StringLit) {
            out << "{ \"" << escape_c_string(g.init->raw_lit) << "\", " << g.init->raw_lit.size() << ", 0 }";
        } else {
            EmitCtx gctx;
            gctx.enums = &enum_map;
            emit_expr(out, *g.init, gctx);
        }
        out << ";\n";
    }
    if (!prog.globals.empty()) out << "\n";

    // Forward declarations allow calling functions/methods defined later in the file.
    for (const auto& imp : prog.impls) {
        for (const auto& m : imp.methods) {
            emit_fn_sig(out, m);
            out << ";\n";
        }
    }
    for (const auto& fn : prog.functions) {
        if (!fn.type_params.empty() || fn.name == "main") continue;
        emit_fn_sig(out, fn);
        out << ";\n";
    }
    if (!prog.impls.empty() || !prog.functions.empty()) out << "\n";

    std::unordered_map<std::string, const FnDecl*> fn_map;
    for (const auto& fn : prog.functions) {
        if (!fn.type_params.empty()) continue;
        fn_map[fn.name] = &fn;
    }
    std::ostringstream task_defs;
    std::ostringstream body_out;
    for (const auto& imp : prog.impls) {
        for (const auto& m : imp.methods) {
            EmitCtx ctx;
            ctx.enums = &enum_map;
            ctx.current_ret = m.return_type;
            ctx.task_defs = &task_defs;
            ctx.fn_decls = &fn_map;
            ctx.drop_scopes.emplace_back();
            for (const auto& p : m.params) {
                if (p.mode == PassMode::Mut) ctx.mut_params.insert(p.name);
                else if (p.mode == PassMode::Take && is_droppable_type(p.type)) {
                    ctx.drop_scopes.back().push_back({p.name, p.type});
                }
            }
            emit_fn_sig(body_out, m);
            body_out << " {\n";
            for (const auto& stmt : m.body) {
                emit_stmt(body_out, *stmt, 1, ctx);
            }
            if (!block_always_exits(m.body)) emit_drops_from(body_out, ctx, 0, 1);
            body_out << "}\n\n";
        }
    }
    for (const auto& fn : prog.functions) {
        if (!fn.type_params.empty()) continue;
        EmitCtx ctx;
        ctx.enums = &enum_map;
        ctx.current_ret = fn.return_type;
        ctx.task_defs = &task_defs;
        ctx.fn_decls = &fn_map;
        ctx.drop_scopes.emplace_back();
        for (const auto& p : fn.params) {
            if (p.mode == PassMode::Mut) ctx.mut_params.insert(p.name);
            else if (p.mode == PassMode::Take && is_droppable_type(p.type)) {
                ctx.drop_scopes.back().push_back({p.name, p.type});
            }
        }
        emit_fn_sig(body_out, fn);
        body_out << " {\n";
        for (const auto& stmt : fn.body) {
            emit_stmt(body_out, *stmt, 1, ctx);
        }
        if (!block_always_exits(fn.body)) emit_drops_from(body_out, ctx, 0, 1);
        body_out << "}\n\n";
    }
    out << task_defs.str() << body_out.str();
    return out.str();
}

} // namespace ysc
