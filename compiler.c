/*
 * COMPILER.C - Bytecode Compiler Implementation
 *
 * Walks the AST and emits stack-based bytecode instructions. Performs semantic
 * analysis (variable resolution) and generates jump offsets for control flow.
 *
 * Single-pass compilation: code is generated during AST traversal.
 * Forward jumps are emitted with placeholder offsets, then patched
 * when the target location is known.
 */

#include "compiler.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* === Bytecode Builder Functions === */

void builder_init(BytecodeBuilder* b) {
    b->capacity = 256;
    b->code = malloc(b->capacity);
    b->count = 0;
}

// Emit a single byte, growing buffer if needed
void emit_byte(BytecodeBuilder* b, uint8_t byte) {
    if (b->count >= b->capacity) {
        b->capacity *= 2;  // Doubling growth strategy
        b->code = realloc(b->code, b->capacity);
    }
    b->code[b->count++] = byte;
}

// Emit an opcode
void emit_op(BytecodeBuilder* b, OpCode op) {
    emit_byte(b, op);
}

// Emit a PUSH instruction with 64-bit constant (9 bytes total)
void emit_constant(BytecodeBuilder* b, int64_t value) {
    emit_op(b, OP_PUSH);
    // Little-endian encoding
    for (int i = 0; i < 8; i++) {
        emit_byte(b, (value >> (i * 8)) & 0xFF);
    }
}

int get_offset(BytecodeBuilder* b) {
    return b->count;
}

// Emit a jump instruction with placeholder offset, return offset position for patching
int emit_jump(BytecodeBuilder* b, OpCode jmp_op) {
    emit_op(b, jmp_op);
    emit_byte(b, 0xFF);  // Placeholder (will be patched later)
    emit_byte(b, 0xFF);
    emit_byte(b, 0xFF);
    emit_byte(b, 0xFF);
    return b->count - 4;  // Return offset where jump distance starts
}

// Patch a previously emitted jump instruction with the actual offset
void patch_jump(BytecodeBuilder* b, int offset, int target) {
    int jump = target - offset - 4;  // Relative offset from after jump instruction
    b->code[offset] = (jump) & 0xFF;
    b->code[offset + 1] = (jump >> 8) & 0xFF;
    b->code[offset + 2] = (jump >> 16) & 0xFF;
    b->code[offset + 3] = (jump >> 24) & 0xFF;
}

// Emit a backward jump for loops (target is already known)
void emit_loop(BytecodeBuilder* b, int loop_start) {
    emit_op(b, OP_JMP);

    int offset = b->count - loop_start + 4;  // Distance to jump back
    emit_byte(b, (-offset) & 0xFF);  // Negative offset (backward)
    emit_byte(b, (-offset >> 8) & 0xFF);
    emit_byte(b, (-offset >> 16) & 0xFF);
    emit_byte(b, (-offset >> 24) & 0xFF);
}

/* === Symbol Table Functions === */
// Tracks variables and their scopes during compilation

void symbol_table_init(SymbolTable* table) {
    table->local_count = 0;
    table->scope_depth = 0;  // 0 = global scope
}

int add_local(SymbolTable* table, const char* name) {
    if (table->local_count >= MAX_LOCALS) {
        fprintf(stderr, "Too many local variables in scope.\n");
        exit(1);
    }

    Local* local = &table->locals[table->local_count];
    local->name = strdup(name);
    local->depth = table->scope_depth;
    local->initialized = false;

    return table->local_count++;
}

// Look up a variable by name (searches from most recent to oldest for shadowing)
int resolve_local(SymbolTable* table, const char* name) {
    // Search backwards to find most recent declaration (proper shadowing)
    for (int i = table->local_count - 1; i >= 0; i--) {
        Local* local = &table->locals[i];
        if (strcmp(local->name, name) == 0) {
            if (!local->initialized) {
                fprintf(stderr, "Can't read local variable in its own initializer.\n");
                exit(1);
            }
            return i;  // Return the variable's stack slot index
        }
    }

    return -1;  // Not found (undefined variable)
}

void mark_initialized(SymbolTable* table) {
    if (table->local_count > 0) {
        table->locals[table->local_count - 1].initialized = true;
    }
}

