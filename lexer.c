/*
 * LEXER.C - Lexical Analysis Implementation
 * Transforms raw source code into a stream of tokens
 */

#include "lexer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* === Lexer State Management === */

void lexer_init(Lexer* lexer, const char* source) {
    lexer->start = source;
    lexer->current = source;
    lexer->line = 1;
}

/* === Character Navigation Helpers === */

// Returns true if at end of source
static bool is_at_end(Lexer* lexer) {
    return *lexer->current == '\0';
}

// Consume and return the current character
static char advance(Lexer* lexer) {
    lexer->current++;
    return lexer->current[-1];  // Character just consumed
}

// Look at current character without consuming it
static char peek(Lexer* lexer) {
    return *lexer->current;
}

// Look ahead one character (for two-char operators like ==, !=)
static char peek_next(Lexer* lexer) {
    if (is_at_end(lexer)) return '\0';
    return lexer->current[1];
}

// Conditionally consume character if it matches
static bool match(Lexer* lexer, char expected) {
    if (is_at_end(lexer)) return false;
    if (*lexer->current != expected) return false;
    lexer->current++;
    return true;
}

/* === Token Construction === */

// Create a token from current lexer state (zero-copy: points into source)
static Token make_token(Lexer* lexer, TokType type) {
    Token token;
    token.type = type;
    token.start = lexer->start;
    token.length = (int)(lexer->current - lexer->start);
    token.line = lexer->line;
    token.int_value = 0;
    return token;
}

// Create an error token with a message
static Token error_token(Lexer* lexer, const char* message) {
    Token token;
    token.type = TOKEN_ERROR;
    token.start = message;  // Points to static error string, not source
    token.length = (int)strlen(message);
    token.line = lexer->line;
    token.int_value = 0;
    return token;
}

/* === Whitespace and Comment Handling === */

// Skip whitespace and comments (// style)
static void skip_whitespace(Lexer* lexer) {
    for (;;) {
        char c = peek(lexer);
        switch (c) {
            case ' ':
            case '\r':
            case '\t':
                advance(lexer);
                break;
            case '\n':
                lexer->line++;  // Track line numbers for error reporting
                advance(lexer);
                break;
            case '/':
                // Check for single-line comment: //
                if (peek_next(lexer) == '/') {
                    // Consume until newline
                    while (peek(lexer) != '\n' && !is_at_end(lexer)) {
                        advance(lexer);
                    }
                } else {
                    return;  // Not a comment, it's division operator
                }
                break;
            default:
                return;  // Non-whitespace found
        }
    }
}

/* === Number Scanning === */

// Scan an integer literal (only integers supported, not floats)
static Token scan_number(Lexer* lexer) {
    // Consume all digits
    while (isdigit(peek(lexer))) {
        advance(lexer);
    }

    // Create token and parse the numeric value
    Token token = make_token(lexer, TOKEN_NUMBER);
    char* num_str = malloc(token.length + 1);
    memcpy(num_str, token.start, token.length);
    num_str[token.length] = '\0';
    token.int_value = atoll(num_str);  // Parse as 64-bit integer
    free(num_str);

    return token;
}

/* === Identifier and Keyword Scanning === */

// Helper to check if remaining characters match a keyword
static TokType check_keyword(const char* start, int length,
                               const char* rest, TokType type) {
    if (strncmp(start, rest, length) == 0) {
        return type;
    }
    return TOKEN_IDENTIFIER;
}

