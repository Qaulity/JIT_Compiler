A JIT compiler I built that compiles bytecode to native x86-64 machine code. Inspired by my coursework in Comparative Languages, Systems, and Computer Organization at Virginia Tech.

The compiler implements the full pipeline: lexing, parsing, bytecode compilation, interpretation, and just-in-time compilation of hot loops to native code.
Source (.toy) → Lexer → Parser → Compiler → VM → JIT → Native x86-64

Windows: build.bat

Linux/macOS: make

Or manually: gcc -Wall -Wextra -O2 -std=c99 -o jit lexer.c parser.c compiler.c vm.c jit.c visualize.c debug.c main.c

## Usage

    jit                         Run test suite + benchmark
    jit test                    Run tests only
    jit bench                   Run benchmark only
    jit file program.toy        Run a program (interpreter)
    jit file program.toy --jit  Run with JIT enabled
    jit vis program.toy         Visualize compilation stages
    jit debug program.toy       Interactive debugger
    jit -i                      REPL mode

## The Language

Simple C-like syntax. Supports variables, arithmetic (+, -, \*, /, %), comparisons, if/else, while, for, break, continue, functions, recursion, arrays, and print.

Example:

    var sum = 0;
    for (var i = 0; i < 100; i++) {
        sum += i;
    }
    print sum;

    function factorial(n) {
        if (n <= 1) return 1;
        return n * factorial(n - 1);
    }
    print factorial(10);

    var arr = [1, 2, 3, 4, 5];
    print arr[2];

## How the JIT Works

1. The interpreter profiles loop execution counts
2. When a loop hits 100 iterations, it gets flagged as "hot"
3. The JIT compiles that loop's bytecode to native x86-64
4. Future iterations run the compiled machine code directly

This gives roughly 8-10x speedup on hot loops.

## Performance

Benchmark results (summing integers in a loop):

    Iterations    Interpreter    JIT        Speedup
    10,000        0.001s         0.001s     ~1x
    100,000       0.007s         0.001s     ~7x
    1,000,000     0.072s         0.009s     ~8x
    10,000,000    0.707s         0.087s     ~8x

## Project Structure

    lexer.c/h       Tokenizer
    parser.c/h      Recursive descent parser, builds AST
    compiler.c/h    Generates bytecode from AST
    vm.c/h          Stack-based bytecode interpreter
    jit.c/h         x86-64 native code generator
    visualize.c/h   Pipeline visualization tool
    debug.c/h       Interactive debugger
    main.c          CLI and test runner

## Technical Details

The JIT manually encodes x86-64 instructions using REX prefixes, ModR/M bytes, etc.

Register allocation:

- R12 = locals array pointer
- R13 = stack array pointer
- R14 = stack_top pointer
- RBX = cached stack index

Uses VirtualAlloc (Windows) or mmap (Unix) with execute permissions for the generated code.

## What I Learned

- Hand-encoding x86-64 instructions and understanding ModR/M, SIB, REX prefixes
- How real JITs like V8 and LuaJIT detect and optimize hot code paths
- The tradeoffs between interpretation speed and compilation overhead
- Debugging generated machine code (fun times with segfaults)

## Resources

- Crafting Interpreters (craftinginterpreters.com) - great intro to bytecode VMs
- Intel SDM - x86-64 instruction reference
- LuaJIT wiki - inspiration for the tracing approach
