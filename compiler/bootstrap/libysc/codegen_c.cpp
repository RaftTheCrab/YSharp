#include "codegen_c.hpp"

#include <sstream>
#include <unordered_map>
#include <unordered_set>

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

static std::string map_type(const std::string& t) {
    if (!t.empty() && t.back() == '?') return "ys_opt_" + t.substr(0, t.size() - 1);
    if (t == "int") return "int32_t";
    if (t == "bool") return "bool";
    if (t == "void") return "void";
    return "ys_" + t;
}

static const char* checked_bin_helper(const std::string& op) {
    if (op == "+") return "ys_add_i32";
    if (op == "-") return "ys_sub_i32";
    if (op == "*") return "ys_mul_i32";
    if (op == "/") return "ys_div_i32";
    if (op == "%") return "ys_mod_i32";
    return nullptr;
}

static const char* checked_assign_helper(const std::string& op) {
    if (op == "+=") return "ys_add_i32";
    if (op == "-=") return "ys_sub_i32";
    if (op == "*=") return "ys_mul_i32";
    if (op == "/=") return "ys_div_i32";
    return nullptr;
}

// Tracks `mut` parameters in the current function so reads/writes lower via pointer.
struct EmitCtx {
    std::unordered_set<std::string> mut_params;
    const std::unordered_map<std::string, const EnumDecl*>* enums = nullptr;
    int tmp_counter = 0;
};

static void emit_expr_raw(std::ostringstream& out, const Expr& e, const EmitCtx& ctx);

static void emit_expr(std::ostringstream& out, const Expr& e, const EmitCtx& ctx) {
    if (!e.wrap_opt_type.empty()) {
        out << "(ys_opt_" << e.wrap_opt_type << "){ .has_value = true, .value = ";
        emit_expr_raw(out, e, ctx);
        out << " }";
        return;
    }
    emit_expr_raw(out, e, ctx);
}