void begin_scope(SymbolTable* table) {
    table->scope_depth++;
}

void end_scope(SymbolTable* table, BytecodeBuilder* builder) {
    (void)builder;  // Not used - locals are in their own array, not on the value stack
    table->scope_depth--;

    // Just clean up the symbol table entries - no stack pops needed
    // because locals are stored in dedicated local slots, not on the value stack
    while (table->local_count > 0 &&
           table->locals[table->local_count - 1].depth > table->scope_depth) {
        free(table->locals[table->local_count - 1].name);
        table->local_count--;
    }
}

/* === Compiler State === */

#define MAX_BREAK_PATCHES 64
#define MAX_LOOP_DEPTH 32

/**
 * LoopContext - Tracks state for compiling break/continue statements
 *
 * When compiling a loop, we need to know:
 * - Where to jump for 'continue' (loop start)
 * - Where to patch 'break' jumps (loop end, not known until after body)
 */
typedef struct {
    int continue_target;              // Bytecode offset for continue (jump back)
    int break_patches[MAX_BREAK_PATCHES]; // Offsets needing patching for break
    int break_patch_count;            // Number of breaks to patch
} LoopContext;

typedef struct {
    BytecodeBuilder* builder;  // Bytecode output buffer
    SymbolTable* symbols;      // Variable tracking
    bool had_error;            // Error flag
    LoopContext loop_stack[MAX_LOOP_DEPTH]; // Nested loop tracking
    int loop_depth;            // Current loop nesting level (0 = not in loop)
    FunctionTable* func_table; // Function registry
    bool in_function;          // True when compiling function body
} Compiler;

static void compiler_init(Compiler* compiler, BytecodeBuilder* builder,
                          SymbolTable* symbols, FunctionTable* func_table) {
    compiler->builder = builder;
    compiler->symbols = symbols;
    compiler->had_error = false;
    compiler->loop_depth = 0;
    compiler->func_table = func_table;
    compiler->in_function = false;
}

static void compile_error(Compiler* compiler, const char* message, int line) {
    fprintf(stderr, "[line %d] Compilation error: %s\n", line, message);
    compiler->had_error = true;
}

/* === AST Compilation Functions === */
// Walk the AST and emit bytecode

// Forward declarations for mutual recursion
static void compile_expression(Compiler* compiler, ASTNode* node);
static void compile_statement(Compiler* compiler, ASTNode* node);

/* === Constant Folding Optimization === */
// Evaluate constant expressions at compile time

static bool is_constant(ASTNode* node) {
    return node && node->type == AST_NUMBER;
}

static int64_t fold_binary(int64_t left, int64_t right, TokType op) {
    switch (op) {
        case TOKEN_PLUS:          return left + right;
        case TOKEN_MINUS:         return left - right;
        case TOKEN_STAR:          return left * right;
        case TOKEN_SLASH:         return right != 0 ? left / right : 0;
        case TOKEN_PERCENT:       return right != 0 ? left % right : 0;
        case TOKEN_LESS:          return left < right ? 1 : 0;
        case TOKEN_LESS_EQUAL:    return left <= right ? 1 : 0;
        case TOKEN_GREATER:       return left > right ? 1 : 0;
        case TOKEN_GREATER_EQUAL: return left >= right ? 1 : 0;
        case TOKEN_EQUAL_EQUAL:   return left == right ? 1 : 0;
        case TOKEN_BANG_EQUAL:    return left != right ? 1 : 0;
        default:                  return 0;
    }
}

