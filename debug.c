/*
 * DEBUG.C - Interactive Debugger Implementation
 */

#include "debug.h"
#include "lexer.h"
#include "parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ===========================================================================
// Debug Info Functions (called during compilation)
// ===========================================================================

void debug_info_init(DebugInfo* info) {
    info->source_map.count = 0;
    info->variable_count = 0;
}

void debug_info_add_line(DebugInfo* info, int bytecode_offset, int source_line) {
    if (info->source_map.count >= MAX_SOURCE_LINES) return;

    // Only add if different from last entry
    if (info->source_map.count > 0) {
        SourceMapEntry* last = &info->source_map.entries[info->source_map.count - 1];
        if (last->source_line == source_line) return;
    }

    SourceMapEntry* entry = &info->source_map.entries[info->source_map.count++];
    entry->bytecode_offset = bytecode_offset;
    entry->source_line = source_line;
}

void debug_info_add_variable(DebugInfo* info, const char* name, int slot, int depth) {
    if (info->variable_count >= MAX_LOCALS) return;

    VariableInfo* var = &info->variables[info->variable_count++];
    var->name = strdup(name);
    var->slot = slot;
    var->scope_depth = depth;
}

// ===========================================================================
// Source Line Splitting
// ===========================================================================

static char** split_source_lines(const char* source, int* count) {
    // Count lines
    int num_lines = 1;
    for (const char* p = source; *p; p++) {
        if (*p == '\n') num_lines++;
    }

    char** lines = malloc(sizeof(char*) * (num_lines + 1));
    *count = 0;

    const char* start = source;
    const char* p = source;

    while (*p) {
        if (*p == '\n') {
            int len = p - start;
            lines[*count] = malloc(len + 1);
            strncpy(lines[*count], start, len);
            lines[*count][len] = '\0';
            (*count)++;
            start = p + 1;
        }
        p++;
    }

    // Last line (if no trailing newline)
    if (start < p) {
        int len = p - start;
        lines[*count] = malloc(len + 1);
        strncpy(lines[*count], start, len);
        lines[*count][len] = '\0';
        (*count)++;
    }

    return lines;
}

// ===========================================================================
// Debugger Core Functions
// ===========================================================================

void debugger_init(Debugger* dbg, const char* source, uint8_t* bytecode,
                   int code_size, DebugInfo* debug_info, FunctionTable* func_table) {
    dbg->vm = malloc(sizeof(VM));
    vm_init(dbg->vm, bytecode, code_size);

    dbg->bytecode = bytecode;
    dbg->code_size = code_size;

    dbg->breakpoint_count = 0;
    dbg->step_mode = false;
    dbg->running = true;

    if (debug_info) {
        dbg->debug_info = *debug_info;
    } else {
        debug_info_init(&dbg->debug_info);
    }

    dbg->source_lines = split_source_lines(source, &dbg->source_line_count);
    dbg->func_table = func_table;
}

void debugger_free(Debugger* dbg) {
    vm_free(dbg->vm);
    free(dbg->vm);

    for (int i = 0; i < dbg->source_line_count; i++) {
        free(dbg->source_lines[i]);
    }
    free(dbg->source_lines);

    for (int i = 0; i < dbg->debug_info.variable_count; i++) {
        free(dbg->debug_info.variables[i].name);
    }
}

int debugger_get_line(Debugger* dbg, int offset) {
    // Find the source line for this bytecode offset
    // Use the last entry whose offset <= current offset
    int line = 0;
    for (int i = 0; i < dbg->debug_info.source_map.count; i++) {
        if (dbg->debug_info.source_map.entries[i].bytecode_offset <= offset) {
            line = dbg->debug_info.source_map.entries[i].source_line;
        } else {
            break;
        }
    }
    return line;
}

bool debugger_set_breakpoint(Debugger* dbg, int line) {
    if (dbg->breakpoint_count >= MAX_BREAKPOINTS) return false;
    if (line < 1 || line > dbg->source_line_count) return false;

    // Check if already set
    for (int i = 0; i < dbg->breakpoint_count; i++) {
        if (dbg->breakpoints[i] == line) return true;
    }

    dbg->breakpoints[dbg->breakpoint_count++] = line;
    return true;
}

bool debugger_remove_breakpoint(Debugger* dbg, int line) {
    for (int i = 0; i < dbg->breakpoint_count; i++) {
        if (dbg->breakpoints[i] == line) {
            // Remove by shifting
            for (int j = i; j < dbg->breakpoint_count - 1; j++) {
                dbg->breakpoints[j] = dbg->breakpoints[j + 1];
            }
            dbg->breakpoint_count--;
            return true;
        }
    }
    return false;
}

static bool is_breakpoint(Debugger* dbg, int line) {
    for (int i = 0; i < dbg->breakpoint_count; i++) {
        if (dbg->breakpoints[i] == line) return true;
    }
    return false;
}