// Determine if identifier is a keyword (uses trie-like approach for efficiency)
static TokType identifier_type(Lexer* lexer) {
    // Check first character to narrow down possibilities
    switch (lexer->start[0]) {
        case 'b':  // "break"
            if (lexer->current - lexer->start > 1) {
                return check_keyword(lexer->start + 1,
                    lexer->current - lexer->start - 1, "reak", TOKEN_BREAK);
            }
            break;
        case 'c':  // "continue"
            if (lexer->current - lexer->start > 1) {
                return check_keyword(lexer->start + 1,
                    lexer->current - lexer->start - 1, "ontinue", TOKEN_CONTINUE);
            }
            break;
        case 'e':  // "else"
            if (lexer->current - lexer->start > 1) {
                return check_keyword(lexer->start + 1,
                    lexer->current - lexer->start - 1, "lse", TOKEN_ELSE);
            }
            break;
        case 'f':  // "for", "function"
            if (lexer->current - lexer->start > 1) {
                switch (lexer->start[1]) {
                    case 'o':
                        return check_keyword(lexer->start + 2,
                            lexer->current - lexer->start - 2, "r", TOKEN_FOR);
                    case 'u':
                        return check_keyword(lexer->start + 2,
                            lexer->current - lexer->start - 2, "nction", TOKEN_FUNCTION);
                }
            }
            break;
        case 'i':  // "if"
            if (lexer->current - lexer->start > 1) {
                return check_keyword(lexer->start + 1,
                    lexer->current - lexer->start - 1, "f", TOKEN_IF);
            }
            break;
        case 'p':  // "print"
            if (lexer->current - lexer->start > 1) {
                return check_keyword(lexer->start + 1,
                    lexer->current - lexer->start - 1, "rint", TOKEN_PRINT);
            }
            break;
        case 'r':  // "return"
            if (lexer->current - lexer->start > 1) {
                return check_keyword(lexer->start + 1,
                    lexer->current - lexer->start - 1, "eturn", TOKEN_RETURN);
            }
            break;
        case 'v':  // "var"
            if (lexer->current - lexer->start > 1) {
                return check_keyword(lexer->start + 1,
                    lexer->current - lexer->start - 1, "ar", TOKEN_VAR);
            }
            break;
        case 'w':  // "while"
            if (lexer->current - lexer->start > 1) {
                return check_keyword(lexer->start + 1,
                    lexer->current - lexer->start - 1, "hile", TOKEN_WHILE);
            }
            break;
    }

    return TOKEN_IDENTIFIER;  // Not a keyword
}

// Scan an identifier or keyword
static Token scan_identifier(Lexer* lexer) {
    // Consume alphanumeric characters and underscores
    while (isalnum(peek(lexer)) || peek(lexer) == '_') {
        advance(lexer);
    }

    return make_token(lexer, identifier_type(lexer));
}

/* === Main Scanning Function === */

// Scan and return the next token from the source
Token scan_token(Lexer* lexer) {
    skip_whitespace(lexer);

    lexer->start = lexer->current;  // Mark beginning of this token

    if (is_at_end(lexer)) {
        return make_token(lexer, TOKEN_EOF);
    }

    char c = advance(lexer);

    // Numbers: 0-9
    if (isdigit(c)) {
        return scan_number(lexer);
    }

    // Identifiers and keywords: a-z, A-Z, _
    if (isalpha(c) || c == '_') {
        return scan_identifier(lexer);
    }

    // Single-character tokens and two-character operators
    switch (c) {
        // Delimiters
        case '(': return make_token(lexer, TOKEN_LPAREN);
        case ')': return make_token(lexer, TOKEN_RPAREN);
        case '{': return make_token(lexer, TOKEN_LBRACE);
        case '}': return make_token(lexer, TOKEN_RBRACE);
        case '[': return make_token(lexer, TOKEN_LBRACKET);
        case ']': return make_token(lexer, TOKEN_RBRACKET);
        case ';': return make_token(lexer, TOKEN_SEMICOLON);
        case ',': return make_token(lexer, TOKEN_COMMA);

        // Arithmetic operators (with two-character variants)
        case '+':
            if (match(lexer, '+')) return make_token(lexer, TOKEN_PLUS_PLUS);
            if (match(lexer, '=')) return make_token(lexer, TOKEN_PLUS_EQUAL);
            return make_token(lexer, TOKEN_PLUS);
        case '-':
            if (match(lexer, '-')) return make_token(lexer, TOKEN_MINUS_MINUS);
            if (match(lexer, '=')) return make_token(lexer, TOKEN_MINUS_EQUAL);
            return make_token(lexer, TOKEN_MINUS);
        case '*':
            if (match(lexer, '=')) return make_token(lexer, TOKEN_STAR_EQUAL);
            return make_token(lexer, TOKEN_STAR);
        case '/':
            if (match(lexer, '=')) return make_token(lexer, TOKEN_SLASH_EQUAL);
            return make_token(lexer, TOKEN_SLASH);
        case '%': return make_token(lexer, TOKEN_PERCENT);

        // Two-character operators (use match for lookahead)
        case '!':
            return make_token(lexer,
                match(lexer, '=') ? TOKEN_BANG_EQUAL : TOKEN_BANG);
        case '=':
            return make_token(lexer,
                match(lexer, '=') ? TOKEN_EQUAL_EQUAL : TOKEN_EQUAL);
        case '<':
            return make_token(lexer,
                match(lexer, '=') ? TOKEN_LESS_EQUAL : TOKEN_LESS);
        case '>':
            return make_token(lexer,
                match(lexer, '=') ? TOKEN_GREATER_EQUAL : TOKEN_GREATER);

        // Logical operators
        case '&':
            if (match(lexer, '&')) return make_token(lexer, TOKEN_AND);
            return error_token(lexer, "Expected '&&'");
        case '|':
            if (match(lexer, '|')) return make_token(lexer, TOKEN_OR);
            return error_token(lexer, "Expected '||'");
    }

    return error_token(lexer, "Unexpected character.");
}

