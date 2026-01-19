/*
 * COMPILER.H - Bytecode Compilation
 *
 * The compiler translates the Abstract Syntax Tree into bytecode, a compact
 * intermediate representation that the VM can execute. This stage performs
 * semantic analysis (variable resolution) and generates a linear sequence
 * of stack-based instructions.
 *
 * Pipeline: AST → [Compiler] → Bytecode → [VM/JIT] → Execution
 */

#ifndef COMPILER_H
#define COMPILER_H

#include "parser.h"
#include <stdint.h>

/**
 * OpCode - Virtual machine instruction set
 *
 * These are the instructions the stack-based virtual machine understands.
 * Each instruction manipulates the value stack or controls program flow.
 *
 * Instruction format:
 *   - Most instructions are 1 byte
 *   - OP_PUSH is followed by 8 bytes (int64_t value)
 *   - OP_LOAD/STORE_LOCAL followed by 1 byte (local variable index)
 *   - OP_JMP/OP_JMP_IF_FALSE followed by 4 bytes (int32_t offset)
 */
typedef enum {
    // Stack manipulation
    OP_PUSH,           // Push 8-byte constant onto stack
    OP_POP,            // Pop and discard top value
    OP_DUP,            // Duplicate top of stack

    // Arithmetic operations (pop two values, push result)
    OP_ADD,            // Addition: a + b
    OP_SUB,            // Subtraction: a - b
    OP_MUL,            // Multiplication: a * b
    OP_DIV,            // Division: a / b (integer division)
    OP_MOD,            // Modulo: a % b
    OP_NEG,            // Negation: -a (unary)

    // Logical operations
    OP_NOT,            // Logical NOT: !a (0 becomes 1, non-zero becomes 0)

    // Comparison operations (pop two values, push 1 or 0)
    OP_EQ,             // Equal: a == b
    OP_LT,             // Less than: a < b
    OP_GT,             // Greater than: a > b

    // Control flow
    OP_JMP,            // Unconditional jump (relative offset)
    OP_JMP_IF_FALSE,   // Jump if top of stack is 0 (pops value)

    // Variable operations
    OP_LOAD_LOCAL,     // Push local variable onto stack (1-byte index follows)
    OP_STORE_LOCAL,    // Pop stack into local variable (1-byte index follows)

    // I/O
    OP_PRINT,          // Pop and print top of stack

    // Function operations
    OP_CALL,           // Call function (1-byte arity + 4-byte address)
    OP_RETURN,         // Return from function

    // Array operations
    OP_NEW_ARRAY,      // Create array from N stack values (1-byte count)
    OP_ARRAY_GET,      // Get element: [array, index] -> [value]
    OP_ARRAY_SET,      // Set element: [array, index, value] -> []
    OP_ARRAY_LEN,      // Get array length: [array] -> [length]

    // Execution control
    OP_HALT            // Stop execution
} OpCode;

/**
 * FunctionInfo - Metadata about a compiled function
 */
typedef struct {
    char* name;              // Function name
    int arity;               // Number of parameters
    int bytecode_offset;     // Where the function starts in bytecode
} FunctionInfo;

#define MAX_FUNCTIONS 64

/**
 * FunctionTable - Registry of all functions in the program
 */
typedef struct {
    FunctionInfo functions[MAX_FUNCTIONS];
    int count;
} FunctionTable;

/**
 * BytecodeBuilder - Dynamic buffer for building bytecode
 *
 * Manages a growing byte array for emitting bytecode instructions.
 * The builder automatically grows the buffer as needed (similar to
 * std::vector in C++ or ArrayList in Java).
 */
typedef struct {
    uint8_t* code;     // Dynamic array of bytecode bytes
    int capacity;      // Allocated size in bytes
    int count;         // Current number of bytes used
} BytecodeBuilder;

#define MAX_LOCALS 256  // Maximum variables in scope at once

/**
 * Local - Represents a local variable during compilation
 *
 * Tracks variable name, scope depth, and initialization state.
 * Initialization tracking catches errors like:
 *   var x = x + 1;  // Error: reading x in its own initializer
 */
typedef struct {
    char* name;        // Variable name (heap-allocated)
    int depth;         // Scope depth (0=global, 1+=nested blocks)
    bool initialized;  // True after initialization completes
} Local;

/**
 * SymbolTable - Tracks variables and their scopes during compilation
 *
 * Implements a simple linear-scan symbol table for local variables.
 * Variables are looked up from end to start (most recent first) to
 * implement proper shadowing: inner scopes can shadow outer scopes.
 *
 * Example:
 *   var x = 1;      // depth=0, locals[0]
 *   {
 *       var x = 2;  // depth=1, locals[1] (shadows outer x)
 *       var y = 3;  // depth=1, locals[2]
 *   }
 *   // After exiting block: locals[1] and locals[2] are popped
 */
typedef struct {
    Local locals[MAX_LOCALS];  // Array of all active local variables
    int local_count;           // Number of locals in use
    int scope_depth;           // Current nesting depth (0=top level)
} SymbolTable;

// Bytecode builder functions
void builder_init(BytecodeBuilder* b);
void emit_byte(BytecodeBuilder* b, uint8_t byte);
void emit_op(BytecodeBuilder* b, OpCode op);
void emit_constant(BytecodeBuilder* b, int64_t value);
int get_offset(BytecodeBuilder* b);
int emit_jump(BytecodeBuilder* b, OpCode jmp_op);
void patch_jump(BytecodeBuilder* b, int offset, int target);
void emit_loop(BytecodeBuilder* b, int loop_start);

// Symbol table functions
void symbol_table_init(SymbolTable* table);
int add_local(SymbolTable* table, const char* name);
int resolve_local(SymbolTable* table, const char* name);
void mark_initialized(SymbolTable* table);
void begin_scope(SymbolTable* table);
void end_scope(SymbolTable* table, BytecodeBuilder* builder);

/**
 * Compile an AST to bytecode
 * @param ast - Root AST node (must be AST_PROGRAM type)
 * @param code_size - Output parameter: receives the bytecode size in bytes
 * @param func_table - Output parameter: receives the function table (can be NULL)
 * @return Dynamically allocated bytecode array (caller must free), or NULL on error
 *
 * This is the main entry point for compilation. It walks the entire AST
 * and generates a linear sequence of bytecode instructions.
 */
uint8_t* compile(ASTNode* ast, int* code_size, FunctionTable* func_table);

/**
 * Disassemble bytecode and print in human-readable format (for debugging)
 * @param code - Bytecode array
 * @param size - Size in bytes
 *
 * Prints each instruction with its offset and operands. Example:
 *   0000 OP_PUSH 42
 *   0009 OP_PUSH 10
 *   0018 OP_ADD
 *   0019 OP_PRINT
 *   0020 OP_HALT
 */
void disassemble(uint8_t* code, int size);

/**
 * Convert an opcode to its string name (for debugging)
 * @param op - Opcode to convert
 * @return String representation (e.g., "PUSH", "ADD", "JMP")
 */
const char* opcode_name(OpCode op);

#endif