void debugger_show_context(Debugger* dbg) {
    int current_line = debugger_get_line(dbg, dbg->vm->ip);

    printf("\n");

    // Show 3 lines before and after
    int start = current_line - 3;
    int end = current_line + 3;
    if (start < 1) start = 1;
    if (end > dbg->source_line_count) end = dbg->source_line_count;

    for (int i = start; i <= end; i++) {
        char marker = ' ';
        if (i == current_line) marker = '>';
        if (is_breakpoint(dbg, i)) {
            if (i == current_line) marker = '*';
            else marker = 'B';
        }

        printf("  %c %3d | %s\n", marker, i, dbg->source_lines[i - 1]);
    }
    printf("\n");
}

void debugger_show_stack(Debugger* dbg) {
    printf("  Stack (%d values): [", dbg->vm->stack_top);
    for (int i = 0; i < dbg->vm->stack_top; i++) {
        printf("%lld", (long long)dbg->vm->stack[i]);
        if (i < dbg->vm->stack_top - 1) printf(", ");
    }
    printf("]\n");
}

void debugger_show_locals(Debugger* dbg) {
    printf("  Locals:\n");

    // Show variables by name if we have debug info
    if (dbg->debug_info.variable_count > 0) {
        for (int i = 0; i < dbg->debug_info.variable_count; i++) {
            VariableInfo* var = &dbg->debug_info.variables[i];
            int slot = dbg->vm->frame_base + var->slot;
            printf("    %s = %lld (slot %d)\n",
                   var->name, (long long)dbg->vm->locals[slot], var->slot);
        }
    } else {
        // Fall back to showing slots
        for (int i = 0; i < 8; i++) {
            int slot = dbg->vm->frame_base + i;
            if (dbg->vm->locals[slot] != 0 || i < 4) {
                printf("    [%d] = %lld\n", i, (long long)dbg->vm->locals[slot]);
            }
        }
    }
}

// ===========================================================================
// Single-Step Execution
// ===========================================================================

bool debugger_step(Debugger* dbg) {
    VM* vm = dbg->vm;

    if (vm->ip >= dbg->code_size) return false;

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
                return false;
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
            printf(">>> %lld\n", (long long)value);
            break;
        }
        case OP_HALT:
            return false;
        default:
            fprintf(stderr, "Unknown opcode: %d\n", instruction);
            return false;
    }

    return true;
}

void debugger_continue(Debugger* dbg) {
    int last_line = -1;

    while (dbg->running) {
        int current_line = debugger_get_line(dbg, dbg->vm->ip);

        // Check breakpoint (only trigger once per line)
        if (current_line != last_line && is_breakpoint(dbg, current_line)) {
            printf("[BREAK] Line %d\n", current_line);
            debugger_show_context(dbg);
            return;
        }
        last_line = current_line;

        if (!debugger_step(dbg)) {
            dbg->running = false;
            printf("\n[END] Program completed.\n");
            return;
        }
    }
}

// ===========================================================================
// Debugger REPL
// ===========================================================================

static void print_debugger_help(void) {
    printf("\nDebugger commands:\n");
    printf("  break <line>, b <line>   Set breakpoint at line\n");
    printf("  delete <line>, d <line>  Remove breakpoint at line\n");
    printf("  list, l                  Show breakpoints\n");
    printf("  continue, c              Run until breakpoint\n");
    printf("  step, s                  Execute one instruction\n");
    printf("  next, n                  Step over (same as step for now)\n");
    printf("  print <var>, p <var>     Print variable value\n");
    printf("  stack                    Show value stack\n");
    printf("  locals                   Show local variables\n");
    printf("  where                    Show current location\n");
    printf("  run, r                   Start/restart execution\n");
    printf("  quit, q                  Exit debugger\n");
    printf("  help, h                  Show this help\n");
    printf("\n");
}

