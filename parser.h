/*
 * PARSER.H - Syntax Analysis and Abstract Syntax Tree (AST) Construction
 *
 * The parser consumes tokens from the lexer and builds an Abstract Syntax Tree,
 * which represents the hierarchical structure of the program. The AST captures
 * the meaning of the code while abstracting away syntactic details.
 *
 * Example: "var x = 5 + 3;" becomes:
 *   AST_VAR_DECL
 *     ├─ name: "x"
 *     └─ initializer: AST_BINARY (PLUS)
 *                       ├─ left: AST_NUMBER(5)
 *                       └─ right: AST_NUMBER(3)
 */

#ifndef PARSER_H
#define PARSER_H

#include "lexer.h"
#include <stdbool.h>

/**
 * ASTNodeType - All possible node types in the Abstract Syntax Tree
 *
 * Each node type represents a different syntactic construct in the language.
 * Expression nodes (NUMBER, VARIABLE, BINARY, UNARY) produce values.
 * Statement nodes (PRINT_STMT, WHILE_STMT, etc.) perform actions.
 */
typedef enum {
    // Expression nodes (produce values)
    AST_NUMBER,          // Integer literal: 42, 100
    AST_VARIABLE,        // Variable reference: x, sum
    AST_BINARY,          // Binary operation: a + b, x * y
    AST_UNARY,           // Unary operation: -x, !flag
    AST_ASSIGNMENT,      // Assignment: x = value
    AST_CALL,            // Function call: name(args)
    AST_ARRAY_LITERAL,   // Array literal: [1, 2, 3]
    AST_INDEX_ACCESS,    // Index access: arr[i]
    AST_INDEX_ASSIGN,    // Index assignment: arr[i] = value

    // Statement nodes (perform actions)
    AST_VAR_DECL,        // Variable declaration: var x = 10;
    AST_PRINT_STMT,      // Print statement: print x;
    AST_EXPR_STMT,       // Expression statement: x + 1; (value discarded)
    AST_WHILE_STMT,      // While loop: while (condition) body
    AST_IF_STMT,         // If statement: if (condition) then else
    AST_BREAK_STMT,      // Break statement: break;
    AST_CONTINUE_STMT,   // Continue statement: continue;
    AST_FUNC_DECL,       // Function declaration: function name(params) { body }
    AST_RETURN_STMT,     // Return statement: return value;

    // Structural nodes
    AST_BLOCK,           // Block: { stmt1; stmt2; ... }
    AST_PROGRAM          // Top-level program (list of statements)
} ASTNodeType;

// Forward declaration for recursive definition
typedef struct ASTNode ASTNode;

/**
 * ASTNode - A node in the Abstract Syntax Tree
 *
 * The AST is a tree structure where each node represents a syntactic construct.
 * Uses a tagged union to store different node types efficiently - only the
 * relevant fields for each type consume memory.
 *
 * Memory layout: Each node has a type tag, line number, then a union of
 * all possible node data. The 'type' field determines which union member is valid.
 */
struct ASTNode {
    ASTNodeType type;      // Discriminator: which union member is active
    int line;              // Source line number (for error reporting)

    union {
        // AST_NUMBER: Integer literal
        struct {
            int64_t value;         // The numeric value
        } number;

        // AST_VARIABLE: Variable reference
        struct {
            char* name;            // Variable name (heap-allocated string)
        } variable;

        // AST_BINARY: Binary operation (e.g., a + b, x * y)
        struct {
            TokType op;          // Operator (TOKEN_PLUS, TOKEN_STAR, etc.)
            ASTNode* left;         // Left operand
            ASTNode* right;        // Right operand
        } binary;

        // AST_UNARY: Unary operation (e.g., -x, !flag)
        struct {
            TokType op;          // Operator (TOKEN_MINUS, TOKEN_BANG)
            ASTNode* operand;      // The operand to apply operator to
        } unary;

        // AST_ASSIGNMENT: Variable assignment (e.g., x = value)
        struct {
            char* name;            // Variable name being assigned to
            ASTNode* value;        // Expression to assign
        } assignment;

