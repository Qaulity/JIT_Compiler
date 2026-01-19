/*
 * LEXER.H - Lexical Analysis (Tokenization)
 *
 * The lexer is the first stage of compilation. It breaks raw source code
 * into tokens (meaningful sequences of characters) for the parser to consume.
 *
 * Example: "var x = 5 + 3;" becomes:
 *   TOKEN_VAR, TOKEN_IDENTIFIER("x"), TOKEN_EQUAL, TOKEN_NUMBER(5),
 *   TOKEN_PLUS, TOKEN_NUMBER(3), TOKEN_SEMICOLON
 */

#ifndef LEXER_H
#define LEXER_H

#include <stdint.h>
#include <stdbool.h>

/**
 * TokType - All possible token types in the language
 *
 * Tokens represent the atomic units of the source language. The lexer
 * scans through the source text and classifies each meaningful sequence
 * into one of these types.
 */
typedef enum {
    // Literals
    TOKEN_NUMBER,         // Integer literals: 42, 100, -5
    TOKEN_IDENTIFIER,     // Variable names: x, sum, myVar

    // Keywords (reserved words that have special meaning)
    TOKEN_VAR,           // Variable declaration
    TOKEN_PRINT,         // Output statement
    TOKEN_IF,            // Conditional statement
    TOKEN_ELSE,          // Alternative branch
    TOKEN_WHILE,         // Loop statement
    TOKEN_FOR,           // For loop statement
    TOKEN_BREAK,         // Break out of loop
    TOKEN_CONTINUE,      // Continue to next iteration
    TOKEN_RETURN,        // Return from function (reserved for future use)
    TOKEN_FUNCTION,      // Function declaration (reserved for future use)

    // Operators
    TOKEN_PLUS,          // +  (addition)
    TOKEN_MINUS,         // -  (subtraction)
    TOKEN_STAR,          // *  (multiplication)
    TOKEN_SLASH,         // /  (division)
    TOKEN_PERCENT,       // %  (modulo)

    // Increment/decrement and compound assignment
    TOKEN_PLUS_PLUS,     // ++ (increment)
    TOKEN_MINUS_MINUS,   // -- (decrement)
    TOKEN_PLUS_EQUAL,    // += (add and assign)
    TOKEN_MINUS_EQUAL,   // -= (subtract and assign)
    TOKEN_STAR_EQUAL,    // *= (multiply and assign)
    TOKEN_SLASH_EQUAL,   // /= (divide and assign)

    // Comparison operators
    TOKEN_EQUAL,         // =  (assignment)
    TOKEN_EQUAL_EQUAL,   // == (equality test)
    TOKEN_BANG,          // !  (logical NOT)
    TOKEN_BANG_EQUAL,    // != (inequality test)
    TOKEN_LESS,          // <  (less than)
    TOKEN_LESS_EQUAL,    // <= (less than or equal)
    TOKEN_GREATER,       // >  (greater than)
    TOKEN_GREATER_EQUAL, // >= (greater than or equal)

    // Logical operators
    TOKEN_AND,           // && (logical AND)
    TOKEN_OR,            // || (logical OR)

    // Delimiters
    TOKEN_LPAREN,        // (  (left parenthesis)
    TOKEN_RPAREN,        // )  (right parenthesis)
    TOKEN_LBRACE,        // {  (left brace - block start)
    TOKEN_RBRACE,        // }  (right brace - block end)
    TOKEN_LBRACKET,      // [  (left bracket - array)
    TOKEN_RBRACKET,      // ]  (right bracket - array)
    TOKEN_SEMICOLON,     // ;  (statement terminator)
    TOKEN_COMMA,         // ,  (separator, for future function args)

    // Special tokens
    TOKEN_EOF,           // End of file marker
    TOKEN_ERROR          // Lexical error (invalid character)
} TokType;

/**
 * Token - A single lexical unit from the source code
 *
 * Represents one meaningful piece of the source after lexical analysis.
 * The token points back to its location in the original source string
 * (zero-copy approach) rather than duplicating strings.
 */
typedef struct {
    TokType type;        // What kind of token this is
    const char* start;     // Pointer to first character in source string
    int length;            // Number of characters this token spans
    int line;              // Source line number (for error reporting)
    int64_t int_value;     // Parsed numeric value (only valid for TOKEN_NUMBER)
} Token;

/**
 * Lexer - Stateful scanner for tokenizing source code
 *
 * The lexer maintains a position in the source string and produces tokens
 * on demand. It's designed as a single-pass scanner that doesn't backtrack.
 *
 * Usage:
 *   Lexer lexer;
 *   lexer_init(&lexer, source_code);
 *   while (token.type != TOKEN_EOF) {
 *       Token token = scan_token(&lexer);
 *       // process token...
 *   }
 */
typedef struct {
    const char* start;     // Start of current token being scanned
    const char* current;   // Current character position in source
    int line;              // Current line number (starts at 1)
} Lexer;

/**
 * Initialize a lexer with source code
 * @param lexer - Lexer to initialize
 * @param source - Null-terminated source code string (must remain valid during lexing)
 */
void lexer_init(Lexer* lexer, const char* source);

/**
 * Scan and return the next token from the source
 * @param lexer - Lexer state
 * @return Next token (or TOKEN_EOF when source is exhausted)
 */
Token scan_token(Lexer* lexer);

/**
 * Convert a token type to a human-readable string
 * @param type - Token type to convert
 * @return String representation (e.g., "NUMBER", "PLUS", "WHILE")
 */
const char* token_type_to_string(TokType type);

/**
 * Print a token in human-readable format (for debugging)
 * @param token - Token to print
 */
void print_token(Token token);

#endif
