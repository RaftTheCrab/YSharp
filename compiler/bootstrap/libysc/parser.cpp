#include "parser.hpp"

#include <climits>

namespace ysc {

// Pratt precedence levels (higher binds tighter). DotDot is omitted so `for i in a..b` stops at `..`.
static int infix_prec(TokenKind kind) {
    switch (kind) {
        case TokenKind::OrOr:    return 5;
        case TokenKind::AndAnd:  return 6;
        case TokenKind::EqEq:
        case TokenKind::NotEq:
        case TokenKind::Lt:
        case TokenKind::LtEq:
        case TokenKind::Gt:
        case TokenKind::GtEq:    return 10;
        case TokenKind::Plus:
        case TokenKind::Minus:   return 20;
        case TokenKind::Star:
        case TokenKind::Slash:
        case TokenKind::Percent: return 30;
        default:                 return -1;
    }
}

static bool is_assign_op(TokenKind kind) {
    return kind == TokenKind::Assign ||
           kind == TokenKind::PlusAssign ||
           kind == TokenKind::MinusAssign ||
           kind == TokenKind::StarAssign ||
           kind == TokenKind::SlashAssign;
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

void Parser::sync_stmt() {
    while (peek().kind != TokenKind::Semicolon &&
           peek().kind != TokenKind::RBrace &&
           peek().kind != TokenKind::Eof) {
        advance();
    }
    match(TokenKind::Semicolon);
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
    if (peek().kind != TokenKind::RParen) {
        while (true) {
            const Token& ptype = expect(TokenKind::Ident, "parameter type");
            const Token& pname = expect(TokenKind::Ident, "parameter name");
            fn.params.push_back({std::string(ptype.text), std::string(pname.text), pname.span});
            if (!match(TokenKind::Comma)) break;
        }
    }
    expect(TokenKind::RParen, "')'");
    fn.body = parse_block();
    return fn;
}

std::vector<std::unique_ptr<Stmt>> Parser::parse_block() {
    std::vector<std::unique_ptr<Stmt>> stmts;
    expect(TokenKind::LBrace, "'{'");
    while (peek().kind != TokenKind::RBrace && peek().kind != TokenKind::Eof) {
        auto s = parse_stmt();
        if (s) stmts.push_back(std::move(s));
    }
    expect(TokenKind::RBrace, "'}'");
    return stmts;
}

std::unique_ptr<Stmt> Parser::parse_stmt() {
    if (match(TokenKind::KwReturn)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::Return;
        s->span = tokens_[pos_ - 1].span;
        if (peek().kind != TokenKind::Semicolon) {
            s->expr = parse_expr();
        }
        expect(TokenKind::Semicolon, "';'");
        return s;
    }

    if (match(TokenKind::KwBreak)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::Break;
        s->span = tokens_[pos_ - 1].span;
        expect(TokenKind::Semicolon, "';'");
        return s;
    }

    if (match(TokenKind::KwContinue)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::Continue;
        s->span = tokens_[pos_ - 1].span;
        expect(TokenKind::Semicolon, "';'");
        return s;
    }

    if (match(TokenKind::KwIf)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::If;
        s->span = tokens_[pos_ - 1].span;
        s->expr = parse_expr();
        s->body = parse_block();
        if (match(TokenKind::KwElse)) {
            if (peek().kind == TokenKind::KwIf) {
                auto nested = parse_stmt();
                if (nested) s->else_body.push_back(std::move(nested));
            } else {
                s->else_body = parse_block();
            }
        }
        return s;
    }

    if (match(TokenKind::KwWhile)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::While;
        s->span = tokens_[pos_ - 1].span;
        s->expr = parse_expr();
        s->body = parse_block();
        return s;
    }

    if (match(TokenKind::KwFor)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::ForRange;
        s->span = tokens_[pos_ - 1].span;
        const Token& var = expect(TokenKind::Ident, "loop variable");
        s->name = std::string(var.text);
        expect(TokenKind::KwIn, "'in'");
        s->expr = parse_expr();
        expect(TokenKind::DotDot, "'..'");
        s->end_expr = parse_expr();
        s->body = parse_block();
        return s;
    }

    // Variable declaration: [const] <type> <name> [= <expr>];
    if (peek().kind == TokenKind::KwConst ||
        (peek().kind == TokenKind::Ident && peek(1).kind == TokenKind::Ident)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::VarDecl;
        s->span = peek().span;
        if (match(TokenKind::KwConst)) s->is_const = true;
        s->type = std::string(expect(TokenKind::Ident, "type").text);
        s->name = std::string(expect(TokenKind::Ident, "variable name").text);
        if (match(TokenKind::Assign)) {
            s->expr = parse_expr();
        }
        expect(TokenKind::Semicolon, "';'");
        return s;
    }

    // Assignment: <ident> (=|+=|-=|*=|/=) <expr>;
    if (peek().kind == TokenKind::Ident && is_assign_op(peek(1).kind)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::Assign;
        const Token& name = advance();
        const Token& op = advance();
        s->span = name.span;
        s->name = std::string(name.text);
        s->op = std::string(op.text);
        s->expr = parse_expr();
        expect(TokenKind::Semicolon, "';'");
        return s;
    }

    auto expr = parse_expr();
    if (!expr) {
        sync_stmt();
        return nullptr;
    }
    auto s = std::make_unique<Stmt>();
    s->kind = Stmt::Kind::ExprStmt;
    s->span = expr->span;
    s->expr = std::move(expr);
    expect(TokenKind::Semicolon, "';'");
    return s;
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
        bin->op = std::string(op_tok.text);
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
            int digit = c - '0';
            if (val > (INT64_MAX - digit) / 10) {
                diags_.error("E0107", t.span, "integer literal overflows int64");
                break;
            }
            val = val * 10 + digit;
        }
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::IntLit;
        e->span = t.span;
        e->int_val = val;
        return e;
    }
    if (t.kind == TokenKind::KwTrue || t.kind == TokenKind::KwFalse) {
        advance();
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::BoolLit;
        e->span = t.span;
        e->bool_val = (t.kind == TokenKind::KwTrue);
        return e;
    }
    if (t.kind == TokenKind::Ident) {
        advance();
        if (match(TokenKind::LParen)) {
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Kind::Call;
            e->span = t.span;
            e->name = std::string(t.text);
            if (peek().kind != TokenKind::RParen) {
                while (true) {
                    auto arg = parse_expr();
                    if (arg) e->args.push_back(std::move(arg));
                    if (!match(TokenKind::Comma)) break;
                }
            }
            expect(TokenKind::RParen, "')'");
            return e;
        }
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::Var;
        e->span = t.span;
        e->name = std::string(t.text);
        return e;
    }
    if (t.kind == TokenKind::Minus || t.kind == TokenKind::Bang) {
        advance();
        auto operand = parse_primary();
        if (!operand) return nullptr;
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::Unary;
        e->span = t.span;
        e->op = std::string(t.text);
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
