// Модель загруженной программы и константы формата файла .mjb
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mjvm {

enum class ReturnKind : uint8_t { Void = 0, Int = 1, Ref = 2 };
inline const char* returnName(ReturnKind kind) {
    return kind == ReturnKind::Int ? "int" : kind == ReturnKind::Ref ? "ref" : "void";
}

// Формат файла (все числа little-endian):
//   "MJVM" | u16 version | u16 const_count | константы...
//   u16 method_count | u16 entry_index | методы...
// Константа: u8 tag (1=int: i32; 2=string: u16 len + bytes)
// Метод:     u16 name_len + name | u8 nargs | u8 nlocals | u8 returns(0/1/2)
//            | u16 max_stack | u32 code_len | code
constexpr char kMagic[4] = {'M', 'J', 'V', 'M'};
constexpr uint16_t kVersion = 2;

enum class ConstTag : uint8_t { Int = 1, Str = 2 };

struct Constant {
    ConstTag tag = ConstTag::Int;
    int32_t i = 0;
    std::string s;
};

struct Method {
    std::string name;
    uint8_t nargs = 0;
    uint8_t nlocals = 0;          // включая аргументы (они лежат в locals[0..nargs))
    ReturnKind returns = ReturnKind::Void;
    uint16_t max_stack = 0;
    std::vector<uint8_t> code;
};

struct Program {
    uint16_t version = kVersion;
    std::vector<Constant> consts;
    std::vector<Method> methods;
    uint16_t entry = 0;
};

Program loadProgram(const std::string& path);   // чтение + верификация
void verifyProgram(const Program& p);

} // namespace mjvm
