/*
 * PARSER.C - Recursive Descent Parser Implementation
 *
 * Transforms a token stream into an Abstract Syntax Tree using recursive descent
 * parsing with operator precedence. Each grammar rule becomes a function.
 *
 * Grammar hierarchy (lowest to highest precedence):
 *   program → statement* EOF
 *   statement → varDecl | printStmt | exprStmt | whileStmt | ifStmt | block
 *   expression → assignment → equality → comparison → term → factor → unary → primary
 */

#include "parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* === AST Node Constructors === */
// These allocate and initialize AST nodes for different syntactic constructs
static ASTNode* make_number_node(int64_t value, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_NUMBER;
    node->line = line;
    node->number.value = value;
    return node;
}

static ASTNode* make_variable_node(const char* name, int length, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_VARIABLE;
    node->line = line;
    node->variable.name = malloc(length + 1);
    memcpy(node->variable.name, name, length);
    node->variable.name[length] = '\0';
    return node;
}

static ASTNode* make_binary_node(TokType op, ASTNode* left, ASTNode* right, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_BINARY;
    node->line = line;
    node->binary.op = op;
    node->binary.left = left;
    node->binary.right = right;
    return node;
}

static ASTNode* make_unary_node(TokType op, ASTNode* operand, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_UNARY;
    node->line = line;
    node->unary.op = op;
    node->unary.operand = operand;
    return node;
}

static ASTNode* make_assignment_node(const char* name, int length, ASTNode* value, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_ASSIGNMENT;
    node->line = line;
    node->assignment.name = malloc(length + 1);
    memcpy(node->assignment.name, name, length);
    node->assignment.name[length] = '\0';
    node->assignment.value = value;
    return node;
}

static ASTNode* make_var_decl_node(const char* name, int length, ASTNode* initializer, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_VAR_DECL;
    node->line = line;
    node->var_decl.name = malloc(length + 1);
    memcpy(node->var_decl.name, name, length);
    node->var_decl.name[length] = '\0';
    node->var_decl.initializer = initializer;
    return node;
}

static ASTNode* make_print_stmt_node(ASTNode* expression, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_PRINT_STMT;
    node->line = line;
    node->print_stmt.expression = expression;
    return node;
}

static ASTNode* make_expr_stmt_node(ASTNode* expression, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_EXPR_STMT;
    node->line = line;
    node->expr_stmt.expression = expression;
    return node;
}

static ASTNode* make_while_stmt_node(ASTNode* condition, ASTNode* body, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_WHILE_STMT;
    node->line = line;
    node->while_stmt.condition = condition;
    node->while_stmt.body = body;
    return node;
}

static ASTNode* make_if_stmt_node(ASTNode* condition, ASTNode* then_branch,
                           ASTNode* else_branch, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_IF_STMT;
    node->line = line;
    node->if_stmt.condition = condition;
    node->if_stmt.then_branch = then_branch;
    node->if_stmt.else_branch = else_branch;
    return node;
}

static ASTNode* make_block_node(int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_BLOCK;
    node->line = line;
    node->block.statements = NULL;
    node->block.count = 0;
    node->block.capacity = 0;
    return node;
}

static ASTNode* make_break_stmt_node(int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_BREAK_STMT;
    node->line = line;
    return node;
}

static ASTNode* make_continue_stmt_node(int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_CONTINUE_STMT;
    node->line = line;
    return node;
}

static ASTNode* make_func_decl_node(const char* name, int name_len,
                                     char** params, int param_count,
                                     ASTNode* body, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_FUNC_DECL;
    node->line = line;
    node->func_decl.name = malloc(name_len + 1);
    memcpy(node->func_decl.name, name, name_len);
    node->func_decl.name[name_len] = '\0';
    node->func_decl.params = params;
    node->func_decl.param_count = param_count;
    node->func_decl.body = body;
    return node;
}

static ASTNode* make_call_node(const char* name, int name_len,
                                ASTNode** arguments, int arg_count, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_CALL;
    node->line = line;
    node->call.name = malloc(name_len + 1);
    memcpy(node->call.name, name, name_len);
    node->call.name[name_len] = '\0';
    node->call.arguments = arguments;
    node->call.arg_count = arg_count;
    return node;
}

static ASTNode* make_return_stmt_node(ASTNode* value, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_RETURN_STMT;
    node->line = line;
    node->return_stmt.value = value;
    return node;
}

