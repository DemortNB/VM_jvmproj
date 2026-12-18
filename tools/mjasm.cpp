// mjasm — ассемблер текстовых .asm в бинарный .mjb
//   mjasm [-o out.mjb] input.asm
//
// Синтаксис:
//   ; комментарий
//   .entry main                      (необязательно; по умолчанию метод "main")
//   .method name args=N locals=N stack=N returns=int|ref|void
//   label:
//       iconst 10 | ldc 100000 | print_str "text\n" | iinc 0 1 | call name | goto label ...
//   .end
#include "opcodes.h"
#include "program.h"
#include "error.h"
#include <set>
#include <utility>

#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>

using namespace mjvm;

namespace {

struct AsmError : std::runtime_error { using std::runtime_error::runtime_error; };

[[noreturn]] void err(int line, const std::string& msg) {
    throw AsmError(std::to_string(line) + ": error: " + msg);
}

// Токен: слово, "строка" (хранится с ведущей " и уже раскодированная) или 'c'.
int hexDigit(char c) {
    if(c>='0' && c<='9') return c-'0';
    if(c>='a' && c<='f') return c-'a'+10;
    if(c>='A' && c<='F') return c-'A'+10;
    return -1;
}
std::vector<std::string> tokenize(const std::string& s, int ln) {
    std::vector<std::string> t;
    size_t i = 0;
    while (i < s.size()) {
        char c = s[i];
        if (std::isspace((unsigned char)c)) { ++i; continue; }
        if (c == ';') break;
        if (c == '"') {
            std::string v = "\"";
            ++i;
            for (;; ++i) {
                if (i >= s.size()) err(ln, "unterminated string literal");
                if (s[i] == '"') { ++i; break; }
                if (s[i] == '\\') {
                    if (++i >= s.size()) err(ln, "bad escape");
                    switch (s[i]) {
                        case 'n': v += '\n'; break;
                        case 't': v += '\t'; break;
                        case 'r': v += '\r'; break;
                        case '0': v += '\0'; break;
                        case 'x': {
                            if (i+2>=s.size() || hexDigit(s[i+1])<0 || hexDigit(s[i+2])<0) err(ln,"invalid hex escape");
                            v += static_cast<char>(16*hexDigit(s[i+1])+hexDigit(s[i+2])); i+=2; break;
                        }
                        case '\\': v += '\\'; break;
                        case '"': v += '"'; break;
                        default: err(ln, std::string("unknown escape \\") + s[i]);
                    }
                } else v += s[i];
            }
            t.push_back(v);
        } else if (c == '\'') {
            size_t j = i + 1;
            if (j < s.size() && s[j] == '\\') j += 2; else j += 1;
            if (j >= s.size() || s[j] != '\'') err(ln, "bad character literal");
            t.push_back(s.substr(i, j - i + 1));
            i = j + 1;
        } else {
            size_t j = i;
            while (j < s.size() && !std::isspace((unsigned char)s[j]) && s[j] != ';') ++j;
            t.push_back(s.substr(i, j - i));
            i = j;
        }
    }
    return t;
}

int64_t parseInt(const std::string& tok, int ln) {
    if (tok.size() >= 3 && tok[0] == '\'') {
        if (tok[1] == '\\') {
            switch (tok[2]) {
                case 'n': return '\n'; case 't': return '\t'; case 'r': return '\r';
                case '0': return 0; case '\\': return '\\'; case '\'': return '\'';
                default: err(ln, "unknown escape in character literal");
            }
        }
        return (unsigned char)tok[1];
    }
    char* end = nullptr;
    errno = 0;
    long long v = std::strtoll(tok.c_str(), &end, 0);
    if (tok.empty() || end != tok.c_str()+tok.size() || errno) err(ln, "expected an integer, got '" + tok + "'");
    return v;
}

struct Item { uint8_t op; std::vector<std::string> ops; int line; uint32_t pc; };
struct AsmMethod {
    std::string name;
    int64_t nargs = 0, nlocals = 0, maxstack = 0;
    ReturnKind ret = ReturnKind::Void;
    int line = 0;
    std::vector<Item> items;
    std::map<std::string, uint32_t> labels;
    uint32_t size = 0;
};

size_t operandCount(Operand k) {
    switch (k) {
        case Operand::None: return 0;
        case Operand::LocalI16: return 2;
        default: return 1;
    }
}

void w8(std::vector<uint8_t>& o, uint32_t v) { o.push_back((uint8_t)v); }
void w16(std::vector<uint8_t>& o, uint32_t v) { w8(o, v); w8(o, v >> 8); }
void w32(std::vector<uint8_t>& o, uint32_t v) { w16(o, v); w16(o, v >> 16); }

} // namespace