/* === Debugging Utilities === */

// Convert token type to string (for debugging and error messages)
const char* token_type_to_string(TokType type) {
    switch (type) {
        case TOKEN_NUMBER: return "NUMBER";
        case TOKEN_IDENTIFIER: return "IDENTIFIER";
        case TOKEN_VAR: return "VAR";
        case TOKEN_PRINT: return "PRINT";
        case TOKEN_IF: return "IF";
        case TOKEN_ELSE: return "ELSE";
        case TOKEN_WHILE: return "WHILE";
        case TOKEN_FOR: return "FOR";
        case TOKEN_BREAK: return "BREAK";
        case TOKEN_CONTINUE: return "CONTINUE";
        case TOKEN_FUNCTION: return "FUNCTION";
        case TOKEN_RETURN: return "RETURN";
        case TOKEN_PLUS: return "PLUS";
        case TOKEN_MINUS: return "MINUS";
        case TOKEN_STAR: return "STAR";
        case TOKEN_SLASH: return "SLASH";
        case TOKEN_PERCENT: return "PERCENT";
        case TOKEN_PLUS_PLUS: return "PLUS_PLUS";
        case TOKEN_MINUS_MINUS: return "MINUS_MINUS";
        case TOKEN_PLUS_EQUAL: return "PLUS_EQUAL";
        case TOKEN_MINUS_EQUAL: return "MINUS_EQUAL";
        case TOKEN_STAR_EQUAL: return "STAR_EQUAL";
        case TOKEN_SLASH_EQUAL: return "SLASH_EQUAL";
        case TOKEN_EQUAL: return "EQUAL";
        case TOKEN_EQUAL_EQUAL: return "EQUAL_EQUAL";
        case TOKEN_BANG: return "BANG";
        case TOKEN_BANG_EQUAL: return "BANG_EQUAL";
        case TOKEN_LESS: return "LESS";
        case TOKEN_LESS_EQUAL: return "LESS_EQUAL";
        case TOKEN_GREATER: return "GREATER";
        case TOKEN_GREATER_EQUAL: return "GREATER_EQUAL";
        case TOKEN_AND: return "AND";
        case TOKEN_OR: return "OR";
        case TOKEN_LPAREN: return "LPAREN";
        case TOKEN_RPAREN: return "RPAREN";
        case TOKEN_LBRACE: return "LBRACE";
        case TOKEN_RBRACE: return "RBRACE";
        case TOKEN_LBRACKET: return "LBRACKET";
        case TOKEN_RBRACKET: return "RBRACKET";
        case TOKEN_SEMICOLON: return "SEMICOLON";
        case TOKEN_COMMA: return "COMMA";
        case TOKEN_EOF: return "EOF";
        case TOKEN_ERROR: return "ERROR";
        default: return "UNKNOWN";
    }
}

// Print token in human-readable format (for debugging)
void print_token(Token token) {
    printf("[Line %d] %-15s '%.*s'",
        token.line,
        token_type_to_string(token.type),
        token.length,
        token.start);

    if (token.type == TOKEN_NUMBER) {
        printf(" (value: %lld)", (long long)token.int_value);
    }
    printf("\n");
}