static ASTNode* make_array_literal_node(ASTNode** elements, int count, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_ARRAY_LITERAL;
    node->line = line;
    node->array_literal.elements = elements;
    node->array_literal.count = count;
    return node;
}

static ASTNode* make_index_access_node(ASTNode* array, ASTNode* index, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_INDEX_ACCESS;
    node->line = line;
    node->index_access.array = array;
    node->index_access.index = index;
    return node;
}

static ASTNode* make_index_assign_node(ASTNode* array, ASTNode* index, ASTNode* value, int line) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_INDEX_ASSIGN;
    node->line = line;
    node->index_assign.array = array;
    node->index_assign.index = index;
    node->index_assign.value = value;
    return node;
}

static ASTNode* make_program_node(void) {
    ASTNode* node = malloc(sizeof(ASTNode));
    node->type = AST_PROGRAM;
    node->line = 0;
    node->program.statements = NULL;
    node->program.count = 0;
    node->program.capacity = 0;
    return node;
}

// Add a statement to a container node (BLOCK or PROGRAM)
static void add_statement(ASTNode* container, ASTNode* statement) {
    ASTNode*** statements;
    int* count;
    int* capacity;

    // Polymorphism via type checking (both BLOCK and PROGRAM hold statement lists)
    if (container->type == AST_BLOCK) {
        statements = &container->block.statements;
        count = &container->block.count;
        capacity = &container->block.capacity;
    } else {
        statements = &container->program.statements;
        count = &container->program.count;
        capacity = &container->program.capacity;
    }

    // Dynamic array growth (doubling strategy)
    if (*count >= *capacity) {
        *capacity = (*capacity == 0) ? 8 : (*capacity * 2);
        *statements = realloc(*statements, sizeof(ASTNode*) * (*capacity));
    }

    (*statements)[(*count)++] = statement;
}

/* === Parser State Management === */
void parser_init(Parser* parser, Lexer* lexer) {
    parser->lexer = lexer;
    parser->had_error = false;
    parser->panic_mode = false;
}

// Report a parse error at the given token
static void error_at(Parser* parser, Token* token, const char* message) {
    if (parser->panic_mode) return;  // Suppress cascading errors
    parser->panic_mode = true;

    fprintf(stderr, "\n");
    fprintf(stderr, "+-- ERROR ");
    for (int i = 0; i < 50; i++) fprintf(stderr, "-");
    fprintf(stderr, "\n");
    fprintf(stderr, "| Line %d: %s\n", token->line, message);

    if (token->type == TOKEN_EOF) {
        fprintf(stderr, "| At: end of file\n");
    } else if (token->type == TOKEN_ERROR) {
        fprintf(stderr, "| At: <lexer error>\n");
    } else {
        fprintf(stderr, "| At: '%.*s'\n", token->length, token->start);
    }

    fprintf(stderr, "+");
    for (int i = 0; i < 60; i++) fprintf(stderr, "-");
    fprintf(stderr, "\n\n");

    parser->had_error = true;
}

// Error at the previously consumed token
static void error(Parser* parser, const char* message) {
    error_at(parser, &parser->previous, message);
}

// Error at the current token (lookahead)
static void error_at_current(Parser* parser, const char* message) {
    error_at(parser, &parser->current, message);
}

// Advance to the next token, skipping any error tokens
static void advance(Parser* parser) {
    parser->previous = parser->current;

    // Skip error tokens and report them
    for (;;) {
        parser->current = scan_token(parser->lexer);
        if (parser->current.type != TOKEN_ERROR) break;

        error_at_current(parser, parser->current.start);
    }
}

// Consume a token of a specific type or report an error
static void consume(Parser* parser, TokType type, const char* message) {
    if (parser->current.type == type) {
        advance(parser);
        return;
    }

    error_at_current(parser, message);
}

// Check if current token matches type (without consuming)
static bool check(Parser* parser, TokType type) {
    return parser->current.type == type;
}

// Conditionally consume token if it matches
static bool match(Parser* parser, TokType type) {
    if (!check(parser, type)) return false;
    advance(parser);
    return true;
}

/* === Recursive Descent Parsing Functions === */
// Each function corresponds to a grammar rule

// Forward declarations for mutual recursion
static ASTNode* parse_expression(Parser* parser);
static ASTNode* parse_statement(Parser* parser);

