#pragma once

#include "diag.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ysc {

struct Expr;
struct Stmt;

enum class PassMode { Borrow, Mut, Take };

struct CallArg {
    PassMode mode = PassMode::Borrow;
    SourceSpan span;
    std::unique_ptr<Expr> value;
};

struct FieldInit {
    std::string name;
    SourceSpan span;
    std::unique_ptr<Expr> value;
};

struct Expr {
    enum class Kind {
        IntLit,
        FloatLit,
        StringLit,
        BoolLit,
        Var,
        Unary,
        Binary,
        Call,
        CCall,
        MethodCall,
        Cast,
        FieldAccess,
        StructLit,
        EnumInit,
        ArrayLit,
        Index,
        NoneLit,
        OptElse,
        Try,
        Spawn,
        AddrOf,
        Deref,
        AssocCall,
    };

    Kind kind;
    SourceSpan span;
    int64_t int_val = 0;        // IntLit value, or array length populated by sema for Index
    double float_val = 0.0;     // FloatLit value
    std::string raw_lit;        // FloatLit source text (without '_') for exact C emission
    std::string resolved_type;  // resolved numeric type for IntLit/FloatLit/Binary
    bool bool_val = false;
    std::string name;           // var/callee/field/struct/enum name, or inner T for NoneLit/OptElse, or T!E for Try/ResultElse
    std::string variant;        // variant name for EnumInit
    std::string err_binding;    // non-empty for `res else |e| fallback`
    std::string wrap_opt_type;  // non-empty when sema wraps a T expr into T?
    std::string wrap_res_type;  // non-empty when sema wraps a T expr into T!E (stores full "T!E")
    std::string wrap_iface_type; // non-empty when sema wraps a concrete T expr into interface I
    std::string wrap_iface_from; // concrete source type of an interface value conversion
    std::string op;
    std::unique_ptr<Expr> lhs;
    std::unique_ptr<Expr> rhs;
    std::vector<CallArg> args;
    std::vector<FieldInit> fields;
    std::vector<std::unique_ptr<Expr>> elems;
};

struct MatchArm {
    bool is_wildcard = false;
    std::string variant;
    std::vector<std::string> bindings;
    SourceSpan span;
    std::vector<std::unique_ptr<Stmt>> body;
};

struct Stmt {
    enum class Kind { VarDecl, Assign, If, While, ForRange, ForIn, Match, Return, Fail, Break, Continue, ExprStmt, Unsafe, DerefAssign };

    Kind kind;
    SourceSpan span;
    bool is_const = false;
    bool is_mut = false;
    std::string type;
    int64_t array_len = -1;     // >= 0 for fixed array T[N] decl or index assign, -2 for List<T> index assign
    std::string list_type;      // target List<T> type for List<T> index assignment
    std::string name;           // var name, or resolved enum type for Match
    std::string field;          // non-empty for field assignment (p.x = ...)
    std::string unwrap_binding; // non-empty for `if opt |val|`
    std::string unwrap_type;    // inner T populated by sema for `if opt |val|`
    std::string op;
    std::unique_ptr<Expr> expr;
    std::unique_ptr<Expr> index_expr;
    std::unique_ptr<Expr> end_expr;
    std::unique_ptr<Expr> value;   // RHS for `*p = value`
    std::vector<std::unique_ptr<Stmt>> body;
    std::vector<std::unique_ptr<Stmt>> else_body;
    std::vector<MatchArm> arms;
};

struct FieldDecl {
    std::string type;
    std::string name;
    SourceSpan span;
};

struct StructDecl {
    bool is_copy = false;
    bool is_pub = false;
    std::string name;
    std::vector<std::string> type_params;
    SourceSpan span;
    std::vector<FieldDecl> fields;
};

struct EnumVariant {
    std::string name;
    SourceSpan span;
    std::vector<std::string> payload_types;
};

struct EnumDecl {
    bool is_copy = false;
    bool is_pub = false;
    std::string name;
    SourceSpan span;
    std::vector<EnumVariant> variants;
};

struct Param {
    PassMode mode = PassMode::Borrow;
    std::string type;
    std::string name;
    SourceSpan span;
};

struct InterfaceMethod {
    PassMode self_mode = PassMode::Borrow;
    std::string return_type;
    std::string name;
    std::vector<Param> params;
    SourceSpan span;
};

struct InterfaceDecl {
    bool is_pub = false;
    std::string name;
    SourceSpan span;
    std::vector<InterfaceMethod> methods;
};

struct FnDecl {
    std::string owner_type; // non-empty for methods inside `impl Type`
    bool is_pub = false;
    std::string return_type;
    std::string name;
    std::vector<std::string> type_params;
    std::vector<std::string> type_param_bounds;
    SourceSpan span;
    std::vector<Param> params;
    std::vector<std::unique_ptr<Stmt>> body;
};

struct ImplDecl {
    std::string interface_name; // non-empty for `impl Interface for Type`
    std::string target_type;
    SourceSpan span;
    std::vector<FnDecl> methods;
};

struct GlobalDecl {
    bool is_const = false;
    bool is_pub = false;
    std::string type;
    std::string name;
    SourceSpan span;
    std::unique_ptr<Expr> init;
};

struct CImport {
    std::string header;
    bool is_system = false;
    std::string alias;
    SourceSpan span;
};

struct ModuleImport {
    std::string module_path; // e.g. "game.player" or "mod_math"
    std::string alias;       // e.g. "player" or "mod_math"
    SourceSpan span;
};

struct ModuleExport {
    std::string alias;
    std::string module_path;
    std::string name;          // original unprefixed name
    std::string prefixed_name; // module-prefixed symbol name
    bool is_pub = false;
};

struct Program {
    std::vector<ModuleImport> imports;
    std::vector<ModuleExport> mod_exports;
    std::vector<CImport> c_imports;
    std::vector<InterfaceDecl> interfaces;
    std::vector<StructDecl> structs;
    std::vector<EnumDecl> enums;
    std::vector<GlobalDecl> globals;
    std::vector<ImplDecl> impls;
    std::vector<FnDecl> functions;
};

} // namespace ysc
