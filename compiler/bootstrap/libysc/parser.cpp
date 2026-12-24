#include "parser.hpp"

#include <climits>
#include <stdexcept>

namespace ysc {

// Pratt precedence levels (higher binds tighter). DotDot is omitted so `for i in a..b` stops at `..`.
static int infix_prec(TokenKind kind) {
    switch (kind) {
        case TokenKind::KwElse:  return 2;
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

size_t Parser::skip_type_tokens(size_t look) const {
    size_t pos = pos_ + look;
    if (pos >= tokens_.size()) return look;
    bool is_ptr = tokens_[pos].kind == TokenKind::KwPtr;
    ++pos;
    if (!is_ptr) {
        while (pos + 1 < tokens_.size() && tokens_[pos].kind == TokenKind::Dot &&
               tokens_[pos + 1].kind == TokenKind::Ident) {
            pos += 2;
        }
    }
    bool is_generic = pos < tokens_.size() && tokens_[pos].kind == TokenKind::Lt;
    if (is_generic) {
        int depth = 0;
        while (pos < tokens_.size()) {
            TokenKind k = tokens_[pos].kind;
            if (k == TokenKind::Lt) {
                ++depth;
            } else if (k == TokenKind::Gt) {
                --depth;
                if (depth == 0) { ++pos; break; }
            } else if (k == TokenKind::Eof) {
                break;
            }
            ++pos;
        }
    }
    return pos - pos_;
}

std::string Parser::parse_base_type() {
    if (match(TokenKind::KwPtr)) {
        expect(TokenKind::Lt, "'<'");
        std::string ty = "ptr<" + parse_base_type() + ">";
        expect(TokenKind::Gt, "'>'");
        return ty;
    }
    std::string base = std::string(expect(TokenKind::Ident, "type").text);
    while (match(TokenKind::Dot)) {
        base += "." + std::string(expect(TokenKind::Ident, "type name").text);
    }
    if (match(TokenKind::Lt)) {
        std::string ty = base + "<" + parse_base_type();
        while (match(TokenKind::Comma)) {
            ty += ",";
            ty += parse_base_type();
        }
        expect(TokenKind::Gt, "'>'");
        ty += ">";
        return ty;
    }
    return base;
}

std::string Parser::parse_type() {
    std::string ty = parse_base_type();
    if (match(TokenKind::Question)) ty += "?";
    return ty;
}

Program Parser::parse_program() {
    Program prog;
    while (peek().kind != TokenKind::Eof) {
        bool is_pub = match(TokenKind::KwPub);
        if (match(TokenKind::KwCopy)) {
            if (peek().kind == TokenKind::KwEnum) {
                auto ed = parse_enum(true);
                ed.is_pub = is_pub;
                prog.enums.push_back(std::move(ed));
            } else {
                auto sd = parse_struct(true);
                sd.is_pub = is_pub;
                prog.structs.push_back(std::move(sd));
            }
        } else if (peek().kind == TokenKind::KwStruct) {
            auto sd = parse_struct(false);
            sd.is_pub = is_pub;
            prog.structs.push_back(std::move(sd));
        } else if (peek().kind == TokenKind::KwEnum) {
            auto ed = parse_enum(false);
            ed.is_pub = is_pub;
            prog.enums.push_back(std::move(ed));
        } else if (peek().kind == TokenKind::KwImport) {
            SourceSpan ispan = advance().span;
            if (peek().kind == TokenKind::Ident && peek().text == "c" &&
                (peek(1).kind == TokenKind::StringLit || peek(1).kind == TokenKind::Lt)) {
                CImport imp;
                imp.span = ispan;
                advance(); // 'c'
                if (peek().kind == TokenKind::StringLit) {
                    std::string_view sv = advance().text;
                    if (sv.size() >= 2 && sv.front() == '"' && sv.back() == '"') {
                        sv = sv.substr(1, sv.size() - 2);
                    }
                    imp.header = std::string(sv);
                    imp.is_system = false;
                } else if (match(TokenKind::Lt)) {
                    std::string hdr;
                    while (peek().kind != TokenKind::Gt && peek().kind != TokenKind::Eof) {
                        hdr += std::string(advance().text);
                    }
                    expect(TokenKind::Gt, "'>'");
                    imp.header = std::move(hdr);
                    imp.is_system = true;
                } else {
                    diags_.error("E0104", peek().span, "expected header path string or <header.h>");
                    sync_stmt();
                    continue;
                }
                if (peek().kind == TokenKind::Ident && peek().text == "as") {
                    advance();
                    imp.alias = std::string(expect(TokenKind::Ident, "import alias").text);
                } else {
                    size_t slash = imp.header.find_last_of("/\\");
                    std::string base = (slash == std::string::npos) ? imp.header : imp.header.substr(slash + 1);
                    size_t dot = base.find('.');
                    imp.alias = (dot == std::string::npos) ? base : base.substr(0, dot);
                }
                expect(TokenKind::Semicolon, "';'");
                prog.c_imports.push_back(std::move(imp));
            } else {
                ModuleImport mimp;
                mimp.span = ispan;
                std::string mpath = std::string(expect(TokenKind::Ident, "module name").text);
                std::string last = mpath;
                while (match(TokenKind::Dot)) {
                    last = std::string(expect(TokenKind::Ident, "module segment").text);
                    mpath += "." + last;
                }
                mimp.module_path = std::move(mpath);
                if (peek().kind == TokenKind::Ident && peek().text == "as") {
                    advance();
                    mimp.alias = std::string(expect(TokenKind::Ident, "import alias").text);
                } else {
                    mimp.alias = std::move(last);
                }
                expect(TokenKind::Semicolon, "';'");
                prog.imports.push_back(std::move(mimp));
            }
        } else if (peek().kind == TokenKind::KwInterface) {
            InterfaceDecl id;
            id.span = advance().span;
            id.is_pub = is_pub;
            id.name = std::string(expect(TokenKind::Ident, "interface name").text);
            expect(TokenKind::LBrace, "'{'");
            while (peek().kind != TokenKind::RBrace && peek().kind != TokenKind::Eof) {
                InterfaceMethod m;
                m.return_type = parse_type();
                const Token& mn = expect(TokenKind::Ident, "method name");
                m.name = std::string(mn.text);
                m.span = mn.span;
                expect(TokenKind::LParen, "'('");
                bool has_self = false;
                if (peek().kind != TokenKind::RParen) {
                    while (true) {
                        PassMode mode = PassMode::Borrow;
                        if (match(TokenKind::KwMut)) mode = PassMode::Mut;
                        else if (match(TokenKind::KwTake)) mode = PassMode::Take;
                        if (!has_self && peek().kind == TokenKind::Ident && peek().text == "self" &&
                            (peek(1).kind == TokenKind::Comma || peek(1).kind == TokenKind::RParen)) {
                            m.self_mode = mode;
                            has_self = true;
                            advance();
                        } else {
                            Param p;
                            p.mode = mode;
                            p.type = parse_type();
                            const Token& pn = expect(TokenKind::Ident, "parameter name");
                            p.name = std::string(pn.text);
                            p.span = pn.span;
                            m.params.push_back(std::move(p));
                        }
                        if (!match(TokenKind::Comma)) break;
                    }
                }
                expect(TokenKind::RParen, "')'");
                expect(TokenKind::Semicolon, "';'");
                id.methods.push_back(std::move(m));
            }
            expect(TokenKind::RBrace, "'}'");
            prog.interfaces.push_back(std::move(id));
        } else if (peek().kind == TokenKind::KwImpl) {
            prog.impls.push_back(parse_impl());
        } else if (peek().kind == TokenKind::KwConst) {
            GlobalDecl g;
            g.span = advance().span;
            g.is_const = true;
            g.is_pub = is_pub;
            g.type = parse_type();
            g.name = std::string(expect(TokenKind::Ident, "constant name").text);
            expect(TokenKind::Assign, "'='");
            g.init = parse_expr();
            expect(TokenKind::Semicolon, "';'");
            prog.globals.push_back(std::move(g));
        } else if (peek().kind == TokenKind::Ident || peek().kind == TokenKind::KwPtr) {
            // Distinguish top-level variable declaration (rejected by S7) from function decl.
            size_t look = skip_type_tokens(0);
            if (peek(look).kind == TokenKind::Question) ++look;
            if (peek(look).kind == TokenKind::Bang) {
                ++look;
                look = skip_type_tokens(look);
                if (peek(look).kind == TokenKind::Question) ++look;
            }
            if (peek(look).kind == TokenKind::Ident &&
                (peek(look + 1).kind == TokenKind::Assign || peek(look + 1).kind == TokenKind::Semicolon)) {
                GlobalDecl g;
                g.is_const = false;
                g.is_pub = is_pub;
                g.type = parse_type();
                const Token& vname = expect(TokenKind::Ident, "variable name");
                g.name = std::string(vname.text);
                g.span = vname.span;
                if (match(TokenKind::Assign)) g.init = parse_expr();
                expect(TokenKind::Semicolon, "';'");
                prog.globals.push_back(std::move(g));
            } else {
                auto fn = parse_fn();
                fn.is_pub = is_pub;
                prog.functions.push_back(std::move(fn));
            }
        } else {
            diags_.error("E0104", peek().span, "expected top-level declaration");
            advance();
        }
    }
    return prog;
}

EnumDecl Parser::parse_enum(bool is_copy) {
    EnumDecl ed;
    ed.is_copy = is_copy;
    expect(TokenKind::KwEnum, "'enum'");
    const Token& name = expect(TokenKind::Ident, "enum name");
    ed.name = std::string(name.text);
    ed.span = name.span;

    expect(TokenKind::LBrace, "'{'");
    while (peek().kind != TokenKind::RBrace && peek().kind != TokenKind::Eof) {
        const Token& vname = expect(TokenKind::Ident, "variant name");
        EnumVariant v;
        v.name = std::string(vname.text);
        v.span = vname.span;
        if (match(TokenKind::LParen)) {
            if (peek().kind != TokenKind::RParen) {
                while (true) {
                    std::string pt = parse_base_type();
                    // Optional payload field name (e.g. `Circle(int radius)`).
                    if (peek().kind == TokenKind::Ident) advance();
                    v.payload_types.push_back(std::move(pt));
                    if (!match(TokenKind::Comma)) break;
                }
            }
            expect(TokenKind::RParen, "')'");
        }
        ed.variants.push_back(std::move(v));
        match(TokenKind::Comma);
    }
    expect(TokenKind::RBrace, "'}'");
    return ed;
}

StructDecl Parser::parse_struct(bool is_copy) {
    StructDecl sd;
    sd.is_copy = is_copy;
    expect(TokenKind::KwStruct, "'struct'");
    const Token& name = expect(TokenKind::Ident, "struct name");
    sd.name = std::string(name.text);
    sd.span = name.span;
    if (match(TokenKind::Lt)) {
        while (true) {
            sd.type_params.push_back(std::string(expect(TokenKind::Ident, "type parameter").text));
            if (!match(TokenKind::Comma)) break;
        }
        expect(TokenKind::Gt, "'>'");
    }

    expect(TokenKind::LBrace, "'{'");
    while (peek().kind != TokenKind::RBrace && peek().kind != TokenKind::Eof) {
        std::string ftype = parse_type();
        const Token& fname = expect(TokenKind::Ident, "field name");
        expect(TokenKind::Semicolon, "';'");
        sd.fields.push_back({std::move(ftype), std::string(fname.text), fname.span});
    }
    expect(TokenKind::RBrace, "'}'");
    return sd;
}

ImplDecl Parser::parse_impl() {
    ImplDecl imp;
    expect(TokenKind::KwImpl, "'impl'");
    const Token& first = expect(TokenKind::Ident, "type or interface name");
    std::string first_name = std::string(first.text);
    while (match(TokenKind::Dot)) {
        first_name += "." + std::string(expect(TokenKind::Ident, "interface name").text);
    }
    if (match(TokenKind::KwFor)) {
        imp.interface_name = std::move(first_name);
        const Token& target = expect(TokenKind::Ident, "type name");
        imp.target_type = std::string(target.text);
        imp.span = target.span;
    } else {
        imp.target_type = std::string(first.text);
        imp.span = first.span;
    }
    expect(TokenKind::LBrace, "'{'");
    while (peek().kind != TokenKind::RBrace && peek().kind != TokenKind::Eof) {
        imp.methods.push_back(parse_fn(imp.target_type));
    }
    expect(TokenKind::RBrace, "'}'");
    return imp;
}

FnDecl Parser::parse_fn(const std::string& owner_type) {
    FnDecl fn;
    fn.owner_type = owner_type;
    std::string ret_type = parse_type();
    if (match(TokenKind::Bang)) {
        ret_type += "!";
        ret_type += parse_type();
    }
    const Token& name = expect(TokenKind::Ident, "function name");
    fn.return_type = std::move(ret_type);
    fn.name = std::string(name.text);
    fn.span = name.span;
    if (match(TokenKind::Lt)) {
        while (true) {
            fn.type_params.push_back(std::string(expect(TokenKind::Ident, "type parameter").text));
            std::string bound;
            if (match(TokenKind::Colon)) {
                bound = std::string(expect(TokenKind::Ident, "interface constraint").text);
                while (match(TokenKind::Dot)) {
                    bound += "." + std::string(expect(TokenKind::Ident, "interface constraint").text);
                }
            }
            fn.type_param_bounds.push_back(std::move(bound));
            if (!match(TokenKind::Comma)) break;
        }
        expect(TokenKind::Gt, "'>'");
    }

    expect(TokenKind::LParen, "'('");
    if (peek().kind != TokenKind::RParen) {
        while (true) {
            PassMode mode = PassMode::Borrow;
            if (match(TokenKind::KwMut)) mode = PassMode::Mut;
            else if (match(TokenKind::KwTake)) mode = PassMode::Take;
            if (!owner_type.empty() && peek().kind == TokenKind::Ident && peek().text == "self" &&
                (peek(1).kind == TokenKind::Comma || peek(1).kind == TokenKind::RParen)) {
                const Token& self_tok = advance();
                fn.params.push_back({mode, owner_type, "self", self_tok.span});
            } else {
                std::string pt = parse_type();
                const Token& pname = expect(TokenKind::Ident, "parameter name");
                fn.params.push_back({mode, std::move(pt), std::string(pname.text), pname.span});
            }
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

    if (match(TokenKind::KwFail)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::Fail;
        s->span = tokens_[pos_ - 1].span;
        s->expr = parse_expr();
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
        if (match(TokenKind::Pipe)) {
            const Token& bind = expect(TokenKind::Ident, "binding name");
            s->unwrap_binding = std::string(bind.text);
            expect(TokenKind::Pipe, "'|'");
        }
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

    if (match(TokenKind::KwMatch)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::Match;
        s->span = tokens_[pos_ - 1].span;
        s->expr = parse_expr();
        expect(TokenKind::LBrace, "'{'");
        while (peek().kind != TokenKind::RBrace && peek().kind != TokenKind::Eof) {
            MatchArm arm;
            const Token& pat = expect(TokenKind::Ident, "pattern");
            arm.span = pat.span;
            if (pat.text == "_") {
                arm.is_wildcard = true;
            } else {
                arm.variant = std::string(pat.text);
                if (match(TokenKind::LParen)) {
                    if (peek().kind != TokenKind::RParen) {
                        while (true) {
                            const Token& b = expect(TokenKind::Ident, "binding name");
                            arm.bindings.push_back(std::string(b.text));
                            if (!match(TokenKind::Comma)) break;
                        }
                    }
                    expect(TokenKind::RParen, "')'");
                }
            }
            expect(TokenKind::FatArrow, "'=>'");
            if (peek().kind == TokenKind::LBrace) {
                arm.body = parse_block();
            } else {
                auto single = parse_stmt();
                if (single) arm.body.push_back(std::move(single));
            }
            s->arms.push_back(std::move(arm));
        }
        expect(TokenKind::RBrace, "'}'");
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

    if (match(TokenKind::KwUnsafe)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::Unsafe;
        s->span = tokens_[pos_ - 1].span;
        s->body = parse_block();
        return s;
    }

    if (match(TokenKind::KwFor)) {
        auto s = std::make_unique<Stmt>();
        s->span = tokens_[pos_ - 1].span;
        if (match(TokenKind::KwMut)) s->is_mut = true;
        const Token& var = expect(TokenKind::Ident, "loop variable");
        s->name = std::string(var.text);
        expect(TokenKind::KwIn, "'in'");
        s->expr = parse_expr();
        if (match(TokenKind::DotDot)) {
            s->kind = Stmt::Kind::ForRange;
            s->end_expr = parse_expr();
        } else {
            s->kind = Stmt::Kind::ForIn;
        }
        s->body = parse_block();
        return s;
    }

    // Variable declaration: [const] <type>[?|<N>] <name> [= <expr>];
    bool is_opt_decl = (peek().kind == TokenKind::Ident && peek(1).kind == TokenKind::Question &&
                        peek(2).kind == TokenKind::Ident);
    bool is_array_decl = (peek().kind == TokenKind::Ident && peek(1).kind == TokenKind::LBracket &&
                          peek(2).kind == TokenKind::IntLit && peek(3).kind == TokenKind::RBracket &&
                          peek(4).kind == TokenKind::Ident);
    bool is_ptr_decl = false;
    if (peek().kind == TokenKind::KwPtr) {
        size_t after = skip_type_tokens(0);
        TokenKind k = peek(after).kind;
        is_ptr_decl = (k == TokenKind::Question || k == TokenKind::Ident || k == TokenKind::LBracket);
    }
    bool is_list_decl = false;
    if (peek().kind == TokenKind::Ident &&
        (peek(1).kind == TokenKind::Lt || peek(1).kind == TokenKind::Dot)) {
        size_t after = skip_type_tokens(0);
        TokenKind k = peek(after).kind;
        is_list_decl = (k == TokenKind::Question || k == TokenKind::Ident);
    }
    if (peek().kind == TokenKind::KwConst || is_opt_decl || is_array_decl || is_ptr_decl ||
        is_list_decl ||
        (peek().kind == TokenKind::Ident && peek(1).kind == TokenKind::Ident)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::VarDecl;
        s->span = peek().span;
        if (match(TokenKind::KwConst)) s->is_const = true;
        s->type = parse_base_type();
        if (match(TokenKind::Question)) {
            s->type += "?";
        } else if (match(TokenKind::LBracket)) {
            const Token& len_tok = expect(TokenKind::IntLit, "array length");
            int64_t len = 0;
            for (char c : len_tok.text) {
                if (c != '_') len = len * 10 + (c - '0');
            }
            s->array_len = len;
            expect(TokenKind::RBracket, "']'");
        }
        s->name = std::string(expect(TokenKind::Ident, "variable name").text);
        if (match(TokenKind::Assign)) {
            s->expr = parse_expr();
        }
        expect(TokenKind::Semicolon, "';'");
        return s;
    }

    // Index assignment: <ident>[<expr>] (=|+=|-=|*=|/=) <expr>;
    if (peek().kind == TokenKind::Ident && peek(1).kind == TokenKind::LBracket) {
        size_t save = pos_;
        const Token& name = advance();
        advance(); // '['
        auto idx = parse_expr();
        if (match(TokenKind::RBracket) && is_assign_op(peek().kind)) {
            const Token& op = advance();
            auto s = std::make_unique<Stmt>();
            s->kind = Stmt::Kind::Assign;
            s->span = name.span;
            s->name = std::string(name.text);
            s->index_expr = std::move(idx);
            s->op = std::string(op.text);
            s->expr = parse_expr();
            expect(TokenKind::Semicolon, "';'");
            return s;
        }
        pos_ = save;
    }

    // Field assignment: <ident>.<field> (=|+=|-=|*=|/=) <expr>;
    if (peek().kind == TokenKind::Ident &&
        peek(1).kind == TokenKind::Dot &&
        peek(2).kind == TokenKind::Ident &&
        is_assign_op(peek(3).kind)) {
        auto s = std::make_unique<Stmt>();
        s->kind = Stmt::Kind::Assign;
        const Token& name = advance();
        advance(); // '.'
        const Token& field = advance();
        const Token& op = advance();
        s->span = name.span;
        s->name = std::string(name.text);
        s->field = std::string(field.text);
        s->op = std::string(op.text);
        s->expr = parse_expr();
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

    // Pointer store: *<expr> = <value>;
    if (peek().kind == TokenKind::Star) {
        size_t save = pos_;
        SourceSpan sp = advance().span;
        auto target = parse_postfix();
        if (target && peek().kind == TokenKind::Assign) {
            auto s = std::make_unique<Stmt>();
            s->kind = Stmt::Kind::DerefAssign;
            s->span = sp;
            s->expr = std::move(target);
            advance(); // '='
            s->value = parse_expr();
            expect(TokenKind::Semicolon, "';'");
            return s;
        }
        pos_ = save;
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
    auto lhs = parse_postfix();
    if (!lhs) return nullptr;

    while (true) {
        int prec = infix_prec(peek().kind);
        if (prec < min_prec) break;

        const Token& op_tok = advance();
        std::string err_binding;
        if (op_tok.kind == TokenKind::KwElse && match(TokenKind::Pipe)) {
            const Token& bind = expect(TokenKind::Ident, "error binding name");
            err_binding = std::string(bind.text);
            expect(TokenKind::Pipe, "'|'");
        }
        auto rhs = parse_expr(prec + 1);
        if (!rhs) return nullptr;

        auto bin = std::make_unique<Expr>();
        if (op_tok.kind == TokenKind::KwElse) {
            bin->kind = Expr::Kind::OptElse;
            bin->err_binding = std::move(err_binding);
        } else {
            bin->kind = Expr::Kind::Binary;
            bin->op = std::string(op_tok.text);
        }
        bin->span = op_tok.span;
        bin->lhs = std::move(lhs);
        bin->rhs = std::move(rhs);
        lhs = std::move(bin);
    }
    return lhs;
}

std::unique_ptr<Expr> Parser::parse_postfix() {
    auto e = parse_primary();
    if (!e) return nullptr;

    while (true) {
        if (match(TokenKind::LBracket)) {
            SourceSpan span = tokens_[pos_ - 1].span;
            auto idx = parse_expr();
            expect(TokenKind::RBracket, "']'");
            auto node = std::make_unique<Expr>();
            node->kind = Expr::Kind::Index;
            node->span = span;
            node->lhs = std::move(e);
            node->rhs = std::move(idx);
            e = std::move(node);
            continue;
        }
        if (match(TokenKind::Dot)) {
            // `in` is a keyword, but it is also the name of `List<T>.in(mut arena)`.
            const Token& field = (peek().kind == TokenKind::KwIn) ? advance()
                                  : expect(TokenKind::Ident, "field or variant name");
            if (match(TokenKind::LParen)) {
                auto init = std::make_unique<Expr>();
                init->span = field.span;
                if (e->kind == Expr::Kind::Var) {
                    // Resolved in sema as EnumInit (if enum name) or MethodCall (if var).
                    init->kind = Expr::Kind::EnumInit;
                    init->name = e->name;
                    init->variant = std::string(field.text);
                } else {
                    init->kind = Expr::Kind::MethodCall;
                    init->lhs = std::move(e);
                    init->name = std::string(field.text);
                }
                if (peek().kind != TokenKind::RParen) {
                    while (true) {
                        PassMode mode = PassMode::Borrow;
                        SourceSpan arg_span = peek().span;
                        if (match(TokenKind::KwMut)) mode = PassMode::Mut;
                        else if (match(TokenKind::KwTake)) mode = PassMode::Take;
                        auto arg = parse_expr();
                        if (arg) init->args.push_back({mode, arg_span, std::move(arg)});
                        if (!match(TokenKind::Comma)) break;
                    }
                }
                expect(TokenKind::RParen, "')'");
                e = std::move(init);
                continue;
            }
            auto access = std::make_unique<Expr>();
            access->kind = Expr::Kind::FieldAccess;
            access->span = field.span;
            access->name = std::string(field.text);
            access->lhs = std::move(e);
            e = std::move(access);
            continue;
        }
        break;
    }
    return e;
}

std::unique_ptr<Expr> Parser::parse_primary() {
    const Token& t = peek();
    if (t.kind == TokenKind::StringLit) {
        advance();
        std::string decoded;
        std::string_view sv = t.text;
        if (sv.size() >= 2 && sv.front() == '"' && sv.back() == '"') {
            sv = sv.substr(1, sv.size() - 2);
        }
        for (size_t i = 0; i < sv.size(); ++i) {
            if (sv[i] == '\\' && i + 1 < sv.size()) {
                char next = sv[++i];
                switch (next) {
                    case 'n':  decoded += '\n'; break;
                    case 'r':  decoded += '\r'; break;
                    case 't':  decoded += '\t'; break;
                    case '\\': decoded += '\\'; break;
                    case '"':  decoded += '"'; break;
                    case '0':  decoded += '\0'; break;
                    default:
                        diags_.error("E0102", t.span, std::string("unknown escape '\\") + next + "'");
                        decoded += next;
                        break;
                }
            } else {
                decoded += sv[i];
            }
        }
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::StringLit;
        e->span = t.span;
        e->raw_lit = std::move(decoded);
        return e;
    }
    if (t.kind == TokenKind::FloatLit) {
        advance();
        std::string clean;
        clean.reserve(t.text.size());
        for (char c : t.text) {
            if (c != '_') clean += c;
        }
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::FloatLit;
        e->span = t.span;
        e->raw_lit = clean;
        try {
            e->float_val = std::stod(clean);
        } catch (const std::exception&) {
            diags_.error("E0107", t.span, "float literal out of range");
        }
        return e;
    }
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
    if (t.kind == TokenKind::KwNone) {
        advance();
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::NoneLit;
        e->span = t.span;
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
    if (t.kind == TokenKind::KwPtr) {
        advance();
        expect(TokenKind::Lt, "'<'");
        std::string ty = "ptr<" + parse_base_type() + ">";
        expect(TokenKind::Gt, "'>'");
        expect(TokenKind::LParen, "'('");
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::Call;
        e->span = t.span;
        e->name = std::move(ty);
        if (peek().kind != TokenKind::RParen) {
            while (true) {
                PassMode mode = PassMode::Borrow;
                SourceSpan arg_span = peek().span;
                if (match(TokenKind::KwMut)) mode = PassMode::Mut;
                else if (match(TokenKind::KwTake)) mode = PassMode::Take;
                auto arg = parse_expr();
                if (arg) e->args.push_back({mode, arg_span, std::move(arg)});
                if (!match(TokenKind::Comma)) break;
            }
        }
        expect(TokenKind::RParen, "')'");
        return e;
    }
    if (t.kind == TokenKind::Ident) {
        advance();
        if ((t.text == "List" || t.text == "Channel" || t.text == "Pool" || t.text == "Map") &&
            peek().kind == TokenKind::Lt) {
            advance(); // '<'
            std::string inner = parse_base_type();
            while (match(TokenKind::Comma)) {
                inner += ",";
                inner += parse_base_type();
            }
            expect(TokenKind::Gt, "'>'");
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Kind::Var;
            e->span = t.span;
            e->name = std::string(t.text) + "<" + inner + ">";
            return e;
        }
        if (match(TokenKind::LParen)) {
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Kind::Call;
            e->span = t.span;
            e->name = std::string(t.text);
            if (peek().kind != TokenKind::RParen) {
                while (true) {
                    PassMode mode = PassMode::Borrow;
                    SourceSpan arg_span = peek().span;
                    if (match(TokenKind::KwMut)) mode = PassMode::Mut;
                    else if (match(TokenKind::KwTake)) mode = PassMode::Take;
                    auto arg = parse_expr();
                    if (arg) e->args.push_back({mode, arg_span, std::move(arg)});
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
    if (t.kind == TokenKind::LBracket) {
        advance();
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::ArrayLit;
        e->span = t.span;
        if (peek().kind != TokenKind::RBracket) {
            while (true) {
                auto elem = parse_expr();
                if (elem) e->elems.push_back(std::move(elem));
                if (!match(TokenKind::Comma)) break;
                if (peek().kind == TokenKind::RBracket) break; // allow trailing comma
            }
        }
        expect(TokenKind::RBracket, "']'");
        return e;
    }
    if (t.kind == TokenKind::LBrace) {
        advance();
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::StructLit;
        e->span = t.span;
        if (peek().kind != TokenKind::RBrace) {
            while (true) {
                const Token& fname = expect(TokenKind::Ident, "field name");
                expect(TokenKind::Colon, "':'");
                auto fval = parse_expr();
                e->fields.push_back({std::string(fname.text), fname.span, std::move(fval)});
                if (!match(TokenKind::Comma)) break;
                if (peek().kind == TokenKind::RBrace) break; // allow trailing comma
            }
        }
        expect(TokenKind::RBrace, "'}'");
        return e;
    }
    if (t.kind == TokenKind::Minus || t.kind == TokenKind::Bang) {
        advance();
        auto operand = parse_postfix();
        if (!operand) return nullptr;
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::Unary;
        e->span = t.span;
        e->op = std::string(t.text);
        e->rhs = std::move(operand);
        return e;
    }
    if (t.kind == TokenKind::Star || t.kind == TokenKind::Amp) {
        advance();
        auto operand = parse_postfix();
        if (!operand) return nullptr;
        auto e = std::make_unique<Expr>();
        e->kind = (t.kind == TokenKind::Star) ? Expr::Kind::Deref : Expr::Kind::AddrOf;
        e->span = t.span;
        e->rhs = std::move(operand);
        return e;
    }
    if (t.kind == TokenKind::KwSpawn) {
        advance();
        auto operand = parse_postfix();
        if (!operand) return nullptr;
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::Spawn;
        e->span = t.span;
        e->rhs = std::move(operand);
        return e;
    }
    if (t.kind == TokenKind::KwTry) {
        advance();
        auto operand = parse_postfix();
        if (!operand) return nullptr;
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::Try;
        e->span = t.span;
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