static ASTNode* parse_primary(Parser* parser) {
    if (match(parser, TOKEN_NUMBER)) {
        return make_number_node(parser->previous.int_value, parser->previous.line);
    }

    if (match(parser, TOKEN_IDENTIFIER)) {
        Token name = parser->previous;

        // Check for function call: identifier followed by '('
        if (match(parser, TOKEN_LPAREN)) {
            // Parse arguments
            ASTNode** arguments = NULL;
            int arg_count = 0;
            int arg_capacity = 0;

            if (!check(parser, TOKEN_RPAREN)) {
                do {
                    if (arg_count >= arg_capacity) {
                        arg_capacity = (arg_capacity == 0) ? 4 : arg_capacity * 2;
                        arguments = realloc(arguments, sizeof(ASTNode*) * arg_capacity);
                    }
                    arguments[arg_count++] = parse_expression(parser);
                } while (match(parser, TOKEN_COMMA));
            }

            consume(parser, TOKEN_RPAREN, "Expected ')' after arguments.");
            return make_call_node(name.start, name.length, arguments, arg_count, name.line);
        }

        // Check for array index access: identifier followed by '['
        if (match(parser, TOKEN_LBRACKET)) {
            ASTNode* array = make_variable_node(name.start, name.length, name.line);
            ASTNode* index = parse_expression(parser);
            consume(parser, TOKEN_RBRACKET, "Expected ']' after index.");
            return make_index_access_node(array, index, name.line);
        }

        // Check for postfix ++/-- operators
        if (match(parser, TOKEN_PLUS_PLUS) || match(parser, TOKEN_MINUS_MINUS)) {
            Token op = parser->previous;
            TokType arith_op = (op.type == TOKEN_PLUS_PLUS) ? TOKEN_PLUS : TOKEN_MINUS;

            // Create: var_ref + 1 (or - 1)
            ASTNode* var_ref = make_variable_node(name.start, name.length, name.line);
            ASTNode* one = make_number_node(1, op.line);
            ASTNode* increment = make_binary_node(arith_op, var_ref, one, op.line);

            // Return assignment: name = name +/- 1
            // Note: For simplicity, postfix has same semantics as prefix (returns new value)
            return make_assignment_node(name.start, name.length, increment, op.line);
        }

        return make_variable_node(name.start, name.length, name.line);
    }

    // Array literal: [expr, expr, ...]
    if (match(parser, TOKEN_LBRACKET)) {
        int line = parser->previous.line;
        ASTNode** elements = NULL;
        int count = 0;
        int capacity = 0;

        if (!check(parser, TOKEN_RBRACKET)) {
            do {
                if (count >= capacity) {
                    capacity = (capacity == 0) ? 4 : capacity * 2;
                    elements = realloc(elements, sizeof(ASTNode*) * capacity);
                }
                elements[count++] = parse_expression(parser);
            } while (match(parser, TOKEN_COMMA));
        }

        consume(parser, TOKEN_RBRACKET, "Expected ']' after array elements.");
        return make_array_literal_node(elements, count, line);
    }

    if (match(parser, TOKEN_LPAREN)) {
        ASTNode* expr = parse_expression(parser);
        consume(parser, TOKEN_RPAREN, "Expected ')' after expression.");
        return expr;
    }

    error(parser, "Expected expression.");
    return NULL;
}

static ASTNode* parse_unary(Parser* parser) {
    // Prefix ++/-- operators: desugar ++i to i = i + 1
    if (match(parser, TOKEN_PLUS_PLUS) || match(parser, TOKEN_MINUS_MINUS)) {
        Token op = parser->previous;
        TokType arith_op = (op.type == TOKEN_PLUS_PLUS) ? TOKEN_PLUS : TOKEN_MINUS;

        // Expect an identifier following ++/--
        consume(parser, TOKEN_IDENTIFIER, "Expected variable name after ++/--.");
        Token name = parser->previous;

        // Create: var_ref + 1 (or - 1)
        ASTNode* var_ref = make_variable_node(name.start, name.length, name.line);
        ASTNode* one = make_number_node(1, op.line);
        ASTNode* increment = make_binary_node(arith_op, var_ref, one, op.line);

        // Return assignment: name = name +/- 1
        return make_assignment_node(name.start, name.length, increment, op.line);
    }

    if (match(parser, TOKEN_MINUS) || match(parser, TOKEN_BANG)) {
        Token op = parser->previous;
        ASTNode* operand = parse_unary(parser);
        return make_unary_node(op.type, operand, op.line);
    }

    return parse_primary(parser);
}

