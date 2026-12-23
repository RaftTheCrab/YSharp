#include "sema.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace ysc {

namespace {

struct VarInfo {
    std::string type;
    bool is_const = false;
    bool initialized = false;
};

struct FnSig {
    std::string return_type;
    std::vector<std::string> param_types;
};

class Checker {
public:
    Checker(const Program& prog, DiagList& diags) : diags_(diags) {
        for (const auto& fn : prog.functions) {
            std::vector<std::string> ptypes;
            ptypes.reserve(fn.params.size());
            for (const auto& p : fn.params) ptypes.push_back(p.type);
            fns_[fn.name] = {fn.return_type, std::move(ptypes)};
        }
    }

    void check(const Program& prog) {
        for (const auto& fn : prog.functions) {
            check_fn(fn);
        }
    }

private:
    void push_scope() { scopes_.emplace_back(); }
    void pop_scope() { scopes_.pop_back(); }

    VarInfo* lookup(const std::string& name) {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            auto found = it->find(name);
            if (found != it->end()) return &found->second;
        }
        return nullptr;
    }

    void declare(const std::string& name, VarInfo info) {
        scopes_.back()[name] = std::move(info);
    }

    void check_fn(const FnDecl& fn) {
        current_ret_ = fn.return_type;
        push_scope();
        for (const auto& p : fn.params) {
            declare(p.name, {p.type, false, true});
        }
        for (const auto& s : fn.body) {
            check_stmt(*s);
        }
        pop_scope();
    }

    void check_block(const std::vector<std::unique_ptr<Stmt>>& body) {
        push_scope();
        for (const auto& s : body) {
            check_stmt(*s);
        }
        pop_scope();
    }

    void check_stmt(const Stmt& s) {
        switch (s.kind) {
            case Stmt::Kind::VarDecl: {
                bool init = (s.expr != nullptr);
                if (s.expr) {
                    std::string et = check_expr(*s.expr);
                    if (!et.empty() && et != s.type) {
                        diags_.error("E0201", s.span,
                                     "type mismatch: expected '" + s.type + "', got '" + et + "'");
                    }
                }
                declare(s.name, {s.type, s.is_const, init});
                break;
            }
            case Stmt::Kind::Assign: {
                VarInfo* v = lookup(s.name);
                if (!v) {
                    diags_.error("E0203", s.span, "undefined variable '" + s.name + "'");
                    return;
                }
                if (v->is_const) {
                    diags_.error("E0308", s.span, "cannot assign to const variable '" + s.name + "'");
                }
                // Compound assignments (+=, -=, etc.) read the variable first.
                if (s.op != "=" && !v->initialized) {
                    diags_.error("E0304", s.span, "use of uninitialized variable '" + s.name + "'");
                }
                std::string et = check_expr(*s.expr);
                if (!et.empty() && et != v->type) {
                    diags_.error("E0201", s.span,
                                 "type mismatch: expected '" + v->type + "', got '" + et + "'");
                }
                v->initialized = true;
                break;
            }
            case Stmt::Kind::If: {
                std::string ct = check_expr(*s.expr);
                if (!ct.empty() && ct != "bool") {
                    diags_.error("E0201", s.expr->span, "if condition must be 'bool'");
                }
                check_block(s.body);
                if (!s.else_body.empty()) check_block(s.else_body);
                break;
            }
            case Stmt::Kind::While: {
                std::string ct = check_expr(*s.expr);
                if (!ct.empty() && ct != "bool") {
                    diags_.error("E0201", s.expr->span, "while condition must be 'bool'");
                }
                check_block(s.body);
                break;
            }
            case Stmt::Kind::ForRange: {
                std::string st = check_expr(*s.expr);
                std::string et = check_expr(*s.end_expr);
                if (!st.empty() && st != "int") {
                    diags_.error("E0201", s.expr->span, "range start must be 'int'");
                }
                if (!et.empty() && et != "int") {
                    diags_.error("E0201", s.end_expr->span, "range end must be 'int'");
                }
                push_scope();
                declare(s.name, {"int", true, true});
                for (const auto& child : s.body) check_stmt(*child);
                pop_scope();
                break;
            }
            case Stmt::Kind::Return: {
                if (!s.expr) {
                    if (current_ret_ != "void") {
                        diags_.error("E0201", s.span, "missing return value for '" + current_ret_ + "'");
                    }
                    return;
                }
                std::string et = check_expr(*s.expr);
                if (!et.empty() && et != current_ret_) {
                    diags_.error("E0201", s.span,
                                 "return type mismatch: expected '" + current_ret_ + "', got '" + et + "'");
                }
                break;
            }
            case Stmt::Kind::Break:
            case Stmt::Kind::Continue:
                break;
            case Stmt::Kind::ExprStmt:
                check_expr(*s.expr);
                break;
        }
    }

