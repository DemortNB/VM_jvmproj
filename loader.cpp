// Загрузчик .mjb и верификатор байт-кода.
#include "error.h"
#include "opcodes.h"
#include "program.h"
#include "verifier.h"

#include <cstring>
#include <fstream>
#include <iterator>

namespace mjvm {
namespace {

class Reader {
public:
    explicit Reader(const std::vector<uint8_t>& b) : b_(b) {}
    uint8_t u8()   { need(1); return b_[p_++]; }
    uint16_t u16() { need(2); uint16_t v = rd16(&b_[p_]); p_ += 2; return v; }
    uint32_t u32() { need(4); uint32_t v = rd32(&b_[p_]); p_ += 4; return v; }
    std::string str(size_t n) { need(n); std::string s((const char*)(b_.data() + p_), n); p_ += n; return s; }
    std::vector<uint8_t> bytes(size_t n) {
        need(n);
        std::vector<uint8_t> v(b_.begin() + p_, b_.begin() + p_ + n);
        p_ += n;
        return v;
    }
    size_t pos() const { return p_; }
    bool done() const { return p_ == b_.size(); }
private:
    void need(size_t n) const {
        if (n > b_.size() - p_)
            throw VmError(ErrorKind::BadFormat,
                          "unexpected end of file at offset " + std::to_string(p_) +
                          " (need " + std::to_string(n) + " more bytes)");
    }
    const std::vector<uint8_t>& b_;
    size_t p_ = 0;
};

std::string hex8(uint8_t v) {
    const char* d = "0123456789ABCDEF";
    return std::string("0x") + d[v >> 4] + d[v & 15];
}

} // namespace

Program loadProgram(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw VmError(ErrorKind::Io, "cannot open file '" + path + "'");
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

    Reader r(buf);
    char magic[4];
    for (char& c : magic) c = (char)r.u8();
    if (std::memcmp(magic, kMagic, 4) != 0)
        throw VmError(ErrorKind::BadFormat, "bad magic number: not an MJVM program file");
    uint16_t ver = r.u16();
    if (ver != 1 && ver != kVersion)
        throw VmError(ErrorKind::BadFormat, "unsupported format version " + std::to_string(ver) +
                      " (expected " + std::to_string(kVersion) + ")");

    Program p;
    p.version = ver;
    uint16_t nconst = r.u16();
    for (uint16_t i = 0; i < nconst; ++i) {
        Constant c;
        uint8_t tag = r.u8();
        if (tag == (uint8_t)ConstTag::Int) {
            c.tag = ConstTag::Int;
            c.i = (int32_t)r.u32();
        } else if (tag == (uint8_t)ConstTag::Str) {
            c.tag = ConstTag::Str;
            c.s = r.str(r.u16());
        } else {
            throw VmError(ErrorKind::BadFormat,
                          "constant #" + std::to_string(i) + ": unknown tag " + std::to_string(tag));
        }
        p.consts.push_back(std::move(c));
    }

    uint16_t nmethods = r.u16();
    p.entry = r.u16();
    for (uint16_t i = 0; i < nmethods; ++i) {
        Method m;
        m.name = r.str(r.u16());
        m.nargs = r.u8();
        m.nlocals = r.u8();
        uint8_t rv = r.u8();
        if (rv > (ver == 1 ? 1 : 2)) throw VmError(ErrorKind::BadFormat, "method '" + m.name + "': bad 'returns' flag");
        m.returns = static_cast<ReturnKind>(rv);
        m.max_stack = r.u16();
        m.code = r.bytes(r.u32());
        p.methods.push_back(std::move(m));
    }
    if (!r.done())
        throw VmError(ErrorKind::BadFormat, "trailing garbage after last method at offset " +
                      std::to_string(r.pos()));

    verifyProgram(p);
    return p;
}

void verifyProgram(const Program& p) {
    if(p.version!=1 && p.version!=kVersion) throw VmError(ErrorKind::VerifyError,"unsupported program version");
    if (p.methods.empty()) throw VmError(ErrorKind::VerifyError, "program has no methods");
    if (p.entry >= p.methods.size())
        throw VmError(ErrorKind::VerifyError, "entry method index " + std::to_string(p.entry) + " out of range");
    if (p.methods[p.entry].nargs != 0)
        throw VmError(ErrorKind::VerifyError, "entry method '" + p.methods[p.entry].name + "' must take no arguments");

    if (p.methods[p.entry].returns == ReturnKind::Ref)
        throw VmError(ErrorKind::VerifyError, "entry method cannot return a reference");

    for (const Method& m : p.methods) {
        auto fail = [&](size_t pc, const std::string& msg) {
            throw verificationError(m.name,pc,msg);
        };
        const size_t n = m.code.size();
        if (n == 0) fail(0, "empty code");
        if(p.version==1 && m.returns==ReturnKind::Ref) fail(0,"version 1 cannot return reference");
        if (m.nargs > m.nlocals) fail(0, "nargs > nlocals");

        std::vector<uint8_t> starts(n, 0);
        struct Jmp { size_t pc; int64_t target; };
        std::vector<Jmp> jumps;
        size_t pc = 0, last = 0;
        while (pc < n) {
            uint8_t op = m.code[pc];
            const OpInfo* info = opInfo(op);
            if (!info || (p.version == 1 && op >= OP_ACONST_NULL)) fail(pc, "unknown opcode " + hex8(op));
            size_t len = 1 + operandSize(info->kind);
            if (pc + len > n) fail(pc, std::string("truncated operand of ") + info->name);
            starts[pc] = 1;
            const uint8_t* a = m.code.data() + pc + 1;
            switch (info->kind) {
                case Operand::Const: {
                    uint16_t idx = rd16(a);
                    if (idx >= p.consts.size()) fail(pc, "constant index out of range");
                    ConstTag want = (op == OP_PRINT_STR) ? ConstTag::Str : ConstTag::Int;
                    if (p.consts[idx].tag != want)
                        fail(pc, std::string(info->name) + " refers to constant of wrong type");
                    break;
                }
                case Operand::Local:
                case Operand::LocalI16:
                    if (a[0] >= m.nlocals) fail(pc, "local variable index " + std::to_string(a[0]) +
                                                    " >= nlocals " + std::to_string(m.nlocals));
                    break;
                case Operand::Method:
                    if (rd16(a) >= p.methods.size()) fail(pc, "method index out of range");
                    break;
                case Operand::Jump:
                    jumps.push_back({pc, (int64_t)pc + (int16_t)rd16(a)});
                    break;
                default: break;
            }
            if (op == OP_RET && m.returns != ReturnKind::Void) fail(pc, "RET requires returns=void");
            if (op == OP_IRETURN && m.returns != ReturnKind::Int) fail(pc, "IRETURN requires returns=int");
            if (op == OP_ARETURN && m.returns != ReturnKind::Ref) fail(pc, "ARETURN requires returns=ref");
            last = pc;
            pc += len;
        }
        for (const Jmp& j : jumps)
            if (j.target < 0 || j.target >= (int64_t)n || !starts[(size_t)j.target])
                fail(j.pc, "jump target " + std::to_string(j.target) + " is not an instruction start");

        uint8_t lop = m.code[last];
        if (lop != OP_GOTO && lop != OP_RET && lop != OP_IRETURN && lop != OP_ARETURN && lop != OP_HALT)
            fail(last, "control may fall off the end of the method");
    }
    verifyControlFlow(p);
}

} // namespace mjvm
