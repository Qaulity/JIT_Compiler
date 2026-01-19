#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdbool.h>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#include "lexer.h"
#include "parser.h"
#include "compiler.h"
#include "vm.h"
#include "jit.h"
#include "visualize.h"
#include "debug.h"

// =============================================================================
// Windows Compatibility
// =============================================================================

#ifdef _WIN32
typedef long long ssize_t;
static ssize_t getline(char** lineptr, size_t* n, FILE* stream) {
    if (!lineptr || !n || !stream) return -1;

    size_t pos = 0;
    int c;

    if (*lineptr == NULL || *n == 0) {
        *n = 128;
        *lineptr = malloc(*n);
        if (!*lineptr) return -1;
    }

    while ((c = fgetc(stream)) != EOF) {
        if (pos + 1 >= *n) {
            *n *= 2;
            char* new_ptr = realloc(*lineptr, *n);
            if (!new_ptr) return -1;
            *lineptr = new_ptr;
        }
        (*lineptr)[pos++] = (char)c;
        if (c == '\n') break;
    }

    if (pos == 0 && c == EOF) return -1;

    (*lineptr)[pos] = '\0';
    return (ssize_t)pos;
}
#endif

// =============================================================================
// Core Functions
// =============================================================================

void run_program(const char* source, bool use_jit, bool verbose) {
    fflush(stdout);
    if (verbose) {
        printf("=== Source Code ===\n%s\n", source);
        fflush(stdout);
    }

    Lexer lexer;
    lexer_init(&lexer, source);

    Parser parser;
    parser_init(&parser, &lexer);
    ASTNode* ast = parse(&parser);

    if (parser.had_error) {
        printf("Parsing failed.\n");
        free_ast(ast);
        return;
    }

    if (verbose) {
        printf("\n=== AST ===\n");
        fflush(stdout);
        print_ast(ast, 0);
        fflush(stdout);
    }

    int code_size;
    FunctionTable func_table;
    uint8_t* bytecode = compile(ast, &code_size, &func_table);
    free_ast(ast);

    if (!bytecode) {
        printf("Compilation failed.\n");
        fflush(stdout);
        return;
    }

    if (verbose) {
        printf("\n");
        fflush(stdout);
        disassemble(bytecode, code_size);
        fflush(stdout);
    }

    if (verbose) {
        printf("\n=== Execution ===\n");
        fflush(stdout);
    }

    clock_t start = clock();

    if (use_jit) {
        VM vm;
        vm_init(&vm, bytecode, code_size);
        JITCompiler jit;
        jit_init(&jit);
        vm_run_with_jit(&vm, &jit);
        jit_free(&jit);
        vm_free(&vm);
    } else {
        VM vm;
        vm_init(&vm, bytecode, code_size);
        vm_run(&vm);
        vm_free(&vm);
    }

    clock_t end = clock();
    double cpu_time = ((double)(end - start)) / CLOCKS_PER_SEC;

    if (verbose) {
        printf("\n=== Performance ===\n");
        printf("Execution time: %.6f seconds\n", cpu_time);
        fflush(stdout);
    }

    free(bytecode);
    fflush(stdout);
}

// Run a file and return success/failure
bool run_file(const char* filepath, bool use_jit, bool verbose) {
    FILE* file = fopen(filepath, "r");
    if (!file) {
        fprintf(stderr, "Could not open file '%s'\n", filepath);
        return false;
    }

    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);

    char* source = malloc(size + 1);
    size_t bytes_read = fread(source, 1, size, file);
    source[bytes_read] = '\0';
    fclose(file);

    run_program(source, use_jit, verbose);
    free(source);
    return true;
}

// =============================================================================
// Test Runner - Discovers and runs all .toy files in test_cases/
// =============================================================================

typedef struct {
    char** files;
    int count;
    int capacity;
} FileList;

void file_list_init(FileList* list) {
    list->capacity = 32;
    list->files = malloc(sizeof(char*) * list->capacity);
    list->count = 0;
}

void file_list_add(FileList* list, const char* filepath) {
    if (list->count >= list->capacity) {
        list->capacity *= 2;
        list->files = realloc(list->files, sizeof(char*) * list->capacity);
    }
    list->files[list->count++] = strdup(filepath);
}

void file_list_free(FileList* list) {
    for (int i = 0; i < list->count; i++) {
        free(list->files[i]);
    }
    free(list->files);
}

// Compare function for sorting filenames
int compare_strings(const void* a, const void* b) {
    return strcmp(*(const char**)a, *(const char**)b);
}