static ASTNode* parse_factor(Parser* parser) {
    ASTNode* expr = parse_unary(parser);

    while (match(parser, TOKEN_STAR) ||
           match(parser, TOKEN_SLASH) ||
           match(parser, TOKEN_PERCENT)) {
        Token op = parser->previous;
        ASTNode* right = parse_unary(parser);
        expr = make_binary_node(op.type, expr, right, op.line);
    }

    return expr;
}

static ASTNode* parse_term(Parser* parser) {
    ASTNode* expr = parse_factor(parser);

    while (match(parser, TOKEN_PLUS) || match(parser, TOKEN_MINUS)) {
        Token op = parser->previous;
        ASTNode* right = parse_factor(parser);
        expr = make_binary_node(op.type, expr, right, op.line);
    }

    return expr;
}

static ASTNode* parse_comparison(Parser* parser) {
    ASTNode* expr = parse_term(parser);

    while (match(parser, TOKEN_GREATER) ||
           match(parser, TOKEN_GREATER_EQUAL) ||
           match(parser, TOKEN_LESS) ||
           match(parser, TOKEN_LESS_EQUAL)) {
        Token op = parser->previous;
        ASTNode* right = parse_term(parser);
        expr = make_binary_node(op.type, expr, right, op.line);
    }

    return expr;
}

static ASTNode* parse_equality(Parser* parser) {
    ASTNode* expr = parse_comparison(parser);

    while (match(parser, TOKEN_EQUAL_EQUAL) || match(parser, TOKEN_BANG_EQUAL)) {
        Token op = parser->previous;
        ASTNode* right = parse_comparison(parser);
        expr = make_binary_node(op.type, expr, right, op.line);
    }

    return expr;
}

// Logical AND: lower precedence than equality, higher than OR
static ASTNode* parse_and(Parser* parser) {
    ASTNode* expr = parse_equality(parser);

    while (match(parser, TOKEN_AND)) {
        int line = parser->previous.line;
        ASTNode* right = parse_equality(parser);
        expr = make_binary_node(TOKEN_AND, expr, right, line);
    }

    return expr;
}

// Logical OR: lowest precedence among expressions
static ASTNode* parse_or(Parser* parser) {
    ASTNode* expr = parse_and(parser);

    while (match(parser, TOKEN_OR)) {
        int line = parser->previous.line;
        ASTNode* right = parse_and(parser);
        expr = make_binary_node(TOKEN_OR, expr, right, line);
    }

    return expr;
}

static ASTNode* parse_assignment(Parser* parser) {
    ASTNode* expr = parse_or(parser);  // Changed from parse_equality

    if (match(parser, TOKEN_EQUAL)) {
        ASTNode* value = parse_assignment(parser);

        if (expr->type == AST_VARIABLE) {
            char* name = expr->variable.name;
            int line = expr->line;

            ASTNode* assignment = make_assignment_node(name, strlen(name),
                                                       value, line);
            free(expr);
            return assignment;
        }

        // Array index assignment: arr[i] = value
        if (expr->type == AST_INDEX_ACCESS) {
            int line = expr->line;
            ASTNode* index_assign = make_index_assign_node(
                expr->index_access.array,
                expr->index_access.index,
                value, line);
            free(expr);  // Free the index_access node (but not its children!)
            return index_assign;
        }

        error(parser, "Invalid assignment target.");
    }

    // Compound assignment: +=, -=, *=, /=
    // Desugar x += 5 to x = x + 5
    if (match(parser, TOKEN_PLUS_EQUAL) || match(parser, TOKEN_MINUS_EQUAL) ||
        match(parser, TOKEN_STAR_EQUAL) || match(parser, TOKEN_SLASH_EQUAL)) {

        Token compound_op = parser->previous;
        TokType arith_op;

        switch (compound_op.type) {
            case TOKEN_PLUS_EQUAL:  arith_op = TOKEN_PLUS;  break;
            case TOKEN_MINUS_EQUAL: arith_op = TOKEN_MINUS; break;
            case TOKEN_STAR_EQUAL:  arith_op = TOKEN_STAR;  break;
            case TOKEN_SLASH_EQUAL: arith_op = TOKEN_SLASH; break;
            default: arith_op = TOKEN_PLUS; break;  // Should never happen
        }

        ASTNode* right_value = parse_assignment(parser);

        if (expr->type == AST_VARIABLE) {
            char* name = expr->variable.name;
            int line = expr->line;

            // Create a new variable reference for the right side of binary op
            ASTNode* var_ref = make_variable_node(name, strlen(name), line);
            // Create: var_ref <op> right_value
            ASTNode* binary = make_binary_node(arith_op, var_ref, right_value, line);
            // Create assignment: name = binary
            ASTNode* assignment = make_assignment_node(name, strlen(name), binary, line);

            free(expr);
            return assignment;
        }

        error(parser, "Invalid compound assignment target.");
    }

    return expr;
}

