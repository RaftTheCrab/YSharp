#include "codegen_c.hpp"

#include <sstream>

namespace ysc {

static std::string escape_line_path(const std::string& path) {
    std::string out;
    out.reserve(path.size());
    for (char c : path) {
        out += (c == '\\') ? '/' : c;
    }
    return out;
}

static void emit_expr(std::ostringstream& out, const Expr& e) {
    switch (e.kind) {
        case Expr::Kind::IntLit:
            out << e.int_val;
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
    }
}

static std::string map_type(const std::string& t) {
    if (t == "int") return "int32_t";
    return t;
}

std::string emit_c17(const Program& prog) {
    std::ostringstream out;
    out << "#include <stdint.h>\n\n";

    for (const auto& fn : prog.functions) {
        if (fn.name == "main") {
            out << "int main(void) {\n";
        } else {
            out << map_type(fn.return_type) << " ys_" << fn.name << "(void) {\n";
        }

        for (const auto& stmt : fn.body) {
            out << "#line " << stmt->span.line << " \""
                << escape_line_path(stmt->span.file) << "\"\n";
            if (stmt->kind == Stmt::Kind::Return && stmt->expr) {
                out << "    return ";
                emit_expr(out, *stmt->expr);
                out << ";\n";
            }
        }
        out << "}\n\n";
    }
    return out.str();
}

} // namespace ysc