// Compile an expression (leaves result on stack)
static void compile_expression(Compiler* compiler, ASTNode* node) {
    if (!node) return;

    switch (node->type) {
        case AST_NUMBER:
            emit_constant(compiler->builder, node->number.value);
            break;

        case AST_VARIABLE: {
            int local_idx = resolve_local(compiler->symbols, node->variable.name);
            if (local_idx == -1) {
                compile_error(compiler, "Undefined variable", node->line);
                return;
            }
            emit_op(compiler->builder, OP_LOAD_LOCAL);
            emit_byte(compiler->builder, local_idx);
            break;
        }

        case AST_BINARY: {
            // Constant folding optimization: if both operands are constants,
            // compute the result at compile time
            if (is_constant(node->binary.left) && is_constant(node->binary.right)) {
                int64_t result = fold_binary(
                    node->binary.left->number.value,
                    node->binary.right->number.value,
                    node->binary.op);
                emit_constant(compiler->builder, result);
                break;
            }

            // Short-circuit evaluation for logical operators
            // Note: OP_JMP_IF_FALSE peeks without popping
            if (node->binary.op == TOKEN_AND) {
                // Evaluate left operand
                compile_expression(compiler, node->binary.left);
                // If false, skip right operand (keep left on stack as result)
                int jump = emit_jump(compiler->builder, OP_JMP_IF_FALSE);
                // Left was true, pop it and evaluate right
                emit_op(compiler->builder, OP_POP);
                compile_expression(compiler, node->binary.right);
                // Patch jump to skip right
                patch_jump(compiler->builder, jump, get_offset(compiler->builder));
                break;
            }

            if (node->binary.op == TOKEN_OR) {
                // Evaluate left operand
                compile_expression(compiler, node->binary.left);
                // If left is false, go evaluate right
                int else_jump = emit_jump(compiler->builder, OP_JMP_IF_FALSE);
                // Left was true, skip right (keep left on stack)
                int end_jump = emit_jump(compiler->builder, OP_JMP);
                // Patch else_jump to here
                patch_jump(compiler->builder, else_jump, get_offset(compiler->builder));
                // Pop false left, evaluate right
                emit_op(compiler->builder, OP_POP);
                compile_expression(compiler, node->binary.right);
                // Patch end_jump to here
                patch_jump(compiler->builder, end_jump, get_offset(compiler->builder));
                break;
            }

            // Evaluate operands (left-to-right, both end up on stack)
            compile_expression(compiler, node->binary.left);
            compile_expression(compiler, node->binary.right);

            // Emit the operation (pops both operands, pushes result)
            switch (node->binary.op) {
                case TOKEN_PLUS:
                    emit_op(compiler->builder, OP_ADD);
                    break;
                case TOKEN_MINUS:
                    emit_op(compiler->builder, OP_SUB);
                    break;
                case TOKEN_STAR:
                    emit_op(compiler->builder, OP_MUL);
                    break;
                case TOKEN_SLASH:
                    emit_op(compiler->builder, OP_DIV);
                    break;
                case TOKEN_PERCENT:
                    emit_op(compiler->builder, OP_MOD);
                    break;
                case TOKEN_EQUAL_EQUAL:
                    emit_op(compiler->builder, OP_EQ);
                    break;
                case TOKEN_BANG_EQUAL:
                    emit_op(compiler->builder, OP_EQ);
                    emit_op(compiler->builder, OP_NOT);
                    break;
                case TOKEN_LESS:
                    emit_op(compiler->builder, OP_LT);
                    break;
                case TOKEN_LESS_EQUAL:
                    emit_op(compiler->builder, OP_GT);
                    emit_op(compiler->builder, OP_NOT);
                    break;
                case TOKEN_GREATER:
                    emit_op(compiler->builder, OP_GT);
                    break;
                case TOKEN_GREATER_EQUAL:
                    emit_op(compiler->builder, OP_LT);
                    emit_op(compiler->builder, OP_NOT);
                    break;
                default:
                    compile_error(compiler, "Unknown binary operator", node->line);
            }
            break;
        }

        case AST_UNARY: {
            // Constant folding for unary operations
            if (is_constant(node->unary.operand)) {
                int64_t val = node->unary.operand->number.value;
                if (node->unary.op == TOKEN_MINUS) {
                    emit_constant(compiler->builder, -val);
                    break;
                } else if (node->unary.op == TOKEN_BANG) {
                    emit_constant(compiler->builder, val ? 0 : 1);
                    break;
                }
            }

            compile_expression(compiler, node->unary.operand);

            switch (node->unary.op) {
                case TOKEN_MINUS:
                    emit_op(compiler->builder, OP_NEG);
                    break;
                case TOKEN_BANG:
                    emit_op(compiler->builder, OP_NOT);
                    break;
                default:
                    compile_error(compiler, "Unknown unary operator", node->line);
            }
            break;
        }

        case AST_ASSIGNMENT: {
            compile_expression(compiler, node->assignment.value);

            int local_idx = resolve_local(compiler->symbols, node->assignment.name);
            if (local_idx == -1) {
                compile_error(compiler, "Undefined variable", node->line);
                return;
            }

            emit_op(compiler->builder, OP_DUP);
            emit_op(compiler->builder, OP_STORE_LOCAL);
            emit_byte(compiler->builder, local_idx);
            break;
        }

        case AST_CALL: {
            // Look up function in table
            int func_idx = -1;
            for (int i = 0; i < compiler->func_table->count; i++) {
                if (strcmp(compiler->func_table->functions[i].name, node->call.name) == 0) {
                    func_idx = i;
                    break;
                }
            }

            if (func_idx == -1) {
                compile_error(compiler, "Undefined function", node->line);
                return;
            }

            FunctionInfo* func = &compiler->func_table->functions[func_idx];

            // Check arity
            if (node->call.arg_count != func->arity) {
                compile_error(compiler, "Wrong number of arguments", node->line);
                return;
            }

            // Push arguments onto stack (left to right)
            for (int i = 0; i < node->call.arg_count; i++) {
                compile_expression(compiler, node->call.arguments[i]);
            }

            // Emit call instruction: OP_CALL + arity + function address
            emit_op(compiler->builder, OP_CALL);
            emit_byte(compiler->builder, node->call.arg_count);
            // Emit function address as 4 bytes
            int32_t addr = func->bytecode_offset;
            emit_byte(compiler->builder, addr & 0xFF);
            emit_byte(compiler->builder, (addr >> 8) & 0xFF);
            emit_byte(compiler->builder, (addr >> 16) & 0xFF);
            emit_byte(compiler->builder, (addr >> 24) & 0xFF);
            break;
        }

        case AST_ARRAY_LITERAL: {
            // Push all elements onto stack (left to right)
            for (int i = 0; i < node->array_literal.count; i++) {
                compile_expression(compiler, node->array_literal.elements[i]);
            }
            // Create array from N stack values
            emit_op(compiler->builder, OP_NEW_ARRAY);
            emit_byte(compiler->builder, node->array_literal.count);
            break;
        }

        case AST_INDEX_ACCESS: {
            // Push array reference
            compile_expression(compiler, node->index_access.array);
            // Push index
            compile_expression(compiler, node->index_access.index);
            // Get element
            emit_op(compiler->builder, OP_ARRAY_GET);
            break;
        }

        case AST_INDEX_ASSIGN: {
            // Push array reference
            compile_expression(compiler, node->index_assign.array);
            // Push index
            compile_expression(compiler, node->index_assign.index);
            // Push value
            compile_expression(compiler, node->index_assign.value);
            // Set element: [array, index, value] -> []
            emit_op(compiler->builder, OP_ARRAY_SET);
            // Push the value again so the expression has a result
            compile_expression(compiler, node->index_assign.value);
            break;
        }

        default:
            compile_error(compiler, "Invalid expression node", node->line);
    }
}

