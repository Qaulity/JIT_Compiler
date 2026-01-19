/*
 * VISUALIZE.C - Step-by-step visualization for learning/debugging
 */

#include "visualize.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ===========================================================================
// Helper Functions
// ===========================================================================

void print_section_header(const char* title, int width) {
    if (title) {
        int title_len = strlen(title);
        int padding = (width - title_len - 4) / 2;
        printf("\n");
        for (int i = 0; i < padding; i++) printf("=");
        printf("[ %s ]", title);
        for (int i = 0; i < padding; i++) printf("=");
        if ((width - title_len - 4) % 2) printf("=");
        printf("\n\n");
    } else {
        for (int i = 0; i < width; i++) printf("-");
        printf("\n");
    }
}

static void print_indent(int depth, bool is_last[], int max_depth) {
    for (int i = 0; i < depth; i++) {
        if (i == depth - 1) {
            printf(is_last[i] ? "  +-- " : "  |-- ");
        } else {
            printf(is_last[i] ? "      " : "  |   ");
        }
    }
}

// ===========================================================================
// Token Visualization
// ===========================================================================

void visualize_tokens(const char* source) {
    print_section_header("TOKENIZATION", 60);

    printf("  Source: %.40s%s\n\n", source, strlen(source) > 40 ? "..." : "");
    printf("  %4s  %-18s  %-20s  %s\n", "#", "TYPE", "LEXEME", "VALUE");
    printf("  ");
    for (int i = 0; i < 56; i++) printf("-");
    printf("\n");

    Lexer lexer;
    lexer_init(&lexer, source);

    int count = 0;
    Token token;
    do {
        token = scan_token(&lexer);
        count++;

        // Extract lexeme
        char lexeme[32];
        int len = token.length > 30 ? 30 : token.length;
        strncpy(lexeme, token.start, len);
        lexeme[len] = '\0';

        // Format special characters
        if (token.type == TOKEN_EOF) {
            strcpy(lexeme, "<EOF>");
        } else if (token.type == TOKEN_ERROR) {
            strcpy(lexeme, "<ERROR>");
        }

        // Print token
        printf("  %4d  %-18s  %-20s", count, token_type_to_string(token.type), lexeme);

        // Print value for numbers
        if (token.type == TOKEN_NUMBER) {
            printf("  = %lld", (long long)token.int_value);
        }
        printf("\n");

    } while (token.type != TOKEN_EOF && token.type != TOKEN_ERROR);

    printf("\n  Total: %d tokens\n", count);
}

// ===========================================================================
// AST Visualization
// ===========================================================================

static void visualize_ast_node(ASTNode* node, int depth, bool is_last[], int max_depth);

static const char* ast_type_name(ASTNodeType type) {
    switch (type) {
        case AST_NUMBER: return "NUMBER";
        case AST_VARIABLE: return "VARIABLE";
        case AST_BINARY: return "BINARY";
        case AST_UNARY: return "UNARY";
        case AST_ASSIGNMENT: return "ASSIGN";
        case AST_VAR_DECL: return "VAR_DECL";
        case AST_PRINT_STMT: return "PRINT";
        case AST_EXPR_STMT: return "EXPR_STMT";
        case AST_WHILE_STMT: return "WHILE";
        case AST_IF_STMT: return "IF";
        case AST_BREAK_STMT: return "BREAK";
        case AST_CONTINUE_STMT: return "CONTINUE";
        case AST_FUNC_DECL: return "FUNCTION";
        case AST_CALL: return "CALL";
        case AST_RETURN_STMT: return "RETURN";
        case AST_ARRAY_LITERAL: return "ARRAY";
        case AST_INDEX_ACCESS: return "INDEX_GET";
        case AST_INDEX_ASSIGN: return "INDEX_SET";
        case AST_BLOCK: return "BLOCK";
        case AST_PROGRAM: return "PROGRAM";
        default: return "UNKNOWN";
    }
}

