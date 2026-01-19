# JIT Compiler - Development Journey

This project was inspired by my coursework at VT in systems, comp lang, and computer organizaiton and started as a way to actually understand how JIT compilation works. The goal was simple to take a toy language, compile it to bytecode, interpret it, and then generate real x86-64 machine code for hot loops.

## Phase 1: Getting the Basics Working

### The Lexer

Tokenization lives in `lexer.c` and `lexer.h`. Single-pass tokenizer that walks through source character by character. Uses zero-copy token references where tokens just point into the original source string to keep things fast and avoid malloc headaches.

The Lexer struct maintains:

    const char* start     Marks the beginning of the current token
    const char* current   Current read position
    int line              Line number for error messages

The navigation helpers are standard: `advance()` consumes and returns the current char, `peek()` looks without consuming, `peek_next()` looks one ahead, and `match(expected)` consumes if it matches and returns a bool. The `is_at_end()` check tests for null terminator.

Each Token holds:

    TokType type          What kind of token (NUMBER, PLUS, WHILE, etc.)
    const char* start     Pointer into source string
    int length            How many characters
    int line              Source line for errors

The full token type enum covers:

    Single-character tokens
    TOKEN_PLUS, TOKEN_MINUS, TOKEN_STAR, TOKEN_SLASH, TOKEN_PERCENT
    TOKEN_LPAREN, TOKEN_RPAREN, TOKEN_LBRACE, TOKEN_RBRACE
    TOKEN_LBRACKET, TOKEN_RBRACKET
    TOKEN_SEMICOLON, TOKEN_COMMA, TOKEN_EQUAL
    TOKEN_BANG, TOKEN_LT, TOKEN_GT

    Multi-character tokens
    TOKEN_PLUS_PLUS, TOKEN_MINUS_MINUS
    TOKEN_PLUS_EQUAL, TOKEN_MINUS_EQUAL, TOKEN_STAR_EQUAL, TOKEN_SLASH_EQUAL
    TOKEN_EQ, TOKEN_NE, TOKEN_LE, TOKEN_GE
    TOKEN_AND, TOKEN_OR

    Literals and identifiers
    TOKEN_NUMBER, TOKEN_IDENTIFIER

    Keywords
    TOKEN_VAR, TOKEN_PRINT, TOKEN_IF, TOKEN_ELSE, TOKEN_WHILE, TOKEN_FOR
    TOKEN_FUNCTION, TOKEN_RETURN, TOKEN_BREAK, TOKEN_CONTINUE, TOKEN_TRUE, TOKEN_FALSE

    Special
    TOKEN_EOF, TOKEN_ERROR

Keyword recognition uses a trie-like approach checking the first character and branching from there. So 'w' checks for "hile" to make TOKEN_WHILE, 'i' checks for "f" to make TOKEN_IF, etc. The check_keyword helper takes the current position, remaining text, and expected token type, does a memcmp, and returns the keyword type if matched or TOKEN_IDENTIFIER otherwise. Not the most elegant thing but it's O(1) for the first character check then just a memcmp for the rest. Fast and easy to extend when new keywords are needed.

The identifier_type function implements this dispatch:

    switch (lexer.start[0])
        case 'b': check for "reak" → TOKEN_BREAK
        case 'c': check for "ontinue" → TOKEN_CONTINUE
        case 'e': check for "lse" → TOKEN_ELSE
        case 'f':
            if length > 1 and second char is 'a': check for "lse" → TOKEN_FALSE
            if length > 1 and second char is 'o': check for "r" → TOKEN_FOR
            if length > 1 and second char is 'u': check for "nction" → TOKEN_FUNCTION
        case 'i': check for "f" → TOKEN_IF
        case 'p': check for "rint" → TOKEN_PRINT
        case 'r': check for "eturn" → TOKEN_RETURN
        case 't': check for "rue" → TOKEN_TRUE
        case 'v': check for "ar" → TOKEN_VAR
        case 'w': check for "hile" → TOKEN_WHILE
        default: TOKEN_IDENTIFIER

Line tracking is built in for error messages so every token knows what line it came from. The lexer increments the line counter on every newline character encountered.

Number scanning consumes digits with `while (is_digit(peek())) advance()` and creates TOKEN_NUMBER. Identifier scanning does similar with is_alpha/is_alnum predicates.

### The Parser

Recursive descent parser in `parser.c` and `parser.h` because it's straightforward and maps nicely to the grammar. The precedence hierarchy:

    primary → unary → factor → term → comparison → equality → assignment

Each function calls the next one down for its operands, so higher precedence operations bind tighter. The actual parsing functions form a chain:

    parse_assignment()       // lowest precedence, handles = and compound assignment
      → parse_or()           // ||
        → parse_and()        // &&
          → parse_equality() // == !=
            → parse_comparison()  // < > <= >=
              → parse_term()      // + -
                → parse_factor()  // * / %
                  → parse_unary() // - ! ++ --
                    → parse_primary() // literals, identifiers, grouping

The Parser struct maintains:

    Token current          The current token being examined
    Token previous         The last consumed token
    bool had_error         Whether any error occurred
    bool panic_mode        In error recovery mode

Token consumption helpers:

    advance()              Move to next token
    check(type)            Test current token type without consuming
    match(type)            Consume if matches, return bool
    consume(type, msg)     Consume expected or error

The AST uses a tagged union where each node has a type tag and a union of possible data. More memory efficient than separate structs for everything, and pattern matching on the type tag is straightforward in the compiler.

The ASTNode struct:

    ASTNodeType type       What kind of node this is
    union {
        int64_t number                                      // AST_NUMBER
        char* name                                          // AST_VARIABLE
        struct { ASTNode* operand; TokType operator; }      // AST_UNARY
        struct { ASTNode* left; ASTNode* right; TokType operator; }  // AST_BINARY
        struct { char* name; ASTNode* value; }              // AST_ASSIGNMENT
        struct { char* name; ASTNode* initializer; }        // AST_VAR_DECL
        struct { ASTNode* expression; }                     // AST_PRINT_STMT, AST_EXPR_STMT
        struct { ASTNode* condition; ASTNode* then_branch; ASTNode* else_branch; }  // AST_IF_STMT
        struct { ASTNode* condition; ASTNode* body; }       // AST_WHILE_STMT
        struct { ASTNode** statements; int count; }         // AST_BLOCK, AST_PROGRAM
        struct { char* name; char** params; int param_count; ASTNode* body; }  // AST_FUNC_DECL
        struct { char* name; ASTNode** arguments; int arg_count; }  // AST_CALL
        struct { ASTNode* value; }                          // AST_RETURN_STMT
        struct { ASTNode** elements; int count; }           // AST_ARRAY_LITERAL
        struct { ASTNode* array; ASTNode* index; }          // AST_INDEX_ACCESS
        struct { ASTNode* array; ASTNode* index; ASTNode* value; }  // AST_INDEX_ASSIGN
    }

The full AST node types:

    AST_NUMBER              Integer literal
    AST_VARIABLE            Variable reference
    AST_UNARY               Unary operation (-, !)
    AST_BINARY              Binary operation (+, -, *, /, %, <, >, ==, etc.)
    AST_ASSIGNMENT          Variable assignment
    AST_VAR_DECL            Variable declaration with optional initializer
    AST_PRINT_STMT          Print statement
    AST_EXPR_STMT           Expression statement (expression with side effects)
    AST_IF_STMT             If statement with optional else
    AST_WHILE_STMT          While loop
    AST_BLOCK               Brace-delimited block
    AST_PROGRAM             Root node containing all top-level statements
    AST_FUNC_DECL           Function declaration
    AST_CALL                Function call
    AST_RETURN_STMT         Return statement
    AST_BREAK_STMT          Break from loop
    AST_CONTINUE_STMT       Continue to next iteration
    AST_ARRAY_LITERAL       Array literal [a, b, c]
    AST_INDEX_ACCESS        Array index read arr[i]
    AST_INDEX_ASSIGN        Array index write arr[i] = v