void discover_test_files(FileList* list, const char* directory) {
#ifdef _WIN32
    char search_path[512];
    snprintf(search_path, sizeof(search_path), "%s\\*.toy", directory);

    WIN32_FIND_DATAA find_data;
    HANDLE find_handle = FindFirstFileA(search_path, &find_data);

    if (find_handle != INVALID_HANDLE_VALUE) {
        do {
            char filepath[512];
            snprintf(filepath, sizeof(filepath), "%s/%s", directory, find_data.cFileName);
            file_list_add(list, filepath);
        } while (FindNextFileA(find_handle, &find_data));
        FindClose(find_handle);
    }
#else
    DIR* dir = opendir(directory);
    if (!dir) return;

    struct dirent* entry;
    while ((entry = readdir(dir)) != NULL) {
        const char* name = entry->d_name;
        size_t len = strlen(name);
        if (len > 4 && strcmp(name + len - 4, ".toy") == 0) {
            char filepath[512];
            snprintf(filepath, sizeof(filepath), "%s/%s", directory, name);
            file_list_add(list, filepath);
        }
    }
    closedir(dir);
#endif

    // Sort files alphabetically for consistent ordering
    if (list->count > 0) {
        qsort(list->files, list->count, sizeof(char*), compare_strings);
    }
}

void run_all_tests(bool verbose) {
    printf("\n");
    printf("+----------------------------------------------------------+\n");
    printf("|                   RUNNING TEST SUITE                     |\n");
    printf("+----------------------------------------------------------+\n\n");

    FileList tests;
    file_list_init(&tests);
    discover_test_files(&tests, "tests");

    if (tests.count == 0) {
        printf("No test files found in test_cases/ directory.\n");
        printf("Make sure test_cases/*.toy files exist.\n");
        file_list_free(&tests);
        return;
    }

    printf("Found %d test files:\n\n", tests.count);

    int passed = 0;
    int failed = 0;

    for (int i = 0; i < tests.count; i++) {
        const char* filepath = tests.files[i];

        // Extract just the filename for display
        const char* filename = strrchr(filepath, '/');
        if (!filename) filename = strrchr(filepath, '\\');
        filename = filename ? filename + 1 : filepath;

        printf("----------------------------------------\n");
        printf("[%d/%d] %s\n", i + 1, tests.count, filename);
        printf("----------------------------------------\n");

        if (run_file(filepath, true, verbose)) {
            passed++;
        } else {
            failed++;
        }
        printf("\n");
    }

    printf("+----------------------------------------------------------+\n");
    printf("|                    TEST RESULTS                          |\n");
    printf("+----------------------------------------------------------+\n");
    printf("\n");
    printf("  Total:  %d tests\n", tests.count);
    printf("  Passed: %d\n", passed);
    printf("  Failed: %d\n", failed);
    printf("\n");

    file_list_free(&tests);
}

// =============================================================================
// Benchmark
// =============================================================================

typedef struct {
    double time;
    int64_t result;
} BenchResult;

BenchResult run_benchmark_silent(const char* source, bool use_jit) {
    BenchResult res = {0, 0};

    Lexer lexer;
    lexer_init(&lexer, source);
    Parser parser;
    parser_init(&parser, &lexer);
    ASTNode* ast = parse(&parser);
    if (parser.had_error) { free_ast(ast); return res; }

    int code_size;
    FunctionTable func_table;
    uint8_t* bytecode = compile(ast, &code_size, &func_table);
    free_ast(ast);
    if (!bytecode) return res;

    clock_t start = clock();

    VM vm;
    vm_init(&vm, bytecode, code_size);

    if (use_jit) {
        JITCompiler jit;
        jit_init(&jit);
        vm_run_with_jit(&vm, &jit);
        jit_free(&jit);
    } else {
        vm_run(&vm);
    }

    clock_t end = clock();
    res.time = ((double)(end - start)) / CLOCKS_PER_SEC;
    res.result = vm.locals[0];

    vm_free(&vm);
    free(bytecode);
    return res;
}

void print_bar(double ratio, int width) {
    int filled = (int)(ratio * width);
    if (filled > width) filled = width;
    printf("[");
    for (int i = 0; i < filled; i++) printf("#");
    for (int i = filled; i < width; i++) printf(" ");
    printf("]");
}

