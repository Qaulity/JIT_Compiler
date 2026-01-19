/*
 * JIT.H - Just-In-Time Compiler (Bytecode → x86-64 Native Code)
 *
 * The JIT compiler is the crown jewel of this project. It translates frequently-
 * executed bytecode (hot loops) into native x86-64 machine code that runs directly
 * on the CPU, providing 10-100x speedup over interpretation.
 *
 * JIT compilation strategy:
 *   1. Profile: VM tracks how many times each loop is executed
 *   2. Detect: When execution count exceeds threshold (100 iterations), mark as "hot"
 *   3. Compile: Translate bytecode loop to x86-64 machine code
 *   4. Execute: Replace interpreted execution with direct native code execution
 *   5. Profit: Subsequent iterations run at native CPU speed!
 *
 * This is the same approach used by:
 *   - JavaScript engines (V8, SpiderMonkey, JavaScriptCore)
 *   - Java HotSpot JVM
 *   - PyPy (Python JIT)
 *   - LuaJIT
 */

#ifndef JIT_H
#define JIT_H

#include "compiler.h"
#include "vm.h"
#include <stdint.h>
#include <stdbool.h>

#define JIT_THRESHOLD 100        // Compile after this many loop iterations
#define MAX_JIT_FUNCTIONS 256    // Maximum number of compiled functions

/**
 * JITBuffer - Executable memory buffer for native code
 *
 * This is NOT normal heap memory. It's allocated with special permissions
 * (PROT_EXEC on Unix, PAGE_EXECUTE_READWRITE on Windows) that allow the
 * CPU to execute it as machine code.
 *
 * Security note: Self-modifying code and executable heaps are often flagged
 * by antivirus software. This is legitimate JIT compilation, not malware!
 */
typedef struct {
    uint8_t* code;     // Executable memory region (allocated via mmap/VirtualAlloc)
    int capacity;      // Total size in bytes
    int offset;        // Current write position
} JITBuffer;

/**
 * JITFunction - Metadata for a compiled native function
 *
 * Tracks where in bytecode this function starts, where the compiled
 * native code lives, and how many times it's been executed (for metrics).
 */
typedef struct {
    int bytecode_offset;   // Where in bytecode this function starts
    void* native_code;     // Pointer to compiled x86-64 code
    int execution_count;   // Number of times executed (for statistics)
    int bytecode_length;   // Length of bytecode that was compiled
} JITFunction;

/**
 * JITCompiler - State for the JIT compilation engine
 *
 * Manages the executable memory buffer and tracks all compiled functions.
 * The JIT compiler is stateful: it accumulates compiled code in a single
 * executable buffer as hot loops are discovered.
 */
typedef struct {
    JITBuffer buffer;                      // Executable memory for native code
    JITFunction functions[MAX_JIT_FUNCTIONS];  // Compiled functions
    int function_count;                    // Number of compiled functions
} JITCompiler;

/**
 * X64Register - x86-64 general-purpose registers
 *
 * These are the 16 general-purpose 64-bit registers in x86-64.
 * The JIT compiler manually encodes instructions using these registers.
 *
 * Register usage in the JIT:
 *   RAX - Primary accumulator (scratch register)
 *   RBX - Stack top pointer (managed by JIT)
 *   RCX - Secondary scratch register
 *   RDX - Used in division operations
 *   R12 - Locals array pointer (callee-saved)
 *   R13 - Stack array pointer (callee-saved)
 *   R14 - Stack top pointer address (callee-saved)
 *   RBP, RSP - Stack frame base and pointer
 */
typedef enum {
    RAX = 0, RCX = 1, RDX = 2, RBX = 3,   // Original x86 registers
    RSP = 4, RBP = 5, RSI = 6, RDI = 7,   // Extended registers
    R8  = 8, R9  = 9, R10 = 10, R11 = 11, // New in x86-64
    R12 = 12, R13 = 13, R14 = 14, R15 = 15
} X64Register;

/**
 * JITFunction_t - Function pointer type for compiled native code
 *
 * Compiled functions follow the Windows x64 calling convention:
 *   RCX = locals array pointer
 *   RDX = stack array pointer
 *   R8  = stack top pointer address
 *   Return value in RAX (currently unused)
 *
 * The compiled code can directly manipulate the VM's locals and stack,
 * providing seamless integration between interpreted and compiled code.
 */
typedef int64_t (*JITFunction_t)(int64_t* locals, int64_t* stack, int* stack_top);

/**
 * Initialize the JIT compiler
 * @param jit - JIT compiler to initialize
 *
 * Allocates executable memory (1MB) where compiled code will be written.
 */
void jit_init(JITCompiler* jit);

/**
 * Free JIT compiler resources
 * @param jit - JIT compiler to clean up
 *
 * Releases executable memory back to the OS.
 */
void jit_free(JITCompiler* jit);

/**
 * Compile a bytecode loop to native x86-64 code
 * @param jit - JIT compiler
 * @param bytecode - Bytecode array
 * @param start - Starting bytecode offset
 * @param end - Ending bytecode offset
 * @return Function pointer to compiled native code
 *
 * Emits x86-64 machine code that performs the same operations as the
 * bytecode, but runs directly on the CPU without interpretation overhead.
 */
JITFunction_t jit_compile_loop(JITCompiler* jit, uint8_t* bytecode, int start, int end);

/**
 * Execute bytecode with JIT compilation enabled
 * @param vm - VM to run
 * @param jit - JIT compiler to use
 *
 * This is an enhanced version of vm_run() that profiles execution and
 * automatically JIT-compiles hot loops. When a loop exceeds the threshold,
 * it's compiled to native code, and subsequent iterations use the fast path.
 *
 * Performance: Typical speedups of 10-100x for numeric loops!
 */
void vm_run_with_jit(VM* vm, JITCompiler* jit);

#endif
