// Единый тип ошибок ВМ: загрузчик, верификатор и интерпретатор бросают VmError.
#pragma once
#include <stdexcept>
#include <string>
#include <vector>

namespace mjvm {

// Порядок важен: всё, что <= VerifyError, считается ошибкой загрузки.
enum class ErrorKind {
    Io, BadFormat, VerifyError,
    StackOverflow, StackUnderflow, CallDepth, DivisionByZero,
    InputEof, InputInvalid, StepLimit, TypeError, NullReference, BoundsError, OutOfMemory
};

inline const char* kindName(ErrorKind k) {
    switch (k) {
        case ErrorKind::Io:             return "IoError";
        case ErrorKind::BadFormat:      return "BadFormat";
        case ErrorKind::VerifyError:    return "VerifyError";
        case ErrorKind::StackOverflow:  return "StackOverflow";
        case ErrorKind::StackUnderflow: return "StackUnderflow";
        case ErrorKind::CallDepth:      return "CallDepthExceeded";
        case ErrorKind::DivisionByZero: return "DivisionByZero";
        case ErrorKind::InputEof:       return "InputEof";
        case ErrorKind::InputInvalid:   return "InputInvalid";
        case ErrorKind::TypeError:       return "TypeError";
        case ErrorKind::NullReference:   return "NullReference";
        case ErrorKind::BoundsError:     return "BoundsError";
        case ErrorKind::OutOfMemory:    return "OutOfMemory";
        case ErrorKind::StepLimit:      return "StepLimitExceeded";
    }
    return "Unknown";
}

class VmError : public std::runtime_error {
public:
    VmError(ErrorKind k, const std::string& msg) : std::runtime_error(msg), kind(k) {}
    ErrorKind kind;
    bool hasVerifyLocation = false;
    std::string verifyMethod;
    size_t verifyOffset = 0;
    std::string where;                  // "method 'f', offset 9, instruction IDIV"
    std::vector<std::string> backtrace; // стек вызовов, от верхнего к нижнему
    bool isLoadError() const { return kind <= ErrorKind::VerifyError; }
};

inline VmError verificationError(const std::string& method,size_t pc,const std::string& msg) {
    VmError e(ErrorKind::VerifyError,"method '"+method+"' offset "+std::to_string(pc)+": "+msg);
    e.hasVerifyLocation=true; e.verifyMethod=method; e.verifyOffset=pc; return e;
}
} // namespace mjvm