static ASTNode* parse_expression(Parser* parser) {
    return parse_assignment(parser);
}

static ASTNode* parse_block(Parser* parser) {
    ASTNode* block = make_block_node(parser->previous.line);

    while (!check(parser, TOKEN_RBRACE) && !check(parser, TOKEN_EOF)) {
        ASTNode* stmt = parse_statement(parser);
        if (stmt) add_statement(block, stmt);
    }

    consume(parser, TOKEN_RBRACE, "Expected '}' after block.");
    return block;
}

static ASTNode* parse_var_declaration(Parser* parser) {
    consume(parser, TOKEN_IDENTIFIER, "Expected variable name.");
    Token name = parser->previous;

    ASTNode* initializer = NULL;
    if (match(parser, TOKEN_EQUAL)) {
        initializer = parse_expression(parser);
    }

    consume(parser, TOKEN_SEMICOLON, "Expected ';' after variable declaration.");
    return make_var_decl_node(name.start, name.length, initializer, name.line);
}

static ASTNode* parse_print_statement(Parser* parser) {
    int line = parser->previous.line;
    ASTNode* expr = parse_expression(parser);
    consume(parser, TOKEN_SEMICOLON, "Expected ';' after value.");
    return make_print_stmt_node(expr, line);
}

static ASTNode* parse_expression_statement(Parser* parser) {
    ASTNode* expr = parse_expression(parser);
    consume(parser, TOKEN_SEMICOLON, "Expected ';' after expression.");
    return make_expr_stmt_node(expr, expr->line);
}

static ASTNode* parse_while_statement(Parser* parser) {
    int line = parser->previous.line;

    consume(parser, TOKEN_LPAREN, "Expected '(' after 'while'.");
    ASTNode* condition = parse_expression(parser);
    consume(parser, TOKEN_RPAREN, "Expected ')' after condition.");

    ASTNode* body = parse_statement(parser);

    return make_while_stmt_node(condition, body, line);
}

static ASTNode* parse_if_statement(Parser* parser) {
    int line = parser->previous.line;

    consume(parser, TOKEN_LPAREN, "Expected '(' after 'if'.");
    ASTNode* condition = parse_expression(parser);
    consume(parser, TOKEN_RPAREN, "Expected ')' after condition.");

    ASTNode* then_branch = parse_statement(parser);
    ASTNode* else_branch = NULL;

    if (match(parser, TOKEN_ELSE)) {
        else_branch = parse_statement(parser);
    }

    return make_if_stmt_node(condition, then_branch, else_branch, line);
}

