#include "parser.hpp"

#include <cstdint>

namespace ysc {

static int infix_prec(TokenKind kind) {
    switch (kind) {
        case TokenKind::Plus:
        case TokenKind::Minus:
            return 10;
        case TokenKind::Star:
        case TokenKind::Slash:
        case TokenKind::Percent:
            return 20;
        default:
            return -1;
    }
}

Parser::Parser(const std::vector<Token>& tokens, DiagList& diags)
    : tokens_(tokens), diags_(diags) {}

const Token& Parser::peek(size_t ahead) const {
    if (pos_ + ahead >= tokens_.size()) return tokens_.back();
    return tokens_[pos_ + ahead];
}

const Token& Parser::advance() {
    const Token& t = peek();
    if (pos_ + 1 < tokens_.size()) ++pos_;
    return t;
}

bool Parser::match(TokenKind kind) {
    if (peek().kind == kind) {
        advance();
        return true;
    }
    return false;
}

const Token& Parser::expect(TokenKind kind, const char* what) {
    if (peek().kind == kind) return advance();
    diags_.error("E0103", peek().span, std::string("expected ") + what);
    return peek();
}

Program Parser::parse_program() {
    Program prog;
    while (peek().kind != TokenKind::Eof) {
        if (peek().kind == TokenKind::Ident) {
            prog.functions.push_back(parse_fn());
        } else {
            diags_.error("E0104", peek().span, "expected function declaration");
            advance();
        }
    }
    return prog;
}

FnDecl Parser::parse_fn() {
    FnDecl fn;
    const Token& ret = expect(TokenKind::Ident, "return type");
    const Token& name = expect(TokenKind::Ident, "function name");
    fn.return_type = std::string(ret.text);
    fn.name = std::string(name.text);
    fn.span = name.span;

    expect(TokenKind::LParen, "'('");
    expect(TokenKind::RParen, "')'");
    expect(TokenKind::LBrace, "'{'");

    while (peek().kind != TokenKind::RBrace && peek().kind != TokenKind::Eof) {
        auto stmt = parse_stmt();
        if (stmt) fn.body.push_back(std::move(stmt));
    }
    expect(TokenKind::RBrace, "'}'");
    return fn;
}

std::unique_ptr<Stmt> Parser::parse_stmt() {
    if (match(TokenKind::KwReturn)) {
        auto stmt = std::make_unique<Stmt>();
        stmt->kind = Stmt::Kind::Return;
        stmt->span = tokens_[pos_ - 1].span;
        stmt->expr = parse_expr();
        expect(TokenKind::Semicolon, "';'");
        return stmt;
    }
    diags_.error("E0105", peek().span, "expected statement");
    while (peek().kind != TokenKind::Semicolon &&
           peek().kind != TokenKind::RBrace &&
           peek().kind != TokenKind::Eof) {
        advance();
    }
    match(TokenKind::Semicolon);
    return nullptr;
}

std::unique_ptr<Expr> Parser::parse_expr(int min_prec) {
    auto lhs = parse_primary();
    if (!lhs) return nullptr;

    while (true) {
        int prec = infix_prec(peek().kind);
        if (prec < min_prec) break;

        const Token& op_tok = advance();
        auto rhs = parse_expr(prec + 1);
        if (!rhs) return nullptr;

        auto bin = std::make_unique<Expr>();
        bin->kind = Expr::Kind::Binary;
        bin->span = op_tok.span;
        bin->op = op_tok.text[0];
        bin->lhs = std::move(lhs);
        bin->rhs = std::move(rhs);
        lhs = std::move(bin);
    }
    return lhs;
}

std::unique_ptr<Expr> Parser::parse_primary() {
    const Token& t = peek();
    if (t.kind == TokenKind::IntLit) {
        advance();
        int64_t val = 0;
        for (char c : t.text) {
            if (c == '_') continue;
            val = val * 10 + (c - '0');
        }
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::IntLit;
        e->span = t.span;
        e->int_val = val;
        return e;
    }
    if (t.kind == TokenKind::Minus) {
        advance();
        auto operand = parse_primary();
        if (!operand) return nullptr;
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::Unary;
        e->span = t.span;
        e->op = '-';
        e->rhs = std::move(operand);
        return e;
    }
    if (t.kind == TokenKind::LParen) {
        advance();
        auto inner = parse_expr();
        expect(TokenKind::RParen, "')'");
        return inner;
    }
    diags_.error("E0106", t.span, "expected expression");
    advance();
    return nullptr;
}

} // namespace ysc
