// src/lexer_impl.hpp — Out-of-line tokenize implementation
namespace cfire::frontend {

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_LEX_INLINE
#else
#define CFIRE_LEX_INLINE inline
#endif

[[nodiscard]] CFIRE_LEX_INLINE auto tokenize(
    std::string_view file,
    std::string_view src,
    std::vector<CommentSpan>* comments
) -> std::expected<std::vector<Token>, SourceError>
{
    std::vector<Token> tokens;
    std::size_t i = 0;
    const std::size_t n = src.size();
    int line = 1;
    int col = 1;

    auto peek = [&](std::size_t offset = 0) -> char {
        return (i + offset < n) ? src[i + offset] : '\0';
    };

    auto advance = [&]() -> char {
        char c = src[i++];
        if (c == '\n') {
            ++line;
            col = 1;
        } else {
            ++col;
        }
        return c;
    };

    while (i < n) {
        char c = peek();
        if (std::isspace(static_cast<unsigned char>(c))) {
            advance();
            continue;
        }
        if (c == '/' && peek(1) == '/') {
            const std::size_t begin = i;
            while (i < n && peek() != '\n') {
                advance();
            }
            if (comments) comments->push_back({begin, i, false});
            continue;
        }
        // `/* ... */` block comments, which nest.
        if (c == '/' && peek(1) == '*') {
            const std::size_t begin = i;
            const int open_line = line;
            const int open_col = col;
            advance();
            advance();
            int depth = 1;
            while (i < n && depth > 0) {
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
                return std::unexpected(SourceError{std::string(file), open_line, open_col, "unterminated block comment; add a closing '*/'", "cfire/SYNTAX"});
            }
            if (comments) comments->push_back({begin, i, true});
            continue;
        }

        int start_line = line;
        int start_col = col;

        // Byte literal b'L': one ASCII character or one byte escape (must precede identifiers).
        if (c == 'b' && peek(1) == '\'') {
            auto lit_error = [&](std::string msg) {
                return std::unexpected(SourceError{std::string(file), static_cast<int>(start_line), static_cast<int>(start_col), std::move(msg), "cfire/SYNTAX"});
            };
            std::string lex;
            lex.push_back(advance()); // 'b'
            lex.push_back(advance()); // '\''
            if (i >= n || peek() == '\n') return lit_error("unterminated byte literal; add a closing \"'\"");
            if (peek() == '\'') return lit_error("empty byte literal b''; a byte literal holds one ASCII character such as b'a'");
            if (peek() == '\\') {
                lex.push_back(advance());
                char esc = i < n ? peek() : '\0';
                if (esc == 'x') {
                    lex.push_back(advance());
                    for (int k = 0; k < 2; ++k) {
                        if (i >= n || !std::isxdigit(static_cast<unsigned char>(peek()))) return lit_error("'\\x' in a byte literal needs two hex digits, as in b'\\x41'");
                        lex.push_back(advance());
                    }
                } else if (esc == 'n' || esc == 't' || esc == 'r' || esc == '0' || esc == '\\' || esc == '\'' || esc == '"') {
                    lex.push_back(advance());
                } else {
                    return lit_error(std::format("unknown escape '\\{}' in byte literal; use \\n, \\t, \\r, \\0, \\\\, \\', \\\" or \\xHH", esc));
                }
            } else if (static_cast<unsigned char>(peek()) >= 0x80) {
                std::size_t j = i;
                while (j < n && src[j] != '\'' && src[j] != '\n') ++j;
                return lit_error(std::format("b'{}' is not ASCII, so it is not a single byte; use a 'char' literal '{}' or a \"{}\" string",
                                             std::string_view(src).substr(i, j - i), std::string_view(src).substr(i, j - i), std::string_view(src).substr(i, j - i)));
            } else {
                lex.push_back(advance());
            }
            if (i >= n || peek() != '\'') {
                return lit_error("a byte literal holds exactly one ASCII character; use double quotes for a string");
            }
            lex.push_back(advance());
            tokens.push_back(Token{TokenKind::Byte, std::move(lex), start_line, start_col});
            continue;
        }

        // Identifiers & Keywords
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            std::string word;
            while (i < n && (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_')) {
                word.push_back(advance());
            }
            if (word == "cpp") {
                std::size_t probe = i;
                while (probe < n && std::isspace(static_cast<unsigned char>(src[probe]))) {
                    ++probe;
                }
                if (probe < n && src[probe] == '{') {
                    while (i < probe) advance();
                    advance(); // '{'
                    int depth = 1;
                    std::string cpp_buf;
                    bool in_str = false;
                    bool in_char = false;
                    bool in_line_comment = false;
                    bool in_block_comment = false;
                    while (i < n && depth > 0) {
                        char ch = advance();
                        if (in_line_comment) {
                            if (ch == '\n') in_line_comment = false;
                            cpp_buf.push_back(ch);
                            continue;
                        }
                        if (in_block_comment) {
                            if (ch == '*' && i < n && peek() == '/') {
                                cpp_buf.push_back(ch);
                                cpp_buf.push_back(advance());
                                in_block_comment = false;
                                continue;
                            }
                            cpp_buf.push_back(ch);
                            continue;
                        }
                        if (in_str) {
                            cpp_buf.push_back(ch);
                            if (ch == '\\' && i < n) {
                                cpp_buf.push_back(advance());
                            } else if (ch == '"') {
                                in_str = false;
                            }
                            continue;
                        }
                        if (in_char) {
                            cpp_buf.push_back(ch);
                            if (ch == '\\' && i < n) {
                                cpp_buf.push_back(advance());
                            } else if (ch == '\'') {
                                in_char = false;
                            }
                            continue;
                        }
                        if (ch == '/' && i < n && peek() == '/') {
                            in_line_comment = true;
                            cpp_buf.push_back(ch);
                            continue;
                        }
                        if (ch == '/' && i < n && peek() == '*') {
                            in_block_comment = true;
                            cpp_buf.push_back(ch);
                            cpp_buf.push_back(advance());
                            continue;
                        }
                        if (ch == '"') {
                            in_str = true;
                            cpp_buf.push_back(ch);
                            continue;
                        }
                        if (ch == '\'') {
                            in_char = true;
                            cpp_buf.push_back(ch);
                            continue;
                        }
                        if (ch == '{') {
                            ++depth;
                        } else if (ch == '}') {
                            --depth;
                            if (depth == 0) break;
                        }
                        cpp_buf.push_back(ch);
                    }
                    tokens.push_back(Token{TokenKind::CppBlock, std::move(cpp_buf), start_line, start_col});
                    continue;
                }
                tokens.push_back(Token{TokenKind::KwCpp, std::move(word), start_line, start_col});
                continue;
            }
            if (auto kw = find_keyword(word)) {
                tokens.push_back(Token{*kw, std::move(word), start_line, start_col});
            } else {
                tokens.push_back(Token{TokenKind::Ident, std::move(word), start_line, start_col});
            }
            continue;
        }

        // Numbers (stop before '..' range operator!)
        if (std::isdigit(static_cast<unsigned char>(c))) {
            std::string num;
            bool is_float = false;
            if (c == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
                num.push_back(advance()); // '0'
                num.push_back(advance()); // 'x'
                while (i < n && (std::isxdigit(static_cast<unsigned char>(peek())) || peek() == '_')) {
                    char ch = advance();
                    if (ch == '_') continue;
                    num.push_back(ch);
                }
                tokens.push_back(Token{TokenKind::Int, std::move(num), start_line, start_col});
                continue;
            }
            if (c == '0' && (peek(1) == 'b' || peek(1) == 'B')) {
                num.push_back(advance()); // '0'
                num.push_back(advance()); // 'b'
                while (i < n && (peek() == '0' || peek() == '1' || peek() == '_')) {
                    char ch = advance();
                    if (ch == '_') continue;
                    num.push_back(ch);
                }
                tokens.push_back(Token{TokenKind::Int, std::move(num), start_line, start_col});
                continue;
            }
            if (c == '0' && (peek(1) == 'o' || peek(1) == 'O')) {
                num.push_back(advance()); // '0'
                num.push_back(advance()); // 'o'
                std::size_t digits = 0;
                while (i < n && ((peek() >= '0' && peek() <= '7') || peek() == '_')) {
                    char ch = advance();
                    if (ch == '_') continue;
                    num.push_back(ch);
                    ++digits;
                }
                if (i < n && (peek() == '8' || peek() == '9')) {
                    return std::unexpected(SourceError{std::string(file), static_cast<int>(start_line), static_cast<int>(start_col),
                        std::format("invalid digit '{}' in octal literal '{}...'", peek(), num)});
                }
                if (digits == 0) {
                    return std::unexpected(SourceError{std::string(file), static_cast<int>(start_line), static_cast<int>(start_col),
                        std::format("expected octal digits after '{}'", num)});
                }
                tokens.push_back(Token{TokenKind::Int, std::move(num), start_line, start_col});
                continue;
            }
            while (i < n && (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_' ||
                             (peek() == '.' && peek(1) != '.'))) {
                char ch = advance();
                if (ch == '_') continue;
                if (ch == '.') is_float = true;
                num.push_back(ch);
            }
            if (i < n && (peek() == 'e' || peek() == 'E')) {
                char next1 = peek(1);
                char next2 = peek(2);
                bool has_exp = std::isdigit(static_cast<unsigned char>(next1)) ||
                    ((next1 == '+' || next1 == '-') && std::isdigit(static_cast<unsigned char>(next2)));
                if (has_exp) {
                    is_float = true;
                    num.push_back(advance()); // 'e' or 'E'
                    if (peek() == '+' || peek() == '-') {
                        num.push_back(advance());
                    }
                    while (i < n && (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_')) {
                        char ch = advance();
                        if (ch == '_') continue;
                        num.push_back(ch);
                    }
                }
            }
            tokens.push_back(Token{is_float ? TokenKind::Float : TokenKind::Int, std::move(num), start_line, start_col});
            continue;
        }

        // Double-quoted String (supports nested quotes inside `{...}` interpolations)
        if (c == '"') {
            advance();
            std::string s;
            int interp_depth = 0;
            bool in_inner_quote = false;
            while (i < n) {
                char cur_ch = peek();
                if (cur_ch == '\\') {
                    s.push_back(advance());
                    if (i < n) {
                        char esc = advance();
                        s.push_back(esc);
                        if (esc == 'u' && i < n && peek() == '{') {
                            s.push_back(advance());
                            while (i < n && peek() != '}' && peek() != '"' && peek() != '\n') {
                                s.push_back(advance());
                            }
                            if (i < n && peek() == '}') s.push_back(advance());
                        }
                    }
                    continue;
                }
                if (in_inner_quote) {
                    if (cur_ch == '"') {
                        in_inner_quote = false;
                    }
                    s.push_back(advance());
                    continue;
                }
                if (cur_ch == '"') {
                    if (interp_depth > 0) {
                        // Only treat '"' as a nested string quote inside `{ ... }` if a matching '"'
                        // and closing '}' appear before the end of the line.
                        bool has_closing_quote = false;
                        bool has_closing_brace = false;
                        for (std::size_t k = i + 1; k < n && src[k] != '\n'; ++k) {
                            if (src[k] == '\\' && k + 1 < n) {
                                ++k;
                                continue;
                            }
                            if (!has_closing_quote) {
                                if (src[k] == '"') has_closing_quote = true;
                            } else if (src[k] == '}') {
                                has_closing_brace = true;
                                break;
                            }
                        }
                        if (has_closing_quote && has_closing_brace) {
                            in_inner_quote = true;
                            s.push_back(advance());
                            continue;
                        }
                    }
                    break;
                }
                if (cur_ch == '{') {
                    char next_c = peek(1);
                    if (interp_depth > 0 || std::isalnum(static_cast<unsigned char>(next_c)) ||
                        next_c == '_' || next_c == '(' || next_c == '*' || next_c == '&' || next_c == '!') {
                        ++interp_depth;
                    }
                    s.push_back(advance());
                    continue;
                }
                if (cur_ch == '}' && interp_depth > 0) {
                    --interp_depth;
                    s.push_back(advance());
                    continue;
                }
                if (cur_ch == '\n') {
                    interp_depth = 0;
                    in_inner_quote = false;
                }
                s.push_back(advance());
            }
            if (i >= n) {
                return std::unexpected(SourceError{std::string(file), static_cast<int>(start_line), static_cast<int>(start_col), std::format("unterminated string literal")});
            }
            advance();
            tokens.push_back(Token{TokenKind::String, std::move(s), start_line, start_col});
            continue;
        }

        // 'a' / 'é' / '🦀' / '\u{1F980}' is a Unicode scalar `char` literal.
        if (c == '\'') {
            auto lit_error = [&](std::string msg) {
                return std::unexpected(SourceError{std::string(file), static_cast<int>(start_line), static_cast<int>(start_col), std::move(msg), "cfire/SYNTAX"});
            };
            std::string lex(1, advance());
            if (i >= n || peek() == '\n') return lit_error("unterminated char literal; add a closing \"'\"");
            if (peek() == '\'') return lit_error("empty char literal ''; a char literal holds one Unicode character such as 'a'");
            if (peek() == '\\') {
                lex.push_back(advance());
                char esc = i < n ? peek() : '\0';
                if (esc == 'x') {
                    lex.push_back(advance());
                    for (int k = 0; k < 2; ++k) {
                        if (i >= n || !std::isxdigit(static_cast<unsigned char>(peek()))) return lit_error("'\\x' in a char literal needs two hex digits, as in '\\x41'");
                        lex.push_back(advance());
                    }
                } else if (esc == 'u') {
                    lex.push_back(advance());
                    if (i >= n || peek() != '{') return lit_error("'\\u' in a char literal requires braces, as in '\\u{1F980}'");
                    lex.push_back(advance()); // '{'
                    int digits = 0;
                    std::uint32_t cp = 0;
                    while (i < n && peek() != '}' && peek() != '\'' && peek() != '\n') {
                        int d = hex_nibble(peek());
                        if (d < 0) return lit_error("'\\u{...}' in a char literal may only contain hex digits (0-9, a-f, A-F)");
                        if (digits < 6) cp = (cp << 4) | static_cast<std::uint32_t>(d);
                        ++digits;
                        lex.push_back(advance());
                    }
                    if (i >= n || peek() != '}') return lit_error("unterminated '\\u{...}' escape in char literal");
                    lex.push_back(advance()); // '}'
                    if (digits == 0 || digits > 6) return lit_error("'\\u{...}' expects 1 to 6 hex digits");
                    if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
                        return lit_error(std::format("Unicode escape \\u{{{:X}}} is not a valid Unicode scalar value", cp));
                    }
                } else if (esc == 'n' || esc == 't' || esc == 'r' || esc == '0' || esc == '\\' || esc == '\'' || esc == '"') {
                    lex.push_back(advance());
                } else {
                    return lit_error(std::format("unknown escape '\\{}' in char literal; use \\n, \\t, \\r, \\0, \\\\, \\', \\\", \\xHH or \\u{{H...}}", esc));
                }
            } else if (static_cast<unsigned char>(peek()) >= 0x80) {
                const auto b0 = static_cast<unsigned char>(peek());
                std::size_t expected_len = 0;
                std::uint32_t cp = 0;
                std::uint32_t min_cp = 0;
                if ((b0 & 0xE0u) == 0xC0u) { cp = b0 & 0x1Fu; expected_len = 2; min_cp = 0x80u; }
                else if ((b0 & 0xF0u) == 0xE0u) { cp = b0 & 0x0Fu; expected_len = 3; min_cp = 0x800u; }
                else if ((b0 & 0xF8u) == 0xF0u) { cp = b0 & 0x07u; expected_len = 4; min_cp = 0x10000u; }
                else return lit_error("invalid UTF-8 lead byte in char literal");
                lex.push_back(advance());
                for (std::size_t k = 1; k < expected_len; ++k) {
                    if (i >= n || (static_cast<unsigned char>(peek()) & 0xC0u) != 0x80u) {
                        return lit_error("invalid UTF-8 sequence in char literal");
                    }
                    const auto bk = static_cast<unsigned char>(advance());
                    lex.push_back(static_cast<char>(bk));
                    cp = (cp << 6) | (bk & 0x3Fu);
                }
                if (cp < min_cp || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
                    return lit_error("invalid Unicode scalar value in char literal");
                }
            } else {
                lex.push_back(advance());
            }
            if (i >= n || peek() != '\'') {
                return lit_error("a char literal holds exactly one Unicode character; use double quotes for a string");
            }
            lex.push_back(advance());
            tokens.push_back(Token{TokenKind::Char, std::move(lex), start_line, start_col});
            continue;
        }

        // Backtick Raw String / Struct Tag
        if (c == '`') {
            advance();
            std::string s;
            while (i < n && peek() != '`') {
                s.push_back(advance());
            }
            if (i >= n) {
                return std::unexpected(SourceError{std::string(file), static_cast<int>(start_line), static_cast<int>(start_col), std::format("unterminated raw string literal")});
            }
            advance();
            tokens.push_back(Token{TokenKind::RawString, std::move(s), start_line, start_col});
            continue;
        }

        // Three-character operators
        char c2 = peek(1);
        char c3 = peek(2);
        if (c == '<' && c2 == '<' && c3 == '=') {
            advance(); advance(); advance();
            tokens.push_back(Token{TokenKind::ShlEq, "<<=", start_line, start_col});
            continue;
        }
        if (c == '>' && c2 == '>' && c3 == '=') {
            advance(); advance(); advance();
            tokens.push_back(Token{TokenKind::ShrEq, ">>=", start_line, start_col});
            continue;
        }
        if (c == '.' && c2 == '.' && c3 == '.') {
            advance(); advance(); advance();
            tokens.push_back(Token{TokenKind::DotDotDot, "...", start_line, start_col});
            continue;
        }
        if (c == '.' && c2 == '.' && c3 == '=') {
            advance(); advance(); advance();
            tokens.push_back(Token{TokenKind::DotDotEq, "..=", start_line, start_col});
            continue;
        }

        // Two-character operators
        if (c == '.' && c2 == '.') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::DotDot, "..", start_line, start_col});
            continue;
        }
        if (c == '=' && c2 == '>') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::FatArrow, "=>", start_line, start_col});
            continue;
        }
        if (c == ':' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::ColonEq, ":=", start_line, start_col});
            continue;
        }
        if (c == ':' && c2 == ':') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::DoubleColon, "::", start_line, start_col});
            continue;
        }
        if (c == '-' && c2 == '>') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::Arrow, "->", start_line, start_col});
            continue;
        }
        if (c == '+' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::PlusEq, "+=", start_line, start_col});
            continue;
        }
        if (c == '-' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::MinusEq, "-=", start_line, start_col});
            continue;
        }
        if (c == '=' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::Eq, "==", start_line, start_col});
            continue;
        }
        if (c == '!' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::Neq, "!=", start_line, start_col});
            continue;
        }
        if (c == '<' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::Le, "<=", start_line, start_col});
            continue;
        }
        if (c == '>' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::Ge, ">=", start_line, start_col});
            continue;
        }
        if (c == '&' && c2 == '&') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::DoubleAmp, "&&", start_line, start_col});
            continue;
        }
        if (c == '|' && c2 == '|') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::DoublePipe, "||", start_line, start_col});
            continue;
        }
        if (c == '<' && c2 == '<') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::Shl, "<<", start_line, start_col});
            continue;
        }
        if (c == '>' && c2 == '>') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::Shr, ">>", start_line, start_col});
            continue;
        }
        if (c == '*' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::StarEq, "*=", start_line, start_col});
            continue;
        }
        if (c == '/' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::SlashEq, "/=", start_line, start_col});
            continue;
        }
        if (c == '%' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::PercentEq, "%=", start_line, start_col});
            continue;
        }
        if (c == '&' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::AmpEq, "&=", start_line, start_col});
            continue;
        }
        if (c == '|' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::PipeEq, "|=", start_line, start_col});
            continue;
        }
        if (c == '^' && c2 == '=') {
            advance(); advance();
            tokens.push_back(Token{TokenKind::CaretEq, "^=", start_line, start_col});
            continue;
        }

        // Single-character symbols
        advance();
        switch (c) {
            case '(': tokens.push_back(Token{TokenKind::LParen, "(", start_line, start_col}); break;
            case ')': tokens.push_back(Token{TokenKind::RParen, ")", start_line, start_col}); break;
            case '{': tokens.push_back(Token{TokenKind::LBrace, "{", start_line, start_col}); break;
            case '}': tokens.push_back(Token{TokenKind::RBrace, "}", start_line, start_col}); break;
            case '[': tokens.push_back(Token{TokenKind::LBracket, "[", start_line, start_col}); break;
            case ']': tokens.push_back(Token{TokenKind::RBracket, "]", start_line, start_col}); break;
            case ':': tokens.push_back(Token{TokenKind::Colon, ":", start_line, start_col}); break;
            case ',': tokens.push_back(Token{TokenKind::Comma, ",", start_line, start_col}); break;
            case '.': tokens.push_back(Token{TokenKind::Dot, ".", start_line, start_col}); break;
            case '=': tokens.push_back(Token{TokenKind::Assign, "=", start_line, start_col}); break;
            case '+': tokens.push_back(Token{TokenKind::Plus, "+", start_line, start_col}); break;
            case '-': tokens.push_back(Token{TokenKind::Minus, "-", start_line, start_col}); break;
            case '*': tokens.push_back(Token{TokenKind::Star, "*", start_line, start_col}); break;
            case '/': tokens.push_back(Token{TokenKind::Slash, "/", start_line, start_col}); break;
            case '%': tokens.push_back(Token{TokenKind::Percent, "%", start_line, start_col}); break;
            case '&': tokens.push_back(Token{TokenKind::Amp, "&", start_line, start_col}); break;
            case '|': tokens.push_back(Token{TokenKind::Pipe, "|", start_line, start_col}); break;
            case '^': tokens.push_back(Token{TokenKind::Caret, "^", start_line, start_col}); break;
            case '~': tokens.push_back(Token{TokenKind::Tilde, "~", start_line, start_col}); break;
            case '!': tokens.push_back(Token{TokenKind::Bang, "!", start_line, start_col}); break;
            case '?': tokens.push_back(Token{TokenKind::Question, "?", start_line, start_col}); break;
            case '@': tokens.push_back(Token{TokenKind::At, "@", start_line, start_col}); break;
            case '<': tokens.push_back(Token{TokenKind::Lt, "<", start_line, start_col}); break;
            case '>': tokens.push_back(Token{TokenKind::Gt, ">", start_line, start_col}); break;
            case ';': tokens.push_back(Token{TokenKind::Semicolon, ";", start_line, start_col}); break;
            default:
                return std::unexpected(SourceError{std::string(file), static_cast<int>(start_line), static_cast<int>(start_col), std::format("unexpected character '{}'", c)});
        }
    }

    tokens.push_back(Token{TokenKind::Eof, "", line, col});
    return tokens;
}

#undef CFIRE_LEX_INLINE

} // namespace cfire::frontend
