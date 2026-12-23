#pragma once

#include "diag.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ysc {

struct Expr {
    enum class Kind { IntLit, BoolLit, Var, Unary, Binary, Call };

    Kind kind;
    SourceSpan span;
    int64_t int_val = 0;
    bool bool_val = false;
    std::string name;
    std::string op;
    std::unique_ptr<Expr> lhs;
    std::unique_ptr<Expr> rhs;
    std::vector<std::unique_ptr<Expr>> args;
};

struct Stmt {
    enum class Kind { VarDecl, Assign, If, While, ForRange, Return, Break, Continue, ExprStmt };

    Kind kind;
    SourceSpan span;
    bool is_const = false;
    std::string type;
    std::string name;
    std::string op;
    std::unique_ptr<Expr> expr;
    std::unique_ptr<Expr> end_expr;
    std::vector<std::unique_ptr<Stmt>> body;
    std::vector<std::unique_ptr<Stmt>> else_body;
};

struct Param {
    std::string type;
    std::string name;
    SourceSpan span;
};

struct FnDecl {
    std::string return_type;
    std::string name;
    SourceSpan span;
    std::vector<Param> params;
    std::vector<std::unique_ptr<Stmt>> body;
};

struct Program {
    std::vector<FnDecl> functions;
};

} // namespace ysc