// Parse for loop: for (init; condition; increment) body
// Desugars to: { init; while (condition) { body; increment; } }
static ASTNode* parse_for_statement(Parser* parser) {
    int line = parser->previous.line;

    consume(parser, TOKEN_LPAREN, "Expected '(' after 'for'.");

    // Initializer: var i = 0 or i = 0 or empty
    ASTNode* init = NULL;
    if (match(parser, TOKEN_VAR)) {
        init = parse_var_declaration(parser);
    } else if (!check(parser, TOKEN_SEMICOLON)) {
        init = make_expr_stmt_node(parse_expression(parser), line);
        consume(parser, TOKEN_SEMICOLON, "Expected ';' after loop initializer.");
    } else {
        consume(parser, TOKEN_SEMICOLON, "Expected ';'.");
    }

    // Condition: i < 10 or empty (infinite loop)
    ASTNode* condition = NULL;
    if (!check(parser, TOKEN_SEMICOLON)) {
        condition = parse_expression(parser);
    }
    consume(parser, TOKEN_SEMICOLON, "Expected ';' after loop condition.");

    // Increment: i = i + 1 or empty
    ASTNode* increment = NULL;
    if (!check(parser, TOKEN_RPAREN)) {
        increment = parse_expression(parser);
    }
    consume(parser, TOKEN_RPAREN, "Expected ')' after for clauses.");

    // Body
    ASTNode* body = parse_statement(parser);

    // Desugar: for(init; cond; incr) body => { init; while(cond) { body; incr; } }

    // If there's an increment, wrap body + increment in a block
    if (increment) {
        ASTNode* body_block = make_block_node(line);
        add_statement(body_block, body);
        add_statement(body_block, make_expr_stmt_node(increment, line));
        body = body_block;
    }

    // If no condition, use 1 (true) for infinite loop
    if (!condition) {
        condition = make_number_node(1, line);
    }

    // Create while loop
    ASTNode* while_loop = make_while_stmt_node(condition, body, line);

    // If there's an initializer, wrap init + while in a block
    if (init) {
        ASTNode* result = make_block_node(line);
        add_statement(result, init);
        add_statement(result, while_loop);
        return result;
    }

    return while_loop;
}

// Parse function declaration: function name(params) { body }
static ASTNode* parse_function_declaration(Parser* parser) {
    int line = parser->previous.line;

    consume(parser, TOKEN_IDENTIFIER, "Expected function name.");
    Token name = parser->previous;

    consume(parser, TOKEN_LPAREN, "Expected '(' after function name.");

    // Parse parameters
    char** params = NULL;
    int param_count = 0;
    int param_capacity = 0;

    if (!check(parser, TOKEN_RPAREN)) {
        do {
            consume(parser, TOKEN_IDENTIFIER, "Expected parameter name.");
            Token param = parser->previous;

            if (param_count >= param_capacity) {
                param_capacity = (param_capacity == 0) ? 4 : param_capacity * 2;
                params = realloc(params, sizeof(char*) * param_capacity);
            }

            params[param_count] = malloc(param.length + 1);
            memcpy(params[param_count], param.start, param.length);
            params[param_count][param.length] = '\0';
            param_count++;
        } while (match(parser, TOKEN_COMMA));
    }

    consume(parser, TOKEN_RPAREN, "Expected ')' after parameters.");
    consume(parser, TOKEN_LBRACE, "Expected '{' before function body.");

    ASTNode* body = parse_block(parser);

    return make_func_decl_node(name.start, name.length, params, param_count, body, line);
}

// Parse return statement: return [expr];
static ASTNode* parse_return_statement(Parser* parser) {
    int line = parser->previous.line;
    ASTNode* value = NULL;

    if (!check(parser, TOKEN_SEMICOLON)) {
        value = parse_expression(parser);
    }

    consume(parser, TOKEN_SEMICOLON, "Expected ';' after return value.");
    return make_return_stmt_node(value, line);
}

static ASTNode* parse_statement(Parser* parser) {
    if (match(parser, TOKEN_PRINT)) {
        return parse_print_statement(parser);
    }

    if (match(parser, TOKEN_VAR)) {
        return parse_var_declaration(parser);
    }

    if (match(parser, TOKEN_FUNCTION)) {
        return parse_function_declaration(parser);
    }

    if (match(parser, TOKEN_RETURN)) {
        return parse_return_statement(parser);
    }

    if (match(parser, TOKEN_WHILE)) {
        return parse_while_statement(parser);
    }

    if (match(parser, TOKEN_FOR)) {
        return parse_for_statement(parser);
    }

    if (match(parser, TOKEN_IF)) {
        return parse_if_statement(parser);
    }

    if (match(parser, TOKEN_LBRACE)) {
        return parse_block(parser);
    }

    if (match(parser, TOKEN_BREAK)) {
        int line = parser->previous.line;
        consume(parser, TOKEN_SEMICOLON, "Expected ';' after 'break'.");
        return make_break_stmt_node(line);
    }

    if (match(parser, TOKEN_CONTINUE)) {
        int line = parser->previous.line;
        consume(parser, TOKEN_SEMICOLON, "Expected ';' after 'continue'.");
        return make_continue_stmt_node(line);
    }

    return parse_expression_statement(parser);
}

