#include "lexer.hpp"

#include <cctype>

namespace ysc {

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
    TokenKind kind = (text == "return") ? TokenKind::KwReturn : TokenKind::Ident;
    return {kind, text, span};
}

Token Lexer::read_number() {
    size_t start = pos_;
    SourceSpan span{file_, line_, col_};
    while (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') {
        advance();
    }
    return {TokenKind::IntLit, src_.substr(start, pos_ - start), span};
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

        SourceSpan span{file_, line_, col_};
        advance();
        std::string_view ch = src_.substr(pos_ - 1, 1);
        switch (c) {
            case '(': tokens.push_back({TokenKind::LParen, ch, span}); break;
            case ')': tokens.push_back({TokenKind::RParen, ch, span}); break;
            case '{': tokens.push_back({TokenKind::LBrace, ch, span}); break;
            case '}': tokens.push_back({TokenKind::RBrace, ch, span}); break;
            case ';': tokens.push_back({TokenKind::Semicolon, ch, span}); break;
            case '+': tokens.push_back({TokenKind::Plus, ch, span}); break;
            case '-': tokens.push_back({TokenKind::Minus, ch, span}); break;
            case '*': tokens.push_back({TokenKind::Star, ch, span}); break;
            case '/': tokens.push_back({TokenKind::Slash, ch, span}); break;
            case '%': tokens.push_back({TokenKind::Percent, ch, span}); break;
            default:
                diags_.error("E0102", span, std::string("unexpected character '") + c + "'");
                tokens.push_back({TokenKind::Invalid, ch, span});
                break;
        }
    }
    return tokens;
}

} // namespace ysc