void debugger_run(Debugger* dbg) {
    printf("\n");
    printf("+-----------------------------------------+\n");
    printf("|           INTERACTIVE DEBUGGER          |\n");
    printf("+-----------------------------------------+\n");
    printf("\nType 'help' for commands.\n");

    debugger_show_context(dbg);

    char line[256];
    while (1) {
        printf("(debug) ");
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin)) break;

        // Remove newline
        line[strcspn(line, "\n")] = 0;

        // Skip empty lines
        if (line[0] == '\0') continue;

        // Parse command
        char cmd[64] = {0};
        char arg[64] = {0};
        sscanf(line, "%63s %63s", cmd, arg);

        if (strcmp(cmd, "help") == 0 || strcmp(cmd, "h") == 0) {
            print_debugger_help();
        }
        else if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "q") == 0) {
            printf("Exiting debugger.\n");
            break;
        }
        else if (strcmp(cmd, "break") == 0 || strcmp(cmd, "b") == 0) {
            if (arg[0] == '\0') {
                printf("Usage: break <line>\n");
            } else {
                int linenum = atoi(arg);
                if (debugger_set_breakpoint(dbg, linenum)) {
                    printf("Breakpoint set at line %d\n", linenum);
                } else {
                    printf("Invalid line number: %d\n", linenum);
                }
            }
        }
        else if (strcmp(cmd, "delete") == 0 || strcmp(cmd, "d") == 0) {
            if (arg[0] == '\0') {
                printf("Usage: delete <line>\n");
            } else {
                int linenum = atoi(arg);
                if (debugger_remove_breakpoint(dbg, linenum)) {
                    printf("Breakpoint removed at line %d\n", linenum);
                } else {
                    printf("No breakpoint at line %d\n", linenum);
                }
            }
        }
        else if (strcmp(cmd, "list") == 0 || strcmp(cmd, "l") == 0) {
            if (dbg->breakpoint_count == 0) {
                printf("No breakpoints set.\n");
            } else {
                printf("Breakpoints:\n");
                for (int i = 0; i < dbg->breakpoint_count; i++) {
                    printf("  Line %d\n", dbg->breakpoints[i]);
                }
            }
        }
        else if (strcmp(cmd, "continue") == 0 || strcmp(cmd, "c") == 0) {
            if (!dbg->running) {
                printf("Program has ended. Use 'run' to restart.\n");
            } else {
                debugger_continue(dbg);
            }
        }
        else if (strcmp(cmd, "step") == 0 || strcmp(cmd, "s") == 0 ||
                 strcmp(cmd, "next") == 0 || strcmp(cmd, "n") == 0) {
            if (!dbg->running) {
                printf("Program has ended. Use 'run' to restart.\n");
            } else {
                if (!debugger_step(dbg)) {
                    dbg->running = false;
                    printf("[END] Program completed.\n");
                } else {
                    debugger_show_context(dbg);
                }
            }
        }
        else if (strcmp(cmd, "print") == 0 || strcmp(cmd, "p") == 0) {
            if (arg[0] == '\0') {
                printf("Usage: print <var>\n");
            } else {
                // Look up variable by name
                bool found = false;
                for (int i = 0; i < dbg->debug_info.variable_count; i++) {
                    if (strcmp(dbg->debug_info.variables[i].name, arg) == 0) {
                        int slot = dbg->vm->frame_base + dbg->debug_info.variables[i].slot;
                        printf("%s = %lld\n", arg, (long long)dbg->vm->locals[slot]);
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    // Try as slot number
                    int slot = atoi(arg);
                    if (slot >= 0 && slot < MAX_LOCALS) {
                        printf("[%d] = %lld\n", slot, (long long)dbg->vm->locals[dbg->vm->frame_base + slot]);
                    } else {
                        printf("Variable '%s' not found.\n", arg);
                    }
                }
            }
        }
        else if (strcmp(cmd, "stack") == 0) {
            debugger_show_stack(dbg);
        }
        else if (strcmp(cmd, "locals") == 0) {
            debugger_show_locals(dbg);
        }
        else if (strcmp(cmd, "where") == 0) {
            debugger_show_context(dbg);
            printf("  IP: %04X\n", dbg->vm->ip);
            debugger_show_stack(dbg);
        }
        else if (strcmp(cmd, "run") == 0 || strcmp(cmd, "r") == 0) {
            // Reset VM and run
            vm_free(dbg->vm);
            vm_init(dbg->vm, dbg->bytecode, dbg->code_size);
            dbg->running = true;
            printf("Starting program...\n");
            debugger_continue(dbg);
        }
        else {
            printf("Unknown command: %s (type 'help' for commands)\n", cmd);
        }
    }
}

// ===========================================================================
// Main Entry Point
// ===========================================================================

void run_debugger(const char* filepath) {
    // Read source file
    FILE* file = fopen(filepath, "r");
    if (!file) {
        fprintf(stderr, "Could not open file '%s'\n", filepath);
        return;
    }

    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);

    char* source = malloc(size + 1);
    size_t bytes_read = fread(source, 1, size, file);
    source[bytes_read] = '\0';
    fclose(file);

    // Tokenize and parse
    Lexer lexer;
    lexer_init(&lexer, source);
    Parser parser;
    parser_init(&parser, &lexer);
    ASTNode* ast = parse(&parser);

    if (parser.had_error) {
        printf("Parsing failed.\n");
        free_ast(ast);
        free(source);
        return;
    }

    // Compile
    int code_size;
    FunctionTable func_table;
    uint8_t* bytecode = compile(ast, &code_size, &func_table);
    free_ast(ast);

    if (!bytecode) {
        printf("Compilation failed.\n");
        free(source);
        return;
    }

    // Generate simple debug info (line mapping from bytecode offsets)
    // This is a simplified version - proper implementation would be in compiler.c
    DebugInfo debug_info;
    debug_info_init(&debug_info);

    // Create mapping based on bytecode structure
    // For now, estimate: each source line generates ~10 bytes of bytecode
    int lines = 1;
    for (const char* p = source; *p; p++) {
        if (*p == '\n') lines++;
    }

    int bytes_per_line = code_size / (lines > 0 ? lines : 1);
    if (bytes_per_line < 1) bytes_per_line = 1;

    for (int i = 1; i <= lines; i++) {
        debug_info_add_line(&debug_info, (i - 1) * bytes_per_line, i);
    }

    // Initialize debugger
    Debugger dbg;
    debugger_init(&dbg, source, bytecode, code_size, &debug_info, &func_table);

    // Run debugger REPL
    debugger_run(&dbg);

    // Cleanup
    debugger_free(&dbg);
    free(bytecode);
    free(source);
}