static void emit_expr_raw(std::ostringstream& out, const Expr& e, const EmitCtx& ctx) {
    switch (e.kind) {
        case Expr::Kind::IntLit:
            out << e.int_val;
            break;
        case Expr::Kind::BoolLit:
            out << (e.bool_val ? "true" : "false");
            break;
        case Expr::Kind::NoneLit:
            out << "(ys_opt_" << e.name << "){ .has_value = false }";
            break;
        case Expr::Kind::OptElse:
            out << "ys_opt_else_" << e.name << "(";
            emit_expr(out, *e.lhs, ctx);
            out << ", ";
            emit_expr(out, *e.rhs, ctx);
            out << ")";
            break;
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
            emit_expr(out, *e.lhs, ctx);
            out << "[ys_bounds_check((size_t)(";
            emit_expr(out, *e.rhs, ctx);
            out << "), " << e.int_val << ", \""
                << escape_line_path(e.span.file) << "\", " << e.span.line << ")]";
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
        case Expr::Kind::Unary:
            out << "(" << e.op;
            emit_expr(out, *e.rhs, ctx);
            out << ")";
            break;
        case Expr::Kind::Binary:
            if (const char* helper = checked_bin_helper(e.op)) {
                out << helper << "(";
                emit_expr(out, *e.lhs, ctx);
                out << ", ";
                emit_expr(out, *e.rhs, ctx);
                out << ", \"" << escape_line_path(e.span.file) << "\", " << e.span.line << ")";
            } else {
                out << "(";
                emit_expr(out, *e.lhs, ctx);
                out << " " << e.op << " ";
                emit_expr(out, *e.rhs, ctx);
                out << ")";
            }
            break;
        case Expr::Kind::Call:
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

static void emit_stmt(std::ostringstream& out, const Stmt& s, int depth, EmitCtx& ctx) {
    out << "#line " << s.span.line << " \"" << escape_line_path(s.span.file) << "\"\n";
    emit_indent(out, depth);

    switch (s.kind) {
        case Stmt::Kind::VarDecl:
            if (s.is_const) out << "const ";
            out << map_type(s.type) << " " << s.name;
            if (s.array_len >= 0) out << "[" << s.array_len << "]";
            if (s.expr) {
                out << " = ";
                emit_expr(out, *s.expr, ctx);
            } else if (!s.type.empty() && s.type.back() == '?') {
                out << " = { .has_value = false }";
            }
            out << ";\n";
            break;
        case Stmt::Kind::Assign: {
            bool is_mut_param = ctx.mut_params.count(s.name) > 0;
            std::string lhs;
            if (s.index_expr) {
                std::ostringstream idx_ss;
                idx_ss << s.name << "[ys_bounds_check((size_t)(";
                emit_expr(idx_ss, *s.index_expr, ctx);
                idx_ss << "), " << s.array_len << ", \""
                       << escape_line_path(s.span.file) << "\", " << s.span.line << ")]";
                lhs = idx_ss.str();
            } else if (!s.field.empty()) {
                lhs = s.name + (is_mut_param ? "->" : ".") + s.field;
            } else {
                lhs = is_mut_param ? ("(*" + s.name + ")") : s.name;
            }
            if (const char* helper = checked_assign_helper(s.op)) {
                out << lhs << " = " << helper << "(" << lhs << ", ";
                emit_expr(out, *s.expr, ctx);
                out << ", \"" << escape_line_path(s.span.file) << "\", " << s.span.line << ");\n";
            } else {
                out << lhs << " = ";
                emit_expr(out, *s.expr, ctx);
                out << ";\n";
            }
            break;
        }
        case Stmt::Kind::If:
            if (!s.unwrap_binding.empty()) {
                std::string tmp = "_ys_o" + std::to_string(ctx.tmp_counter++);
                out << "{\n";
                emit_indent(out, depth + 1);
                out << "ys_opt_" << s.unwrap_type << " " << tmp << " = ";
                emit_expr(out, *s.expr, ctx);
                out << ";\n";
                emit_indent(out, depth + 1);
                out << "if (" << tmp << ".has_value) {\n";
                emit_indent(out, depth + 2);
                out << "const " << map_type(s.unwrap_type) << " " << s.unwrap_binding
                    << " = " << tmp << ".value;\n";
                for (const auto& child : s.body) emit_stmt(out, *child, depth + 2, ctx);
                emit_indent(out, depth + 1);
                out << "}";
                if (!s.else_body.empty()) {
                    out << " else {\n";
                    for (const auto& child : s.else_body) emit_stmt(out, *child, depth + 2, ctx);
                    emit_indent(out, depth + 1);
                    out << "}";
                }
                out << "\n";
                emit_indent(out, depth);
                out << "}\n";
                break;
            }
            out << "if (";
            emit_expr(out, *s.expr, ctx);
            out << ") {\n";
            for (const auto& child : s.body) emit_stmt(out, *child, depth + 1, ctx);
            emit_indent(out, depth);
            out << "}";
            if (!s.else_body.empty()) {
                out << " else {\n";
                for (const auto& child : s.else_body) emit_stmt(out, *child, depth + 1, ctx);
                emit_indent(out, depth);
                out << "}";
            }
            out << "\n";
            break;
        case Stmt::Kind::Match: {
            std::string tmp = "_ys_m" + std::to_string(ctx.tmp_counter++);
            out << "{\n";
            emit_indent(out, depth + 1);
            out << "ys_" << s.name << " " << tmp << " = ";
            emit_expr(out, *s.expr, ctx);
            out << ";\n";
            emit_indent(out, depth + 1);
            out << "switch (" << tmp << ".tag) {\n";

            const EnumDecl* ed = nullptr;
            if (ctx.enums) {
                auto it = ctx.enums->find(s.name);
                if (it != ctx.enums->end()) ed = it->second;
            }

            for (const auto& arm : s.arms) {
                emit_indent(out, depth + 2);
                if (arm.is_wildcard) {
                    out << "default: {\n";
                } else {
                    out << "case ys_" << s.name << "_" << arm.variant << ": {\n";
                    if (ed) {
                        for (const auto& v : ed->variants) {
                            if (v.name != arm.variant) continue;
                            for (size_t i = 0; i < arm.bindings.size(); ++i) {
                                emit_indent(out, depth + 3);
                                out << "const " << map_type(v.payload_types[i]) << " "
                                    << arm.bindings[i] << " = " << tmp << ".data."
                                    << arm.variant << "._" << i << ";\n";
                            }
                            break;
                        }
                    }
                }
                for (const auto& child : arm.body) emit_stmt(out, *child, depth + 3, ctx);
                emit_indent(out, depth + 3);
                out << "break;\n";
                emit_indent(out, depth + 2);
                out << "}\n";
            }
            emit_indent(out, depth + 1);
            out << "}\n";
            emit_indent(out, depth);
            out << "}\n";
            break;
        }
        case Stmt::Kind::While:
            out << "while (";
            emit_expr(out, *s.expr, ctx);
            out << ") {\n";
            for (const auto& child : s.body) emit_stmt(out, *child, depth + 1, ctx);
            emit_indent(out, depth);
            out << "}\n";
            break;
        case Stmt::Kind::ForRange:
            out << "for (int32_t " << s.name << " = ";
            emit_expr(out, *s.expr, ctx);
            out << "; " << s.name << " < ";
            emit_expr(out, *s.end_expr, ctx);
            out << "; ++" << s.name << ") {\n";
            for (const auto& child : s.body) emit_stmt(out, *child, depth + 1, ctx);
            emit_indent(out, depth);
            out << "}\n";
            break;
        case Stmt::Kind::Return:
            out << "return";
            if (s.expr) {
                out << " ";
                emit_expr(out, *s.expr, ctx);
            }
            out << ";\n";
            break;
        case Stmt::Kind::Break:
            out << "break;\n";
            break;
        case Stmt::Kind::Continue:
            out << "continue;\n";
            break;
        case Stmt::Kind::ExprStmt:
            emit_expr(out, *s.expr, ctx);
            out << ";\n";
            break;
    }
}

// Non-main functions use a ys_ prefix to avoid colliding with C keywords or libc symbols.
static void emit_fn_sig(std::ostringstream& out, const FnDecl& fn) {
    if (fn.name == "main") {
        out << "int main(void)";
        return;
    }
    out << map_type(fn.return_type) << " ys_" << fn.name << "(";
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

static void collect_opt_types_expr(const Expr& e, std::unordered_set<std::string>& opts) {
    if (!e.wrap_opt_type.empty()) opts.insert(e.wrap_opt_type);
    if ((e.kind == Expr::Kind::NoneLit || e.kind == Expr::Kind::OptElse) && !e.name.empty()) {
        opts.insert(e.name);
    }
    if (e.lhs) collect_opt_types_expr(*e.lhs, opts);
    if (e.rhs) collect_opt_types_expr(*e.rhs, opts);
    for (const auto& a : e.args) if (a.value) collect_opt_types_expr(*a.value, opts);
    for (const auto& f : e.fields) if (f.value) collect_opt_types_expr(*f.value, opts);
    for (const auto& el : e.elems) if (el) collect_opt_types_expr(*el, opts);
}

static void collect_opt_types_stmt(const Stmt& s, std::unordered_set<std::string>& opts) {
    if (!s.type.empty() && s.type.back() == '?') opts.insert(s.type.substr(0, s.type.size() - 1));
    if (!s.unwrap_type.empty()) opts.insert(s.unwrap_type);
    if (s.expr) collect_opt_types_expr(*s.expr, opts);
    if (s.index_expr) collect_opt_types_expr(*s.index_expr, opts);
    if (s.end_expr) collect_opt_types_expr(*s.end_expr, opts);
    for (const auto& c : s.body) collect_opt_types_stmt(*c, opts);
    for (const auto& c : s.else_body) collect_opt_types_stmt(*c, opts);
    for (const auto& a : s.arms) for (const auto& c : a.body) collect_opt_types_stmt(*c, opts);
}

std::string emit_c17(const Program& prog) {
    std::ostringstream out;
    out << "#include \"ys_runtime.h\"\n\n";

    std::unordered_set<std::string> opt_types;
    for (const auto& fn : prog.functions) {
        if (!fn.return_type.empty() && fn.return_type.back() == '?') {
            opt_types.insert(fn.return_type.substr(0, fn.return_type.size() - 1));
        }
        for (const auto& p : fn.params) {
            if (!p.type.empty() && p.type.back() == '?') {
                opt_types.insert(p.type.substr(0, p.type.size() - 1));
            }
        }
        for (const auto& s : fn.body) collect_opt_types_stmt(*s, opt_types);
    }

    for (const auto& sd : prog.structs) {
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
        out << "typedef struct ys_opt_" << t << " {\n";
        out << "    bool has_value;\n";
        out << "    " << ct << " value;\n";
        out << "} ys_opt_" << t << ";\n\n";
        out << "static inline " << ct << " ys_opt_else_" << t << "(ys_opt_" << t << " o, " << ct << " fb) {\n";
        out << "    return o.has_value ? o.value : fb;\n";
        out << "}\n\n";
    }

    // Forward declarations allow calling functions defined later in the file.
    for (const auto& fn : prog.functions) {
        if (fn.name == "main") continue;
        emit_fn_sig(out, fn);
        out << ";\n";
    }
    if (!prog.functions.empty()) out << "\n";

    for (const auto& fn : prog.functions) {
        EmitCtx ctx;
        ctx.enums = &enum_map;
        for (const auto& p : fn.params) {
            if (p.mode == PassMode::Mut) ctx.mut_params.insert(p.name);
        }
        emit_fn_sig(out, fn);
        out << " {\n";
        for (const auto& stmt : fn.body) {
            emit_stmt(out, *stmt, 1, ctx);
        }
        out << "}\n\n";
    }
    return out.str();
}

} // namespace ysc