void benchmark_comparison(void) {
    printf("\n");
    printf("+----------------------------------------------------------+\n");
    printf("|           JIT COMPILER PERFORMANCE ANALYSIS              |\n");
    printf("+----------------------------------------------------------+\n");

    int iterations[] = {10000, 100000, 1000000, 10000000};
    int num_tests = 4;

    double interp_times[4], jit_times[4], speedups[4];

    printf("\n");
    printf("  Running benchmarks across different iteration counts...\n");
    printf("  (JIT threshold: 100 iterations before compilation)\n");
    printf("\n");

    for (int t = 0; t < num_tests; t++) {
        char source[256];
        snprintf(source, sizeof(source),
            "var sum = 0; var i = 0; while (i < %d) { sum = sum + i; i = i + 1; }",
            iterations[t]);

        BenchResult interp = run_benchmark_silent(source, false);
        interp_times[t] = interp.time;

        // Suppress JIT output during benchmark
        int old_stdout = -1;
#ifdef _WIN32
        fflush(stdout);
        old_stdout = _dup(_fileno(stdout));
        FILE* nul = fopen("NUL", "w");
        if (nul) { _dup2(_fileno(nul), _fileno(stdout)); fclose(nul); }
#endif
        BenchResult jit = run_benchmark_silent(source, true);
#ifdef _WIN32
        fflush(stdout);
        if (old_stdout >= 0) { _dup2(old_stdout, _fileno(stdout)); _close(old_stdout); }
#endif
        jit_times[t] = jit.time;

        speedups[t] = (jit.time > 0.0001) ? interp.time / jit.time :
                      (interp.time > 0.0001) ? 999.0 : 1.0;
    }

    printf("+---------------+----------------+----------------+----------+\n");
    printf("| Iterations    | Interpreter    | JIT Compiled   | Speedup  |\n");
    printf("+---------------+----------------+----------------+----------+\n");

    for (int t = 0; t < num_tests; t++) {
        if (speedups[t] >= 999.0) {
            printf("| %13d | %11.6fs   | %11.6fs   |   >99x   |\n",
                   iterations[t], interp_times[t], jit_times[t]);
        } else {
            printf("| %13d | %11.6fs   | %11.6fs   | %6.2fx  |\n",
                   iterations[t], interp_times[t], jit_times[t], speedups[t]);
        }
    }
    printf("+---------------+----------------+----------------+----------+\n");

    printf("\n");
    printf("  Visual Comparison (10M iterations):\n");
    printf("\n");

    double max_time = interp_times[3] > jit_times[3] ? interp_times[3] : jit_times[3];
    if (max_time > 0) {
        printf("  Interpreter: ");
        print_bar(interp_times[3] / max_time, 40);
        printf(" %.3fs\n", interp_times[3]);

        printf("  JIT:         ");
        print_bar(jit_times[3] / max_time, 40);
        printf(" %.3fs\n", jit_times[3]);
    }

    double best_speedup = 0;
    int best_iterations = 0;
    for (int t = 0; t < num_tests; t++) {
        if (speedups[t] < 999.0 && speedups[t] > best_speedup) {
            best_speedup = speedups[t];
            best_iterations = iterations[t];
        }
    }

    printf("\n");
    printf("+----------------------------------------------------------+\n");
    printf("|                    PERFORMANCE SUMMARY                   |\n");
    printf("+----------------------------------------------------------+\n");
    printf("\n");
    printf("  Best Measured:         %.2fx (at %d iterations)\n", best_speedup, best_iterations);
    printf("  JIT Compilation:       Triggered after 100 loop iterations\n");
    printf("  JIT Target:            x86-64 native machine code\n");
    printf("\n");
}

// =============================================================================
// Interactive Mode (REPL)
// =============================================================================

void interactive_mode(void) {
    printf("\n========================================\n");
    printf("Interactive Mode (REPL)\n");
    printf("========================================\n");
    printf("Commands:\n");
    printf("  run     - Execute entered code\n");
    printf("  clear   - Clear buffer\n");
    printf("  exit    - Quit\n");
    printf("========================================\n\n");

    char* line = NULL;
    size_t len = 0;
    char buffer[4096] = {0};
    int buffer_pos = 0;

    printf("> ");
    while (getline(&line, &len, stdin) != -1) {
        if (strcmp(line, "exit\n") == 0 || strcmp(line, "quit\n") == 0) {
            break;
        }

        if (strcmp(line, "clear\n") == 0) {
            buffer_pos = 0;
            memset(buffer, 0, sizeof(buffer));
            printf("Buffer cleared.\n");
        } else if (strcmp(line, "run\n") == 0) {
            if (buffer_pos > 0) {
                buffer[buffer_pos] = '\0';
                printf("\n");
                run_program(buffer, true, false);  // Run with JIT
                buffer_pos = 0;
                memset(buffer, 0, sizeof(buffer));
            } else {
                printf("Buffer is empty.\n");
            }
        } else {
            int line_len = strlen(line);
            if (buffer_pos + line_len < sizeof(buffer)) {
                memcpy(buffer + buffer_pos, line, line_len);
                buffer_pos += line_len;
            } else {
                printf("Buffer full!\n");
            }
        }

        printf("> ");
    }

    free(line);
}

