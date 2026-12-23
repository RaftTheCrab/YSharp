#pragma once

#include "diag.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace ysc {

enum class TokenKind {
    Ident,
    IntLit,
    KwReturn,
    LParen,
    RParen,
    LBrace,
    RBrace,
    Semicolon,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Eof,
    Invalid,
};

struct Token {
    TokenKind kind;
    std::string_view text;
    SourceSpan span;
};

class Lexer {
public:
    Lexer(std::string file, std::string_view src, DiagList& diags);
    std::vector<Token> tokenize();

private:
    char peek(size_t ahead = 0) const;
    char advance();
    void skip_ws_and_comments();
    Token read_ident();
    Token read_number();

    std::string file_;
    std::string_view src_;
    DiagList& diags_;
    size_t pos_ = 0;
    int line_ = 1;
    int col_ = 1;
};

} // namespace ysc