static void compile_statement(Compiler* compiler, ASTNode* node) {
    if (!node) return;

    switch (node->type) {
        case AST_VAR_DECL: {
            if (node->var_decl.initializer) {
                compile_expression(compiler, node->var_decl.initializer);
            } else {
                emit_constant(compiler->builder, 0);
            }

            int local_idx = add_local(compiler->symbols, node->var_decl.name);
            mark_initialized(compiler->symbols);

            emit_op(compiler->builder, OP_STORE_LOCAL);
            emit_byte(compiler->builder, local_idx);
            break;
        }

        case AST_PRINT_STMT: {
            compile_expression(compiler, node->print_stmt.expression);
            emit_op(compiler->builder, OP_PRINT);
            break;
        }

        case AST_EXPR_STMT: {
            compile_expression(compiler, node->expr_stmt.expression);
            emit_op(compiler->builder, OP_POP);
            break;
        }

        case AST_BLOCK: {
            begin_scope(compiler->symbols);

            for (int i = 0; i < node->block.count; i++) {
                compile_statement(compiler, node->block.statements[i]);
            }

            end_scope(compiler->symbols, compiler->builder);
            break;
        }

        case AST_WHILE_STMT: {
            // Push loop context for break/continue
            if (compiler->loop_depth >= MAX_LOOP_DEPTH) {
                compile_error(compiler, "Too many nested loops", node->line);
                return;
            }
            LoopContext* loop = &compiler->loop_stack[compiler->loop_depth++];
            loop->break_patch_count = 0;

            int loop_start = get_offset(compiler->builder);
            loop->continue_target = loop_start;  // Continue jumps back here

            compile_expression(compiler, node->while_stmt.condition);

            int exit_jump = emit_jump(compiler->builder, OP_JMP_IF_FALSE);
            emit_op(compiler->builder, OP_POP);

            compile_statement(compiler, node->while_stmt.body);

            emit_loop(compiler->builder, loop_start);

            // Patch the condition-false exit jump
            patch_jump(compiler->builder, exit_jump, get_offset(compiler->builder));
            emit_op(compiler->builder, OP_POP);

            // Patch all break statements to jump here (after loop)
            for (int i = 0; i < loop->break_patch_count; i++) {
                patch_jump(compiler->builder, loop->break_patches[i],
                          get_offset(compiler->builder));
            }

            // Pop loop context
            compiler->loop_depth--;
            break;
        }

        case AST_IF_STMT: {
            compile_expression(compiler, node->if_stmt.condition);

            int then_jump = emit_jump(compiler->builder, OP_JMP_IF_FALSE);
            emit_op(compiler->builder, OP_POP);

            compile_statement(compiler, node->if_stmt.then_branch);

            int else_jump = emit_jump(compiler->builder, OP_JMP);

            patch_jump(compiler->builder, then_jump, get_offset(compiler->builder));
            emit_op(compiler->builder, OP_POP);

            if (node->if_stmt.else_branch) {
                compile_statement(compiler, node->if_stmt.else_branch);
            }

            patch_jump(compiler->builder, else_jump, get_offset(compiler->builder));
            break;
        }

        case AST_BREAK_STMT: {
            if (compiler->loop_depth == 0) {
                compile_error(compiler, "'break' used outside of loop", node->line);
                return;
            }
            // Emit forward jump (will be patched when loop ends)
            LoopContext* loop = &compiler->loop_stack[compiler->loop_depth - 1];
            if (loop->break_patch_count >= MAX_BREAK_PATCHES) {
                compile_error(compiler, "Too many break statements in loop", node->line);
                return;
            }
            int jump = emit_jump(compiler->builder, OP_JMP);
            loop->break_patches[loop->break_patch_count++] = jump;
            break;
        }

        case AST_CONTINUE_STMT: {
            if (compiler->loop_depth == 0) {
                compile_error(compiler, "'continue' used outside of loop", node->line);
                return;
            }
            // Emit backward jump to loop start
            LoopContext* loop = &compiler->loop_stack[compiler->loop_depth - 1];
            emit_loop(compiler->builder, loop->continue_target);
            break;
        }

        case AST_FUNC_DECL: {
            // Skip function declarations in first pass (they're already in func_table)
            // In second pass, we compile the function body
            FunctionInfo* func = NULL;
            for (int i = 0; i < compiler->func_table->count; i++) {
                if (strcmp(compiler->func_table->functions[i].name, node->func_decl.name) == 0) {
                    func = &compiler->func_table->functions[i];
                    break;
                }
            }

            if (!func) {
                compile_error(compiler, "Function not in table", node->line);
                return;
            }

            // Record where this function's code starts
            func->bytecode_offset = get_offset(compiler->builder);

            // Set up new scope for function body
            begin_scope(compiler->symbols);
            compiler->in_function = true;

            // Add parameters as local variables
            for (int i = 0; i < node->func_decl.param_count; i++) {
                add_local(compiler->symbols, node->func_decl.params[i]);
                mark_initialized(compiler->symbols);
            }

            // Compile function body
            compile_statement(compiler, node->func_decl.body);

            // Implicit return 0 if no explicit return
            emit_constant(compiler->builder, 0);
            emit_op(compiler->builder, OP_RETURN);

            end_scope(compiler->symbols, compiler->builder);
            compiler->in_function = false;
            break;
        }

        case AST_RETURN_STMT: {
            if (!compiler->in_function) {
                compile_error(compiler, "'return' used outside of function", node->line);
                return;
            }

            if (node->return_stmt.value) {
                compile_expression(compiler, node->return_stmt.value);
            } else {
                emit_constant(compiler->builder, 0);  // return 0 if no value
            }

            emit_op(compiler->builder, OP_RETURN);
            break;
        }

        case AST_PROGRAM: {
            for (int i = 0; i < node->program.count; i++) {
                compile_statement(compiler, node->program.statements[i]);
            }
            break;
        }

        default:
            compile_error(compiler, "Unknown statement type", node->line);
    }
}

