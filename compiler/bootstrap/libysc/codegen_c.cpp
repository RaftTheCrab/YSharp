#include "codegen_c.hpp"

#include <sstream>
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
};

static void emit_expr(std::ostringstream& out, const Expr& e, const EmitCtx& ctx) {
    switch (e.kind) {
        case Expr::Kind::IntLit:
            out << e.int_val;
            break;
        case Expr::Kind::BoolLit:
            out << (e.bool_val ? "true" : "false");
            break;
        case Expr::Kind::Var:
            if (ctx.mut_params.count(e.name)) out << "(*" << e.name << ")";
            else out << e.name;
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

static void emit_stmt(std::ostringstream& out, const Stmt& s, int depth, const EmitCtx& ctx) {
    out << "#line " << s.span.line << " \"" << escape_line_path(s.span.file) << "\"\n";
    emit_indent(out, depth);

    switch (s.kind) {
        case Stmt::Kind::VarDecl:
            if (s.is_const) out << "const ";
            out << map_type(s.type) << " " << s.name;
            if (s.expr) {
                out << " = ";
                emit_expr(out, *s.expr, ctx);
            }
            out << ";\n";
            break;
        case Stmt::Kind::Assign: {
            bool is_mut_param = ctx.mut_params.count(s.name) > 0;
            std::string lhs;
            if (!s.field.empty()) {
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

std::string emit_c17(const Program& prog) {
    std::ostringstream out;
    out << "#include \"ys_runtime.h\"\n\n";

    for (const auto& sd : prog.structs) {
        out << "typedef struct ys_" << sd.name << " {\n";
        for (const auto& f : sd.fields) {
            out << "    " << map_type(f.type) << " " << f.name << ";\n";
        }
        out << "} ys_" << sd.name << ";\n\n";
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
