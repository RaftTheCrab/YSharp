#pragma once

#include "diag.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace ysc {

// Y# token kinds. Type names (int, bool, void) stay Ident so the lexer stays small.
enum class TokenKind {
    Ident,
    IntLit,
    FloatLit,
    StringLit,
    KwConst,
    KwCopy,
    KwStruct,
    KwEnum,
    KwImpl,
    KwImport,
    KwInterface,
    KwMatch,
    KwMut,
    KwTake,
    KwReturn,
    KwSpawn,
    KwFail,
    KwUnsafe,
    KwPtr,
    KwPub,
    KwTry,
    KwIf,
    KwElse,
    KwWhile,
    KwFor,
    KwIn,
    KwBreak,
    KwContinue,
    KwTrue,
    KwFalse,
    KwNone,
    LParen,
    RParen,
    LBrace,
    RBrace,
    LBracket,
    RBracket,
    Comma,
    Colon,
    Semicolon,
    Dot,
    DotDot,
    FatArrow,
    Question,
    Pipe,
    Assign,
    PlusAssign,
    MinusAssign,
    StarAssign,
    SlashAssign,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    EqEq,
    NotEq,
    Lt,
    LtEq,
    Gt,
    GtEq,
    AndAnd,
    Amp,
    OrOr,
    Bang,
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
    Token read_string();

    std::string file_;
    std::string_view src_;
    DiagList& diags_;
    size_t pos_ = 0;
    int line_ = 1;
    int col_ = 1;
};

} // namespace ysc
