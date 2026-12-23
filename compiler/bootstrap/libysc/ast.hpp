#pragma once

#include "diag.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ysc {

struct Expr {
    enum class Kind { IntLit, Unary, Binary };

    Kind kind;
    SourceSpan span;
    int64_t int_val = 0;
    char op = '\0';
    std::unique_ptr<Expr> lhs;
    std::unique_ptr<Expr> rhs;
};

struct Stmt {
    enum class Kind { Return };

    Kind kind;
    SourceSpan span;
    std::unique_ptr<Expr> expr;
};

struct FnDecl {
    std::string return_type;
    std::string name;
    SourceSpan span;
    std::vector<std::unique_ptr<Stmt>> body;
};

struct Program {
    std::vector<FnDecl> functions;
};

} // namespace ysc