static const char* op_to_string(TokType op) {
    switch (op) {
        case TOKEN_PLUS: return "+";
        case TOKEN_MINUS: return "-";
        case TOKEN_STAR: return "*";
        case TOKEN_SLASH: return "/";
        case TOKEN_PERCENT: return "%";
        case TOKEN_EQUAL_EQUAL: return "==";
        case TOKEN_BANG_EQUAL: return "!=";
        case TOKEN_LESS: return "<";
        case TOKEN_LESS_EQUAL: return "<=";
        case TOKEN_GREATER: return ">";
        case TOKEN_GREATER_EQUAL: return ">=";
        case TOKEN_AND: return "&&";
        case TOKEN_OR: return "||";
        case TOKEN_BANG: return "!";
        default: return "?";
    }
}

static void visualize_ast_node(ASTNode* node, int depth, bool is_last[], int max_depth) {
    if (!node || depth >= max_depth) return;

    print_indent(depth, is_last, max_depth);

    switch (node->type) {
        case AST_NUMBER:
            printf("NUMBER: %lld\n", (long long)node->number.value);
            break;

        case AST_VARIABLE:
            printf("VAR: %s\n", node->variable.name);
            break;

        case AST_BINARY:
            printf("BINARY [%s]\n", op_to_string(node->binary.op));
            is_last[depth] = false;
            visualize_ast_node(node->binary.left, depth + 1, is_last, max_depth);
            is_last[depth] = true;
            visualize_ast_node(node->binary.right, depth + 1, is_last, max_depth);
            break;

        case AST_UNARY:
            printf("UNARY [%s]\n", op_to_string(node->unary.op));
            is_last[depth] = true;
            visualize_ast_node(node->unary.operand, depth + 1, is_last, max_depth);
            break;

        case AST_ASSIGNMENT:
            printf("ASSIGN: %s =\n", node->assignment.name);
            is_last[depth] = true;
            visualize_ast_node(node->assignment.value, depth + 1, is_last, max_depth);
            break;

        case AST_VAR_DECL:
            printf("VAR_DECL: %s\n", node->var_decl.name);
            if (node->var_decl.initializer) {
                is_last[depth] = true;
                visualize_ast_node(node->var_decl.initializer, depth + 1, is_last, max_depth);
            }
            break;

        case AST_PRINT_STMT:
            printf("PRINT\n");
            is_last[depth] = true;
            visualize_ast_node(node->print_stmt.expression, depth + 1, is_last, max_depth);
            break;

        case AST_EXPR_STMT:
            printf("EXPR_STMT\n");
            is_last[depth] = true;
            visualize_ast_node(node->expr_stmt.expression, depth + 1, is_last, max_depth);
            break;

        case AST_WHILE_STMT:
            printf("WHILE\n");
            is_last[depth] = false;
            print_indent(depth + 1, is_last, max_depth);
            printf("condition:\n");
            is_last[depth + 1] = true;
            visualize_ast_node(node->while_stmt.condition, depth + 2, is_last, max_depth);
            is_last[depth] = true;
            print_indent(depth + 1, is_last, max_depth);
            printf("body:\n");
            is_last[depth + 1] = true;
            visualize_ast_node(node->while_stmt.body, depth + 2, is_last, max_depth);
            break;

        case AST_IF_STMT:
            printf("IF\n");
            is_last[depth] = false;
            print_indent(depth + 1, is_last, max_depth);
            printf("condition:\n");
            visualize_ast_node(node->if_stmt.condition, depth + 2, is_last, max_depth);
            print_indent(depth + 1, is_last, max_depth);
            printf("then:\n");
            visualize_ast_node(node->if_stmt.then_branch, depth + 2, is_last, max_depth);
            if (node->if_stmt.else_branch) {
                is_last[depth] = true;
                print_indent(depth + 1, is_last, max_depth);
                printf("else:\n");
                visualize_ast_node(node->if_stmt.else_branch, depth + 2, is_last, max_depth);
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
                printf("%s%s", node->func_decl.params[i],
                       i < node->func_decl.param_count - 1 ? ", " : "");
            }
            printf(")\n");
            is_last[depth] = true;
            visualize_ast_node(node->func_decl.body, depth + 1, is_last, max_depth);
            break;

        case AST_CALL:
            printf("CALL: %s()\n", node->call.name);
            for (int i = 0; i < node->call.arg_count; i++) {
                is_last[depth] = (i == node->call.arg_count - 1);
                visualize_ast_node(node->call.arguments[i], depth + 1, is_last, max_depth);
            }
            break;

        case AST_RETURN_STMT:
            printf("RETURN\n");
            if (node->return_stmt.value) {
                is_last[depth] = true;
                visualize_ast_node(node->return_stmt.value, depth + 1, is_last, max_depth);
            }
            break;

        case AST_ARRAY_LITERAL:
            printf("ARRAY [%d elements]\n", node->array_literal.count);
            for (int i = 0; i < node->array_literal.count; i++) {
                is_last[depth] = (i == node->array_literal.count - 1);
                visualize_ast_node(node->array_literal.elements[i], depth + 1, is_last, max_depth);
            }
            break;

        case AST_INDEX_ACCESS:
            printf("INDEX_GET\n");
            is_last[depth] = false;
            visualize_ast_node(node->index_access.array, depth + 1, is_last, max_depth);
            is_last[depth] = true;
            visualize_ast_node(node->index_access.index, depth + 1, is_last, max_depth);
            break;

        case AST_INDEX_ASSIGN:
            printf("INDEX_SET\n");
            is_last[depth] = false;
            visualize_ast_node(node->index_assign.array, depth + 1, is_last, max_depth);
            visualize_ast_node(node->index_assign.index, depth + 1, is_last, max_depth);
            is_last[depth] = true;
            visualize_ast_node(node->index_assign.value, depth + 1, is_last, max_depth);
            break;

        case AST_BLOCK:
            printf("BLOCK (%d stmts)\n", node->block.count);
            for (int i = 0; i < node->block.count; i++) {
                is_last[depth] = (i == node->block.count - 1);
                visualize_ast_node(node->block.statements[i], depth + 1, is_last, max_depth);
            }
            break;

        case AST_PROGRAM:
            printf("PROGRAM (%d stmts)\n", node->program.count);
            for (int i = 0; i < node->program.count; i++) {
                is_last[depth] = (i == node->program.count - 1);
                visualize_ast_node(node->program.statements[i], depth + 1, is_last, max_depth);
            }
            break;

        default:
            printf("<%s>\n", ast_type_name(node->type));
    }
}

