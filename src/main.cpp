// mjvm — запуск программы .mjb:  mjvm [-t] [-d] [--max-steps N] program.mjb
#include "disasm.h"
#include "error.h"
#include "program.h"
#include "vm.h"

#include <cstdlib>
#include <cerrno>
#include <limits>
#include <cstring>
#include <iostream>

using namespace mjvm;

static void usage() {
    std::cerr <<
        "usage: mjvm [options] program.mjb\n"
        "  -t, --trace          print every executed instruction and the operand stack (stderr)\n"
        "  --emit-asm           emit reassemblable source (stdout)\n"
        "  --verify-only        verify bytecode without executing (stdout: OK)\n"
        "  -d, --disasm         disassemble the program and exit\n"
        "  --max-steps N        abort after N instructions (protection from infinite loops)\n"
        "  --max-depth N        maximum call depth (default 10000)\n"
        "  --stack-slots N      size of the value stack in slots (default 1048576)\n"
        "  --heap-slots N       slots per heap semispace (default 65536)\n"
        "  --gc-log             log each garbage collection (stderr)\n"
        "  --gc-moves           log each relocated object; implies --gc-log (stderr)\n"
        "  -h, --help           this help\n"
        "exit codes: 0 void success (or main int & 255), 1 usage, 2 load/verify error, 3 runtime error\n";
}

static bool parseNum(const char* s, uint64_t& out) {
    char* end = nullptr;
    if (!*s) return false;
    for (const char* p = s; *p; ++p) if (*p < '0' || *p > '9') return false;
    errno = 0;
    out = std::strtoull(s, &end, 10);
    return !errno && end && *end == 0 && end != s;
}

int main(int argc, char** argv) {
    VmOptions opt;
    bool disasm = false, verifyOnly = false, emitAsm = false;
    const char* path = nullptr;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        uint64_t n;
        auto num = [&]() {
            if (i + 1 >= argc || !parseNum(argv[i + 1], n)) {
                std::cerr << "mjvm: option " << a << " needs a non-negative integer\n";
                std::exit(1);
            }
            ++i;
        };
        if (a == "-t" || a == "--trace") opt.trace = true;
        else if (a == "--emit-asm") emitAsm = true;
        else if (a == "--verify-only") verifyOnly = true;
        else if (a == "-d" || a == "--disasm") disasm = true;
        else if (a == "--max-steps") { num(); opt.max_steps = n; }
        else if (a == "--max-depth") { num(); if (n > SIZE_MAX) return 1; opt.max_frames = (size_t)n; }
        else if (a == "--gc-log") opt.gc_log = true;
        else if (a == "--gc-moves") { opt.gc_log = true; opt.gc_moves = true; }
        else if (a == "--heap-slots") { num(); if (n > INT32_MAX) { std::cerr << "mjvm: heap too large\n"; return 1; } opt.heap_slots = (size_t)n; }
        else if (a == "--stack-slots") { num(); if (n > SIZE_MAX) return 1; opt.stack_slots = (size_t)n; }
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else if (!a.empty() && a[0] == '-') { std::cerr << "mjvm: unknown option " << a << "\n"; usage(); return 1; }
        else if (!path) path = argv[i];
        else { std::cerr << "mjvm: more than one program given\n"; return 1; }
    }
    if (!path || int(disasm)+int(verifyOnly)+int(emitAsm)>1) { usage(); return 1; }

    Program prog;
    try {
        prog = loadProgram(path);
    } catch (const VmError& e) {
        std::cerr << "mjvm: load error [" << kindName(e.kind) << "]: " << e.what() << "\n";
        return 2;
    } catch (const std::bad_alloc&) {
        std::cerr << "mjvm: load error: insufficient host memory\n"; return 2;
    } catch (const std::length_error&) {
        std::cerr << "mjvm: load error: verification data too large\n"; return 2;
    }
    if(emitAsm) { emitAssembly(prog,std::cout); return 0; }
    if (verifyOnly) { std::cout << "OK\n"; return 0; }
    if (disasm) { disassemble(prog, std::cout); return 0; }

    try {
        VM vm(prog, opt, std::cin, std::cout, std::cerr);
        return vm.run() & 0xFF;
    } catch (const VmError& e) {
        std::cerr << "mjvm: runtime error [" << kindName(e.kind) << "]: " << e.what() << "\n";
        if (!e.where.empty()) std::cerr << "  in " << e.where << "\n";
        if (!e.backtrace.empty()) {
            std::cerr << "  stack trace:\n";
            for (const auto& l : e.backtrace) std::cerr << "    " << l << "\n";
        }
        return 3;
    } catch (const std::bad_alloc&) {
        std::cerr << "mjvm: runtime error [OutOfMemory]: host allocation failed\n";
        return 3;
    } catch (const std::length_error&) {
        std::cerr << "mjvm: runtime error [OutOfMemory]: host allocation too large\n";
        return 3;
    }
}
