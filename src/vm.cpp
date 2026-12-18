// Интерпретатор байт-кода.
#include "vm.h"
#include "disasm.h"
#include "opcodes.h"

#include <climits>
#include <istream>
#include <ostream>
#include <sstream>

namespace mjvm {
namespace {

// Арифметика int32 с заворотом (как в JVM), без UB знакового переполнения.
inline int32_t add32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
inline int32_t sub32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
inline int32_t mul32(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }
inline int32_t jumpTarget(uint32_t pc, const uint8_t* arg) {
    return (int32_t)((int64_t)pc + (int16_t)rd16(arg));
}

} // namespace

VM::VM(const Program& prog, const VmOptions& opt, std::istream& in, std::ostream& out, std::ostream& trace)
    : prog_(prog), opt_(opt), in_(in), out_(out), trace_(trace), heap_(opt.heap_slots), slots_(opt.stack_slots) {
    frames_.reserve(64);
}

void VM::enter(uint16_t idx, size_t base) {
    const Method& m = prog_.methods[idx];
    if (frames_.size() >= opt_.max_frames)
        throw VmError(ErrorKind::CallDepth,
                      "call depth limit exceeded (" + std::to_string(opt_.max_frames) + " frames)");
    if (base > slots_.size() || static_cast<size_t>(m.nlocals) + m.max_stack > slots_.size() - base)
        throw VmError(ErrorKind::StackOverflow, "value stack exhausted (" +
                      std::to_string(slots_.size()) + " slots)");
    size_t opbase = base + m.nlocals;
    for (size_t i = base + m.nargs; i < opbase; ++i) slots_[i] = 0;  // локальные инициализируются нулём
    sp_ = opbase;
    frames_.push_back({&m, 0, 0, base, opbase});
}

void VM::push(const Frame& f, Value v) {
    if (sp_ - f.opbase >= f.m->max_stack)
        throw VmError(ErrorKind::StackOverflow, "operand stack overflow (method declares max_stack=" +
                      std::to_string(f.m->max_stack) + ")");
    slots_[sp_++] = v;
}

Value VM::pop(const Frame& f) {
    if (sp_ == f.opbase)
        throw VmError(ErrorKind::StackUnderflow, "operand stack underflow");
    return slots_[--sp_];
}

void VM::traceInstr(const Frame& f) {
    trace_ << "step=" << steps_ << " depth=" << frames_.size() << " " << f.m->name << "@" << f.cur << "\t" << disasmInstr(prog_, *f.m, f.cur) << "\t| [";
    for (size_t i = f.opbase; i < sp_; ++i) trace_ << (i > f.opbase ? " " : "") << slots_[i];
    trace_ << "] locals=[";
    for (size_t i = f.base; i < f.opbase; ++i) trace_ << (i > f.base ? " " : "") << slots_[i];
    trace_ << "] heap=" << heap_.used() << "/" << heap_.capacity()
           << " objects=" << heap_.live() << "\n";
}

void VM::decorate(VmError& e) {
    if (frames_.empty()) return;
    const Frame& top = frames_.back();
    const OpInfo* info = opInfo(top.m->code[top.cur]);
    std::ostringstream w;
    w << "method '" << top.m->name << "', offset " << top.cur << ", instruction "
      << (info ? info->name : "?");
    e.where = w.str();
    const size_t kMaxShown = 12;   // длинные (рекурсивные) трассы сокращаем
    size_t shown = 0;
    for (auto it = frames_.rbegin(); it != frames_.rend(); ++it, ++shown) {
        if (shown == kMaxShown) {
            e.backtrace.push_back("... and " + std::to_string(frames_.size() - kMaxShown) + " more frames");
            break;
        }
        e.backtrace.push_back("at " + it->m->name + " (offset " + std::to_string(it->cur) + ")");
    }
}

int32_t VM::run() {
    frames_.clear();
    heap_.reset();
    sp_ = 0;
    steps_ = 0;
    try {
        enter(prog_.entry, 0);
        int32_t r = exec();
        out_.flush();
        return r;
    } catch (VmError& e) {
        out_.flush();
        decorate(e);
        throw;
    }
}

int32_t VM::exec() {
#define BIN(NAME, EXPR) \
    case OP_##NAME: { int32_t b = pop(f).asInt(); int32_t a = pop(f).asInt(); push(f, (EXPR)); break; }
#define JMP1(NAME, COND) \
    case OP_##NAME: { int32_t v = pop(f).asInt(); if (COND) next = (uint32_t)jumpTarget(pc, arg); break; }
#define JMP2(NAME, COND) \
    case OP_##NAME: { int32_t b = pop(f).asInt(); int32_t a = pop(f).asInt(); if (COND) next = (uint32_t)jumpTarget(pc, arg); break; }

    for (;;) {
        Frame& f = frames_.back();
        const uint8_t* code = f.m->code.data();
        const uint32_t pc = f.pc;
        const uint8_t op = code[pc];            // верификатор гарантирует корректность pc
        f.cur = pc;
        ++steps_;
        if (opt_.max_steps && steps_ > opt_.max_steps)
            throw VmError(ErrorKind::StepLimit,
                          "instruction limit (" + std::to_string(opt_.max_steps) + ") exceeded; infinite loop?");
        if (opt_.trace) traceInstr(f);

        uint32_t next = pc + 1 + operandSize(opInfo(op)->kind);
        const uint8_t* arg = code + pc + 1;

        switch (op) {
            case OP_NOP: break;
            case OP_ICONST: push(f, static_cast<int32_t>(rd32(arg))); break;
            case OP_LDC:    push(f, prog_.consts[rd16(arg)].i); break;
            case OP_POP:    pop(f); break;
            case OP_DUP:    { Value v = pop(f); push(f, v); push(f, v); break; }
            case OP_SWAP:   { Value b = pop(f); Value a = pop(f); push(f, b); push(f, a); break; }

            case OP_ILOAD:  push(f, slots_[f.base + arg[0]].asInt()); break;
            case OP_ISTORE: slots_[f.base + arg[0]] = pop(f).asInt(); break;
            case OP_IINC:   slots_[f.base + arg[0]] = add32(slots_[f.base + arg[0]].asInt(), (int16_t)rd16(arg + 1)); break;

            BIN(IADD, add32(a, b))
            BIN(ISUB, sub32(a, b))
            BIN(IMUL, mul32(a, b))
            BIN(IAND, a & b)
            BIN(IOR,  a | b)
            BIN(IXOR, a ^ b)
            BIN(ISHL, (int32_t)((uint32_t)a << (b & 31)))
            BIN(ISHR, a >> (b & 31))
            case OP_IDIV: {
                int32_t b = pop(f).asInt(); int32_t a = pop(f).asInt();
                if (b == 0) throw VmError(ErrorKind::DivisionByZero, "integer division by zero");
                push(f, (a == INT_MIN && b == -1) ? a : a / b);
                break;
            }
            case OP_IREM: {
                int32_t b = pop(f).asInt(); int32_t a = pop(f).asInt();
                if (b == 0) throw VmError(ErrorKind::DivisionByZero, "integer remainder by zero");
                push(f, (b == -1) ? 0 : a % b);
                break;
            }
            case OP_INEG: push(f, sub32(0, pop(f).asInt())); break;

            case OP_GOTO: next = (uint32_t)jumpTarget(pc, arg); break;
            JMP1(IFEQ, v == 0)
            JMP1(IFNE, v != 0)
            JMP1(IFLT, v <  0)
            JMP1(IFGE, v >= 0)
            JMP1(IFGT, v >  0)
            JMP1(IFLE, v <= 0)
            JMP2(IF_ICMPEQ, a == b)
            JMP2(IF_ICMPNE, a != b)
            JMP2(IF_ICMPLT, a <  b)
            JMP2(IF_ICMPGE, a >= b)
            JMP2(IF_ICMPGT, a >  b)
            JMP2(IF_ICMPLE, a <= b)

            case OP_CALL: {
                uint16_t idx = rd16(arg);
                const Method& callee = prog_.methods[idx];
                if (sp_ - f.opbase < callee.nargs)
                    throw VmError(ErrorKind::StackUnderflow,
                                  "not enough arguments on the stack for call to '" + callee.name + "'");
                f.pc = next;
                enter(idx, sp_ - callee.nargs);   // аргументы становятся первыми locals callee
                continue;
            }
            case OP_RET:
            case OP_IRETURN:
            case OP_ARETURN: {
                bool has = (op != OP_RET);
                Value rv = has ? pop(f) : Value(0);
                if (op == OP_IRETURN) rv.asInt();
                if (op == OP_ARETURN) rv.asRef();
                sp_ = f.base;                      // снимаем кадр вместе с аргументами
                frames_.pop_back();
                if (frames_.empty()) return rv.asInt();
                if (has) push(frames_.back(), rv);
                continue;
            }
            case OP_ACONST_NULL: push(f, Value::ref(0)); break;
            case OP_ALOAD: push(f, Value::ref(slots_[f.base + arg[0]].asRef())); break;
            case OP_ASTORE: slots_[f.base + arg[0]] = Value::ref(pop(f).asRef()); break;
            case OP_NEW:
            case OP_NEWARRAY:
            case OP_ANEWARRAY: {
                const auto kind = op == OP_NEW ? Heap::Kind::Object :
                    op == OP_NEWARRAY ? Heap::Kind::IntArray : Heap::Kind::RefArray;
                const int32_t length = op == OP_NEW ? rd16(arg) : pop(f).asInt();
                // No reference is held only in a C++ temporary at this safe point.
                push(f, heap_.allocate(kind, length, slots_.data(), sp_,
                                       (opt_.gc_log || opt_.gc_moves) ? &trace_ : nullptr, opt_.gc_moves));
                break;
            }
            case OP_GETFIELD: { Value r = pop(f); push(f, heap_.field(r, rd16(arg))); break; }
            case OP_PUTFIELD: { Value v = pop(f), r = pop(f); heap_.setField(r, rd16(arg), v); break; }
            case OP_ARRAYLENGTH: push(f, heap_.length(pop(f))); break;
            case OP_IALOAD:
            case OP_AALOAD: {
                int32_t i = pop(f).asInt(); Value r = pop(f);
                push(f, heap_.element(r, i, op == OP_IALOAD ? Heap::Kind::IntArray : Heap::Kind::RefArray));
                break;
            }
            case OP_IASTORE:
            case OP_AASTORE: {
                Value v = pop(f); int32_t i = pop(f).asInt(); Value r = pop(f);
                heap_.setElement(r, i, op == OP_IASTORE ? Heap::Kind::IntArray : Heap::Kind::RefArray, v);
                break;
            }
            case OP_IFNULL:
            case OP_IFNONNULL: {
                bool isNull = pop(f).asRef() == 0;
                if (isNull == (op == OP_IFNULL)) next = (uint32_t)jumpTarget(pc, arg);
                break;
            }
            case OP_IF_ACMPEQ:
            case OP_IF_ACMPNE: {
                int32_t b = pop(f).asRef(), a = pop(f).asRef();
                if ((a == b) == (op == OP_IF_ACMPEQ)) next = (uint32_t)jumpTarget(pc, arg);
                break;
            }
            case OP_GC:
                heap_.collect(slots_.data(), sp_, (opt_.gc_log || opt_.gc_moves) ? &trace_ : nullptr, "explicit", opt_.gc_moves);
                break;
            case OP_HALT: return 0;

            case OP_PRINT_INT:  out_ << pop(f).asInt(); break;
            case OP_PRINT_CHAR: out_.put((char)pop(f).asInt()); break;
            case OP_PRINT_STR:  out_ << prog_.consts[rd16(arg)].s; break;
            case OP_READ_INT: {
                int32_t v;
                if (!(in_ >> v)) {
                    if (in_.eof())
                        throw VmError(ErrorKind::InputEof, "READ_INT: end of input");
                    throw VmError(ErrorKind::InputInvalid, "READ_INT: input is not a 32-bit integer");
                }
                push(f, v);
                break;
            }
            default:
                throw VmError(ErrorKind::VerifyError, "unreachable: unknown opcode");
        }
        f.pc = next;
    }
#undef BIN
#undef JMP1
#undef JMP2
}

} // namespace mjvm