        // AST_VAR_DECL: Variable declaration (e.g., var x = 10;)
        struct {
            char* name;            // Variable name
            ASTNode* initializer;  // Initial value (or NULL for uninitialized)
        } var_decl;

        // AST_PRINT_STMT: Print statement
        struct {
            ASTNode* expression;   // Expression to print
        } print_stmt;

        // AST_EXPR_STMT: Expression used as statement (value discarded)
        struct {
            ASTNode* expression;   // The expression
        } expr_stmt;

        // AST_WHILE_STMT: While loop
        struct {
            ASTNode* condition;    // Loop condition (checked before each iteration)
            ASTNode* body;         // Loop body (statement or block)
        } while_stmt;

        // AST_IF_STMT: Conditional statement
        struct {
            ASTNode* condition;    // Condition to test
            ASTNode* then_branch;  // Executed if condition is true
            ASTNode* else_branch;  // Executed if false (or NULL if no else)
        } if_stmt;

        // AST_FUNC_DECL: Function declaration
        struct {
            char* name;            // Function name
            char** params;         // Parameter names array
            int param_count;       // Number of parameters
            ASTNode* body;         // Function body (block)
        } func_decl;

        // AST_CALL: Function call expression
        struct {
            char* name;            // Function name
            ASTNode** arguments;   // Argument expressions
            int arg_count;         // Number of arguments
        } call;

        // AST_RETURN_STMT: Return statement
        struct {
            ASTNode* value;        // Return value (or NULL for void)
        } return_stmt;

        // AST_ARRAY_LITERAL: Array literal [elem1, elem2, ...]
        struct {
            ASTNode** elements;    // Array elements
            int count;             // Number of elements
        } array_literal;

        // AST_INDEX_ACCESS: Array index access arr[index]
        struct {
            ASTNode* array;        // Array expression
            ASTNode* index;        // Index expression
        } index_access;

        // AST_INDEX_ASSIGN: Array index assignment arr[index] = value
        struct {
            ASTNode* array;        // Array expression
            ASTNode* index;        // Index expression
            ASTNode* value;        // Value to assign
        } index_assign;

        // AST_BLOCK: Sequence of statements in braces { ... }
        struct {
            ASTNode** statements;  // Dynamic array of statement pointers
            int count;             // Number of statements
            int capacity;          // Allocated capacity (for growth)
        } block;

        // AST_PROGRAM: Top-level program (root of AST)
        struct {
            ASTNode** statements;  // Dynamic array of top-level statements
            int count;             // Number of statements
            int capacity;          // Allocated capacity
        } program;
    };
};

/**
 * Parser - Stateful parser that builds an AST from tokens
 *
 * Uses recursive descent parsing with operator precedence. The parser
 * maintains two tokens: 'current' (lookahead) and 'previous' (just consumed).
 * This allows single-token lookahead for parsing decisions.
 *
 * Error handling uses "panic mode recovery": when an error is detected,
 * the parser synchronizes to the next statement boundary to continue
 * checking for more errors (rather than aborting on first error).
 */
typedef struct {
    Lexer* lexer;          // Token source
    Token current;         // Current token (lookahead)
    Token previous;        // Previously consumed token
    bool had_error;        // True if any parse error occurred
    bool panic_mode;       // True during error recovery (suppresses cascading errors)
} Parser;

/**
 * Initialize the parser with a lexer
 * @param parser - Parser to initialize
 * @param lexer - Lexer to consume tokens from (must be initialized)
 */
void parser_init(Parser* parser, Lexer* lexer);

/**
 * Parse the entire program and return the AST root
 * @param parser - Parser state
 * @return Root AST node (AST_PROGRAM type), or NULL on error
 *
 * Note: Caller is responsible for freeing the AST with free_ast()
 */
ASTNode* parse(Parser* parser);

/**
 * Print an AST in human-readable tree format (for debugging)
 * @param node - Root node to print
 * @param depth - Current indentation depth (start with 0)
 */
void print_ast(ASTNode* node, int depth);

/**
 * Recursively free an AST and all its children
 * @param node - Root node to free (can be NULL)
 */
void free_ast(ASTNode* node);

#endif