Error recovery uses panic mode. When something goes wrong, skip tokens until hitting a statement boundary (semicolon, closing brace, or keyword like `while` or `if`) and try again. The synchronize function implements this:

    while not at end
        if previous is semicolon: return
        switch current type
            TOKEN_VAR, TOKEN_IF, TOKEN_WHILE, TOKEN_FOR, TOKEN_PRINT, TOKEN_FUNCTION, TOKEN_RETURN:
                return
            default:
                advance

Not perfect but good enough for a toy language. At least it doesn't cascade hundreds of errors from one typo.

## Phase 2: Bytecode Compilation

### The Instruction Set

Designing the bytecode was fun. Went with a stack-based VM because it's simpler than register-based and there's no need to worry about register allocation in the compiler (that comes later in the JIT).

The core instructions:

    OP_PUSH (1 + 8 bytes)       Push 64-bit immediate onto stack
    OP_POP (1 byte)             Discard top of stack
    OP_DUP (1 byte)             Duplicate top of stack
    OP_ADD (1 byte)             Pop two, push sum
    OP_SUB (1 byte)             Pop two, push difference
    OP_MUL (1 byte)             Pop two, push product
    OP_DIV (1 byte)             Pop two, push quotient (with zero check)
    OP_MOD (1 byte)             Pop two, push remainder (with zero check)
    OP_NEG (1 byte)             Negate top of stack
    OP_NOT (1 byte)             Logical not (0→1, nonzero→0)
    OP_EQ (1 byte)              Pop two, push 1 if equal else 0
    OP_LT (1 byte)              Pop two, push 1 if a < b
    OP_GT (1 byte)              Pop two, push 1 if a > b
    OP_JMP (1 + 4 bytes)        Unconditional relative jump
    OP_JMP_IF_FALSE (1 + 4)     Jump if top of stack is 0 (peek, don't pop)
    OP_LOAD_LOCAL (1 + 1)       Push value from local slot
    OP_STORE_LOCAL (1 + 1)      Pop value into local slot
    OP_CALL (1 + 1 + 4)         Call function (arity + address)
    OP_RETURN (1 byte)          Return from function
    OP_NEW_ARRAY (1 + 1)        Create array from N stack values
    OP_ARRAY_GET (1 byte)       arr[index] - pop index, pop arr ref, push element
    OP_ARRAY_SET (1 byte)       arr[index] = val - pop val, pop index, pop arr ref
    OP_ARRAY_LEN (1 byte)       len(arr) - pop arr ref, push length
    OP_PRINT (1 byte)           Pop and print value
    OP_HALT (1 byte)            Stop execution

The opcode enum:

    enum {
        OP_PUSH = 0,
        OP_POP,
        OP_DUP,
        OP_ADD,
        OP_SUB,
        OP_MUL,
        OP_DIV,
        OP_MOD,
        OP_NEG,
        OP_NOT,
        OP_EQ,
        OP_LT,
        OP_GT,
        OP_JMP,
        OP_JMP_IF_FALSE,
        OP_LOAD_LOCAL,
        OP_STORE_LOCAL,
        OP_CALL,
        OP_RETURN,
        OP_NEW_ARRAY,
        OP_ARRAY_GET,
        OP_ARRAY_SET,
        OP_ARRAY_LEN,
        OP_PRINT,
        OP_HALT,
    };

### The Compiler

The compiler in `compiler.c` does single-pass AST traversal. The Compiler struct:

    uint8_t* code              Bytecode output buffer
    int code_size              Current position in buffer
    int code_capacity          Allocated size

    SymbolTable symbols        Maps variable names to local slots
    int local_count            Next available local slot

    FunctionTable functions    Maps function names to metadata
    int function_count         How many functions defined

    LoopContext loop_stack[32] Tracks active loops for break/continue
    int loop_depth             How deep in nested loops

Symbol table for variable lookup:

    typedef struct {
        char* names[256]       Variable names
        int slots[256]         Corresponding local slot indices
        int depths[256]        Scope depth when declared
        int count              Number of entries
    } SymbolTable

For expressions, the compiler recursively compiles left operand (pushes to stack), compiles right operand (pushes to stack), then emits the operation (pops two, pushes result). Numbers just emit OP_PUSH with the value. Variables emit OP_LOAD_LOCAL with the slot index from the symbol table.

Example compilation of `x = a + b * c`:

    1. Recognize assignment, get slot for x
    2. Compile right side (a + b * c)
       2a. Compile term (a)
           - compile_binary calls compile_binary which calls compile_primary
           - emit OP_LOAD_LOCAL for a
       2b. See +, compile factor (b * c)
           2b1. Compile b → OP_LOAD_LOCAL for b
           2b2. See *, compile c → OP_LOAD_LOCAL for c
           2b3. Emit OP_MUL
       2c. Emit OP_ADD
    3. Emit OP_STORE_LOCAL for x

Resulting bytecode:

    OP_LOAD_LOCAL 0    (a)
    OP_LOAD_LOCAL 1    (b)
    OP_LOAD_LOCAL 2    (c)
    OP_MUL
    OP_ADD
    OP_STORE_LOCAL 3   (x)

Jump targets need forward patching. When compiling an `if` statement, the compiler emits OP_JMP_IF_FALSE with a placeholder offset of 0, records the address, compiles the then-branch, then goes back and patches the placeholder with the actual offset to skip over the then-branch.

The patching mechanism:

    // Emit jump with placeholder
    int jump_addr = emit_jmp_if_false(0);

    // Compile the body
    compile_statement(then_branch);

    // Patch the placeholder with real offset
    int offset = current_offset - jump_addr - 5;  // 5 = instruction size
    patch_jump(jump_addr, offset);

Built a disassembler early on for debugging. Being able to see bytecode output was essential for finding compiler bugs:

    === Bytecode Disassembly ===
    0000 OP_PUSH 0
    0009 OP_STORE_LOCAL 0
    0011 OP_LOAD_LOCAL 0
    0013 OP_PUSH 10
    0022 OP_LT
    0023 OP_JMP_IF_FALSE 38 (to 0066)
    ...

The disassembler walks through bytecode, decodes each instruction based on its opcode, and prints it with the offset. Variable-length instructions (OP_PUSH, jumps, etc.) advance by their full size.

### The Interpreter

Classic fetch-decode-execute loop in `vm.c`. The VM struct holds:

    int64_t stack[256]         Value stack for computations
    int stack_top              Current stack position (next free slot)

    int64_t locals[256]        Local variable storage
    int frame_base             Base offset for current function frame

    uint8_t* code              Bytecode to execute
    int ip                     Instruction pointer

    CallFrame frames[64]       Call stack for function returns
    int frame_count            Depth of call stack

    Heap heap                  Array storage

    int* execution_counts      Profile data for loop headers
    int* loop_headers          Known loop header addresses
    int loop_header_count      Number of loop headers

The main loop fetches the opcode at the current IP, increments IP, then switches on the opcode to execute it.

    while (1) {
        // Profile loop headers
        for (int i = 0; i < vm->loop_header_count; i++) {
            if (vm->ip == vm->loop_headers[i]) {
                vm->execution_counts[vm->ip]++;
            }
        }

        uint8_t instruction = vm->code[vm->ip++];

        switch (instruction) {
            case OP_PUSH: ...
            case OP_ADD: ...
            case OP_HALT: return;
            ...
        }
    }

OP_PUSH reads 8 bytes from the code stream as a value and pushes it. OP_ADD pops two values, adds them, pushes the result. OP_HALT returns from the function. About 25 cases total, nothing special, but it works and gives a baseline to compare JIT performance against.

Stack manipulation detail:

    OP_PUSH:
        int64_t value = *(int64_t*)(&vm->code[vm->ip]);
        vm->ip += 8;
        vm->stack[vm->stack_top++] = value;

    OP_ADD:
        int64_t b = vm->stack[--vm->stack_top];
        int64_t a = vm->stack[--vm->stack_top];
        vm->stack[vm->stack_top++] = a + b;

    OP_LOAD_LOCAL:
        uint8_t slot = vm->code[vm->ip++];
        vm->stack[vm->stack_top++] = vm->locals[vm->frame_base + slot];

    OP_STORE_LOCAL:
        uint8_t slot = vm->code[vm->ip++];
        vm->locals[vm->frame_base + slot] = vm->stack[--vm->stack_top];

One thing added early was execution count profiling. The VM tracks how many times each loop header executes. During initialization, it scans the bytecode looking for backward jumps (negative offsets on OP_JMP), and the target of each backward jump is a loop header. Then in the main loop, whenever the IP hits a known loop header, it increments the count for that address. This is how hot code gets detected for JIT compilation.

Loop header detection in vm_init:

    for (int i = 0; i < code_size; ) {
        uint8_t op = bytecode[i];
        if (op == OP_JMP) {
            int32_t offset = *(int32_t*)(&bytecode[i + 1]);
            if (offset < 0) {  // Backward jump = loop
                int target = i + 5 + offset;
                vm->loop_headers[vm->loop_header_count++] = target;
            }
            i += 5;
        } else if (op == OP_PUSH) {
            i += 9;
        } else if (op == OP_LOAD_LOCAL || op == OP_STORE_LOCAL) {
            i += 2;
        } // ... other instruction sizes
    }

## Phase 3: The JIT (Where Things Got Interesting)

This is where the real learning happened. x86-64 encoding is... complicated.

### Memory Setup

First challenge: getting executable memory. Can't just malloc some bytes and jump to them. Modern OSes enforce W^X (write xor execute) so memory is either writable OR executable, not both.

On Windows it's VirtualAlloc with MEM_COMMIT | MEM_RESERVE and PAGE_EXECUTE_READWRITE flags. On Unix it's mmap with PROT_READ | PROT_WRITE | PROT_EXEC and MAP_PRIVATE | MAP_ANONYMOUS. The execute permission flags tell the OS this memory will contain code.

    #ifdef _WIN32
    code = VirtualAlloc(NULL, JIT_CODE_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    #else
    code = mmap(NULL, JIT_CODE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    #endif

The JITContext struct:

    uint8_t* code              Executable memory buffer
    int code_size              Current write position
    int capacity               Allocated size

    int bytecode_to_native[4096]   Maps bytecode offsets to native offsets
    int native_to_bytecode[4096]   Maps native offsets to bytecode offsets

### x86-64 Instruction Encoding

All instructions are hand-encoded, no assembler library, just raw bytes. Painful but educational.

The general structure of an x86-64 instruction:

    [Prefixes 0-4] [REX 0-1] [Opcode 1-3] [ModR/M 0-1] [SIB 0-1] [Disp 0-4] [Imm 0-8]

REX prefixes (bytes 0x40-0x4F) are needed for 64-bit operand size (REX.W = bit 3) and for accessing registers R8-R15 (REX.R, REX.X, REX.B extend the register fields in ModR/M and SIB).

REX byte layout:

    0100 W R X B
         │ │ │ └── extends r/m field (ModR/M) or base (SIB)
         │ │ └──── extends index field (SIB)
         │ └────── extends reg field (ModR/M)
         └──────── 64-bit operand size

The ModR/M byte encodes operands: two bits for mod (00=memory, 01=mem+disp8, 10=mem+disp32, 11=register), three bits for reg (register operand or opcode extension), three bits for r/m (register or memory operand).

ModR/M byte layout:

    mm rrr bbb
    │  │   └── r/m field (register or memory operand)
    │  └────── reg field (register operand or opcode extension)
    └───────── mod field (addressing mode)

    mod = 00: [r/m] (register indirect)
    mod = 01: [r/m + disp8] (8-bit displacement)
    mod = 10: [r/m + disp32] (32-bit displacement)
    mod = 11: r/m is register (register direct)

The SIB byte is needed for complex addressing like [base + index*scale + displacement]: two bits for scale (00=1, 01=2, 10=4, 11=8), three bits for index register, three bits for base register.

SIB byte layout:

    ss iii bbb
    │  │   └── base register
    │  └────── index register
    └───────── scale (1, 2, 4, or 8)

Register encoding:

    RAX/EAX = 0    R8  = 0 (with REX.B)
    RCX/ECX = 1    R9  = 1 (with REX.B)
    RDX/EDX = 2    R10 = 2 (with REX.B)
    RBX/EBX = 3    R11 = 3 (with REX.B)
    RSP/ESP = 4    R12 = 4 (with REX.B)
    RBP/EBP = 5    R13 = 5 (with REX.B)
    RSI/ESI = 6    R14 = 6 (with REX.B)
    RDI/EDI = 7    R15 = 7 (with REX.B)

Register allocation for the JIT:

    R12 = pointer to locals[] array
    R13 = pointer to value stack array
    R14 = pointer to stack_top variable
    RBX = current stack top index (cached for performance)

Windows x64 calling convention requires preserving RBX and R12-R15, so they get saved in the prologue and restored in the epilogue. The calling convention also passes the first four arguments in RCX, RDX, R8, R9.

JIT function signature:

    int jit_execute(int64_t* locals, int64_t* stack, int* stack_top)
                    ^RCX             ^RDX           ^R8

### Emitting Instructions

Prologue setup:

    push rbp                   55
    mov rbp, rsp               48 89 E5
    push rbx                   53
    push r12                   41 54
    push r13                   41 55
    push r14                   41 56
    mov r12, rcx               49 89 CC    (locals pointer)
    mov r13, rdx               49 89 D5    (stack pointer)
    mov r14, r8                4D 89 C6    (stack_top pointer)
    mov ebx, [r14]             41 8B 1E    (load current stack_top)

Epilogue teardown:

    mov [r14], ebx             41 89 1E    (save stack_top back)
    xor rax, rax               48 31 C0    (return 0)
    pop r14                    41 5E
    pop r13                    41 5D
    pop r12                    41 5C
    pop rbx                    5B
    pop rbp                    5D
    ret                        C3

How operations translate to machine code:

**OP_PUSH immediate** emits: mov rax, imm64 (REX.W + opcode 0xB8 + 8 bytes), then mov [r13 + rbx*8], rax (store to stack at current index), then inc rbx (advance stack top).

**OP_ADD** emits: dec rbx (pop index), mov rcx, [r13 + rbx*8] (load second operand), dec rbx, mov rax, [r13 + rbx*8] (load first operand), add rax, rcx, mov [r13 + rbx*8], rax (store result), inc rbx.

**OP_LT** (less than comparison) emits: cmp rax, rcx, then setl al (sets AL to 1 if less, 0 otherwise), then movzx rax, al (zero-extends to 64 bits). The setcc instructions were tricky to figure out but they're the cleanest way to get a boolean result from a comparison.

**OP_JMP** emits: 0xE9 followed by a 4-byte relative offset. The offset is calculated from the end of the instruction, not the start. That caused some headaches (see bug #3).

Complete translation table:

    OP_PUSH         mov rax, imm64; mov [r13+rbx*8], rax; inc rbx
    OP_POP          dec rbx
    OP_DUP          mov rax, [r13+(rbx-1)*8]; mov [r13+rbx*8], rax; inc rbx
    OP_ADD          dec rbx; mov rcx, [r13+rbx*8]; dec rbx; mov rax, [r13+rbx*8]; add rax, rcx; mov [r13+rbx*8], rax; inc rbx
    OP_SUB          Same pattern with sub rax, rcx
    OP_MUL          Same pattern with imul rax, rcx
    OP_DIV          cdq; idiv rcx (requires special handling)
    OP_LT           cmp rax, rcx; setl al; movzx rax, al
    OP_GT           cmp rax, rcx; setg al; movzx rax, al
    OP_EQ           cmp rax, rcx; sete al; movzx rax, al
    OP_LOAD_LOCAL   mov rax, [r12+idx*8]; mov [r13+rbx*8], rax; inc rbx
    OP_STORE_LOCAL  dec rbx; mov rax, [r13+rbx*8]; mov [r12+idx*8], rax
    OP_JMP          jmp rel32 (offset patched)
    OP_JMP_IF_FALSE mov rax, [r13+(rbx-1)*8]; test rax, rax; jz rel32

Encoding example for mov [r13+rbx*8], rax:

    REX.W = 1 (64-bit)
    REX.R = 0 (rax is 0-7)
    REX.X = 0 (rbx is 0-7)
    REX.B = 1 (r13 base needs extension)

    REX = 0100 1001 = 0x49

    Opcode = 0x89 (mov r/m, r)

    ModR/M:
        mod = 00 (memory, no displacement)
        reg = 000 (rax)
        r/m = 100 (SIB follows)
    ModR/M = 00 000 100 = 0x04

    SIB:
        scale = 11 (8)
        index = 011 (rbx)
        base = 101 (r13, with REX.B)
    SIB = 11 011 101 = 0xDD

    Full encoding: 49 89 04 DD

### Hot Loop Detection

The JIT kicks in when a loop has been executed 100 times. The interpreter checks execution counts at loop headers, and when one crosses the threshold, it calls jit_compile_loop with the bytecode range for that loop. Finding the loop boundaries means scanning forward from the loop header to find the backward jump that targets it.

JIT trigger check in vm_run:

    for (int i = 0; i < vm->loop_header_count; i++) {
        if (vm->ip == vm->loop_headers[i]) {
            vm->execution_counts[vm->ip]++;
            if (vm->execution_counts[vm->ip] == 100) {
                // Find loop end
                int loop_end = find_loop_end(vm, vm->ip);
                // Compile the hot loop
                jit_compile(vm, vm->ip, loop_end);
            }
        }
    }

## Phase 4: The Bug Parade

There were bugs. Documenting these because the same mistakes will probably happen again someday.

### 1. TokenType Name Collision

Windows SDK has its own TokenType somewhere in its headers. Compilation failed with cryptic errors about redefinition. Fixed by renaming the enum to TokType throughout the codebase. Annoying but simple.

### 2. No getline() on Windows

The getline() function is POSIX, doesn't exist on Windows. Linker errors. Fixed by writing a compatible version in main.c wrapped in #ifdef \_WIN32.

    #ifdef _WIN32
    ssize_t getline(char** lineptr, size_t* n, FILE* stream) {
        // Custom implementation...
    }
    #endif

### 3. Jump Offset Calculation (This One Hurt)

Jump offsets were being calculated from the start of the instruction, but x86 relative jumps are relative to the END of the instruction (the address of the next instruction). So a JMP at address 10 with a 5-byte encoding needs the offset calculated from address 15, not 10.

Spent way too long on this one. The disassembler showed correct-looking offsets but they were all off by 5 bytes. Loops would either hang forever or jump to garbage and crash.

Wrong:

    offset = target - jmp_address

Right:

    offset = target - (jmp_address + 5)

### 4. JMP_IF_FALSE Stack Semantics

Originally JMP_IF_FALSE popped the condition value. This caused stack underflow in complex control flow, especially with else branches. When you have if/else, the condition needs to survive across the patching.

Fixed by changing JMP_IF_FALSE to peek without popping. The compiler now emits a separate OP_POP after the condition check. Much cleaner semantically too.

### 5. JIT Only Compiling the Condition

The JIT was compiling only the loop condition check, not the body. It was SLOWER than the interpreter, about 0.5x speed, because the overhead of calling into JIT code just to check a condition then returning to the interpreter for the body was worse than just interpreting everything.

The loop boundary detection was stopping at the first jump instruction found, which was the conditional jump OUT of the loop, not the backward jump at the end. Fixed by scanning forward to find the backward OP_JMP that targets the loop header.

### 6. Nested Loop Boundaries

With nested loops there are multiple backward jumps. The boundary detection was stopping at the first backward jump found (the inner loop) instead of the one that actually targets the outer loop header.

Fixed by scanning for ALL backward jumps and finding the one that targets the CURRENT loop header. For nested loops, that's the last backward jump in the range.

### 7. Scope Exit Popping Locals

The end_scope() function was emitting OP_POP for each variable going out of scope. This caused stack corruption where stack_top would go negative.

Example that broke: a while loop with `var j = 0` declared inside. Every iteration, j would be "popped" from the value stack. But locals aren't on the value stack, they have their own slots!

Confusion between the value stack (for expression evaluation) and the locals array (for variables). Fixed by having end_scope() only clean up the symbol table with no OP_POP emission. Variables in locals[] just get overwritten on the next iteration.

### 8. Windows File Reading (Subtle)

Reading source files was including garbage at the end. Programs would parse correctly but have junk appended, fragments of PATH or other environment variables.

Windows text mode file handling: when opening with fopen("r"), ftell() returns the file size counting \r\n as two bytes, but fread() in text mode converts \r\n to \n, reading fewer bytes than ftell() said. So if the file is 100 bytes with some \r\n sequences, ftell() says 100 but fread() only reads 95. The null terminator went at position 100, leaving bytes 95-99 as uninitialized memory.

Fixed by using the actual return value from fread(): `source[bytes_read] = '\0'` instead of `source[size] = '\0'`.

### 9. Missing OP_EQ in JIT

Implemented OP_LT and OP_GT in the JIT but forgot OP_EQ. Tests with == in hot loops would produce wrong results, but only when JIT-compiled.

When the JIT encounters an opcode it doesn't handle, it bails out early. The loop would be partially compiled then fall back to the interpreter in a potentially inconsistent state.

Fixed by adding the missing case: cmp rax, rcx; sete al; movzx rax, al.

## Phase 5: Performance Tuning

Once the bugs were fixed, the JIT actually worked. Like, really worked.

Benchmark results:

    Iterations      Interpreter     JIT         Speedup
    10,000          ~0.001s         ~0.000s     >10x
    100,000         ~0.004s         ~0.000s     >10x
    1,000,000       ~0.038s         ~0.005s     ~7.6x
    10,000,000      ~0.366s         ~0.046s     ~8.0x
    100,000,000     ~3.8s           ~0.47s      ~8.1x

The ~8x speedup is expected. The interpreter has significant overhead per instruction: fetch opcode from memory, switch dispatch (indirect jump), fetch operands, perform operation, store result. The JIT eliminates almost all of that since it's straight-line native code.

Small iteration counts show artificially high speedups because of timer resolution. The JIT finishes in less time than the timer can measure accurately.

The JIT isn't perfectly optimal. It still simulates the stack in memory (real compilers use registers), does bounds checking on every stack access (could be eliminated with analysis), and calls back to C for operations like print. But for a learning project, 8x is satisfying.

## Phase 6: Language Features

With the core working, real language features started going in.

### Constant Folding

The compiler now evaluates constant expressions at compile time. In compile_binary(), before emitting opcodes, if both operands are AST_NUMBER nodes, it computes the result and emits a single OP_PUSH instead of push-push-operate. So `3 * 4 + 2` compiles to PUSH 14 instead of PUSH 3; PUSH 4; MUL; PUSH 2; ADD.

Small optimization but satisfying to implement.

    if (node->left->type == AST_NUMBER && node->right->type == AST_NUMBER) {
        int64_t left = node->left->number;
        int64_t right = node->right->number;
        int64_t result;
        switch (node->operator) {
            case TOKEN_PLUS:  result = left + right; break;
            case TOKEN_MINUS: result = left - right; break;
            case TOKEN_STAR:  result = left * right; break;
            case TOKEN_SLASH: result = left / right; break;
            case TOKEN_PERCENT: result = left % right; break;
        }
        emit_push(result);
        return;
    }

### Logical Operators (&&, ||)

Short-circuit evaluation. For `a && b`, if a is false, b never gets evaluated. The compiler emits: compile left, OP_JMP_IF_FALSE with placeholder, OP_POP, compile right, patch the jump. If left is false it jumps over the right operand entirely.

For || (or), the logic is inverted: if left is true, skip the right operand. This requires OP_JMP_IF_TRUE or inverting the condition.

### For Loops

Syntax: for (init; condition; increment) body

Didn't want to add new bytecode so it just desugars in the parser to: { init; while (condition) { body; increment; } }

No new opcodes needed, just AST transformation. The compiler and VM don't even know `for` exists.

    // In parser: desugar for to while
    // for (init; cond; incr) body
    // becomes: { init; while (cond) { body; incr; } }

    ASTNode* init_stmt = ...;
    ASTNode* condition = ...;
    ASTNode* increment = ...;
    ASTNode* body = ...;

    ASTNode* body_with_incr = make_block(body, make_expr_stmt(increment));
    ASTNode* while_loop = make_while(condition, body_with_incr);
    ASTNode* block = make_block(init_stmt, while_loop);
    return block;

## Phase 7: CLI & Tooling

### Test Infrastructure

Got tired of manually running test cases so automatic test discovery was added. On Windows it uses FindFirstFile/FindNextFile, on Unix it uses opendir/readdir. Files get sorted alphabetically for consistent ordering.

Output shows progress:

    [1/27] test_array_create.toy ... PASS
    [2/27] test_array_loop.toy ... PASS
    ...
    =========================
    Total: 27 | Passed: 27 | Failed: 0

Test runner implementation reads expected output from comments in the test file (lines starting with // Should print X) and compares against actual output.

### CLI Commands

    jit                     Run all tests + benchmark
    jit test                Run all tests only
    jit bench               Run benchmark only
    jit file <path>         Run specific file (interpreter)
    jit file <path> --jit   Run specific file (with JIT)
    jit vis <path>          Visualize compilation stages
    jit debug <path>        Interactive debugger
    jit -i                  Interactive REPL
    jit help                Show help message

### Output Logging

The -o flag captures output to log files. It finds the next available log number (logs/run1.txt, logs/run2.txt, etc.) and redirects stdout there. Useful for comparing runs or keeping records of JIT behavior.

### Interactive Mode

The REPL lets you type code and see results immediately. It accumulates state across lines so you can define variables and use them later. Type `clear` to reset.

## Phase 8: Assembly Dump

Wanted to see what the JIT was actually generating, so a mini x86-64 disassembler got added. When a hot loop gets compiled it prints the generated assembly:

    [JIT] Compiling hot loop at offset 22 (executed 100 times)
    [JIT] Compilation complete! (bytecode 22-76)

    [JIT] Generated x86-64 Assembly:
    ----------------------------------------
      0000:  55                             push rbp
      0001:  48 89 e5                       mov rbp, rsp
      0004:  53                             push rbx
      0005:  41 54                          push r12
      0007:  41 55                          push r13
      0009:  41 56                          push r14
      000b:  49 89 cc                       mov r12, rcx
      000e:  49 89 d5                       mov r13, rdx
      0011:  4d 89 c6                       mov r14, r8
      0014:  41 8b 1e                       mov ebx, [r14]
      0017:  49 8b 44 dd 00                 mov rax, [r13+rbx*8-0x08]
      001c:  48 b9 e8 03 00 00 00 00 00 00  mov rcx, 0x3e8
      0026:  48 39 c8                       cmp rax, rcx
      0029:  0f 9c c0                       setl al
      002c:  48 0f b6 c0                    movzx rax, al
      ...
      0122:  e9 f0 fe ff ff                 jmp 0x0017
      0127:  41 89 1e                       mov [r14], ebx
      012a:  48 31 c0                       xor rax, rax
      012d:  41 5e                          pop r14
      012f:  41 5d                          pop r13
      0131:  41 5c                          pop r12
      0133:  5b                             pop rbx
      0134:  5d                             pop rbp
      0135:  c3                             ret
    ----------------------------------------

The disassembler (dump_jit_assembly in jit.c) only handles instructions the JIT actually emits, not a full x86 decoder. About 180 lines of code.

Decoding process: check for REX prefix (0x40-0x4F), read opcode (1-3 bytes), parse ModR/M if present, parse SIB if needed for complex addressing, read displacement/immediate based on the mod field.

Key opcodes handled:

    0x50-0x57    push r64
    0x58-0x5F    pop r64
    0x89         mov r/m, r
    0x8B         mov r, r/m
    0xB8-0xBF    mov r, imm64 (with REX.W)
    0x01         add r/m, r
    0x29         sub r/m, r
    0x39         cmp r/m, r
    0x0F AF      imul r, r/m
    0x0F B6      movzx r, r/m8
    0x0F 9C      setl r/m8
    0x0F 9F      setg r/m8
    0x0F 94      sete r/m8
    0xE9         jmp rel32
    0x0F 84      jz rel32
    0xC3         ret
    0x48 31      xor r64, r64
    0xFF /0      inc r/m
    0xFF /1      dec r/m

## Phase 9: The Big Features

This is where the language started feeling like a real language.

### Break/Continue

Seems simple but the implementation is tricky. When compiling a `break`, the loop end address isn't known yet since that's a forward reference. And with nested loops, break needs to exit only the innermost one.

Solution: maintain a loop context stack. Each loop pushes a context that tracks the continue target (loop header address, known immediately) and a list of break jump locations that need patching later.

The LoopContext struct:

    typedef struct {
        int continue_target;      // Bytecode offset to jump for continue
        int break_patches[64];    // Offsets of break jumps needing patching
        int break_patch_count;    // How many breaks to patch
    } LoopContext;

When entering a loop, push a new context and record the current bytecode offset as the continue target. When compiling `continue`, emit OP_JMP with a backward offset to the continue target. When compiling `break`, emit OP_JMP with a placeholder offset of 0 and record the address in the break patches list.

After compiling the loop body, patch all recorded break jumps to point to the current offset (just after the loop). Then pop the loop context.

Compilation flow for while loop with break/continue:

    1. push_loop_context()
    2. set continue_target = current offset (loop header)
    3. compile condition
    4. emit JMP_IF_FALSE (exit jump)
    5. emit POP
    6. compile body (may contain break/continue)
       - continue: emit JMP to continue_target
       - break: emit JMP 0, record in break_patches
    7. emit JMP back to loop header
    8. patch exit jump
    9. patch all break_patches to current offset
    10. pop_loop_context()

### Increment Operators (++, --, +=, etc.)

These don't need new opcodes at all. The parser just desugars them into existing constructs.

Prefix ++/-- in parse_unary(): when TOKEN_PLUS_PLUS is matched, parse the following identifier, then build an AST for `identifier = identifier + 1` and return that.

Postfix ++/-- in parse_primary(): after parsing an identifier, check for TOKEN_PLUS_PLUS and do the same desugaring. (In a real language prefix and postfix would have different semantics but for simplicity they're the same here.)

Compound assignment in parse_assignment(): when TOKEN_PLUS_EQUAL is matched after an identifier, parse the right side, then build an AST for `identifier = identifier + right` and return that. Same pattern for -=, \*=, /=.

Desugaring example:

    Source: x += 5
    Desugars to AST for: x = x + 5

    Source: ++i
    Desugars to AST for: i = i + 1

    Source: arr[0]++
    Not supported (would need lvalue handling)

The compiler and VM don't even know these operators exist. Clean separation of concerns.

### Functions

This one touched every file in the project.

New tokens: TOKEN_FUNCTION, TOKEN_RETURN

New AST nodes: AST_FUNC_DECL (holds name, params array, param count, body), AST_CALL (holds name, arguments array, arg count), AST_RETURN_STMT (holds return value expression)

New opcodes: OP_CALL (1 byte opcode + 1 byte arity + 4 byte address), OP_RETURN (1 byte)

The tricky part: functions can call each other in any order, including mutual recursion. A function might be called before its definition is seen.

Solution: two-pass compilation.

Pass 1 walks the AST collecting all function declarations into a FunctionTable. Each entry records name, arity, and a placeholder bytecode_offset of -1.

    typedef struct {
        char* name;
        int arity;
        int bytecode_offset;
    } FunctionInfo;

    typedef struct {
        FunctionInfo functions[64];
        int count;
    } FunctionTable;

Pass 2 compiles the main code first (emits OP_HALT at the end), then compiles each function body, recording the actual bytecode offset when each function's code starts. When a function call is compiled, the function table is consulted to get the target address.

For the VM, a call stack with frames was added. The CallFrame struct holds return_ip (where to return to) and frame_base (base index in the locals array for this frame).

    typedef struct {
        int return_ip;
        int frame_base;
    } CallFrame;

OP_CALL implementation:

    1. Read arity (1 byte) and function address (4 bytes) from bytecode
    2. Save current frame: push {return_ip=IP, frame_base} onto frames stack
    3. Compute new frame_base = old_frame_base + locals_per_frame
    4. Pop arity arguments from value stack into locals[frame_base..frame_base+arity-1]
    5. Set IP = function address

OP_RETURN implementation:

    1. Pop return value from value stack
    2. Pop frame from frames stack
    3. Restore IP = frame.return_ip
    4. Restore frame_base = frame.frame_base
    5. Push return value onto value stack

Memory layout for recursive calls like factorial(5):

    locals[] array:
    ┌──────────────┬──────────────┬──────────────┬──────────────┐
    │  Frame 0     │  Frame 1     │  Frame 2     │  Frame 3     │
    │  (main)      │  (factorial) │  (factorial) │  (factorial) │
    │  [0..63]     │  [64..127]   │  [128..191]  │  [192..255]  │
    └──────────────┴──────────────┴──────────────┴──────────────┘

Each frame gets 64 local variable slots. With a 256-slot locals array, can have up to 4 frames deep. MAX_FRAMES and MAX_LOCALS are configurable.

Tested with recursive Fibonacci and factorial. Both work. Watching the call stack grow and shrink during recursion was satisfying.

### Arrays

Arrays introduced heap allocation. Until now everything lived on the stack or in the locals array. Arrays need dynamic memory.

New AST nodes: AST_ARRAY_LITERAL ([1, 2, 3]), AST_INDEX_ACCESS (arr[i]), AST_INDEX_ASSIGN (arr[i] = value)

New opcodes: OP_NEW_ARRAY (opcode + 1 byte count), OP_ARRAY_GET (pops index, pops array ref, pushes element), OP_ARRAY_SET (pops value, pops index, pops array ref), OP_ARRAY_LEN (pops array ref, pushes length)

The heap is just an array of ArrayObject pointers. Each ArrayObject holds a data pointer (int64_t array) and length. Variables hold array INDICES (references), not the arrays themselves.

    typedef struct {
        int64_t* data;
        int length;
    } ArrayObject;

    typedef struct {
        ArrayObject* arrays[1024];
        int count;
    } Heap;

Example: `var arr = [10, 20, 30]`

Compiles to: PUSH 10, PUSH 20, PUSH 30, NEW_ARRAY 3, STORE_LOCAL 0

Stack after NEW_ARRAY: the three values are popped, an ArrayObject is allocated with those values, the object is stored in the heap at index 0, and 0 (the array reference) is pushed onto the stack.

OP_NEW_ARRAY implementation:

    1. Read count from bytecode
    2. Allocate ArrayObject
    3. Allocate data array (count * sizeof(int64_t))
    4. Pop count values from stack into data array (reverse order)
    5. Store ArrayObject pointer in heap.arrays[heap.count]
    6. Push heap.count onto stack (this is the array reference)
    7. Increment heap.count

OP_ARRAY_GET implementation:

    1. Pop index from stack
    2. Pop array_ref from stack
    3. Bounds check: if array_ref < 0 or >= heap.count, error
    4. Get array = heap.arrays[array_ref]
    5. Bounds check: if index < 0 or >= array->length, error
    6. Push array->data[index] onto stack

OP_ARRAY_SET implementation:

    1. Pop value from stack
    2. Pop index from stack
    3. Pop array_ref from stack
    4. Bounds check array_ref
    5. Get array = heap.arrays[array_ref]
    6. Bounds check index
    7. array->data[index] = value

Memory gets freed when the VM shuts down. No garbage collection yet, so arrays created in loops will accumulate. Good enough for now.

    // In vm_free:
    for (int i = 0; i < vm->heap.count; i++) {
        if (vm->heap.arrays[i]) {
            free(vm->heap.arrays[i]->data);
            free(vm->heap.arrays[i]);
        }
    }

## Phase 10: Visualization Mode

Added a step-by-step visualization system for learning and debugging. Running `jit vis program.toy` shows the complete compilation pipeline in detail.

### Files Added

    visualize.h        Header with visualization function declarations
    visualize.c        Implementation (~500 lines)

### CLI Integration

New commands added to main.c:

    jit vis <file>              Visualize all stages
    jit vis <file> --tokens     Show tokenization only
    jit vis <file> --ast        Show AST only
    jit vis <file> --bytecode   Show bytecode only
    jit vis <file> --exec       Show execution trace only
    jit vis <file> --all        Show all stages (default)

The VisualizationOptions struct controls what gets displayed:

    typedef struct {
        bool show_tokens;      // Display tokenization
        bool show_ast;         // Display AST tree
        bool show_bytecode;    // Display bytecode listing
        bool show_execution;   // Display step-by-step execution
        int max_exec_steps;    // Limit execution steps (0 = unlimited)
    } VisualizationOptions;

### Token Visualization

The visualize_tokens function re-tokenizes the source and displays each token in a table format:

    ======================[ TOKENIZATION ]======================

      Source: var x = 5 + 10; print x;...

         #  TYPE                LEXEME                VALUE
      --------------------------------------------------------
         1  VAR                 var
         2  IDENTIFIER          x
         3  EQUAL               =
         4  NUMBER              5                     = 5
         5  PLUS                +
         6  NUMBER              10                    = 10
         7  SEMICOLON           ;
         ...

      Total: 12 tokens

Shows token type, lexeme (the actual text), and parsed value for numbers. Useful for understanding how the lexer breaks up source code.

### AST Visualization

The visualize_ast_tree function displays the AST with tree-drawing characters:

    ==================[ ABSTRACT SYNTAX TREE ]==================

    PROGRAM (4 stmts)
      |-- VAR_DECL: x
      |     +-- NUMBER: 5
      |-- VAR_DECL: y
      |     +-- NUMBER: 10
      |-- VAR_DECL: sum
      |     +-- BINARY [+]
      |           |-- VAR: x
      |           +-- VAR: y
      +-- PRINT
            +-- VAR: sum

Each node type has custom formatting:

    AST_NUMBER         NUMBER: <value>
    AST_VARIABLE       VAR: <name>
    AST_BINARY         BINARY [<op>] with left/right children
    AST_UNARY          UNARY [<op>] with operand child
    AST_ASSIGNMENT     ASSIGN: <name> = with value child
    AST_VAR_DECL       VAR_DECL: <name> with initializer child
    AST_WHILE_STMT     WHILE with condition: and body: children
    AST_IF_STMT        IF with condition:, then:, else: children
    AST_FUNC_DECL      FUNCTION: <name>(<params>) with body child
    AST_CALL           CALL: <name>() with argument children
    AST_ARRAY_LITERAL  ARRAY [<count> elements] with element children
    AST_BLOCK          BLOCK (<count> stmts) with statement children
    AST_PROGRAM        PROGRAM (<count> stmts) with statement children

The tree drawing uses is_last[] tracking to correctly draw vertical lines for non-last children and corners for last children at each depth level.

### Bytecode Visualization

The visualize_bytecode function shows each instruction with operands and descriptions:

    ========================[ BYTECODE ]========================

      ADDR  OPCODE          OPERANDS              DESCRIPTION
      --------------------------------------------------------
      0000  PUSH            5                     Push value onto stack
      0009  STORE_LOCAL     slot 0                Pop to locals[0]
      000B  PUSH            10                    Push value onto stack
      0014  STORE_LOCAL     slot 1                Pop to locals[1]
      0016  LOAD_LOCAL      slot 0                Push locals[0]
      0018  LOAD_LOCAL      slot 1                Push locals[1]
      001A  ADD                                   Pop 2, push sum
      001B  STORE_LOCAL     slot 2                Pop to locals[2]
      001D  LOAD_LOCAL      slot 2                Push locals[2]
      001F  PRINT                                 Pop and print
      0020  HALT                                  Stop execution

      Total: 33 bytes

For jump instructions, shows the offset and target address:

    JMP             +76 (-> 0051)         Jump unconditionally
    JMP_IF_FALSE    +9 (-> 0020)          Jump if top == 0

For function calls, looks up the function name in the function table:

    CALL            fib(1 args)           Call function at 0005

### Execution Visualization

The visualize_execution function steps through the VM one instruction at a time, showing state after each:

    ====================[ EXECUTION TRACE ]=====================

      Step-by-step execution (max 100 steps):

      [0000] IP=0000  PUSH 5
      Stack: [5]
      Locals: {[0]=0, [1]=0, [2]=0, [3]=0}

      [0001] IP=0009  STORE_LOCAL 0
      Stack: [] (empty)
      Locals: {[0]=5, [1]=0, [2]=0, [3]=0}

      [0002] IP=000B  PUSH 10
      Stack: [10]
      Locals: {[0]=5, [1]=0, [2]=0, [3]=0}

      ...

      [0009] IP=001F  PRINT
               >>> OUTPUT: 15
      Stack: [] (empty)
      Locals: {[0]=5, [1]=10, [2]=15, [3]=0}

      [0010] 0020: HALT

      Execution complete.

Shows:

    Step number in brackets
    Current instruction pointer (IP)
    Instruction being executed (with operands)
    Stack state after execution (last 8 values)
    Local variable values (first 8 non-zero or first 4)

For PRINT instructions, shows the actual output with >>> OUTPUT: prefix.

Execution is capped at max_exec_steps (default 100) to prevent infinite output from loops. When the limit is reached:

    (Reached max steps limit)

The execution trace is a simplified single-step interpreter implemented directly in visualize.c. It duplicates the VM logic but adds state printing between each instruction. This is intentional to keep the visualization self-contained.

### Full Pipeline

The visualize_full function runs all stages in sequence:

    1. Call visualize_tokens(source) if options->show_tokens
    2. Parse source into AST
    3. Call visualize_ast_tree(ast) if options->show_ast
    4. Compile AST to bytecode
    5. Call visualize_bytecode(code, size, func_table) if options->show_bytecode
    6. Create VM and call visualize_execution(vm, max_steps) if options->show_execution

Error handling at each stage: if parsing fails, print error and return. If compilation fails, print error and return.

### Example Output

For the program:

    var x = 5;
    var y = 10;
    var sum = x + y;
    print sum;

Running `jit vis program.toy` shows all four stages: tokenization (21 tokens), AST (PROGRAM with 4 VAR_DECL/PRINT children), bytecode (33 bytes, 11 instructions), and execution (11 steps, output 15).

This is useful for:

    Learning how compilers work step by step
    Debugging why a program produces wrong results
    Understanding how high-level constructs become bytecode
    Seeing how the stack machine executes instructions

## Phase 11: Interactive Debugger

Added an interactive debugger with breakpoints, stepping, and variable inspection. Running `jit debug program.toy` starts the debugger REPL.

### Files Added

    debug.h        Header with debugger function declarations
    debug.c        Implementation (~500 lines)

### Data Structures

Source mapping tracks which bytecode offset corresponds to which source line:

    typedef struct {
        int bytecode_offset;
        int source_line;
    } SourceMapEntry;

    typedef struct {
        SourceMapEntry entries[MAX_SOURCE_LINES];
        int count;
    } SourceMap;

Variable info preserves variable names for debugging:

    typedef struct {
        char* name;
        int slot;
        int scope_depth;
    } VariableInfo;

The main debugger state:

    typedef struct {
        VM* vm;                          // VM being debugged
        uint8_t* bytecode;               // Bytecode being executed
        int code_size;                   // Size of bytecode
        int breakpoints[MAX_BREAKPOINTS];// Breakpoint line numbers
        int breakpoint_count;            // Number of breakpoints
        bool step_mode;                  // Single-step mode
        bool running;                    // Debugger is running
        DebugInfo debug_info;            // Source mappings and variable info
        char** source_lines;             // Source code split by lines
        int source_line_count;           // Number of source lines
        FunctionTable* func_table;       // Function table for names
    } Debugger;

### Commands

    break <line>, b <line>    Set breakpoint at line
    delete <line>, d <line>   Remove breakpoint at line
    list, l                   Show all breakpoints
    continue, c               Run until next breakpoint
    step, s                   Execute one bytecode instruction
    next, n                   Step over (same as step for now)
    print <var>, p <var>      Print variable value by name
    stack                     Show value stack contents
    locals                    Show all local variables
    where                     Show current location with context
    run, r                    Start/restart execution
    quit, q                   Exit debugger
    help, h                   Show help

### Source Context Display

The debugger shows source code with markers:

    >     Current execution line
    B     Line has breakpoint
    *     Current line with breakpoint (hit)

Example display:

        1 | // Simple test
        2 | var x = 5;
    *   3 | var y = 10;    <- breakpoint hit here
        4 | var sum = x + y;
        5 | print sum;

Shows 3 lines before and after the current position for context.

### Breakpoint Implementation

Breakpoints are stored as line numbers in an array. When continuing execution, the debugger checks if the current source line has a breakpoint:

    1. Get source line for current bytecode offset from source map
    2. If line has breakpoint AND line changed since last check
    3. Stop execution and show context

The "line changed" check prevents triggering the same breakpoint repeatedly on multi-instruction lines.

### Single-Step Execution

The debugger_step function executes exactly one bytecode instruction. It duplicates the VM switch statement but returns true/false for whether execution should continue. After each step, the context is redisplayed.

### Variable Lookup

The print command looks up variables by name using the debug info:

    1. Search variable table for matching name
    2. Get slot number from variable info
    3. Add frame_base to get actual locals[] index
    4. Print value

Falls back to treating the argument as a slot number if no name matches.

### Example Session

    > jit debug program.toy

    +-----------------------------------------+
    |           INTERACTIVE DEBUGGER          |
    +-----------------------------------------+

    Type 'help' for commands.

      >   1 | var x = 5;
          2 | var y = 10;
          3 | var sum = x + y;
          4 | print sum;

    (debug) b 3
    Breakpoint set at line 3
    (debug) c
    [BREAK] Line 3

          1 | var x = 5;
          2 | var y = 10;
      *   3 | var sum = x + y;
          4 | print sum;

    (debug) locals
      Locals:
        [0] = 5
        [1] = 10
        [2] = 0
        [3] = 0
    (debug) s

          1 | var x = 5;
          2 | var y = 10;
      B   3 | var sum = x + y;
      >   4 | print sum;

    (debug) p 2
    [2] = 15
    (debug) c
    >>> 15

    [END] Program completed.
    (debug) q
    Exiting debugger.

### Source Map Generation

Currently uses a simplified heuristic: divide bytecode size by line count to estimate bytes per line. For proper debugging, the compiler should emit source line info as it generates each instruction. That would require modifying compile() to accept a DebugInfo pointer and call debug_info_add_line() at each AST node.

## Phase 12: Extended Testing & Bug Fixes

Comprehensive testing session uncovered several bugs and expanded the test suite significantly.

### Bug : JIT Frame Base Missing (Critical)

The JIT fallback interpreter in vm_run_with_jit() was missing frame_base offsets for local variable access. This caused all function calls to fail when running in JIT mode.

Location: jit.c lines 1224-1234

The OP_LOAD_LOCAL and OP_STORE_LOCAL cases were accessing vm->locals[local_idx] directly instead of vm->locals[vm->frame_base + local_idx]. This worked fine for the main code (where frame_base is 0) but broke any function call.

Before (broken):

    case OP_LOAD_LOCAL: {
        uint8_t local_idx = vm->code[vm->ip++];
        vm->stack[vm->stack_top++] = vm->locals[local_idx];  // Wrong!
        break;
    }

    case OP_STORE_LOCAL: {
        uint8_t local_idx = vm->code[vm->ip++];
        vm->locals[local_idx] = vm->stack[--vm->stack_top];  // Wrong!
        break;
    }

After (fixed):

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

This fix resolved failures in test_factorial, test_function_basic, and test_recursion when running with --jit.

### Bug : Visualization Missing Opcodes

The execution trace in visualize.c was missing switch cases for OP_DUP and OP_HALT, causing them to display as "??? (2)" and similar.

Location: visualize.c execution trace switch statement

Added:

    case OP_DUP: printf("DUP\n"); break;
    case OP_HALT: printf("HALT\n"); break;

### Known Limitations Discovered

**Mutual recursion not supported.** The two-pass compilation collects function declarations first, but forward references within function bodies still resolve to -1. Example that crashes:

    function isEven(n) {
        if (n == 0) return 1;
        return isOdd(n - 1);  // isOdd not yet compiled
    }
    function isOdd(n) {
        if (n == 0) return 0;
        return isEven(n - 1);
    }

Would require a third pass or lazy address resolution to fix.

**JIT limitation with complex conditional loops.** The Collatz sequence test produces wrong results in JIT mode. collatz_steps(27) returns 62 instead of the correct 111. The interpreter produces correct results. Likely an issue with how the JIT handles nested if/else inside while loops with complex iteration patterns. Not fixed yet, requires investigation of the JIT's conditional compilation.

**Debugger source map heuristic.** The current debugger estimates source line from bytecode position using a simple ratio. This breaks for multi-statement lines and complex expressions. Proper fix requires the compiler to emit line info during code generation.

### New Test Files (24 added)

Expanded the test suite from 27 to 51 tests:

**Edge Cases**
test_edge_negative.toy Negative number handling in arithmetic and comparisons
test_edge_zero.toy Zero as divisor (caught), zero in comparisons and array index
test_edge_large.toy Large number arithmetic (millions), overflow behavior
test_modulo.toy Modulo with positive/negative operands, edge cases

**Algorithm Tests**
test_algo_primes.toy Prime number checker with trial division
test_algo_gcd.toy Greatest common divisor using Euclidean algorithm
test_algo_power.toy Integer exponentiation via repeated multiplication
test_algo_sum_digits.toy Sum digits of a number iteratively

**Nested Structure Tests**
test_nested_loops_deep.toy Four levels of nested loops with iteration counts
test_nested_functions.toy Functions calling other functions, multi-level returns
test_nested_conditionals.toy Deeply nested if/else chains with various conditions

**Stress Tests**
test_stress_recursion.toy Deep recursive calls (ackermann-like patterns)
test_array_advanced.toy Complex array operations and index manipulation
test_array_bubble_sort.toy Bubble sort implementation on arrays
test_array_reverse.toy In-place array reversal algorithm

**Combination Tests**
test_combo_array_func.toy Functions that operate on arrays, array return via global
test_combo_all_operators.toy Exercise all operators in various combinations
test_combo_control_flow.toy Mix of while, for, if, break, continue in one program
test_combo_math_intensive.toy Heavy arithmetic with function calls

**Scope & Operator Tests**
test_logical_operators.toy && and || with short-circuit evaluation verification
test_scope.toy Variable shadowing, block scopes, loop scopes
test_collatz.toy Collatz conjecture step counting (known JIT issue)
test_binary_search.toy Binary search in sorted array

### Test Results

All 51 tests pass in interpreter mode:

    =========================
    Total: 51 | Passed: 51 | Failed: 0

JIT mode passes all tests except test_collatz.toy (known limitation).

Benchmark results consistent with previous measurements (8.13x speedup on 100M iterations).

## Test Suite

51 test files covering all features:

**Control Flow**
test_break.toy Break from loop when condition met
test_continue.toy Skip even numbers, sum odds → 25
test_nested_break.toy Break inner loop only → 3, 6

**Operators**
test_increment.toy ++i, i++, --i, i-- → 1, 2, 1, 0
test_compound.toy +=, -=, \*=, /= → 15, 12, 24, 6
test_for_increment.toy For loop with i++ → 10

**Functions**
test_function_basic.toy Simple add/multiply → 5, 30
test_recursion.toy Fibonacci(10) → 55
test_factorial.toy factorial(5), factorial(10) → 120, 3628800

**Arrays**
test_array_create.toy [10, 20, 30] access → 10, 20, 30
test_array_modify.toy Modify elements → 1, 100, 12
test_array_loop.toy Sum [1,2,3,4,5] → 15

**JIT Correctness**
test_jit_correctness.toy ADD, SUB, MUL verification
test_jit_edge_cases.toy Nested loops + conditionals
test_compare.toy LT, GT, EQ in hot loops

**Benchmarks**
benchmark_1m.toy 1 million iterations
benchmark_10m.toy 10 million iterations
benchmark_100m.toy 100 million iterations

## Current State

The project has grown quite a bit:

    lexer.c/h       Tokenization                    ~400 lines
    parser.c/h      AST building                    ~1000 lines
    compiler.c/h    Bytecode generation             ~800 lines
    vm.c/h          Interpreter                     ~400 lines
    jit.c/h         x86-64 code gen + disasm        ~1300 lines
    visualize.c/h   Step-by-step visualization      ~500 lines
    debug.c/h       Interactive debugger            ~500 lines
    main.c          CLI, tests, REPL                ~800 lines

Total: ~5700 lines of C.

## What's Next

Still on the todo list:

**Debugger** Breakpoints, stepping, variable inspection with interactive commands - done

**Register allocation** The JIT currently simulates the stack in memory. Real register allocation would eliminate memory traffic for hot values and provide another 1.5-2x speedup.

**ARM64 backend** Port the JIT to ARM64 for Apple Silicon support. Different instruction encoding (fixed 32-bit width) and calling convention.

## Building & Running

Build:
gcc -Wall -Wextra -O2 -std=c99 -o jit.exe lexer.c parser.c compiler.c vm.c jit.c main.c

Run tests:
./jit.exe test

Run benchmark:
./jit.exe bench

Run a specific file:
./jit.exe file myprogram.toy --jit

Interactive mode:
./jit.exe -i

With output logging:
./jit.exe test -o

## Architecture Overview

    Source Code (.toy)
           │
           ▼
       ┌────────┐
       │ Lexer  │ → Token Stream
       └────────┘
           │
           ▼
       ┌────────┐
       │ Parser │ → AST
       └────────┘
           │
           ▼
      ┌──────────┐
      │ Compiler │ → Bytecode
      └──────────┘
           │
           ▼
      ┌─────────────────────────┐
      │          VM             │
      │  ┌─────────┐ ┌───────┐  │
      │  │Interp.  │ │  JIT  │  │
      │  │ (cold)  │ │ (hot) │  │
      │  └─────────┘ └───────┘  │
      └─────────────────────────┘
           │
           ▼
        Output

The interpreter handles everything initially. When a loop hits 100 iterations, the JIT compiles it to native x86-64. Future iterations run at full speed.
