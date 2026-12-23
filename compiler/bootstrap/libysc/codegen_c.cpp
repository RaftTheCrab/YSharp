#include "codegen_c.hpp"

#include <sstream>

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
    return t;
}

static void emit_expr(std::ostringstream& out, const Expr& e) {
    switch (e.kind) {
        case Expr::Kind::IntLit:
            out << e.int_val;
            break;
        case Expr::Kind::BoolLit:
            out << (e.bool_val ? "true" : "false");
            break;
        case Expr::Kind::Var:
            out << e.name;
            break;
        case Expr::Kind::Unary:
            out << "(" << e.op;
            emit_expr(out, *e.rhs);
            out << ")";
            break;
        case Expr::Kind::Binary:
            out << "(";
            emit_expr(out, *e.lhs);
            out << " " << e.op << " ";
            emit_expr(out, *e.rhs);
            out << ")";
            break;
        case Expr::Kind::Call:
            out << "ys_" << e.name << "(";
            for (size_t i = 0; i < e.args.size(); ++i) {
                if (i > 0) out << ", ";
                emit_expr(out, *e.args[i]);
            }
            out << ")";
            break;
    }
}

static void emit_indent(std::ostringstream& out, int depth) {
    for (int i = 0; i < depth; ++i) out << "    ";
}

static void emit_stmt(std::ostringstream& out, const Stmt& s, int depth) {
    out << "#line " << s.span.line << " \"" << escape_line_path(s.span.file) << "\"\n";
    emit_indent(out, depth);

    switch (s.kind) {
        case Stmt::Kind::VarDecl:
            if (s.is_const) out << "const ";
            out << map_type(s.type) << " " << s.name;
            if (s.expr) {
                out << " = ";
                emit_expr(out, *s.expr);
            }
            out << ";\n";
            break;
        case Stmt::Kind::Assign:
            out << s.name << " " << s.op << " ";
            emit_expr(out, *s.expr);
            out << ";\n";
            break;
        case Stmt::Kind::If:
            out << "if (";
            emit_expr(out, *s.expr);
            out << ") {\n";
            for (const auto& child : s.body) emit_stmt(out, *child, depth + 1);
            emit_indent(out, depth);
            out << "}";
            if (!s.else_body.empty()) {
                out << " else {\n";
                for (const auto& child : s.else_body) emit_stmt(out, *child, depth + 1);
                emit_indent(out, depth);
                out << "}";
            }
            out << "\n";
            break;
        case Stmt::Kind::While:
            out << "while (";
            emit_expr(out, *s.expr);
            out << ") {\n";
            for (const auto& child : s.body) emit_stmt(out, *child, depth + 1);
            emit_indent(out, depth);
            out << "}\n";
            break;
        case Stmt::Kind::ForRange:
            out << "for (int32_t " << s.name << " = ";
            emit_expr(out, *s.expr);
            out << "; " << s.name << " < ";
            emit_expr(out, *s.end_expr);
            out << "; ++" << s.name << ") {\n";
            for (const auto& child : s.body) emit_stmt(out, *child, depth + 1);
            emit_indent(out, depth);
            out << "}\n";
            break;
        case Stmt::Kind::Return:
            out << "return";
            if (s.expr) {
                out << " ";
                emit_expr(out, *s.expr);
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
            emit_expr(out, *s.expr);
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
            out << map_type(fn.params[i].type) << " " << fn.params[i].name;
        }
    }
    out << ")";
}

std::string emit_c17(const Program& prog) {
    std::ostringstream out;
    out << "#include <stdbool.h>\n";
    out << "#include <stdint.h>\n\n";

    // Forward declarations allow calling functions defined later in the file.
    for (const auto& fn : prog.functions) {
        if (fn.name == "main") continue;
        emit_fn_sig(out, fn);
        out << ";\n";
    }
    if (!prog.functions.empty()) out << "\n";

    for (const auto& fn : prog.functions) {
        emit_fn_sig(out, fn);
        out << " {\n";
        for (const auto& stmt : fn.body) {
            emit_stmt(out, *stmt, 1);
        }
        out << "}\n\n";
    }
    return out.str();
}

} // namespace ysc
