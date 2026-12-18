#include "heap.h"
#include <algorithm>
#include <limits>
#include <ostream>

namespace mjvm {
namespace {
size_t checkedCapacity(size_t capacity) {
    if (capacity > static_cast<size_t>(INT32_MAX))
        throw VmError(ErrorKind::OutOfMemory, "heap capacity exceeds INT32_MAX slots");
    return capacity;
}
} // namespace
Heap::Heap(size_t capacity) : spaces_{std::vector<Value>(checkedCapacity(capacity)), std::vector<Value>(capacity)} { reset(); }
void Heap::reset() {
    used_ = collections_ = activeSpace_ = 0;
    handles_.clear(); handles_.push_back({}); // handle 0 is null
    free_.clear();
}
Value Heap::allocate(Kind kind, int32_t length, const Value* roots, size_t count, std::ostream* log, bool logMoves) {
    if (length < 0) throw VmError(ErrorKind::BoundsError, "negative allocation length");
    const size_t need = Header + static_cast<size_t>(length);
    if (need > capacity()) throw VmError(ErrorKind::OutOfMemory, "object exceeds semispace capacity");
    if (need > capacity() - used_) collect(roots, count, log, "allocation", logMoves);
    if (need > capacity() - used_) throw VmError(ErrorKind::OutOfMemory, "live objects leave insufficient heap space");
    int32_t id;
    if (free_.empty()) {
        id = static_cast<int32_t>(handles_.size());
        handles_.push_back({});
    } else { id = free_.back(); free_.pop_back(); }
    handles_[id] = {used_, Dead};
    active()[used_] = id;
    active()[used_ + 1] = static_cast<int32_t>(kind);
    active()[used_ + 2] = length;
    // Untyped object fields start at null; int arrays start at zero.
    std::fill_n(active().begin() + used_ + Header, length,
                kind == Kind::IntArray ? Value(0) : Value::ref(0));
    used_ += need;
    return Value::ref(id);
}
void Heap::collect(const Value* roots, size_t count, std::ostream* log,
                   const char* reason, bool logMoves) {
    const size_t before = used_, objectsBefore = live();
    const size_t fromSpace = activeSpace_, toSpace = 1 - fromSpace;
    const auto& from = spaces_[fromSpace];
    auto& to = spaces_[toSpace];
    // Reserve before committing; no allocation is needed in the commit phase.
    free_.reserve(handles_.size());
    for (auto& h : handles_) h.nextOffset = Dead;
    size_t tail = 0, copied = 0, shifted = 0;
    auto forward = [&](Value v) {
        if (!v.isRef() || v.payload == 0) return;
        // Resolve through the old table throughout the copy. A bad root or
        // edge must not leave the active heap pointing into the other space.
        const size_t old = address(v);
        auto& h = handles_[static_cast<size_t>(v.payload)];
        if (h.nextOffset != Dead) return; // shared/cyclic reference
        const size_t size = Header + static_cast<size_t>(from[old + 2].asInt());
        if (size > capacity() - tail)
            throw VmError(ErrorKind::OutOfMemory, "live objects exceed semispace capacity");
        std::copy_n(from.begin() + old, size, to.begin() + tail);
        h.nextOffset = tail;
        if (old != tail) ++shifted;
        tail += size; ++copied;
    };
    // Cheney: destination blocks themselves form the breadth-first queue.
    for (size_t i = 0; i < count; ++i) forward(roots[i]);
    for (size_t scan = 0; scan < tail;) {
        const size_t length = static_cast<size_t>(to[scan + 2].asInt());
        for (size_t i = 0; i < length; ++i) forward(to[scan + Header + i]);
        scan += Header + length;
    }
    // Commit: all objects have been physically copied. Publish new offsets
    // and switch the active space together, with the VM stopped.
    free_.clear();
    for (size_t i = 1; i < handles_.size(); ++i) {
        auto& h = handles_[i];
        h.offset = h.nextOffset;
        h.nextOffset = Dead;
        if (h.offset == Dead) free_.push_back(static_cast<int32_t>(i));
    }
    activeSpace_ = toSpace; used_ = tail; ++collections_;
    if (log) {
        *log << "[gc #" << collections_ << " reason=" << reason
             << "] slots=" << before << "->" << used_ << "/" << capacity()
             << " objects=" << objectsBefore << "->" << copied
             << " reclaimed=" << before - used_ << " moved=" << copied
             << " space=" << fromSpace << "->" << toSpace
             << " offset_changed=" << shifted << '\n';
        if (logMoves) {
            // Old space is intact until the next allocation/collection.
            // Walk its blocks in allocation order to report both locations.
            for (size_t old = 0; old < before;) {
                const auto id = from[old].asInt();
                const size_t size = Header + static_cast<size_t>(from[old + 2].asInt());
                const auto now = handles_[static_cast<size_t>(id)].offset;
                if (now != Dead)
                    *log << "[gc-move #" << collections_ << "] ref#" << id
                         << " from=" << fromSpace << ':' << old
                         << " to=" << toSpace << ':' << now << " slots=" << size << '\n';
                old += size;
            }
        }
    }
}
size_t Heap::address(Value ref) const {
    const int32_t id = ref.asRef();
    if (id == 0) throw VmError(ErrorKind::NullReference, "null reference");
    if (id < 0 || static_cast<size_t>(id) >= handles_.size() || handles_[id].offset == Dead)
        throw VmError(ErrorKind::TypeError, "invalid heap handle");
    return handles_[id].offset;
}
size_t Heap::slot(Value ref, int32_t index, Kind kind) const {
    size_t a = address(ref);
    if (active()[a + 1].asInt() != static_cast<int32_t>(kind))
        throw VmError(ErrorKind::TypeError, "wrong heap object kind");
    if (index < 0 || index >= active()[a + 2].asInt())
        throw VmError(ErrorKind::BoundsError, "field/array index out of bounds: " + std::to_string(index));
    return a + Header + static_cast<size_t>(index);
}
Value Heap::field(Value r, int32_t i) const { return active()[slot(r, i, Kind::Object)]; }
void Heap::setField(Value r, int32_t i, Value v) { active()[slot(r, i, Kind::Object)] = v; }
int32_t Heap::length(Value r) const {
    size_t a = address(r);
    if (active()[a + 1].asInt() == static_cast<int32_t>(Kind::Object))
        throw VmError(ErrorKind::TypeError, "arraylength requires an array");
    return active()[a + 2].asInt();
}
Value Heap::element(Value r, int32_t i, Kind kind) const { return active()[slot(r, i, kind)]; }
void Heap::setElement(Value r, int32_t i, Kind kind, Value v) {
    if (kind == Kind::IntArray) v.asInt(); else v.asRef();
    active()[slot(r, i, kind)] = v;
}
} // namespace mjvm