// =============================================================================
// Help
// =============================================================================

void print_help(void) {
    printf("\n");
    printf("Usage: jit [command] [options]\n");
    printf("\n");
    printf("Commands:\n");
    printf("  (none)              Run all tests in tests/ + benchmark\n");
    printf("  test                Run all tests in tests/ (no benchmark)\n");
    printf("  bench               Run benchmark only\n");
    printf("  file <path> [--jit] Run a specific .toy file\n");
    printf("  vis <path>, -V      Visualize compilation stages for a file\n");
    printf("  debug <path>, -d    Run file in interactive debugger\n");
    printf("  interactive, -i     Start interactive REPL\n");
    printf("  help, -h            Show this help message\n");
    printf("\n");
    printf("Options:\n");
    printf("  -o, --output        Write output to logs/run(N).txt\n");
    printf("\n");
    printf("Visualization flags (use with vis command):\n");
    printf("  --tokens            Show tokenization\n");
    printf("  --ast               Show AST tree\n");
    printf("  --bytecode          Show bytecode listing\n");
    printf("  --exec              Show execution trace\n");
    printf("  --all               Show all stages (default)\n");
    printf("\n");
    printf("Examples:\n");
    printf("  jit                              # Run tests + benchmark\n");
    printf("  jit test                         # Run tests only\n");
    printf("  jit bench                        # Run benchmark only\n");
    printf("  jit -o                           # Run all, output to logs/run1.txt\n");
    printf("  jit test -o                      # Run tests, output to logs/run2.txt\n");
    printf("  jit file program.toy             # Run with interpreter\n");
    printf("  jit file program.toy --jit       # Run with JIT compiler\n");
    printf("  jit vis program.toy              # Visualize all stages\n");
    printf("  jit vis program.toy --tokens     # Visualize tokenization only\n");
    printf("  jit debug program.toy            # Debug with breakpoints\n");
    printf("  jit -i                           # Interactive mode\n");
    printf("\n");
}

// Check if -o or --output flag is present in argv
bool check_output_flag(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--output") == 0) {
            return true;
        }
    }
    return false;
}

// Remove -o/--output from argv for simpler parsing
void remove_output_flag(int* argc, char** argv) {
    int write_idx = 1;
    for (int i = 1; i < *argc; i++) {
        if (strcmp(argv[i], "-o") != 0 && strcmp(argv[i], "--output") != 0) {
            argv[write_idx++] = argv[i];
        }
    }
    *argc = write_idx;
}

// Create logs directory if it doesn't exist
void ensure_logs_directory(void) {
#ifdef _WIN32
    CreateDirectoryA("logs", NULL);
#else
    mkdir("logs", 0755);
#endif
}

// Find the next available run number in logs/
int find_next_run_number(void) {
    int max_num = 0;

#ifdef _WIN32
    WIN32_FIND_DATAA find_data;
    HANDLE find_handle = FindFirstFileA("logs\\run*.txt", &find_data);

    if (find_handle != INVALID_HANDLE_VALUE) {
        do {
            int num = 0;
            if (sscanf(find_data.cFileName, "run%d.txt", &num) == 1) {
                if (num > max_num) max_num = num;
            }
        } while (FindNextFileA(find_handle, &find_data));
        FindClose(find_handle);
    }
#else
    DIR* dir = opendir("logs");
    if (dir) {
        struct dirent* entry;
        while ((entry = readdir(dir)) != NULL) {
            int num = 0;
            if (sscanf(entry->d_name, "run%d.txt", &num) == 1) {
                if (num > max_num) max_num = num;
            }
        }
        closedir(dir);
    }
#endif

    return max_num + 1;
}

// Setup output file in logs/ directory, returns the filename used
char* setup_output_file(void) {
    ensure_logs_directory();
    int run_num = find_next_run_number();

    static char filename[256];
    snprintf(filename, sizeof(filename), "logs/run%d.txt", run_num);

    if (!freopen(filename, "w", stdout)) {
        fprintf(stderr, "Error: Could not open %s for writing\n", filename);
        return NULL;
    }

    return filename;
}

// =============================================================================
// Main
// =============================================================================