int main(int argc, char** argv) {
    std::string in, out;
    bool unchecked=false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-o") {
            if(i+1>=argc || !out.empty()) { std::cerr << "mjasm: -o requires one output path\n"; return 1; }
            out=argv[++i];
        }
        else if(a=="--unchecked") unchecked=true;
        else if (a == "-h" || a == "--help") { std::cerr << "usage: mjasm [--unchecked] [-o out.mjb] input.asm\n"; return 0; }
        else if (!a.empty() && a[0]=='-') { std::cerr << "mjasm: unknown option " << a << "\n"; return 1; }
        else if (in.empty()) in = a;
        else { std::cerr << "mjasm: too many arguments\n"; return 1; }
    }
    if (in.empty()) { std::cerr << "usage: mjasm [--unchecked] [-o out.mjb] input.asm\n"; return 1; }
    if (out.empty()) {
        out = in;
        size_t dot = out.rfind('.');
        size_t slash=out.find_last_of("/\\");
        if(dot!=std::string::npos && (slash==std::string::npos || dot>slash)) out.erase(dot);
        out += ".mjb";
    }
    if(in==out) { std::cerr << "mjasm: input and output must differ\n"; return 1; }

    try {
        std::ifstream f(in);
        if (!f) throw AsmError("cannot open '" + in + "'");

        std::map<std::string, uint8_t> mnemonics;
        for (int c = 0; c < 256; ++c)
            if (const OpInfo* i = opInfo((uint8_t)c)) mnemonics[i->name] = (uint8_t)c;

        // ---- разбор ----
        std::vector<AsmMethod> methods;
        std::string entryName = "main";
        bool entrySeen=false, versionSeen=false;
        uint16_t version=kVersion;
        std::vector<Constant> explicitConsts;
        AsmMethod* cur = nullptr;
        std::string line;
        int ln = 0;
        while (std::getline(f, line)) {
            ++ln;
            auto tok = tokenize(line, ln);
            size_t k = 0;
            while (k < tok.size() && tok[k].size() > 1 && tok[k].back() == ':' && tok[k][0] != '"') {
                if (!cur) err(ln, "label outside of a method");
                std::string name = tok[k].substr(0, tok[k].size() - 1);
                if (cur->labels.count(name)) err(ln, "duplicate label '" + name + "'");
                cur->labels[name] = cur->size;
                ++k;
            }
            if (k >= tok.size()) continue;
            const std::string& head = tok[k];

            if (head == ".entry") {
                if (cur || k + 2 != tok.size()) err(ln, ".entry expects one method name outside methods");
                if(entrySeen) err(ln,"duplicate .entry");
                entrySeen=true; entryName = tok[k + 1];
            } else if (head == ".version") {
                if(cur || !methods.empty() || versionSeen || k+2!=tok.size()) err(ln,"invalid or duplicate .version");
                auto v=parseInt(tok[k+1],ln);
                if(v!=1 && v!=2) err(ln,"version must be 1 or 2");
                version=static_cast<uint16_t>(v); versionSeen=true;
            } else if (head == ".const") {
                if(cur || !methods.empty() || k+3!=tok.size()) err(ln,".const requires type and literal before methods");
                if(explicitConsts.size()>=UINT16_MAX) err(ln,"too many constants");
                Constant c;
                if(tok[k+1]=="int") {
                    auto v=parseInt(tok[k+2],ln);
                    if(v<INT32_MIN || v>int64_t(UINT32_MAX)) err(ln,"int constant outside 32-bit range");
                    c.tag=ConstTag::Int;
                    c.i=v>INT32_MAX ? static_cast<int32_t>(v-4294967296LL) : static_cast<int32_t>(v);
                } else if(tok[k+1]=="str" && !tok[k+2].empty() && tok[k+2][0]=='"') {
                    c.tag=ConstTag::Str; c.s=tok[k+2].substr(1);
                    if(c.s.size()>UINT16_MAX) err(ln,"string too long");
                } else err(ln,".const expects int or str literal");
                explicitConsts.push_back(std::move(c));
            } else if (head == ".method") {
                if (cur) err(ln, "nested .method (missing .end?)");
                if (k + 1 >= tok.size()) err(ln, ".method needs a name");
                methods.emplace_back();
                cur = &methods.back();
                cur->name = tok[k + 1];
                cur->line = ln;
                for (const auto& m : methods)
                    if (&m != cur && m.name == cur->name) err(ln, "duplicate method '" + cur->name + "'");
                std::set<std::string> attributes;
                for (size_t j = k + 2; j < tok.size(); ++j) {
                    size_t eq = tok[j].find('=');
                    if (eq == std::string::npos) err(ln, "expected key=value, got '" + tok[j] + "'");
                    std::string key = tok[j].substr(0, eq), val = tok[j].substr(eq + 1);
                    if(!attributes.insert(key).second) err(ln,"duplicate attribute: "+key);
                    if (key == "args") cur->nargs = parseInt(val, ln);
                    else if (key == "locals") cur->nlocals = parseInt(val, ln);
                    else if (key == "stack") cur->maxstack = parseInt(val, ln);
                    else if (key == "returns") {
                        if (val == "int") cur->ret = ReturnKind::Int;
                        else if (val == "void") cur->ret = ReturnKind::Void;
                        else if (val == "ref") cur->ret = ReturnKind::Ref;
                        else err(ln, "returns must be int, ref or void");
                    } else err(ln, "unknown attribute '" + key + "'");
                }
                if (cur->nargs < 0 || cur->nargs > 255 || cur->nlocals < 0 || cur->nlocals > 255 ||
                    cur->maxstack < 0 || cur->maxstack > 65535)
                    err(ln, "args/locals must be 0..255 and stack 0..65535");
                if(cur->nlocals < cur->nargs) {
                    if(attributes.count("locals")) err(ln,"locals must be >= args");
                    cur->nlocals=cur->nargs;
                }
            } else if (head == ".end") {
                if (!cur || k + 1 != tok.size()) err(ln, "unexpected .end or extra operands");
                cur = nullptr;
            } else if (head[0] == '.') {
                err(ln, "unknown directive '" + head + "'");
            } else {
                if (!cur) err(ln, "instruction outside of a method");
                std::string up;
                for (char c : head) up += (char)std::toupper((unsigned char)c);
                auto it = mnemonics.find(up);
                if (it == mnemonics.end()) err(ln, "unknown instruction '" + head + "'");
                const OpInfo* info = opInfo(it->second);
                Item item{it->second, {tok.begin() + k + 1, tok.end()}, ln, cur->size};
                if (item.ops.size() != operandCount(info->kind))
                    err(ln, "'" + head + "' expects " + std::to_string(operandCount(info->kind)) +
                            " operand(s), got " + std::to_string(item.ops.size()));
                if (cur->size > UINT32_MAX - 1 - operandSize(info->kind)) err(ln, "method code too long");
                cur->size += 1 + operandSize(info->kind);
                cur->items.push_back(std::move(item));
            }
        }
        if(f.bad()) throw AsmError("error reading input");
        if (cur) err(ln, "missing .end for method '" + cur->name + "'");
        if (methods.empty()) throw AsmError(in + ": error: no methods defined");

        if (methods.size() > UINT16_MAX) err(ln, "too many methods");
        for (const auto& m : methods) if (m.name.size() > UINT16_MAX) err(m.line, "method name too long");
        std::map<std::string, uint16_t> methodIndex;
        for (size_t i = 0; i < methods.size(); ++i) methodIndex[methods[i].name] = (uint16_t)i;
        if (!methodIndex.count(entryName)) throw AsmError(in + ": error: entry method '" + entryName + "' not found");

        // ---- генерация ----
        std::vector<Constant> consts=explicitConsts;
        std::map<int32_t, uint16_t> intIdx;
        std::map<std::string, uint16_t> strIdx;
        for(size_t i=0;i<consts.size();++i) {
            if(consts[i].tag==ConstTag::Int) intIdx.emplace(consts[i].i,static_cast<uint16_t>(i));
            else strIdx.emplace(consts[i].s,static_cast<uint16_t>(i));
        }
        auto internInt = [&](int32_t v, int ln) {
            auto it = intIdx.find(v);
            if (it != intIdx.end()) return it->second;
            if (consts.size() >= 65535) err(ln, "too many constants");
            Constant c; c.tag = ConstTag::Int; c.i = v;
            consts.push_back(c);
            return intIdx[v] = (uint16_t)(consts.size() - 1);
        };
        auto internStr = [&](const std::string& s, int ln) {
            auto it = strIdx.find(s);
            if (it != strIdx.end()) return it->second;
            if (consts.size() >= 65535) err(ln, "too many constants");
            if (s.size() > 65535) err(ln, "string literal too long");
            Constant c; c.tag = ConstTag::Str; c.s = s;
            consts.push_back(c);
            return strIdx[s] = (uint16_t)(consts.size() - 1);
        };

        std::vector<std::vector<uint8_t>> codes;
        for (auto& m : methods) {
            std::vector<uint8_t> code;
            for (auto& it : m.items) {
                const OpInfo* info = opInfo(it.op);
                w8(code, it.op);
                switch (info->kind) {
                    case Operand::None: break;
                    case Operand::U16: {
                        int64_t v = parseInt(it.ops[0], it.line);
                        if (v < 0 || v > UINT16_MAX) err(it.line, "operand must be 0..65535");
                        w16(code, static_cast<uint16_t>(v));
                        break;
                    }
                    case Operand::I32: {
                        int64_t v = parseInt(it.ops[0], it.line);
                        if (v < INT32_MIN || v > (int64_t)UINT32_MAX) err(it.line, "value does not fit in 32 bits");
                        w32(code, (uint32_t)v);
                        break;
                    }
                    case Operand::Const: {
                        if(it.ops[0].size()>1 && it.ops[0][0]=='#') {
                            auto n=parseInt(it.ops[0].substr(1),it.line);
                            if(n<0 || static_cast<size_t>(n)>=consts.size()) err(it.line,"constant index out of range");
                            auto want=it.op==OP_PRINT_STR ? ConstTag::Str : ConstTag::Int;
                            if(consts[n].tag!=want) err(it.line,"constant index has wrong type");
                            w16(code,static_cast<uint16_t>(n)); break;
                        }
                        if (it.op == OP_PRINT_STR) {
                            if (it.ops[0][0] != '"') err(it.line, "print_str expects a \"string\" literal");
                            w16(code, internStr(it.ops[0].substr(1), it.line));
                        } else {
                            int64_t v = parseInt(it.ops[0], it.line);
                            if (v < INT32_MIN || v > int64_t(UINT32_MAX)) err(it.line, "ldc value does not fit in 32 bits");
                            int32_t n=v>INT32_MAX ? static_cast<int32_t>(v-4294967296LL) : static_cast<int32_t>(v);
                            w16(code, internInt(n, it.line));
                        }
                        break;
                    }
                    case Operand::Local:
                    case Operand::LocalI16: {
                        int64_t l = parseInt(it.ops[0], it.line);
                        if (l < 0 || l > 255) err(it.line, "local index must be 0..255");
                        w8(code, (uint32_t)l);
                        if (info->kind == Operand::LocalI16) {
                            int64_t d = parseInt(it.ops[1], it.line);
                            if (d < INT16_MIN || d > INT16_MAX) err(it.line, "iinc delta must fit in int16");
                            w16(code, (uint16_t)(int16_t)d);
                        }
                        break;
                    }
                    case Operand::Jump: {
                        int64_t off;
                        const std::string& t = it.ops[0];
                        if (t[0] == '+' || t[0] == '-') {   // сырое относительное смещение (для тестов верификатора)
                            off = parseInt(t, it.line);
                        } else {
                            auto l = m.labels.find(t);
                            if (l == m.labels.end()) err(it.line, "unknown label '" + t + "'");
                            off = (int64_t)l->second - (int64_t)it.pc;
                        }
                        if (off < INT16_MIN || off > INT16_MAX) err(it.line, "jump too far");
                        w16(code, (uint16_t)(int16_t)off);
                        break;
                    }
                    case Operand::Method: {
                        auto mi = methodIndex.find(it.ops[0]);
                        if (mi == methodIndex.end()) err(it.line, "unknown method '" + it.ops[0] + "'");
                        w16(code, mi->second);
                        break;
                    }
                }
            }
            codes.push_back(std::move(code));
        }

        // ---- verification of the same in-memory Program used by the loader ----
        if(!unchecked) {
            Program p; p.version=version; p.entry=methodIndex.at(entryName); p.consts=consts;
            for(size_t i=0;i<methods.size();++i) {
                const auto& m=methods[i]; Method outm;
                outm.name=m.name; outm.nargs=static_cast<uint8_t>(m.nargs);
                outm.nlocals=static_cast<uint8_t>(m.nlocals); outm.max_stack=static_cast<uint16_t>(m.maxstack);
                outm.returns=m.ret; outm.code=codes[i];
                p.methods.push_back(std::move(outm));
            }
            try { verifyProgram(p); } catch(const VmError& e) {
                // Both verification passes attach method/offset. Map to source.
                if(e.hasVerifyLocation) {
                    for(auto& m:methods) if(m.name==e.verifyMethod) {
                        for(auto& it:m.items) if(it.pc==e.verifyOffset) err(it.line,e.what());
                        err(m.line,e.what());
                    }
                }
                throw AsmError(e.what());
            }
        }
        // ---- запись файла ----
        std::vector<uint8_t> o;
        for (char c : kMagic) w8(o, (uint8_t)c);
        w16(o, version);
        w16(o, (uint32_t)consts.size());
        for (auto& c : consts) {
            w8(o, (uint8_t)c.tag);
            if (c.tag == ConstTag::Int) w32(o, (uint32_t)c.i);
            else { w16(o, (uint32_t)c.s.size()); for (char ch : c.s) w8(o, (uint8_t)ch); }
        }
        w16(o, (uint32_t)methods.size());
        w16(o, methodIndex[entryName]);
        for (size_t i = 0; i < methods.size(); ++i) {
            auto& m = methods[i];
            w16(o, (uint32_t)m.name.size());
            for (char ch : m.name) w8(o, (uint8_t)ch);
            w8(o, (uint32_t)m.nargs);
            w8(o, (uint32_t)m.nlocals);
            w8(o, static_cast<uint8_t>(m.ret));
            w16(o, (uint32_t)m.maxstack);
            w32(o, (uint32_t)codes[i].size());
            o.insert(o.end(), codes[i].begin(), codes[i].end());
        }
        std::ofstream of(out, std::ios::binary);
        if (!of) throw AsmError("cannot write '" + out + "'");
        of.write((const char*)o.data(), (std::streamsize)o.size());
        of.close();
        if (!of) throw AsmError("cannot finish writing '" + out + "'");
    } catch (const AsmError& e) {
        std::cerr << "mjasm: " << in << ":" << e.what() << "\n";
        return 1;
    } catch(const std::bad_alloc&) {
        std::cerr << "mjasm: insufficient host memory\n"; return 1;
    } catch(const std::length_error&) {
        std::cerr << "mjasm: input or generated program too large\n"; return 1;
    }
    return 0;
}
