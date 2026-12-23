#include "lexer.hpp"

#include <cctype>

namespace ysc {

static TokenKind lookup_keyword(std::string_view text) {
    if (text == "const")    return TokenKind::KwConst;
    if (text == "copy")     return TokenKind::KwCopy;
    if (text == "struct")   return TokenKind::KwStruct;
    if (text == "enum")     return TokenKind::KwEnum;
    if (text == "impl")     return TokenKind::KwImpl;
    if (text == "import")    return TokenKind::KwImport;
    if (text == "interface") return TokenKind::KwInterface;
    if (text == "match")     return TokenKind::KwMatch;
    if (text == "mut")      return TokenKind::KwMut;
    if (text == "take")     return TokenKind::KwTake;
    if (text == "return")   return TokenKind::KwReturn;
    if (text == "spawn")    return TokenKind::KwSpawn;
    if (text == "fail")     return TokenKind::KwFail;
    if (text == "unsafe")   return TokenKind::KwUnsafe;
    if (text == "ptr")      return TokenKind::KwPtr;
    if (text == "pub")      return TokenKind::KwPub;
    if (text == "try")      return TokenKind::KwTry;
    if (text == "if")       return TokenKind::KwIf;
    if (text == "else")     return TokenKind::KwElse;
    if (text == "while")    return TokenKind::KwWhile;
    if (text == "for")      return TokenKind::KwFor;
    if (text == "in")       return TokenKind::KwIn;
    if (text == "break")    return TokenKind::KwBreak;
    if (text == "continue") return TokenKind::KwContinue;
    if (text == "true")     return TokenKind::KwTrue;
    if (text == "false")    return TokenKind::KwFalse;
    if (text == "none")     return TokenKind::KwNone;
    return TokenKind::Ident;
}

Lexer::Lexer(std::string file, std::string_view src, DiagList& diags)
    : file_(std::move(file)), src_(src), diags_(diags) {}

char Lexer::peek(size_t ahead) const {
    if (pos_ + ahead >= src_.size()) return '\0';
    return src_[pos_ + ahead];
}

char Lexer::advance() {
    char c = src_[pos_++];
    if (c == '\n') {
        ++line_;
        col_ = 1;
    } else {
        ++col_;
    }
    return c;
}

void Lexer::skip_ws_and_comments() {
    while (pos_ < src_.size()) {
        char c = peek();
        if (std::isspace(static_cast<unsigned char>(c))) {
            advance();
        } else if (c == '/' && peek(1) == '/') {
            while (pos_ < src_.size() && peek() != '\n') advance();
        } else if (c == '/' && peek(1) == '*') {
            advance();
            advance();
            int depth = 1; // Y# allows nested block comments
            while (pos_ < src_.size() && depth > 0) {
                if (peek() == '/' && peek(1) == '*') {
                    advance();
                    advance();
                    ++depth;
                } else if (peek() == '*' && peek(1) == '/') {
                    advance();
                    advance();
                    --depth;
                } else {
                    advance();
                }
            }
            if (depth > 0) {
                diags_.error("E0101", {file_, line_, col_}, "unterminated block comment");
            }
        } else {
            break;
        }
    }
}

Token Lexer::read_ident() {
    size_t start = pos_;
    SourceSpan span{file_, line_, col_};
    while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') {
        advance();
    }
    std::string_view text = src_.substr(start, pos_ - start);
    return {lookup_keyword(text), text, span};
}

Token Lexer::read_number() {
    size_t start = pos_;
    SourceSpan span{file_, line_, col_};
    bool is_float = false;
    while (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') {
        advance();
    }
    // Only consume '.' as decimal point when followed by a digit (keep '..' as range token).
    if (peek() == '.' && std::isdigit(static_cast<unsigned char>(peek(1)))) {
        is_float = true;
        advance();
        while (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') {
            advance();
        }
    }
    if (peek() == 'e' || peek() == 'E') {
        is_float = true;
        advance();
        if (peek() == '+' || peek() == '-') advance();
        size_t exp_start = pos_;
        while (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') {
            advance();
        }
        if (pos_ == exp_start) {
            diags_.error("E0107", span, "expected exponent digits in float literal");
        }
    }
    return {is_float ? TokenKind::FloatLit : TokenKind::IntLit, src_.substr(start, pos_ - start), span};
}

