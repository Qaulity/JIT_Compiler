/*
 * VM.H - Virtual Machine (Bytecode Interpreter)
 *
 * The VM is a stack-based interpreter that executes bytecode instructions.
 * It maintains a value stack for computation and tracks execution statistics
 * for the JIT compiler to use.
 *
 * Execution model:
 *   1. Fetch instruction at IP (instruction pointer)
 *   2. Decode instruction to determine operation
 *   3. Execute operation (manipulate stack, update IP, etc.)
 *   4. Repeat until OP_HALT
 */

#ifndef VM_H
#define VM_H

#include "compiler.h"
#include <stdint.h>

#define STACK_SIZE 1024  // Maximum stack depth
#define MAX_CODE 4096    // Maximum bytecode size (in bytes)
#define MAX_FRAMES 256   // Maximum call stack depth
#define MAX_ARRAYS 1024  // Maximum number of arrays in heap

/**
 * CallFrame - Stack frame for function calls
 *
 * Each function call pushes a new frame that tracks:
 * - Where to return to after the function completes
 * - The base of the local variable space for this call
 */
typedef struct {
    int return_ip;       // IP to return to after function returns
    int frame_base;      // Base index in locals array for this frame
} CallFrame;

/**
 * ArrayObject - Heap-allocated array
 */
typedef struct {
    int64_t* data;       // Array elements
    int length;          // Number of elements
} ArrayObject;

/**
 * Heap - Memory for dynamic allocations (arrays)
 */
typedef struct {
    ArrayObject* arrays[MAX_ARRAYS];  // Array pointers
    int count;                         // Number of arrays allocated
} Heap;

/**
 * VM - Virtual machine state
 *
 * This structure contains all the state needed to execute bytecode:
 * - A value stack for computation
 * - The bytecode array and instruction pointer
 * - Local variable storage
 * - Profiling data for JIT compilation
 *
 * The VM uses a stack-based architecture where all operations work on
 * the stack. For example, to compute 5 + 3:
 *   PUSH 5      -> stack: [5]
 *   PUSH 3      -> stack: [5, 3]
 *   ADD         -> stack: [8]
 */
typedef struct {
    // Value stack for computation
    int64_t stack[STACK_SIZE];  // The operand stack (grows upward)
    int stack_top;               // Index of next free slot (stack size)

    // Program execution state
    uint8_t* code;               // Bytecode array (not owned by VM)
    int ip;                      // Instruction pointer (current bytecode offset)

    // Variable storage
    int64_t locals[MAX_LOCALS];  // Local variables (indexed by bytecode)

    // Call stack for functions
    CallFrame frames[MAX_FRAMES];  // Call frame stack
    int frame_count;               // Number of active frames
    int frame_base;                // Current frame's base in locals array

    // Heap for arrays
    Heap heap;                     // Dynamic memory for arrays

    // Profiling data for JIT compilation
    int* execution_counts;       // Execution count for each bytecode offset
    int* loop_headers;           // Array of loop header offsets (for hot loop detection)
    int loop_header_count;       // Number of detected loop headers
} VM;

/**
 * Initialize the VM with bytecode
 * @param vm - VM to initialize
 * @param bytecode - Bytecode array (must remain valid during execution)
 * @param code_size - Size of bytecode in bytes
 *
 * This scans the bytecode to identify loop headers (targets of backward jumps)
 * for profiling purposes.
 */
void vm_init(VM* vm, uint8_t* bytecode, int code_size);

/**
 * Free VM resources (profiling data)
 * @param vm - VM to clean up
 *
 * Note: Does not free the bytecode array (VM doesn't own it)
 */
void vm_free(VM* vm);

/**
 * Execute bytecode until OP_HALT
 * @param vm - VM to run
 *
 * This is the interpreter main loop. It fetches, decodes, and executes
 * instructions one at a time. Pure interpretation with no JIT.
 */
void vm_run(VM* vm);

#endif
