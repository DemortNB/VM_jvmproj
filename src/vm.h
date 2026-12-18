#pragma once
#include "error.h"
#include "program.h"
#include "heap.h"

#include <cstddef>
#include <iosfwd>
#include <vector>

namespace mjvm {

struct VmOptions {
    size_t heap_slots = 65536; // slots per semispace
    bool gc_log = false;
    bool gc_moves = false;
    bool trace = false;            // печатать каждую инструкцию и стек
    uint64_t max_steps = 0;        // 0 = без лимита
    size_t stack_slots = 1u << 20; // размер общего стека значений (в слотах)
    size_t max_frames = 10000;     // максимальная глубина вызовов
};

class VM {
public:
    VM(const Program& prog, const VmOptions& opt,
       std::istream& in, std::ostream& out, std::ostream& trace);

    // Выполняет программу с входного метода. Возвращает значение IRETURN из main (или 0).
    // При ошибке бросает VmError с заполненными where/backtrace.
    int32_t run();

private:
    struct Frame {
        const Method* m;
        uint32_t pc;      // следующая инструкция (адрес возврата для нижних кадров)
        uint32_t cur;     // начало текущей/вызывающей инструкции (для диагностики)
        size_t base;      // начало locals в общем стеке
        size_t opbase;    // начало операндного стека кадра
    };

    int32_t exec();
    void enter(uint16_t method_index, size_t base);
    void push(const Frame& f, Value v);
    Value pop(const Frame& f);
    void decorate(VmError& e);
    void traceInstr(const Frame& f);

    const Program& prog_;
    VmOptions opt_;
    std::istream& in_;
    std::ostream& out_;
    std::ostream& trace_;

    Heap heap_;
    std::vector<Value> slots_;   // единый стек: [locals|operands] кадров подряд
    std::vector<Frame> frames_;
    size_t sp_ = 0;              // вершина операндного стека текущего кадра
    uint64_t steps_ = 0;
};

} // namespace mjvm