void visualize_ast_tree(ASTNode* node) {
    print_section_header("ABSTRACT SYNTAX TREE", 60);

    bool is_last[64] = {0};
    visualize_ast_node(node, 0, is_last, 64);
    printf("\n");
}

// ===========================================================================
// Bytecode Visualization
// ===========================================================================

void visualize_bytecode(uint8_t* code, int size, FunctionTable* func_table) {
    print_section_header("BYTECODE", 60);

    printf("  %4s  %-14s  %-20s  %s\n", "ADDR", "OPCODE", "OPERANDS", "DESCRIPTION");
    printf("  ");
    for (int i = 0; i < 56; i++) printf("-");
    printf("\n");

    int i = 0;
    while (i < size) {
        uint8_t op = code[i];
        int start_addr = i;

        printf("  %04X  ", start_addr);

        switch (op) {
            case OP_PUSH: {
                int64_t val = *(int64_t*)(&code[i + 1]);
                printf("%-14s  %-20lld  Push value onto stack\n", "PUSH", (long long)val);
                i += 9;
                break;
            }
            case OP_POP:
                printf("%-14s  %-20s  Discard top of stack\n", "POP", "");
                i++;
                break;
            case OP_DUP:
                printf("%-14s  %-20s  Duplicate top\n", "DUP", "");
                i++;
                break;
            case OP_ADD:
                printf("%-14s  %-20s  Pop 2, push sum\n", "ADD", "");
                i++;
                break;
            case OP_SUB:
                printf("%-14s  %-20s  Pop 2, push difference\n", "SUB", "");
                i++;
                break;
            case OP_MUL:
                printf("%-14s  %-20s  Pop 2, push product\n", "MUL", "");
                i++;
                break;
            case OP_DIV:
                printf("%-14s  %-20s  Pop 2, push quotient\n", "DIV", "");
                i++;
                break;
            case OP_MOD:
                printf("%-14s  %-20s  Pop 2, push remainder\n", "MOD", "");
                i++;
                break;
            case OP_NEG:
                printf("%-14s  %-20s  Negate top\n", "NEG", "");
                i++;
                break;
            case OP_NOT:
                printf("%-14s  %-20s  Logical NOT top\n", "NOT", "");
                i++;
                break;
            case OP_EQ:
                printf("%-14s  %-20s  Pop 2, push (a == b)\n", "EQ", "");
                i++;
                break;
            case OP_LT:
                printf("%-14s  %-20s  Pop 2, push (a < b)\n", "LT", "");
                i++;
                break;
            case OP_GT:
                printf("%-14s  %-20s  Pop 2, push (a > b)\n", "GT", "");
                i++;
                break;
            case OP_JMP: {
                int32_t offset = *(int32_t*)(&code[i + 1]);
                int target = i + 5 + offset;
                char operand[32];
                snprintf(operand, sizeof(operand), "%+d (-> %04X)", offset, target);
                printf("%-14s  %-20s  Jump unconditionally\n", "JMP", operand);
                i += 5;
                break;
            }
            case OP_JMP_IF_FALSE: {
                int32_t offset = *(int32_t*)(&code[i + 1]);
                int target = i + 5 + offset;
                char operand[32];
                snprintf(operand, sizeof(operand), "%+d (-> %04X)", offset, target);
                printf("%-14s  %-20s  Jump if top == 0\n", "JMP_IF_FALSE", operand);
                i += 5;
                break;
            }
            case OP_LOAD_LOCAL: {
                uint8_t slot = code[i + 1];
                char operand[32];
                snprintf(operand, sizeof(operand), "slot %d", slot);
                printf("%-14s  %-20s  Push locals[%d]\n", "LOAD_LOCAL", operand, slot);
                i += 2;
                break;
            }
            case OP_STORE_LOCAL: {
                uint8_t slot = code[i + 1];
                char operand[32];
                snprintf(operand, sizeof(operand), "slot %d", slot);
                printf("%-14s  %-20s  Pop to locals[%d]\n", "STORE_LOCAL", operand, slot);
                i += 2;
                break;
            }
            case OP_CALL: {
                uint8_t arity = code[i + 1];
                int32_t addr = *(int32_t*)(&code[i + 2]);
                char operand[32];
                // Try to find function name
                const char* fname = "?";
                if (func_table) {
                    for (int f = 0; f < func_table->count; f++) {
                        if (func_table->functions[f].bytecode_offset == addr) {
                            fname = func_table->functions[f].name;
                            break;
                        }
                    }
                }
                snprintf(operand, sizeof(operand), "%s(%d args)", fname, arity);
                printf("%-14s  %-20s  Call function at %04X\n", "CALL", operand, addr);
                i += 6;
                break;
            }
            case OP_RETURN:
                printf("%-14s  %-20s  Return from function\n", "RETURN", "");
                i++;
                break;
            case OP_NEW_ARRAY: {
                uint8_t count = code[i + 1];
                char operand[32];
                snprintf(operand, sizeof(operand), "%d elements", count);
                printf("%-14s  %-20s  Create array from stack\n", "NEW_ARRAY", operand);
                i += 2;
                break;
            }
            case OP_ARRAY_GET:
                printf("%-14s  %-20s  arr[idx] -> value\n", "ARRAY_GET", "");
                i++;
                break;
            case OP_ARRAY_SET:
                printf("%-14s  %-20s  arr[idx] = value\n", "ARRAY_SET", "");
                i++;
                break;
            case OP_ARRAY_LEN:
                printf("%-14s  %-20s  Push array length\n", "ARRAY_LEN", "");
                i++;
                break;
            case OP_PRINT:
                printf("%-14s  %-20s  Pop and print\n", "PRINT", "");
                i++;
                break;
            case OP_HALT:
                printf("%-14s  %-20s  Stop execution\n", "HALT", "");
                i++;
                break;
            default:
                printf("%-14s  %-20d  Unknown opcode\n", "???", op);
                i++;
        }
    }

    printf("\n  Total: %d bytes\n", size);
}

