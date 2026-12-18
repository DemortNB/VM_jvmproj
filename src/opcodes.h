// Описание ISA: единый источник правды для ВМ, дизассемблера и ассемблера.
#pragma once
#include <array>
#include <cstdint>

namespace mjvm {

// Вид операнда, идущего сразу за кодом операции (little-endian).
enum class Operand : uint8_t {
    None,      // нет операнда
    I32,       // 4 байта: непосредственное знаковое число
    Const,     // 2 байта: индекс в пуле констант
    Local,     // 1 байт: номер локальной переменной
    LocalI16,  // 3 байта: номер локальной (1) + знаковая дельта (2)
    Jump,      // 2 байта: знаковое смещение от начала инструкции
    U16,       // 2 bytes: unsigned size or field index
    Method     // 2 байта: индекс метода в таблице методов
};

//        имя         код   операнд
#define MJVM_OPCODES(X) \
    X(NOP,        0x00, None)     \
    X(ICONST,     0x01, I32)      \
    X(LDC,        0x02, Const)    \
    X(POP,        0x03, None)     \
    X(DUP,        0x04, None)     \
    X(SWAP,       0x05, None)     \
    X(ILOAD,      0x10, Local)    \
    X(ISTORE,     0x11, Local)    \
    X(IINC,       0x12, LocalI16) \
    X(IADD,       0x20, None)     \
    X(ISUB,       0x21, None)     \
    X(IMUL,       0x22, None)     \
    X(IDIV,       0x23, None)     \
    X(IREM,       0x24, None)     \
    X(INEG,       0x25, None)     \
    X(IAND,       0x26, None)     \
    X(IOR,        0x27, None)     \
    X(IXOR,       0x28, None)     \
    X(ISHL,       0x29, None)     \
    X(ISHR,       0x2A, None)     \
    X(GOTO,       0x40, Jump)     \
    X(IFEQ,       0x41, Jump)     \
    X(IFNE,       0x42, Jump)     \
    X(IFLT,       0x43, Jump)     \
    X(IFGE,       0x44, Jump)     \
    X(IFGT,       0x45, Jump)     \
    X(IFLE,       0x46, Jump)     \
    X(IF_ICMPEQ,  0x47, Jump)     \
    X(IF_ICMPNE,  0x48, Jump)     \
    X(IF_ICMPLT,  0x49, Jump)     \
    X(IF_ICMPGE,  0x4A, Jump)     \
    X(IF_ICMPGT,  0x4B, Jump)     \
    X(IF_ICMPLE,  0x4C, Jump)     \
    X(CALL,       0x50, Method)   \
    X(RET,        0x51, None)     \
    X(IRETURN,    0x52, None)     \
    X(HALT,       0x53, None)     \
    X(PRINT_INT,  0x60, None)     \
    X(PRINT_CHAR, 0x61, None)     \
    X(PRINT_STR,  0x62, Const)    \
    X(READ_INT,   0x63, None)     \
    X(ACONST_NULL,0x70, None)     \
    X(ALOAD,      0x71, Local)    \
    X(ASTORE,     0x72, Local)    \
    X(ARETURN,    0x73, None)     \
    X(NEW,        0x74, U16)      \
    X(GETFIELD,   0x75, U16)      \
    X(PUTFIELD,   0x76, U16)      \
    X(NEWARRAY,   0x77, None)     \
    X(ANEWARRAY,  0x78, None)     \
    X(ARRAYLENGTH,0x79, None)     \
    X(IALOAD,     0x7A, None)     \
    X(IASTORE,    0x7B, None)     \
    X(AALOAD,     0x7C, None)     \
    X(AASTORE,    0x7D, None)     \
    X(IFNULL,     0x7E, Jump)     \
    X(IFNONNULL,  0x7F, Jump)     \
    X(IF_ACMPEQ,  0x80, Jump)     \
    X(IF_ACMPNE,  0x81, Jump)     \
    X(GC,         0x82, None)

enum Op : uint8_t {
#define X(NAME, CODE, KIND) OP_##NAME = CODE,
    MJVM_OPCODES(X)
#undef X
};

struct OpInfo { const char* name; Operand kind; };

// nullptr, если код операции неизвестен.
inline const OpInfo* opInfo(uint8_t code) {
    static const std::array<OpInfo, 256> table = [] {
        std::array<OpInfo, 256> t{};
        for (auto& e : t) e = {nullptr, Operand::None};
#define X(NAME, CODE, KIND) t[CODE] = {#NAME, Operand::KIND};
        MJVM_OPCODES(X)
#undef X
        return t;
    }();
    return table[code].name ? &table[code] : nullptr;
}

inline unsigned operandSize(Operand k) {
    switch (k) {
        case Operand::None:     return 0;
        case Operand::I32:      return 4;
        case Operand::Const:    return 2;
        case Operand::Local:    return 1;
        case Operand::LocalI16: return 3;
        case Operand::Jump:     return 2;
        case Operand::Method:   return 2;
        case Operand::U16:      return 2;
    }
    return 0;
}

inline uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t rd32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

} // namespace mjvm