// Parse the entire program (entry point)
ASTNode* parse(Parser* parser) {
    advance(parser);  // Prime the parser with the first token

    ASTNode* program = make_program_node();

    while (!match(parser, TOKEN_EOF)) {
        ASTNode* stmt = parse_statement(parser);
        if (stmt) add_statement(program, stmt);

        // Error recovery: synchronize at statement boundaries
        if (parser->panic_mode) {
            while (parser->current.type != TOKEN_EOF) {
                if (parser->previous.type == TOKEN_SEMICOLON) break;

                // Synchronize on statement keywords
                switch (parser->current.type) {
                    case TOKEN_VAR:
                    case TOKEN_PRINT:
                    case TOKEN_WHILE:
                    case TOKEN_FOR:
                    case TOKEN_IF:
                    case TOKEN_RETURN:
                        return program;
                    default:
                        ;  // Keep scanning
                }

                advance(parser);
            }

            parser->panic_mode = false;  // Resume normal parsing
        }
    }

    return program;
}

/* === AST Debugging and Cleanup === */

// Helper for indented printing
static void print_indent(int depth) {
    for (int i = 0; i < depth; i++) {
        printf("  ");
    }
}

// Recursively print AST in tree format
void print_ast(ASTNode* node, int depth) {
    if (!node) {
        print_indent(depth);
        printf("(null)\n");
        return;
    }

    print_indent(depth);

    switch (node->type) {
        case AST_NUMBER:
            printf("NUMBER: %lld\n", (long long)node->number.value);
            break;

        case AST_VARIABLE:
            printf("VARIABLE: %s\n", node->variable.name);
            break;

        case AST_BINARY:
            printf("BINARY: %s\n", token_type_to_string(node->binary.op));
            print_ast(node->binary.left, depth + 1);
            print_ast(node->binary.right, depth + 1);
            break;

        case AST_UNARY:
            printf("UNARY: %s\n", token_type_to_string(node->unary.op));
            print_ast(node->unary.operand, depth + 1);
            break;

        case AST_ASSIGNMENT:
            printf("ASSIGNMENT: %s =\n", node->assignment.name);
            print_ast(node->assignment.value, depth + 1);
            break;

        case AST_VAR_DECL:
            printf("VAR_DECL: %s\n", node->var_decl.name);
            print_ast(node->var_decl.initializer, depth + 1);
            break;

        case AST_PRINT_STMT:
            printf("PRINT\n");
            print_ast(node->print_stmt.expression, depth + 1);
            break;

        case AST_EXPR_STMT:
            printf("EXPR_STMT\n");
            print_ast(node->expr_stmt.expression, depth + 1);
            break;

        case AST_WHILE_STMT:
            printf("WHILE\n");
            print_indent(depth + 1);
            printf("condition:\n");
            print_ast(node->while_stmt.condition, depth + 2);
            print_indent(depth + 1);
            printf("body:\n");
            print_ast(node->while_stmt.body, depth + 2);
            break;

        case AST_IF_STMT:
            printf("IF\n");
            print_indent(depth + 1);
            printf("condition:\n");
            print_ast(node->if_stmt.condition, depth + 2);
            print_indent(depth + 1);
            printf("then:\n");
            print_ast(node->if_stmt.then_branch, depth + 2);
            if (node->if_stmt.else_branch) {
                print_indent(depth + 1);
                printf("else:\n");
                print_ast(node->if_stmt.else_branch, depth + 2);
            }
            break;

        case AST_BREAK_STMT:
            printf("BREAK\n");
            break;

        case AST_CONTINUE_STMT:
            printf("CONTINUE\n");
            break;

        case AST_FUNC_DECL:
            printf("FUNCTION: %s(", node->func_decl.name);
            for (int i = 0; i < node->func_decl.param_count; i++) {
                printf("%s", node->func_decl.params[i]);
                if (i < node->func_decl.param_count - 1) printf(", ");
            }
            printf(")\n");
            print_ast(node->func_decl.body, depth + 1);
            break;

        case AST_CALL:
            printf("CALL: %s(%d args)\n", node->call.name, node->call.arg_count);
            for (int i = 0; i < node->call.arg_count; i++) {
                print_ast(node->call.arguments[i], depth + 1);
            }
            break;

        case AST_RETURN_STMT:
            printf("RETURN\n");
            if (node->return_stmt.value) {
                print_ast(node->return_stmt.value, depth + 1);
            }
            break;

        case AST_ARRAY_LITERAL:
            printf("ARRAY_LITERAL (%d elements)\n", node->array_literal.count);
            for (int i = 0; i < node->array_literal.count; i++) {
                print_ast(node->array_literal.elements[i], depth + 1);
            }
            break;

        case AST_INDEX_ACCESS:
            printf("INDEX_ACCESS\n");
            print_indent(depth + 1);
            printf("array:\n");
            print_ast(node->index_access.array, depth + 2);
            print_indent(depth + 1);
            printf("index:\n");
            print_ast(node->index_access.index, depth + 2);
            break;

        case AST_INDEX_ASSIGN:
            printf("INDEX_ASSIGN\n");
            print_indent(depth + 1);
            printf("array:\n");
            print_ast(node->index_assign.array, depth + 2);
            print_indent(depth + 1);
            printf("index:\n");
            print_ast(node->index_assign.index, depth + 2);
            print_indent(depth + 1);
            printf("value:\n");
            print_ast(node->index_assign.value, depth + 2);
            break;

        case AST_BLOCK:
            printf("BLOCK (%d statements)\n", node->block.count);
            for (int i = 0; i < node->block.count; i++) {
                print_ast(node->block.statements[i], depth + 1);
            }
            break;

        case AST_PROGRAM:
            printf("PROGRAM (%d statements)\n", node->program.count);
            for (int i = 0; i < node->program.count; i++) {
                print_ast(node->program.statements[i], depth + 1);
            }
            break;
    }
}