/* === Main Compilation Entry Point === */

// First pass: collect function declarations into the function table
static void collect_functions(ASTNode* ast, FunctionTable* func_table) {
    if (!ast) return;

    if (ast->type == AST_FUNC_DECL) {
        if (func_table->count >= MAX_FUNCTIONS) {
            fprintf(stderr, "Too many functions\n");
            return;
        }

        FunctionInfo* func = &func_table->functions[func_table->count++];
        func->name = strdup(ast->func_decl.name);
        func->arity = ast->func_decl.param_count;
        func->bytecode_offset = -1;  // Will be set during compilation
    } else if (ast->type == AST_PROGRAM) {
        for (int i = 0; i < ast->program.count; i++) {
            collect_functions(ast->program.statements[i], func_table);
        }
    } else if (ast->type == AST_BLOCK) {
        for (int i = 0; i < ast->block.count; i++) {
            collect_functions(ast->block.statements[i], func_table);
        }
    }
}

// Compile an AST to bytecode
uint8_t* compile(ASTNode* ast, int* code_size, FunctionTable* func_table) {
    BytecodeBuilder builder;
    builder_init(&builder);

    SymbolTable symbols;
    symbol_table_init(&symbols);

    // Initialize function table if provided
    FunctionTable local_func_table;
    if (!func_table) {
        func_table = &local_func_table;
    }
    func_table->count = 0;

    // First pass: collect all function declarations
    collect_functions(ast, func_table);

    Compiler compiler;
    compiler_init(&compiler, &builder, &symbols, func_table);

    // Two-pass approach for functions:
    // 1. First compile all function bodies (so we know their addresses)
    // 2. Then compile the main program code

    // Jump over function bodies (main code starts after functions)
    int main_jump = -1;
    if (func_table->count > 0) {
        main_jump = emit_jump(&builder, OP_JMP);
    }

    // Compile all function bodies
    if (ast->type == AST_PROGRAM) {
        for (int i = 0; i < ast->program.count; i++) {
            if (ast->program.statements[i]->type == AST_FUNC_DECL) {
                compile_statement(&compiler, ast->program.statements[i]);
            }
        }
    }

    // Patch jump to main code
    if (main_jump >= 0) {
        patch_jump(&builder, main_jump, get_offset(&builder));
    }

    // Compile main program (skip function declarations)
    if (ast->type == AST_PROGRAM) {
        for (int i = 0; i < ast->program.count; i++) {
            if (ast->program.statements[i]->type != AST_FUNC_DECL) {
                compile_statement(&compiler, ast->program.statements[i]);
            }
        }
    } else {
        compile_statement(&compiler, ast);
    }

    // Terminate with HALT
    emit_op(&builder, OP_HALT);

    if (compiler.had_error) {
        free(builder.code);
        return NULL;
    }

    *code_size = builder.count;
    return builder.code;
}