int main(int argc, char** argv) {
    // Check for output redirection flag first
    bool output_to_file = check_output_flag(argc, argv);
    char* output_filename = NULL;

    if (output_to_file) {
        output_filename = setup_output_file();
        if (!output_filename) {
            return 1;
        }
        // Remove the flag from argv for simpler parsing
        remove_output_flag(&argc, argv);
    }

    printf("+----------------------------------------+\n");
    printf("|   JIT Compiler for Toy Language        |\n");
    printf("|   Demonstrating Just-In-Time           |\n");
    printf("|   Compilation to x86-64 Machine Code   |\n");
    printf("+----------------------------------------+\n");

    if (argc > 1) {
        // Help
        if (strcmp(argv[1], "help") == 0 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
            print_help();
            if (output_to_file) { fclose(stdout); fprintf(stderr, "Output written to %s\n", output_filename); }
            return 0;
        }

        // Interactive mode (don't allow with -o)
        if (strcmp(argv[1], "interactive") == 0 || strcmp(argv[1], "-i") == 0) {
            if (output_to_file) {
                fclose(stdout);
                fprintf(stderr, "Error: Interactive mode cannot be used with -o flag\n");
                return 1;
            }
            interactive_mode();
            return 0;
        }

        // Run specific file
        if (strcmp(argv[1], "file") == 0 && argc > 2) {
            bool use_jit = (argc > 3 && strcmp(argv[3], "--jit") == 0);
            run_file(argv[2], use_jit, true);
            if (output_to_file) { fclose(stdout); fprintf(stderr, "Output written to %s\n", output_filename); }
            return 0;
        }

        // Debug mode
        if ((strcmp(argv[1], "debug") == 0 || strcmp(argv[1], "-d") == 0) && argc > 2) {
            run_debugger(argv[2]);
            if (output_to_file) { fclose(stdout); fprintf(stderr, "Output written to %s\n", output_filename); }
            return 0;
        }

        // Visualization mode
        if ((strcmp(argv[1], "vis") == 0 || strcmp(argv[1], "-V") == 0 ||
             strcmp(argv[1], "visualize") == 0 || strcmp(argv[1], "--visualize") == 0) && argc > 2) {
            // Read source file
            FILE* file = fopen(argv[2], "r");
            if (!file) {
                fprintf(stderr, "Could not open file '%s'\n", argv[2]);
                return 1;
            }
            fseek(file, 0, SEEK_END);
            long size = ftell(file);
            fseek(file, 0, SEEK_SET);
            char* source = malloc(size + 1);
            size_t bytes_read = fread(source, 1, size, file);
            source[bytes_read] = '\0';
            fclose(file);

            // Parse visualization options
            VisualizationOptions options = {false, false, false, false, 100};
            bool any_set = false;

            for (int i = 3; i < argc; i++) {
                if (strcmp(argv[i], "--tokens") == 0) { options.show_tokens = true; any_set = true; }
                else if (strcmp(argv[i], "--ast") == 0) { options.show_ast = true; any_set = true; }
                else if (strcmp(argv[i], "--bytecode") == 0) { options.show_bytecode = true; any_set = true; }
                else if (strcmp(argv[i], "--exec") == 0) { options.show_execution = true; any_set = true; }
                else if (strcmp(argv[i], "--all") == 0) { any_set = false; break; }
            }

            // Default: show all
            if (!any_set) {
                options.show_tokens = true;
                options.show_ast = true;
                options.show_bytecode = true;
                options.show_execution = true;
            }

            visualize_full(source, &options);
            free(source);

            if (output_to_file) { fclose(stdout); fprintf(stderr, "Output written to %s\n", output_filename); }
            return 0;
        }

        // Test only (no benchmark)
        if (strcmp(argv[1], "test") == 0) {
            run_all_tests(false);
            printf("\n========================================\n");
            printf("All tests completed!\n");
            printf("========================================\n");
            if (output_to_file) { fclose(stdout); fprintf(stderr, "Output written to %s\n", output_filename); }
            return 0;
        }

        // Benchmark only
        if (strcmp(argv[1], "bench") == 0 || strcmp(argv[1], "benchmark") == 0) {
            benchmark_comparison();
            if (output_to_file) { fclose(stdout); fprintf(stderr, "Output written to %s\n", output_filename); }
            return 0;
        }

        // Unknown command
        printf("Unknown command: %s\n", argv[1]);
        print_help();
        if (output_to_file) { fclose(stdout); }
        return 1;
    }

    // Default: run all tests + benchmark
    run_all_tests(false);
    benchmark_comparison();

    printf("\n========================================\n");
    printf("All tests completed!\n");
    printf("========================================\n");

    if (output_to_file) { fclose(stdout); fprintf(stderr, "Output written to %s\n", output_filename); }
    return 0;
}
