#pragma once

#include "ast.hpp"
#include "diag.hpp"
#include "lexer.hpp"

#include <vector>

namespace ysc {

class Parser {
public:
    Parser(const std::vector<Token>& tokens, DiagList& diags);
    Program parse_program();

private:
    const Token& peek(size_t ahead = 0) const;
    const Token& advance();
    bool match(TokenKind kind);
    const Token& expect(TokenKind kind, const char* what);
    void sync_stmt();

    StructDecl parse_struct(bool is_copy);
    EnumDecl parse_enum(bool is_copy);
    ImplDecl parse_impl();
    FnDecl parse_fn(const std::string& owner_type = "");
    std::vector<std::unique_ptr<Stmt>> parse_block();
    std::unique_ptr<Stmt> parse_stmt();
    std::string parse_base_type();
    std::string parse_type();
    size_t skip_type_tokens(size_t pos) const;
    std::unique_ptr<Expr> parse_expr(int min_prec = 0);
    std::unique_ptr<Expr> parse_postfix();
    std::unique_ptr<Expr> parse_primary();

    const std::vector<Token>& tokens_;
    DiagList& diags_;
    size_t pos_ = 0;
};

} // namespace ysc
