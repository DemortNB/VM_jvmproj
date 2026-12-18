#pragma once
#include "error.h"
#include <cstdint>
#include <ostream>

namespace mjvm {
// No implicit conversion back to integer: references cannot enter arithmetic.
struct Value {
    enum class Tag : uint8_t { Int, Ref };
    int32_t payload = 0;
    Tag tag = Tag::Int;
    Value() = default;
    Value(int32_t n) : payload(n) {}
    static Value ref(int32_t handle) { Value v(handle); v.tag = Tag::Ref; return v; }
    bool isRef() const { return tag == Tag::Ref; }
    int32_t asInt() const {
        if (isRef()) throw VmError(ErrorKind::TypeError, "expected int, got reference");
        return payload;
    }
    int32_t asRef() const {
        if (!isRef()) throw VmError(ErrorKind::TypeError, "expected reference, got int");
        return payload;
    }
};
inline std::ostream& operator<<(std::ostream& os, Value v) {
    if (!v.isRef()) return os << v.payload;
    if (v.payload == 0) return os << "null";
    return os << "ref#" << v.payload;
}
} // namespace mjvm
