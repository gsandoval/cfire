#pragma once
// src/lexer_types.hpp — Token Definitions and Keyword Tables for cfire (.cf)

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace cfire::frontend {

enum class TokenKind : int {
    Eof = 0,
    Ident,
    Int,
    Float,
    String,
    RawString, // Backtick `...`
    Char,      // Unicode scalar literal 'a', 'é', '🦀', '\u{1F980}'; the lexeme keeps its quotes
    Byte,      // ASCII byte literal b'L'; the lexeme keeps its b'...' quotes
    CppBlock,  // Removed inline cpp { ... } block; lexed as a balanced span solely to emit a single migration error

    // Keywords (29)
    KwPackage,
    KwPub,
    KwImport,
    KwCpp,
    KwAs,
    KwType,
    KwStruct,
    KwEnum,
    KwInterface,
    KwMap,
    KwFn,
    KwAsync,
    KwIn,
    KwMut,
    KwMove,
    KwIf,
    KwElse,
    KwFor,
    KwMatch,
    KwDefer,
    KwReturn,
    KwBreak,
    KwContinue,
    KwTry,
    KwOr,
    KwTest,
    KwTrue,
    KwFalse,
    KwNone,

    // Symbols & Operators (36)
    LParen,
    RParen,
    LBrace,
    RBrace,
    LBracket,
    RBracket,
    Colon,
    ColonEq,
    DoubleColon,
    Comma,
    Dot,
    DotDot,
    DotDotEq,
    DotDotDot,
    Arrow,
    FatArrow,
    Assign,
    PlusEq,
    MinusEq,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Amp,
    DoubleAmp,
    Pipe,
    DoublePipe,
    Bang,
    Question,
    At,
    Eq,
    Neq,
    Lt,
    Gt,
    Le,
    Ge,
    StarEq,
    SlashEq,
    PercentEq,
    AmpEq,
    PipeEq,
    Caret,
    CaretEq,
    Tilde,
    Shl,
    Shr,
    ShlEq,
    ShrEq,
    Semicolon,
};

struct Token {
    TokenKind kind = TokenKind::Eof;
    std::string lexeme{};
    int line = 1;
    int col = 1;
};

[[nodiscard]] inline auto make_tok(TokenKind k, std::string_view lx, int l, int c) -> Token {
    return Token{k, std::string(lx), l, c};
}

[[nodiscard]] inline auto token_kind_name(TokenKind k) -> std::string_view {
    switch (k) {
        case TokenKind::Eof: return "EOF";
        case TokenKind::Ident: return "IDENT";
        case TokenKind::Int: return "INT";
        case TokenKind::Float: return "FLOAT";
        case TokenKind::String: return "STRING";
        case TokenKind::RawString: return "RAW_STRING";
        case TokenKind::Char: return "CHAR";
        case TokenKind::Byte: return "BYTE";
        case TokenKind::CppBlock: return "CPP_BLOCK";
        case TokenKind::KwPackage: return "package";
        case TokenKind::KwPub: return "pub";
        case TokenKind::KwImport: return "import";
        case TokenKind::KwCpp: return "cpp";
        case TokenKind::KwAs: return "as";
        case TokenKind::KwType: return "type";
        case TokenKind::KwStruct: return "struct";
        case TokenKind::KwEnum: return "enum";
        case TokenKind::KwInterface: return "interface";
        case TokenKind::KwMap: return "map";
        case TokenKind::KwFn: return "fn";
        case TokenKind::KwAsync: return "async";
        case TokenKind::KwIn: return "in";
        case TokenKind::KwMut: return "mut";
        case TokenKind::KwMove: return "move";
        case TokenKind::KwIf: return "if";
        case TokenKind::KwElse: return "else";
        case TokenKind::KwFor: return "for";
        case TokenKind::KwMatch: return "match";
        case TokenKind::KwDefer: return "defer";
        case TokenKind::KwReturn: return "return";
        case TokenKind::KwBreak: return "break";
        case TokenKind::KwContinue: return "continue";
        case TokenKind::KwTry: return "try";
        case TokenKind::KwOr: return "or";
        case TokenKind::KwTest: return "test";
        case TokenKind::KwTrue: return "true";
        case TokenKind::KwFalse: return "false";
        case TokenKind::KwNone: return "none";
        case TokenKind::LParen: return "(";
        case TokenKind::RParen: return ")";
        case TokenKind::LBrace: return "{";
        case TokenKind::RBrace: return "}";
        case TokenKind::LBracket: return "[";
        case TokenKind::RBracket: return "]";
        case TokenKind::Colon: return ":";
        case TokenKind::ColonEq: return ":=";
        case TokenKind::DoubleColon: return "::";
        case TokenKind::Comma: return ",";
        case TokenKind::Dot: return ".";
        case TokenKind::DotDot: return "..";
        case TokenKind::DotDotEq: return "..=";
        case TokenKind::DotDotDot: return "...";
        case TokenKind::Arrow: return "->";
        case TokenKind::FatArrow: return "=>";
        case TokenKind::Assign: return "=";
        case TokenKind::PlusEq: return "+=";
        case TokenKind::MinusEq: return "-=";
        case TokenKind::StarEq: return "*=";
        case TokenKind::SlashEq: return "/=";
        case TokenKind::PercentEq: return "%=";
        case TokenKind::AmpEq: return "&=";
        case TokenKind::PipeEq: return "|=";
        case TokenKind::Caret: return "^";
        case TokenKind::CaretEq: return "^=";
        case TokenKind::Tilde: return "~";
        case TokenKind::Shl: return "<<";
        case TokenKind::Shr: return ">>";
        case TokenKind::ShlEq: return "<<=";
        case TokenKind::ShrEq: return ">>=";
        case TokenKind::Plus: return "+";
        case TokenKind::Minus: return "-";
        case TokenKind::Star: return "*";
        case TokenKind::Slash: return "/";
        case TokenKind::Percent: return "%";
        case TokenKind::Amp: return "&";
        case TokenKind::DoubleAmp: return "&&";
        case TokenKind::Pipe: return "|";
        case TokenKind::DoublePipe: return "||";
        case TokenKind::Bang: return "!";
        case TokenKind::Question: return "?";
        case TokenKind::At: return "@";
        case TokenKind::Eq: return "==";
        case TokenKind::Neq: return "!=";
        case TokenKind::Lt: return "<";
        case TokenKind::Gt: return ">";
        case TokenKind::Le: return "<=";
        case TokenKind::Ge: return ">=";
        case TokenKind::Semicolon: return ";";
    }
    return "?";
}

inline const std::unordered_map<std::string_view, TokenKind>& keyword_map() {
    static const std::unordered_map<std::string_view, TokenKind> kKeywords = {
        {"package", TokenKind::KwPackage},
        {"pub", TokenKind::KwPub},
        {"import", TokenKind::KwImport},
        {"cpp", TokenKind::KwCpp},
        {"as", TokenKind::KwAs},
        {"type", TokenKind::KwType},
        {"struct", TokenKind::KwStruct},
        {"enum", TokenKind::KwEnum},
        {"interface", TokenKind::KwInterface},
        {"map", TokenKind::KwMap},
        {"fn", TokenKind::KwFn},
        {"async", TokenKind::KwAsync},
        {"in", TokenKind::KwIn},
        {"mut", TokenKind::KwMut},
        {"move", TokenKind::KwMove},
        {"if", TokenKind::KwIf},
        {"else", TokenKind::KwElse},
        {"for", TokenKind::KwFor},
        {"match", TokenKind::KwMatch},
        {"defer", TokenKind::KwDefer},
        {"return", TokenKind::KwReturn},
        {"break", TokenKind::KwBreak},
        {"continue", TokenKind::KwContinue},
        {"try", TokenKind::KwTry},
        {"or", TokenKind::KwOr},
        {"test", TokenKind::KwTest},
        {"true", TokenKind::KwTrue},
        {"false", TokenKind::KwFalse},
        {"none", TokenKind::KwNone},
    };
    return kKeywords;
}

[[nodiscard]] inline auto find_keyword(std::string_view w) -> std::optional<TokenKind> {
    const auto& map = keyword_map();
    auto it = map.find(w);
    if (it != map.end()) return it->second;
    return std::nullopt;
}

[[nodiscard]] inline auto hex_nibble(char c) noexcept -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Decodes a `TokenKind::Byte` lexeme (`b'a'`, `b'\n'`, `b'\x41'`) into its 8-bit value.
[[nodiscard]] inline auto decode_byte_literal(std::string_view lexeme) noexcept -> std::optional<std::uint8_t> {
    if (lexeme.size() < 4 || !lexeme.starts_with("b'") || !lexeme.ends_with('\'')) return std::nullopt;
    std::string_view body = lexeme.substr(2, lexeme.size() - 3);
    if (body.size() == 1) {
        auto ub = static_cast<unsigned char>(body[0]);
        if (ub < 0x80u && body[0] != '\\') return static_cast<std::uint8_t>(ub);
        return std::nullopt;
    }
    if (body[0] != '\\' || body.size() < 2) return std::nullopt;
    if (body.size() == 2) {
        switch (body[1]) {
            case 'n': return '\n';
            case 't': return '\t';
            case 'r': return '\r';
            case '0': return '\0';
            case '\\': return '\\';
            case '\'': return '\'';
            case '"': return '"';
            default: return std::nullopt;
        }
    }
    if (body.size() == 4 && body[1] == 'x') {
        int hi = hex_nibble(body[2]);
        int lo = hex_nibble(body[3]);
        if (hi < 0 || lo < 0) return std::nullopt;
        return static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return std::nullopt;
}

// Decodes a `TokenKind::Char` lexeme (`'a'`, `'é'`, `'🦀'`, `'\u{1F980}'`, `'\x41'`) into its Unicode scalar.
[[nodiscard]] inline auto decode_char_literal(std::string_view lexeme) noexcept -> std::optional<std::uint32_t> {
    if (lexeme.size() < 3 || lexeme.front() != '\'' || lexeme.back() != '\'') return std::nullopt;
    std::string_view body = lexeme.substr(1, lexeme.size() - 2);
    if (body.empty()) return std::nullopt;
    if (body[0] == '\\') {
        if (body.size() == 2) {
            switch (body[1]) {
                case 'n': return '\n';
                case 't': return '\t';
                case 'r': return '\r';
                case '0': return '\0';
                case '\\': return '\\';
                case '\'': return '\'';
                case '"': return '"';
                default: return std::nullopt;
            }
        }
        if (body.size() == 4 && body[1] == 'x') {
            int hi = hex_nibble(body[2]);
            int lo = hex_nibble(body[3]);
            if (hi < 0 || lo < 0) return std::nullopt;
            return static_cast<std::uint32_t>((hi << 4) | lo);
        }
        if (body.size() >= 5 && body[1] == 'u' && body[2] == '{' && body.back() == '}') {
            std::string_view hex = body.substr(3, body.size() - 4);
            if (hex.empty() || hex.size() > 6) return std::nullopt;
            std::uint32_t cp = 0;
            for (char c : hex) {
                int d = hex_nibble(c);
                if (d < 0) return std::nullopt;
                cp = (cp << 4) | static_cast<std::uint32_t>(d);
            }
            if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return std::nullopt;
            return cp;
        }
        return std::nullopt;
    }
    const auto b0 = static_cast<unsigned char>(body[0]);
    if (b0 < 0x80u) {
        return body.size() == 1 ? std::optional<std::uint32_t>{b0} : std::nullopt;
    }
    std::uint32_t cp = 0;
    std::size_t expected_len = 0;
    std::uint32_t min_cp = 0;
    if ((b0 & 0xE0u) == 0xC0u) { cp = b0 & 0x1Fu; expected_len = 2; min_cp = 0x80u; }
    else if ((b0 & 0xF0u) == 0xE0u) { cp = b0 & 0x0Fu; expected_len = 3; min_cp = 0x800u; }
    else if ((b0 & 0xF8u) == 0xF0u) { cp = b0 & 0x07u; expected_len = 4; min_cp = 0x10000u; }
    else return std::nullopt;
    if (body.size() != expected_len) return std::nullopt;
    for (std::size_t k = 1; k < expected_len; ++k) {
        const auto bk = static_cast<unsigned char>(body[k]);
        if ((bk & 0xC0u) != 0x80u) return std::nullopt;
        cp = (cp << 6) | (bk & 0x3Fu);
    }
    if (cp < min_cp || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return std::nullopt;
    return cp;
}

} // namespace cfire::frontend