/* === Bytecode Disassembly (Debugging) === */

const char* opcode_name(OpCode op) {
    switch (op) {
        case OP_PUSH: return "PUSH";
        case OP_POP: return "POP";
        case OP_DUP: return "DUP";
        case OP_ADD: return "ADD";
        case OP_SUB: return "SUB";
        case OP_MUL: return "MUL";
        case OP_DIV: return "DIV";
        case OP_MOD: return "MOD";
        case OP_NEG: return "NEG";
        case OP_NOT: return "NOT";
        case OP_EQ: return "EQ";
        case OP_LT: return "LT";
        case OP_GT: return "GT";
        case OP_JMP: return "JMP";
        case OP_JMP_IF_FALSE: return "JMP_IF_FALSE";
        case OP_LOAD_LOCAL: return "LOAD_LOCAL";
        case OP_STORE_LOCAL: return "STORE_LOCAL";
        case OP_PRINT: return "PRINT";
        case OP_CALL: return "CALL";
        case OP_RETURN: return "RETURN";
        case OP_NEW_ARRAY: return "NEW_ARRAY";
        case OP_ARRAY_GET: return "ARRAY_GET";
        case OP_ARRAY_SET: return "ARRAY_SET";
        case OP_ARRAY_LEN: return "ARRAY_LEN";
        case OP_HALT: return "HALT";
        default: return "UNKNOWN";
    }
}

