/*
 * VM.C - Stack-Based Virtual Machine Implementation
 *
 * Interprets bytecode using a fetch-decode-execute cycle. Maintains a value
 * stack for computation and profiles execution for JIT compilation.
 *
 * The VM uses a stack-based architecture where all operations work on the stack:
 *   PUSH 5    -> [5]
 *   PUSH 3    -> [5, 3]
 *   ADD       -> [8]
 */

#include "vm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void vm_init(VM* vm, uint8_t* bytecode, int code_size) {
    vm->stack_top = 0;
    vm->code = bytecode;
    vm->ip = 0;
    memset(vm->locals, 0, sizeof(vm->locals));

    // Initialize call frame tracking
    vm->frame_count = 0;
    vm->frame_base = 0;

    // Initialize heap for arrays
    vm->heap.count = 0;

    vm->execution_counts = calloc(MAX_CODE, sizeof(int));
    vm->loop_headers = malloc(sizeof(int) * 64);
    vm->loop_header_count = 0;

    // Detect loop headers by finding backward jump targets (for profiling)
    // A loop header is the target of a backward jump (negative offset)
    for (int i = 0; i < code_size; ) {
        uint8_t op = bytecode[i];
        if (op == OP_JMP) {
            int32_t offset = *(int32_t*)(&bytecode[i + 1]);
            if (offset < 0) {  // Backward jump = loop
                int target = i + 5 + offset;
                vm->loop_headers[vm->loop_header_count++] = target;
            }
            i += 5;
        } else if (op == OP_JMP_IF_FALSE) {
            i += 5;
        } else if (op == OP_PUSH) {
            i += 9;
        } else if (op == OP_LOAD_LOCAL || op == OP_STORE_LOCAL) {
            i += 2;
        } else if (op == OP_CALL) {
            i += 6;  // 1 byte opcode + 1 byte arity + 4 bytes address
        } else if (op == OP_NEW_ARRAY) {
            i += 2;  // 1 byte opcode + 1 byte count
        } else {
            i += 1;
        }
    }
}

void vm_free(VM* vm) {
    free(vm->execution_counts);
    free(vm->loop_headers);

    // Free all arrays in heap
    for (int i = 0; i < vm->heap.count; i++) {
        if (vm->heap.arrays[i]) {
            free(vm->heap.arrays[i]->data);
            free(vm->heap.arrays[i]);
        }
    }
}

/* === Interpreter Main Loop === */

