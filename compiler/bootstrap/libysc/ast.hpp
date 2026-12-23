#pragma once

#include "diag.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ysc {

struct Expr;

struct FieldInit {
    std::string name;
    SourceSpan span;
    std::unique_ptr<Expr> value;
};

enum class PassMode { Borrow, Mut, Take };

struct CallArg {
    PassMode mode = PassMode::Borrow;
    SourceSpan span;
    std::unique_ptr<Expr> value;
};

struct Expr {
    enum class Kind { IntLit, BoolLit, Var, Unary, Binary, Call, FieldAccess, StructLit };

    Kind kind;
    SourceSpan span;
    int64_t int_val = 0;
    bool bool_val = false;
    std::string name;           // var/callee/field name, or resolved struct type for StructLit
    std::string op;
    std::unique_ptr<Expr> lhs;
    std::unique_ptr<Expr> rhs;
    std::vector<CallArg> args;
    std::vector<FieldInit> fields;
};

struct Stmt {
    enum class Kind { VarDecl, Assign, If, While, ForRange, Return, Break, Continue, ExprStmt };

    Kind kind;
    SourceSpan span;
    bool is_const = false;
    std::string type;
    std::string name;
    std::string field;          // non-empty for field assignment (p.x = ...)
    std::string op;
    std::unique_ptr<Expr> expr;
    std::unique_ptr<Expr> end_expr;
    std::vector<std::unique_ptr<Stmt>> body;
    std::vector<std::unique_ptr<Stmt>> else_body;
};

struct FieldDecl {
    std::string type;
    std::string name;
    SourceSpan span;
};

struct StructDecl {
    bool is_copy = false;
    std::string name;
    SourceSpan span;
    std::vector<FieldDecl> fields;
};

struct Param {
    PassMode mode = PassMode::Borrow;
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
    std::vector<StructDecl> structs;
    std::vector<FnDecl> functions;
};

} // namespace ysc