// ===========================================================================
// Execution Visualization
// ===========================================================================

static void print_stack(VM* vm, int max_show) {
    printf("  Stack: [");
    int start = vm->stack_top > max_show ? vm->stack_top - max_show : 0;
    if (start > 0) printf("..., ");
    for (int i = start; i < vm->stack_top; i++) {
        printf("%lld", (long long)vm->stack[i]);
        if (i < vm->stack_top - 1) printf(", ");
    }
    printf("]");
    if (vm->stack_top == 0) printf(" (empty)");
    printf("\n");
}

static void print_locals(VM* vm, int max_show) {
    printf("  Locals: {");
    int shown = 0;
    for (int i = 0; i < max_show && shown < 8; i++) {
        if (vm->locals[vm->frame_base + i] != 0 || i < 4) {
            if (shown > 0) printf(", ");
            printf("[%d]=%lld", i, (long long)vm->locals[vm->frame_base + i]);
            shown++;
        }
    }
    printf("}\n");
}

void visualize_execution(VM* vm, int max_steps) {
    print_section_header("EXECUTION TRACE", 60);

    printf("  Step-by-step execution (max %d steps):\n\n", max_steps > 0 ? max_steps : 9999);

    int step = 0;
    while (step < max_steps || max_steps == 0) {
        if (vm->ip >= MAX_CODE) break;

        uint8_t op = vm->code[vm->ip];
        if (op == OP_HALT) {
            printf("  [%04d] %04X: HALT\n", step, vm->ip);
            printf("\n  Execution complete.\n");
            break;
        }

        // Print step header
        printf("  [%04d] IP=%04X  ", step, vm->ip);

        // Decode and print instruction
        switch (op) {
            case OP_PUSH: {
                int64_t val = *(int64_t*)(&vm->code[vm->ip + 1]);
                printf("PUSH %lld\n", (long long)val);
                break;
            }
            case OP_POP: printf("POP\n"); break;
            case OP_DUP: printf("DUP\n"); break;
            case OP_ADD: printf("ADD\n"); break;
            case OP_SUB: printf("SUB\n"); break;
            case OP_MUL: printf("MUL\n"); break;
            case OP_DIV: printf("DIV\n"); break;
            case OP_MOD: printf("MOD\n"); break;
            case OP_NEG: printf("NEG\n"); break;
            case OP_NOT: printf("NOT\n"); break;
            case OP_EQ: printf("EQ\n"); break;
            case OP_LT: printf("LT\n"); break;
            case OP_GT: printf("GT\n"); break;
            case OP_JMP: {
                int32_t offset = *(int32_t*)(&vm->code[vm->ip + 1]);
                printf("JMP %+d\n", offset);
                break;
            }
            case OP_JMP_IF_FALSE: {
                int32_t offset = *(int32_t*)(&vm->code[vm->ip + 1]);
                printf("JMP_IF_FALSE %+d (top=%lld)\n", offset,
                       vm->stack_top > 0 ? (long long)vm->stack[vm->stack_top - 1] : 0);
                break;
            }
            case OP_LOAD_LOCAL: {
                uint8_t slot = vm->code[vm->ip + 1];
                printf("LOAD_LOCAL %d (=%lld)\n", slot,
                       (long long)vm->locals[vm->frame_base + slot]);
                break;
            }
            case OP_STORE_LOCAL: {
                uint8_t slot = vm->code[vm->ip + 1];
                printf("STORE_LOCAL %d\n", slot);
                break;
            }
            case OP_CALL: {
                uint8_t arity = vm->code[vm->ip + 1];
                int32_t addr = *(int32_t*)(&vm->code[vm->ip + 2]);
                printf("CALL arity=%d addr=%04X\n", arity, addr);
                break;
            }
            case OP_RETURN: printf("RETURN\n"); break;
            case OP_NEW_ARRAY: {
                uint8_t count = vm->code[vm->ip + 1];
                printf("NEW_ARRAY %d\n", count);
                break;
            }
            case OP_ARRAY_GET: printf("ARRAY_GET\n"); break;
            case OP_ARRAY_SET: printf("ARRAY_SET\n"); break;
            case OP_ARRAY_LEN: printf("ARRAY_LEN\n"); break;
            case OP_PRINT: printf("PRINT\n"); break;
            case OP_HALT: printf("HALT\n"); break;
            default: printf("??? (%d)\n", op); break;
        }

        // Execute one instruction manually
        uint8_t instruction = vm->code[vm->ip++];

        switch (instruction) {
            case OP_PUSH: {
                int64_t value = *(int64_t*)(&vm->code[vm->ip]);
                vm->ip += 8;
                vm->stack[vm->stack_top++] = value;
                break;
            }
            case OP_POP:
                vm->stack_top--;
                break;
            case OP_DUP: {
                int64_t value = vm->stack[vm->stack_top - 1];
                vm->stack[vm->stack_top++] = value;
                break;
            }
            case OP_ADD: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = a + b;
                break;
            }
            case OP_SUB: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = a - b;
                break;
            }
            case OP_MUL: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = a * b;
                break;
            }
            case OP_DIV: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = a / b;
                break;
            }
            case OP_MOD: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = a % b;
                break;
            }
            case OP_NEG:
                vm->stack[vm->stack_top - 1] = -vm->stack[vm->stack_top - 1];
                break;
            case OP_NOT: {
                int64_t value = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = !value;
                break;
            }
            case OP_EQ: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = (a == b) ? 1 : 0;
                break;
            }
            case OP_LT: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = (a < b) ? 1 : 0;
                break;
            }
            case OP_GT: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = (a > b) ? 1 : 0;
                break;
            }
            case OP_JMP: {
                int32_t offset = *(int32_t*)(&vm->code[vm->ip]);
                vm->ip += 4;
                vm->ip += offset;
                break;
            }
            case OP_JMP_IF_FALSE: {
                int32_t offset = *(int32_t*)(&vm->code[vm->ip]);
                vm->ip += 4;
                int64_t condition = vm->stack[vm->stack_top - 1];
                if (!condition) {
                    vm->ip += offset;
                }
                break;
            }
            case OP_LOAD_LOCAL: {
                uint8_t local_idx = vm->code[vm->ip++];
                vm->stack[vm->stack_top++] = vm->locals[vm->frame_base + local_idx];
                break;
            }
            case OP_STORE_LOCAL: {
                uint8_t local_idx = vm->code[vm->ip++];
                vm->locals[vm->frame_base + local_idx] = vm->stack[--vm->stack_top];
                break;
            }
            case OP_CALL: {
                uint8_t arity = vm->code[vm->ip++];
                int32_t func_addr = *(int32_t*)(&vm->code[vm->ip]);
                vm->ip += 4;
                CallFrame* frame = &vm->frames[vm->frame_count++];
                frame->return_ip = vm->ip;
                frame->frame_base = vm->frame_base;
                int new_base = vm->frame_base + MAX_LOCALS / MAX_FRAMES;
                vm->frame_base = new_base;
                for (int i = arity - 1; i >= 0; i--) {
                    vm->locals[vm->frame_base + i] = vm->stack[--vm->stack_top];
                }
                vm->ip = func_addr;
                break;
            }
            case OP_RETURN: {
                int64_t return_value = vm->stack[--vm->stack_top];
                if (vm->frame_count == 0) {
                    vm->stack[vm->stack_top++] = return_value;
                    goto done;
                }
                CallFrame* frame = &vm->frames[--vm->frame_count];
                vm->ip = frame->return_ip;
                vm->frame_base = frame->frame_base;
                vm->stack[vm->stack_top++] = return_value;
                break;
            }
            case OP_NEW_ARRAY: {
                uint8_t count = vm->code[vm->ip++];
                ArrayObject* arr = malloc(sizeof(ArrayObject));
                arr->length = count;
                arr->data = malloc(sizeof(int64_t) * count);
                for (int i = count - 1; i >= 0; i--) {
                    arr->data[i] = vm->stack[--vm->stack_top];
                }
                int arr_idx = vm->heap.count;
                vm->heap.arrays[vm->heap.count++] = arr;
                vm->stack[vm->stack_top++] = arr_idx;
                break;
            }
            case OP_ARRAY_GET: {
                int64_t index = vm->stack[--vm->stack_top];
                int64_t arr_idx = vm->stack[--vm->stack_top];
                ArrayObject* arr = vm->heap.arrays[arr_idx];
                vm->stack[vm->stack_top++] = arr->data[index];
                break;
            }
            case OP_ARRAY_SET: {
                int64_t value = vm->stack[--vm->stack_top];
                int64_t index = vm->stack[--vm->stack_top];
                int64_t arr_idx = vm->stack[--vm->stack_top];
                ArrayObject* arr = vm->heap.arrays[arr_idx];
                arr->data[index] = value;
                break;
            }
            case OP_ARRAY_LEN: {
                int64_t arr_idx = vm->stack[--vm->stack_top];
                ArrayObject* arr = vm->heap.arrays[arr_idx];
                vm->stack[vm->stack_top++] = arr->length;
                break;
            }
            case OP_PRINT: {
                int64_t value = vm->stack[--vm->stack_top];
                printf("           >>> OUTPUT: %lld\n", (long long)value);
                break;
            }
            case OP_HALT:
                goto done;
        }

        // Print state after instruction
        print_stack(vm, 8);
        print_locals(vm, 8);
        printf("\n");

        step++;
    }

