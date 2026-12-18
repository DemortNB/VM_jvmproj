// Abstract interpretation of the stack and locals, including call arguments.
#include "verifier.h"
#include "error.h"
#include "opcodes.h"
#include <algorithm>
#include <deque>
#include <map>
#include <vector>

namespace mjvm {
namespace {
// Ref describes an unknown reference kind; Dynamic describes a value whose
// tag is not declared (GETFIELD or an argument of an uncalled method).
using Type = uint8_t;
constexpr Type Int=1, Null=2, Obj=4, IArray=8, RArray=16, Ref=32, Dynamic=64;
constexpr Type Refs=Null|Obj|IArray|RArray|Ref;
constexpr Type Any=Int|Refs|Dynamic;
struct State { std::vector<Type> locals, stack; };
struct Incoming { bool seen=false, pending=false; std::vector<Type> args; };
[[noreturn]] void fail(const Method& m, size_t pc, const std::string& msg) {
    throw verificationError(m.name,pc,msg);
}
const char* description(Type expected) {
    if (expected==Int) return "int";
    if (expected==Refs) return "reference";
    if (expected==(Obj|Null|Ref)) return "object reference";
    if (expected==(IArray|Null|Ref)) return "int array reference";
    if (expected==(RArray|Null|Ref)) return "ref array reference";
    return "array reference";
}
void require(const Method& m, size_t pc, Type actual, Type expected) {
    // A definite incompatible alternative is an error. Dynamic can only
    // be checked at runtime. Null/unknown reference kinds are checked there too.
    if (actual & ~(expected|Dynamic))
        fail(m,pc,std::string("type mismatch: expected ")+description(expected));
}
int32_t signed16(uint16_t u) { return u<=32767 ? int32_t(u) : int32_t(u)-65536; }

class Analysis {
    const Program& p;
    std::vector<Incoming> inputs;
    std::deque<size_t> methods;
    size_t work=0;
    // Bound analysis memory and work on pathological input; do not silently
    // skip validation. Limits count abstract values, not host bytes.
    static constexpr size_t stateBudget=8'000'000, workBudget=100'000'000;
    void offer(size_t idx, const std::vector<Type>& args) {
        auto& in=inputs[idx];
        bool changed=!in.seen;
        in.seen=true;
        for(size_t i=0;i<args.size();++i) {
            Type merged=in.args[i]|args[i];
            if(merged!=in.args[i]) { in.args[i]=merged; changed=true; }
        }
        if(changed && !in.pending) { in.pending=true; methods.push_back(idx); }
    }
    void analyze(size_t idx) {
        const auto& m=p.methods[idx];
        std::map<size_t,State> states;
        std::deque<size_t> queue;
        size_t cells=0;
        auto merge=[&](size_t pc,const State& s) {
            auto it=states.find(pc);
            if(it==states.end()) {
                size_t cost=1+s.locals.size()+s.stack.size();
                if(cost>stateBudget-cells) fail(m,pc,"verification state budget exceeded");
                cells+=cost;
                states.emplace(pc,s); queue.push_back(pc); return;
            }
            auto& old=it->second;
            if(old.stack.size()!=s.stack.size()) fail(m,pc,"incompatible stack heights at control-flow join");
            bool changed=false;
            auto join=[&](std::vector<Type>& a,const std::vector<Type>& b,bool stack) {
                for(size_t i=0;i<a.size();++i) {
                    Type t=a[i]|b[i];
                    // Operand stacks must agree on int vs ref. Locals can be
                    // reused at different types; a subsequent typed read checks them.
                    if(stack && (t&Int) && (t&Refs))
                        fail(m,pc,"incompatible stack types at control-flow join");
                    if(t!=a[i]) { a[i]=t; changed=true; }
                }
            };
            join(old.stack,s.stack,true); join(old.locals,s.locals,false);
            if(changed) queue.push_back(pc);
        };
        State entry;
        entry.locals.assign(m.nlocals,Int);
        std::copy(inputs[idx].args.begin(),inputs[idx].args.end(),entry.locals.begin());
        merge(0,entry);
        while(!queue.empty()) {
            size_t pc=queue.front(); queue.pop_front();
            State s=states.at(pc);
            size_t cost=1+s.locals.size()+s.stack.size();
            if(cost>workBudget-work) fail(m,pc,"verification work budget exceeded");
            work+=cost;
            auto op=m.code[pc]; auto* a=m.code.data()+pc+1;
            size_t next=pc+1+operandSize(opInfo(op)->kind);
            auto pop=[&](Type expected=Any)->Type {
                if(s.stack.empty()) fail(m,pc,"operand stack underflow");
                Type t=s.stack.back(); s.stack.pop_back();
                require(m,pc,t,expected); return t;
            };
            auto push=[&](Type t) {
                if(s.stack.size()>=m.max_stack) fail(m,pc,"operand stack exceeds max_stack");
                s.stack.push_back(t);
            };
            auto jump=[&] { merge(size_t(int64_t(pc)+signed16(rd16(a))),s); };
            switch(op) {
                case OP_NOP: case OP_GC: case OP_PRINT_STR: break;
                case OP_ICONST: case OP_LDC: case OP_READ_INT: push(Int); break;
                case OP_ACONST_NULL: push(Null); break;
                case OP_NEW: push(Obj); break;
                case OP_POP: pop(); break;
                case OP_DUP: { Type t=pop(); push(t); push(t); break; }
                case OP_SWAP: { Type b=pop(), aa=pop(); push(b); push(aa); break; }
                case OP_ILOAD: require(m,pc,s.locals[a[0]],Int); push(Int); break;
                case OP_ALOAD: {
                    Type t=s.locals[a[0]]; require(m,pc,t,Refs);
                    push((t&Refs)|((t&Dynamic)?Ref:0)); break;
                }
                case OP_ISTORE: pop(Int); s.locals[a[0]]=Int; break;
                case OP_ASTORE: { Type t=pop(Refs); s.locals[a[0]]=(t&Refs)|((t&Dynamic)?Ref:0); break; }
                case OP_IINC: require(m,pc,s.locals[a[0]],Int); s.locals[a[0]]=Int; break;
                case OP_IADD: case OP_ISUB: case OP_IMUL: case OP_IDIV: case OP_IREM:
                case OP_IAND: case OP_IOR: case OP_IXOR: case OP_ISHL: case OP_ISHR:
                    pop(Int); pop(Int); push(Int); break;
                case OP_INEG: pop(Int); push(Int); break;
                case OP_PRINT_INT: case OP_PRINT_CHAR: pop(Int); break;
                case OP_GOTO: jump(); continue;
                case OP_IFEQ: case OP_IFNE: case OP_IFLT: case OP_IFGE: case OP_IFGT: case OP_IFLE:
                    pop(Int); jump(); break;
                case OP_IF_ICMPEQ: case OP_IF_ICMPNE: case OP_IF_ICMPLT:
                case OP_IF_ICMPGE: case OP_IF_ICMPGT: case OP_IF_ICMPLE:
                    pop(Int); pop(Int); jump(); break;
                case OP_IFNULL: case OP_IFNONNULL: pop(Refs); jump(); break;
                case OP_IF_ACMPEQ: case OP_IF_ACMPNE: pop(Refs); pop(Refs); jump(); break;
                case OP_CALL: {
                    size_t callee=rd16(a); const auto& cm=p.methods[callee];
                    std::vector<Type> args(cm.nargs);
                    for(size_t i=args.size();i>0;--i) args[i-1]=pop();
                    offer(callee,args);
                    if(cm.returns==ReturnKind::Int) push(Int);
                    if(cm.returns==ReturnKind::Ref) push(Ref);
                    break;
                }
                case OP_RET: case OP_HALT: continue;
                case OP_IRETURN: pop(Int); continue;
                case OP_ARETURN: pop(Refs); continue;
                case OP_GETFIELD: pop(Obj|Null|Ref); push(Dynamic); break;
                case OP_PUTFIELD: pop(); pop(Obj|Null|Ref); break;
                case OP_NEWARRAY: pop(Int); push(IArray); break;
                case OP_ANEWARRAY: pop(Int); push(RArray); break;
                case OP_ARRAYLENGTH: pop(IArray|RArray|Null|Ref); push(Int); break;
                case OP_IALOAD: pop(Int); pop(IArray|Null|Ref); push(Int); break;
                case OP_AALOAD: pop(Int); pop(RArray|Null|Ref); push(Ref); break;
                case OP_IASTORE: pop(Int); pop(Int); pop(IArray|Null|Ref); break;
                case OP_AASTORE: pop(Refs); pop(Int); pop(RArray|Null|Ref); break;
                default: fail(m,pc,"missing verifier semantics");
            }
            if(next>=m.code.size()) fail(m,pc,"reachable fallthrough past method");
            merge(next,s);
        }
    }
    void drain() {
        while(!methods.empty()) {
            size_t i=methods.front(); methods.pop_front(); inputs[i].pending=false;
            analyze(i);
        }
    }
public:
    explicit Analysis(const Program& prog):p(prog),inputs(p.methods.size()) {
        for(size_t i=0;i<inputs.size();++i) inputs[i].args.resize(p.methods[i].nargs);
    }
    void run() {
        offer(p.entry,{}); drain();
        // Even unused methods are checked for stack/known type errors. Their
        // unconstrained arguments remain dynamic rather than inventing signatures.
        for(size_t i=0;i<inputs.size();++i)
            if(!inputs[i].seen) { offer(i,std::vector<Type>(p.methods[i].nargs,Dynamic)); drain(); }
    }
};
}
void verifyControlFlow(const Program& p) { Analysis(p).run(); }
}