static void disassemble_instruction(uint8_t* code, int* offset) {
    printf("%04d ", *offset);

    uint8_t instruction = code[(*offset)++];

    switch (instruction) {
        case OP_PUSH: {
            int64_t value = *(int64_t*)(&code[*offset]);
            *offset += 8;
            printf("OP_PUSH %lld\n", (long long)value);
            break;
        }
        case OP_POP:
            printf("OP_POP\n");
            break;
        case OP_DUP:
            printf("OP_DUP\n");
            break;
        case OP_ADD:
            printf("OP_ADD\n");
            break;
        case OP_SUB:
            printf("OP_SUB\n");
            break;
        case OP_MUL:
            printf("OP_MUL\n");
            break;
        case OP_DIV:
            printf("OP_DIV\n");
            break;
        case OP_MOD:
            printf("OP_MOD\n");
            break;
        case OP_NEG:
            printf("OP_NEG\n");
            break;
        case OP_NOT:
            printf("OP_NOT\n");
            break;
        case OP_EQ:
            printf("OP_EQ\n");
            break;
        case OP_LT:
            printf("OP_LT\n");
            break;
        case OP_GT:
            printf("OP_GT\n");
            break;
        case OP_LOAD_LOCAL: {
            uint8_t local_idx = code[(*offset)++];
            printf("OP_LOAD_LOCAL %d\n", local_idx);
            break;
        }
        case OP_STORE_LOCAL: {
            uint8_t local_idx = code[(*offset)++];
            printf("OP_STORE_LOCAL %d\n", local_idx);
            break;
        }
        case OP_JMP: {
            int32_t jump_offset = *(int32_t*)(&code[*offset]);
            *offset += 4;
            printf("OP_JMP %d (to %04d)\n", jump_offset,
                   *offset + jump_offset);
            break;
        }
        case OP_JMP_IF_FALSE: {
            int32_t jump_offset = *(int32_t*)(&code[*offset]);
            *offset += 4;
            printf("OP_JMP_IF_FALSE %d (to %04d)\n", jump_offset,
                   *offset + jump_offset);
            break;
        }
        case OP_PRINT:
            printf("OP_PRINT\n");
            break;
        case OP_CALL: {
            uint8_t arity = code[(*offset)++];
            int32_t func_addr = *(int32_t*)(&code[*offset]);
            *offset += 4;
            printf("OP_CALL arity=%d addr=%04d\n", arity, func_addr);
            break;
        }
        case OP_RETURN:
            printf("OP_RETURN\n");
            break;
        case OP_NEW_ARRAY: {
            uint8_t count = code[(*offset)++];
            printf("OP_NEW_ARRAY %d\n", count);
            break;
        }
        case OP_ARRAY_GET:
            printf("OP_ARRAY_GET\n");
            break;
        case OP_ARRAY_SET:
            printf("OP_ARRAY_SET\n");
            break;
        case OP_ARRAY_LEN:
            printf("OP_ARRAY_LEN\n");
            break;
        case OP_HALT:
            printf("OP_HALT\n");
            break;
        default:
            printf("UNKNOWN OPCODE: %d\n", instruction);
            break;
    }
}

void disassemble(uint8_t* code, int size) {
    printf("=== Bytecode Disassembly ===\n");
    int offset = 0;
    while (offset < size) {
        disassemble_instruction(code, &offset);
    }
    printf("============================\n");
}