Token Lexer::read_string() {
    SourceSpan span{file_, line_, col_};
    size_t start = pos_;
    advance(); // opening '"'
    while (pos_ < src_.size() && peek() != '"') {
        if (peek() == '\\') {
            advance();
            if (pos_ >= src_.size()) break;
        }
        advance();
    }
    if (pos_ >= src_.size()) {
        diags_.error("E0101", span, "unterminated string literal");
        return {TokenKind::StringLit, src_.substr(start, pos_ - start), span};
    }
    advance(); // closing '"'
    return {TokenKind::StringLit, src_.substr(start, pos_ - start), span};
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> tokens;
    while (true) {
        skip_ws_and_comments();
        if (pos_ >= src_.size()) {
            tokens.push_back({TokenKind::Eof, "", {file_, line_, col_}});
            break;
        }

        char c = peek();
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            tokens.push_back(read_ident());
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            tokens.push_back(read_number());
            continue;
        }
        if (c == '"') {
            tokens.push_back(read_string());
            continue;
        }

        SourceSpan span{file_, line_, col_};
        size_t start = pos_;
        char n = peek(1);

        auto push2 = [&](TokenKind kind) {
            advance();
            advance();
            tokens.push_back({kind, src_.substr(start, 2), span});
        };

        if (c == '=' && n == '=') { push2(TokenKind::EqEq); continue; }
        if (c == '=' && n == '>') { push2(TokenKind::FatArrow); continue; }
        if (c == '!' && n == '=') { push2(TokenKind::NotEq); continue; }
        if (c == '<' && n == '=') { push2(TokenKind::LtEq); continue; }
        if (c == '>' && n == '=') { push2(TokenKind::GtEq); continue; }
        if (c == '&' && n == '&') { push2(TokenKind::AndAnd); continue; }
        if (c == '|' && n == '|') { push2(TokenKind::OrOr); continue; }
        if (c == '.' && n == '.') { push2(TokenKind::DotDot); continue; }
        if (c == '+' && n == '=') { push2(TokenKind::PlusAssign); continue; }
        if (c == '-' && n == '=') { push2(TokenKind::MinusAssign); continue; }
        if (c == '*' && n == '=') { push2(TokenKind::StarAssign); continue; }
        if (c == '/' && n == '=') { push2(TokenKind::SlashAssign); continue; }

        advance();
        std::string_view ch = src_.substr(start, 1);
        switch (c) {
            case '(': tokens.push_back({TokenKind::LParen, ch, span}); break;
            case ')': tokens.push_back({TokenKind::RParen, ch, span}); break;
            case '{': tokens.push_back({TokenKind::LBrace, ch, span}); break;
            case '}': tokens.push_back({TokenKind::RBrace, ch, span}); break;
            case '[': tokens.push_back({TokenKind::LBracket, ch, span}); break;
            case ']': tokens.push_back({TokenKind::RBracket, ch, span}); break;
            case ',': tokens.push_back({TokenKind::Comma, ch, span}); break;
            case ':': tokens.push_back({TokenKind::Colon, ch, span}); break;
            case ';': tokens.push_back({TokenKind::Semicolon, ch, span}); break;
            case '.': tokens.push_back({TokenKind::Dot, ch, span}); break;
            case '=': tokens.push_back({TokenKind::Assign, ch, span}); break;
            case '+': tokens.push_back({TokenKind::Plus, ch, span}); break;
            case '-': tokens.push_back({TokenKind::Minus, ch, span}); break;
            case '*': tokens.push_back({TokenKind::Star, ch, span}); break;
            case '/': tokens.push_back({TokenKind::Slash, ch, span}); break;
            case '%': tokens.push_back({TokenKind::Percent, ch, span}); break;
            case '<': tokens.push_back({TokenKind::Lt, ch, span}); break;
            case '>': tokens.push_back({TokenKind::Gt, ch, span}); break;
            case '!': tokens.push_back({TokenKind::Bang, ch, span}); break;
            case '&': tokens.push_back({TokenKind::Amp, ch, span}); break;
            case '?': tokens.push_back({TokenKind::Question, ch, span}); break;
            case '|': tokens.push_back({TokenKind::Pipe, ch, span}); break;
            default:
                diags_.error("E0102", span, std::string("unexpected character '") + c + "'");
                tokens.push_back({TokenKind::Invalid, ch, span});
                break;
        }
    }
    return tokens;
}

} // namespace ysc
