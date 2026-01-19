/*
 * DEBUG.H - Interactive Debugger
 *
 * Provides step-by-step debugging capabilities:
 *   - Breakpoints at source lines
 *   - Single-step execution
 *   - Variable inspection
 *   - Stack examination
 */

#ifndef DEBUG_H
#define DEBUG_H

#include "vm.h"
#include "compiler.h"
#include <stdbool.h>

#define MAX_BREAKPOINTS 64
#define MAX_SOURCE_LINES 1024

/**
 * SourceMapEntry - Maps bytecode offset to source line
 */
typedef struct {
    int bytecode_offset;
    int source_line;
} SourceMapEntry;

/**
 * SourceMap - Maps between bytecode and source lines
 */
typedef struct {
    SourceMapEntry entries[MAX_SOURCE_LINES];
    int count;
} SourceMap;

/**
 * VariableInfo - Information about a local variable for debugging
 */
typedef struct {
    char* name;
    int slot;
    int scope_depth;
} VariableInfo;

/**
 * DebugInfo - Debug information generated during compilation
 */
typedef struct {
    SourceMap source_map;
    VariableInfo variables[MAX_LOCALS];
    int variable_count;
} DebugInfo;

/**
 * Debugger - Interactive debugger state
 */
typedef struct {
    VM* vm;                          // VM being debugged
    uint8_t* bytecode;               // Bytecode being executed
    int code_size;                   // Size of bytecode

    int breakpoints[MAX_BREAKPOINTS]; // Breakpoint line numbers
    int breakpoint_count;             // Number of breakpoints

    bool step_mode;                   // Single-step mode
    bool running;                     // Debugger is running

    DebugInfo debug_info;             // Debug information from compiler

    char** source_lines;              // Source code split by lines
    int source_line_count;            // Number of source lines

    FunctionTable* func_table;        // Function table for names
} Debugger;

/**
 * Initialize the debugger
 * @param dbg - Debugger to initialize
 * @param source - Source code string
 * @param bytecode - Compiled bytecode
 * @param code_size - Size of bytecode
 * @param debug_info - Debug information from compilation
 * @param func_table - Function table
 */
void debugger_init(Debugger* dbg, const char* source, uint8_t* bytecode,
                   int code_size, DebugInfo* debug_info, FunctionTable* func_table);

/**
 * Free debugger resources
 * @param dbg - Debugger to free
 */
void debugger_free(Debugger* dbg);

/**
 * Run the debugger REPL
 * @param dbg - Debugger state
 */
void debugger_run(Debugger* dbg);

/**
 * Set a breakpoint at a source line
 * @param dbg - Debugger state
 * @param line - Source line number (1-based)
 * @return true if breakpoint was set, false if invalid line
 */
bool debugger_set_breakpoint(Debugger* dbg, int line);

/**
 * Remove a breakpoint at a source line
 * @param dbg - Debugger state
 * @param line - Source line number (1-based)
 * @return true if breakpoint was removed, false if not found
 */
bool debugger_remove_breakpoint(Debugger* dbg, int line);

/**
 * Execute one bytecode instruction
 * @param dbg - Debugger state
 * @return true if execution should continue, false if halted
 */
bool debugger_step(Debugger* dbg);

/**
 * Continue execution until breakpoint or halt
 * @param dbg - Debugger state
 */
void debugger_continue(Debugger* dbg);

/**
 * Print the current source line context
 * @param dbg - Debugger state
 */
void debugger_show_context(Debugger* dbg);

/**
 * Print the value stack
 * @param dbg - Debugger state
 */
void debugger_show_stack(Debugger* dbg);

/**
 * Print local variables
 * @param dbg - Debugger state
 */
void debugger_show_locals(Debugger* dbg);

/**
 * Get the source line for a bytecode offset
 * @param dbg - Debugger state
 * @param offset - Bytecode offset
 * @return Source line number (1-based), or 0 if not found
 */
int debugger_get_line(Debugger* dbg, int offset);

/**
 * Generate debug info during compilation
 * Called by the compiler to record source mappings
 */
void debug_info_init(DebugInfo* info);
void debug_info_add_line(DebugInfo* info, int bytecode_offset, int source_line);
void debug_info_add_variable(DebugInfo* info, const char* name, int slot, int depth);

/**
 * Run a file in debug mode
 * @param filepath - Path to .toy file
 */
void run_debugger(const char* filepath);

#endif