    std::string check_expr(const Expr& e) {
        switch (e.kind) {
            case Expr::Kind::IntLit:  return "int";
            case Expr::Kind::BoolLit: return "bool";
            case Expr::Kind::Var: {
                VarInfo* v = lookup(e.name);
                if (!v) {
                    diags_.error("E0203", e.span, "undefined variable '" + e.name + "'");
                    return "";
                }
                if (!v->initialized) {
                    diags_.error("E0304", e.span, "use of uninitialized variable '" + e.name + "'");
                }
                return v->type;
            }
            case Expr::Kind::Unary: {
                std::string rt = check_expr(*e.rhs);
                if (e.op == "!" && !rt.empty() && rt != "bool") {
                    diags_.error("E0201", e.span, "'!' requires 'bool'");
                }
                if (e.op == "-" && !rt.empty() && rt != "int") {
                    diags_.error("E0201", e.span, "unary '-' requires 'int'");
                }
                return rt;
            }
            case Expr::Kind::Binary: {
                std::string lt = check_expr(*e.lhs);
                std::string rt = check_expr(*e.rhs);
                if (e.op == "&&" || e.op == "||") {
                    if ((!lt.empty() && lt != "bool") || (!rt.empty() && rt != "bool")) {
                        diags_.error("E0201", e.span, "'" + e.op + "' requires 'bool' operands");
                    }
                    return "bool";
                }
                if (e.op == "==" || e.op == "!=") {
                    if (!lt.empty() && !rt.empty() && lt != rt) {
                        diags_.error("E0201", e.span, "cannot compare '" + lt + "' with '" + rt + "'");
                    }
                    return "bool";
                }
                if (e.op == "<" || e.op == "<=" || e.op == ">" || e.op == ">=") {
                    if ((!lt.empty() && lt != "int") || (!rt.empty() && rt != "int")) {
                        diags_.error("E0201", e.span, "'" + e.op + "' requires 'int' operands");
                    }
                    return "bool";
                }
                if ((!lt.empty() && lt != "int") || (!rt.empty() && rt != "int")) {
                    diags_.error("E0201", e.span, "'" + e.op + "' requires 'int' operands");
                }
                return "int";
            }
            case Expr::Kind::Call: {
                auto it = fns_.find(e.name);
                if (it == fns_.end()) {
                    diags_.error("E0203", e.span, "undefined function '" + e.name + "'");
                    return "";
                }
                const FnSig& sig = it->second;
                if (e.args.size() != sig.param_types.size()) {
                    diags_.error("E0203", e.span,
                                 "wrong argument count for '" + e.name + "'");
                    return sig.return_type;
                }
                for (size_t i = 0; i < e.args.size(); ++i) {
                    std::string at = check_expr(*e.args[i]);
                    if (!at.empty() && at != sig.param_types[i]) {
                        diags_.error("E0201", e.args[i]->span,
                                     "argument type mismatch: expected '" + sig.param_types[i] +
                                     "', got '" + at + "'");
                    }
                }
                return sig.return_type;
            }
        }
        return "";
    }

    DiagList& diags_;
    std::unordered_map<std::string, FnSig> fns_;
    std::vector<std::unordered_map<std::string, VarInfo>> scopes_;
    std::string current_ret_;
};

} // namespace

void check_program(const Program& prog, DiagList& diags) {
    Checker checker(prog, diags);
    checker.check(prog);
}

} // namespace ysc