// Recursively free AST and all its children
void free_ast(ASTNode* node) {
    if (!node) return;

    // Free children first, then the node itself (post-order traversal)
    switch (node->type) {
        case AST_VARIABLE:
            free(node->variable.name);
            break;
        case AST_BINARY:
            free_ast(node->binary.left);
            free_ast(node->binary.right);
            break;
        case AST_UNARY:
            free_ast(node->unary.operand);
            break;
        case AST_ASSIGNMENT:
            free(node->assignment.name);
            free_ast(node->assignment.value);
            break;
        case AST_VAR_DECL:
            free(node->var_decl.name);
            free_ast(node->var_decl.initializer);
            break;
        case AST_PRINT_STMT:
            free_ast(node->print_stmt.expression);
            break;
        case AST_EXPR_STMT:
            free_ast(node->expr_stmt.expression);
            break;
        case AST_WHILE_STMT:
            free_ast(node->while_stmt.condition);
            free_ast(node->while_stmt.body);
            break;
        case AST_IF_STMT:
            free_ast(node->if_stmt.condition);
            free_ast(node->if_stmt.then_branch);
            free_ast(node->if_stmt.else_branch);
            break;
        case AST_BREAK_STMT:
        case AST_CONTINUE_STMT:
            // No children to free
            break;
        case AST_FUNC_DECL:
            free(node->func_decl.name);
            for (int i = 0; i < node->func_decl.param_count; i++) {
                free(node->func_decl.params[i]);
            }
            free(node->func_decl.params);
            free_ast(node->func_decl.body);
            break;
        case AST_CALL:
            free(node->call.name);
            for (int i = 0; i < node->call.arg_count; i++) {
                free_ast(node->call.arguments[i]);
            }
            free(node->call.arguments);
            break;
        case AST_RETURN_STMT:
            free_ast(node->return_stmt.value);
            break;
        case AST_ARRAY_LITERAL:
            for (int i = 0; i < node->array_literal.count; i++) {
                free_ast(node->array_literal.elements[i]);
            }
            free(node->array_literal.elements);
            break;
        case AST_INDEX_ACCESS:
            free_ast(node->index_access.array);
            free_ast(node->index_access.index);
            break;
        case AST_INDEX_ASSIGN:
            free_ast(node->index_assign.array);
            free_ast(node->index_assign.index);
            free_ast(node->index_assign.value);
            break;
        case AST_BLOCK:
            for (int i = 0; i < node->block.count; i++) {
                free_ast(node->block.statements[i]);
            }
            free(node->block.statements);
            break;
        case AST_PROGRAM:
            for (int i = 0; i < node->program.count; i++) {
                free_ast(node->program.statements[i]);
            }
            free(node->program.statements);
            break;
        default:
            break;
    }

    free(node);
}
