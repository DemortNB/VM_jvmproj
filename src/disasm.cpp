#include "disasm.h"
#include "opcodes.h"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <ostream>
#include <sstream>
#include <set>

namespace mjvm {
namespace {
std::string escape(const std::string& s) {
    std::string r;
    for (char c : s) {
        switch (c) {
            case '\n': r += "\\n"; break;
            case '\t': r += "\\t"; break;
            case '\r': r += "\\r"; break;
            case '\0': r += "\\0"; break;
            case '"':  r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            default: {
                unsigned char u=static_cast<unsigned char>(c);
                if(u<32 || u>=127) {
                    const char* hex="0123456789ABCDEF";
                    r+="\\x"; r+=hex[u>>4]; r+=hex[u&15];
                } else r+=c;
            }
        }
    }
    return r;
}
} // namespace

std::string disasmInstr(const Program& p, const Method& m, uint32_t pc, uint32_t* len) {
    const OpInfo* info = opInfo(m.code[pc]);
    std::ostringstream s;
    std::string name = info->name;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
    s << name;
    const uint8_t* a = m.code.data() + pc + 1;
    switch (info->kind) {
        case Operand::None: break;
        case Operand::U16: s << " " << rd16(a); break;
        case Operand::I32:  s << " " << (int32_t)rd32(a); break;
        case Operand::Const: {
            uint16_t i = rd16(a);
            s << " #" << i << " ; ";
            if (m.code[pc] == OP_PRINT_STR) s << '"' << escape(p.consts[i].s) << '"';
            else s << p.consts[i].i;
            break;
        }
        case Operand::Local:    s << " " << (unsigned)a[0]; break;
        case Operand::LocalI16: s << " " << (unsigned)a[0] << " " << (int16_t)rd16(a + 1); break;
        case Operand::Jump:     s << " @" << (int64_t)pc + (int16_t)rd16(a); break;
        case Operand::Method:   s << " #" << rd16(a) << " ; " << p.methods[rd16(a)].name; break;
    }
    if (len) *len = 1 + operandSize(info->kind);
    return s.str();
}

void disassemble(const Program& p, std::ostream& os) {
    os << "MJVM version " << p.version << "\nconstants:\n";
    for (size_t i = 0; i < p.consts.size(); ++i) {
        os << "  #" << i << " ";
        if (p.consts[i].tag == ConstTag::Int) os << "int " << p.consts[i].i << "\n";
        else os << "str \"" << escape(p.consts[i].s) << "\"\n";
    }
    for (size_t k = 0; k < p.methods.size(); ++k) {
        const Method& m = p.methods[k];
        os << "\nmethod " << m.name << (k == p.entry ? " (entry)" : "")
           << "  args=" << (int)m.nargs << " locals=" << (int)m.nlocals
           << " stack=" << m.max_stack << " returns=" << returnName(m.returns) << "\n";
        for (uint32_t pc = 0; pc < m.code.size();) {
            uint32_t len;
            os << "  " << std::setw(4) << pc << ":  " << disasmInstr(p, m, pc, &len) << "\n";
            pc += len;
        }
    }
}

// Source mode uses labels and indexed constants, preserving even unused or
// duplicate pool entries. Normal symbolic method names are retained.
void emitAssembly(const Program& p, std::ostream& os) {
    std::vector<std::string> names;
    std::set<std::string> unique;
    bool keep=true;
    for(const auto& m:p.methods) {
        if(m.name.empty() || (!std::isalpha(static_cast<unsigned char>(m.name[0])) && m.name[0]!='_') ||
           !std::all_of(m.name.begin(),m.name.end(),[](unsigned char c){ return std::isalnum(c)||c=='_'; }) ||
           !unique.insert(m.name).second) keep=false;
    }
    for(size_t i=0;i<p.methods.size();++i)
        names.push_back(keep?p.methods[i].name:"method_"+std::to_string(i));
    os << ".version " << p.version << "\n";
    for(auto& c:p.consts) {
        if(c.tag==ConstTag::Int) os << ".const int " << c.i << "\n";
        else os << ".const str \"" << escape(c.s) << "\"\n";
    }
    os << ".entry " << names[p.entry] << "\n";
    for(size_t i=0;i<p.methods.size();++i) {
        const auto& m=p.methods[i];
        os << "\n.method " << names[i] << " args=" << unsigned(m.nargs) << " locals=" << unsigned(m.nlocals)
           << " stack=" << m.max_stack << " returns=" << returnName(m.returns) << "\n";
        std::set<uint32_t> targets;
        for(uint32_t pc=0;pc<m.code.size();) {
            const auto* info=opInfo(m.code[pc]); const auto* a=m.code.data()+pc+1;
            if(info->kind==Operand::Jump) targets.insert(uint32_t(int64_t(pc)+int16_t(rd16(a))));
            pc+=1+operandSize(info->kind);
        }
        for(uint32_t pc=0;pc<m.code.size();) {
            if(targets.count(pc)) os << "L" << pc << ":\n";
            auto* info=opInfo(m.code[pc]); auto* a=m.code.data()+pc+1;
            std::string name=info->name;
            std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return std::tolower(c);});
            os << "    ";
            if(info->kind==Operand::Jump) os << name << " L" << int64_t(pc)+int16_t(rd16(a));
            else if(info->kind==Operand::Method) os << name << " " << names[rd16(a)];
            else if(info->kind==Operand::Const) os << name << " #" << rd16(a);
            else os << disasmInstr(p,m,pc);
            os << "\n"; pc+=1+operandSize(info->kind);
        }
        os << ".end\n";
    }
}

} // namespace mjvm
