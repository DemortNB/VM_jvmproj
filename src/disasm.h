#pragma once
#include "program.h"
#include <iosfwd>
#include <string>

namespace mjvm {
// Текст одной инструкции по смещению pc ("iload 0", "ifle @18", "call #1 ; fact"...).
std::string disasmInstr(const Program& p, const Method& m, uint32_t pc, uint32_t* len = nullptr);
void disassemble(const Program& p, std::ostream& os);
void emitAssembly(const Program& p, std::ostream& os);
}
