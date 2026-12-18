#pragma once
#include "value.h"
#include <array>
#include <cstddef>
#include <vector>
#include <iosfwd>

namespace mjvm {
// Two equal semispaces. Each block is [handle, kind, length, payload...].
// References carry a stable handle, not a physical offset.
class Heap {
public:
    enum class Kind : int32_t { Object, IntArray, RefArray };
    explicit Heap(size_t capacity);
    void reset();
    Value allocate(Kind kind, int32_t length, const Value* roots, size_t count,
                   std::ostream* log, bool logMoves = false);
    void collect(const Value* roots, size_t count, std::ostream* log, const char* reason,
                 bool logMoves = false);
    Value field(Value ref, int32_t index) const;
    void setField(Value ref, int32_t index, Value value);
    int32_t length(Value ref) const;
    Value element(Value ref, int32_t index, Kind kind) const;
    void setElement(Value ref, int32_t index, Kind kind, Value value);
    // Diagnostic location, not a VM reference; valid until the next collection/reset.
    struct Location { size_t space; size_t offset; };
    Location location(Value ref) const { return {activeSpace_, address(ref)}; }
    size_t used() const { return used_; }
    size_t capacity() const { return active().size(); }
    size_t live() const { return handles_.size() - 1 - free_.size(); }
    size_t collections() const { return collections_; }
private:
    static constexpr size_t Header = 3;
    static constexpr size_t Dead = static_cast<size_t>(-1);
    // Keep the old address until the entire copy succeeds. nextOffset is the
    // forwarding address in the destination (Dead means not forwarded).
    struct Handle { size_t offset = Dead; size_t nextOffset = Dead; };
    std::array<std::vector<Value>, 2> spaces_;
    size_t activeSpace_ = 0;
    std::vector<Value>& active() { return spaces_[activeSpace_]; }
    const std::vector<Value>& active() const { return spaces_[activeSpace_]; }
    std::vector<Handle> handles_;
    std::vector<int32_t> free_;
    size_t used_ = 0, collections_ = 0;
    size_t address(Value ref) const;
    size_t slot(Value ref, int32_t index, Kind kind) const;
};
} // namespace mjvm