done:
    if (step >= max_steps && max_steps > 0) {
        printf("\n  (Reached max steps limit)\n");
    }
}

// ===========================================================================
// Full Pipeline Visualization
// ===========================================================================

void visualize_full(const char* source, VisualizationOptions* options) {
    printf("\n");
    printf("+============================================================+\n");
    printf("|              VISUALIZATION MODE                            |\n");
    printf("+============================================================+\n");

    // 1. Tokenization
    if (options->show_tokens) {
        visualize_tokens(source);
    }

    // 2. Parsing
    Lexer lexer;
    lexer_init(&lexer, source);
    Parser parser;
    parser_init(&parser, &lexer);
    ASTNode* ast = parse(&parser);

    if (parser.had_error) {
        printf("\nParsing failed - cannot continue visualization.\n");
        free_ast(ast);
        return;
    }

    if (options->show_ast) {
        visualize_ast_tree(ast);
    }

    // 3. Compilation
    int code_size;
    FunctionTable func_table;
    uint8_t* bytecode = compile(ast, &code_size, &func_table);
    free_ast(ast);

    if (!bytecode) {
        printf("\nCompilation failed - cannot continue visualization.\n");
        return;
    }

    if (options->show_bytecode) {
        visualize_bytecode(bytecode, code_size, &func_table);
    }

    // 4. Execution
    if (options->show_execution) {
        VM vm;
        vm_init(&vm, bytecode, code_size);
        visualize_execution(&vm, options->max_exec_steps > 0 ? options->max_exec_steps : 100);
        vm_free(&vm);
    }

    free(bytecode);

    printf("\n+============================================================+\n");
    printf("|              END VISUALIZATION                             |\n");
    printf("+============================================================+\n\n");
}