void vm_run(VM* vm) {
    while (1) {
        // Profile loop headers for JIT compilation
        for (int i = 0; i < vm->loop_header_count; i++) {
            if (vm->ip == vm->loop_headers[i]) {
                vm->execution_counts[vm->ip]++;
            }
        }

        // Fetch-decode-execute cycle
        uint8_t instruction = vm->code[vm->ip++];

        switch (instruction) {
            // Stack operations
            case OP_PUSH: {
                int64_t value = *(int64_t*)(&vm->code[vm->ip]);
                vm->ip += 8;  // Skip 8-byte constant
                vm->stack[vm->stack_top++] = value;
                break;
            }

            case OP_POP: {
                vm->stack_top--;  // Discard top value
                break;
            }

            case OP_DUP: {
                int64_t value = vm->stack[vm->stack_top - 1];
                vm->stack[vm->stack_top++] = value;  // Duplicate top
                break;
            }

            // Arithmetic (pop two, push result)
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
                if (b == 0) {
                    fprintf(stderr, "Runtime error: Division by zero\n");
                    exit(1);
                }
                vm->stack[vm->stack_top++] = a / b;
                break;
            }

            case OP_MOD: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                if (b == 0) {
                    fprintf(stderr, "Runtime error: Division by zero\n");
                    exit(1);
                }
                vm->stack[vm->stack_top++] = a % b;
                break;
            }

            case OP_NEG: {
                vm->stack[vm->stack_top - 1] = -vm->stack[vm->stack_top - 1];
                break;
            }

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
                vm->ip += 4;  // Skip past the 4-byte offset
                vm->ip += offset;
                break;
            }

            case OP_JMP_IF_FALSE: {
                int32_t offset = *(int32_t*)(&vm->code[vm->ip]);
                vm->ip += 4;
                // Peek at top of stack without popping (compiler emits separate OP_POP)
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

                // Save current frame state
                if (vm->frame_count >= MAX_FRAMES) {
                    fprintf(stderr, "Runtime error: Call stack overflow\n");
                    exit(1);
                }

                CallFrame* frame = &vm->frames[vm->frame_count++];
                frame->return_ip = vm->ip;
                frame->frame_base = vm->frame_base;

                // Set up new frame base (after current locals)
                // Find the next available slot in locals
                int new_base = vm->frame_base + MAX_LOCALS / MAX_FRAMES;
                vm->frame_base = new_base;

                // Copy arguments from stack to new frame's locals
                for (int i = arity - 1; i >= 0; i--) {
                    vm->locals[vm->frame_base + i] = vm->stack[--vm->stack_top];
                }

                // Jump to function
                vm->ip = func_addr;
                break;
            }

            case OP_RETURN: {
                // Get return value from stack
                int64_t return_value = vm->stack[--vm->stack_top];

                if (vm->frame_count == 0) {
                    // Returning from main - shouldn't happen normally
                    vm->stack[vm->stack_top++] = return_value;
                    return;
                }

                // Restore previous frame
                CallFrame* frame = &vm->frames[--vm->frame_count];
                vm->ip = frame->return_ip;
                vm->frame_base = frame->frame_base;

                // Push return value onto stack
                vm->stack[vm->stack_top++] = return_value;
                break;
            }

            case OP_NEW_ARRAY: {
                uint8_t count = vm->code[vm->ip++];

                if (vm->heap.count >= MAX_ARRAYS) {
                    fprintf(stderr, "Runtime error: Too many arrays\n");
                    exit(1);
                }

                // Allocate array object
                ArrayObject* arr = malloc(sizeof(ArrayObject));
                arr->length = count;
                arr->data = malloc(sizeof(int64_t) * count);

                // Pop elements from stack (in reverse order)
                for (int i = count - 1; i >= 0; i--) {
                    arr->data[i] = vm->stack[--vm->stack_top];
                }

                // Store array in heap and push its index as a "reference"
                int arr_idx = vm->heap.count;
                vm->heap.arrays[vm->heap.count++] = arr;
                vm->stack[vm->stack_top++] = arr_idx;
                break;
            }

            case OP_ARRAY_GET: {
                int64_t index = vm->stack[--vm->stack_top];
                int64_t arr_idx = vm->stack[--vm->stack_top];

                if (arr_idx < 0 || arr_idx >= vm->heap.count) {
                    fprintf(stderr, "Runtime error: Invalid array reference\n");
                    exit(1);
                }

                ArrayObject* arr = vm->heap.arrays[arr_idx];
                if (index < 0 || index >= arr->length) {
                    fprintf(stderr, "Runtime error: Array index out of bounds (index %lld, length %d)\n",
                            (long long)index, arr->length);
                    exit(1);
                }

                vm->stack[vm->stack_top++] = arr->data[index];
                break;
            }

            case OP_ARRAY_SET: {
                int64_t value = vm->stack[--vm->stack_top];
                int64_t index = vm->stack[--vm->stack_top];
                int64_t arr_idx = vm->stack[--vm->stack_top];

                if (arr_idx < 0 || arr_idx >= vm->heap.count) {
                    fprintf(stderr, "Runtime error: Invalid array reference\n");
                    exit(1);
                }

                ArrayObject* arr = vm->heap.arrays[arr_idx];
                if (index < 0 || index >= arr->length) {
                    fprintf(stderr, "Runtime error: Array index out of bounds (index %lld, length %d)\n",
                            (long long)index, arr->length);
                    exit(1);
                }

                arr->data[index] = value;
                break;
            }

            case OP_ARRAY_LEN: {
                int64_t arr_idx = vm->stack[--vm->stack_top];

                if (arr_idx < 0 || arr_idx >= vm->heap.count) {
                    fprintf(stderr, "Runtime error: Invalid array reference\n");
                    exit(1);
                }

                ArrayObject* arr = vm->heap.arrays[arr_idx];
                vm->stack[vm->stack_top++] = arr->length;
                break;
            }

            case OP_PRINT: {
                int64_t value = vm->stack[--vm->stack_top];
                printf("%lld\n", (long long)value);
                break;
            }

            case OP_HALT: {
                return;
            }

            default:
                fprintf(stderr, "Unknown opcode: %d\n", instruction);
                exit(1);
        }
    }
}
