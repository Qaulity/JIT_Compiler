/*
 * VISUALIZE.H - Step-by-step visualization for learning/debugging
 *
 * Provides detailed views of each compilation stage:
 *   - Tokenization: See how source code becomes tokens
 *   - AST: See the tree structure of parsed code
 *   - Bytecode: See the generated instructions with annotations
 *   - Execution: Step through with stack/variable state
 */

#ifndef VISUALIZE_H
#define VISUALIZE_H

#include "lexer.h"
#include "parser.h"
#include "compiler.h"
#include "vm.h"
#include <stdbool.h>

/**
 * VisualizationOptions - Control what gets displayed
 */
typedef struct {
    bool show_tokens;      // Display tokenization
    bool show_ast;         // Display AST tree
    bool show_bytecode;    // Display bytecode listing
    bool show_execution;   // Display step-by-step execution
    int max_exec_steps;    // Limit execution steps (0 = unlimited)
} VisualizationOptions;

/**
 * Visualize the tokenization of source code
 * Shows each token with its type, value, and position
 * @param source - Source code string
 */
void visualize_tokens(const char* source);

/**
 * Visualize the AST in a tree format
 * Enhanced version with box-drawing characters
 * @param node - Root AST node
 */
void visualize_ast_tree(ASTNode* node);

/**
 * Visualize bytecode with annotations and analysis
 * Shows instruction, operands, and what each does
 * @param code - Bytecode array
 * @param size - Size in bytes
 * @param func_table - Function table (for call resolution)
 */
void visualize_bytecode(uint8_t* code, int size, FunctionTable* func_table);

/**
 * Visualize execution step by step
 * Shows stack state, variables, and current instruction
 * @param vm - VM to trace (will be modified during execution)
 * @param max_steps - Maximum steps to show (0 = until halt)
 */
void visualize_execution(VM* vm, int max_steps);

/**
 * Run full visualization pipeline on source code
 * @param source - Source code string
 * @param options - What to visualize
 */
void visualize_full(const char* source, VisualizationOptions* options);

/**
 * Print a horizontal separator line
 * @param title - Optional title for the section (NULL for plain line)
 * @param width - Line width
 */
void print_section_header(const char* title, int width);

#endif
