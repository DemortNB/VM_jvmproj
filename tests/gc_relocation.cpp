// Unit tests inspect physical locations independently of the VM's log.
// Do not use assert: Release builds define NDEBUG.
#include "heap.h"
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace mjvm;
using Kind = Heap::Kind;
static unsigned checks = 0;
static void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
    ++checks;
}
static void at(const Heap& h, Value v, size_t space, size_t offset) {
    auto loc = h.location(v);
    check(loc.space == space && loc.offset == offset, "incorrect physical location");
}
static Value alloc(Heap& h, Kind k, int32_t n) {
    return h.allocate(k, n, nullptr, 0, nullptr);
}
static void collect(Heap& h, const Value* roots, size_t n) {
    h.collect(roots, n, nullptr, "test");
}
template<class F> static void error(ErrorKind expected, F action) {
    try { action(); } catch (const VmError& e) {
        check(e.kind == expected, "wrong error kind"); return;
    }
    throw std::runtime_error("expected VmError");
}
static void graph() {
    Heap h(24);
    Value garbage = alloc(h, Kind::Object, 0); // 0..2
    Value root = alloc(h, Kind::Object, 2);    // 3..7
    Value gap = alloc(h, Kind::Object, 1);     // 8..11
    Value refs = alloc(h, Kind::RefArray, 2);  // 12..16
    Value ints = alloc(h, Kind::IntArray, 2);  // 17..21
    h.setField(root, 0, refs); h.setField(root, 1, root);
    h.setElement(refs, 0, Kind::RefArray, ints);
    h.setElement(refs, 1, Kind::RefArray, root);
    h.setElement(ints, 0, Kind::IntArray, 42);
    h.setElement(ints, 1, Kind::IntArray, -7);
    at(h, root, 0, 3); at(h, refs, 0, 12); at(h, ints, 0, 17);
    Value roots[] = {root, root, Value(garbage.asRef()), Value::ref(0)};
    std::ostringstream log;
    h.collect(roots, 4, &log, "test", true);
    at(h, root, 1, 0); at(h, refs, 1, 5); at(h, ints, 1, 10);
    check(h.used() == 15 && h.live() == 3, "graph not compacted");
    check(h.field(root, 0).asRef() == refs.asRef(), "field reference changed");
    check(h.field(root, 1).asRef() == root.asRef(), "self cycle broken");
    check(h.element(refs, 0, Kind::RefArray).asRef() == ints.asRef(), "array reference changed");
    check(h.element(refs, 1, Kind::RefArray).asRef() == root.asRef(), "cycle broken");
    check(h.length(ints) == 2 && h.length(refs) == 2, "array header lost");
    check(h.element(ints, 0, Kind::IntArray).asInt() == 42 &&
          h.element(ints, 1, Kind::IntArray).asInt() == -7, "array data lost");
    error(ErrorKind::TypeError, [&] { h.location(garbage); });
    error(ErrorKind::TypeError, [&] { h.location(gap); });
    check(log.str().find("moved=3 space=0->1 offset_changed=3") != std::string::npos, "bad summary");
    check(log.str().find("ref#2 from=0:3 to=1:0 slots=5") != std::string::npos, "bad relocation log");
    check(log.str().find("ref#1 from=") == std::string::npos, "garbage reported as moved");
    // Mutate the new bank; a second collection must copy the updated payload.
    h.setElement(ints, 0, Kind::IntArray, 99);
    Value filler = alloc(h, Kind::Object, 6);
    at(h, filler, 1, 15);
    check(h.used() == 24, "free suffix could not be allocated");
    collect(h, roots, 4);
    at(h, root, 0, 0); at(h, refs, 0, 5); at(h, ints, 0, 10);
    check(h.element(ints, 0, Kind::IntArray).asInt() == 99, "second copy read stale bank");
    check(h.used() == 15 && h.live() == 3, "second GC leaked filler");
    // A different root order changes placement, not identity.
    Value reordered[] = {ints, root};
    collect(h, reordered, 2);
    at(h, ints, 1, 0); at(h, root, 1, 5); at(h, refs, 1, 10);
    check(h.field(root, 0).asRef() == refs.asRef(), "reference broken by reorder");
    collect(h, nullptr, 0);
    check(h.used() == 0 && h.live() == 0, "unreachable cycle survived");
    h.reset();
    at(h, alloc(h, Kind::Object, 0), 0, 0);
    check(h.collections() == 0, "reset did not reset GC count");
}
static void automatic() {
    Heap h(12);
    alloc(h, Kind::Object, 1);
    Value root = alloc(h, Kind::Object, 1);
    alloc(h, Kind::Object, 1);
    h.setField(root, 0, Value(123));
    at(h, root, 0, 4);
    std::ostringstream log;
    Value added = h.allocate(Kind::Object, 1, &root, 1, &log, true);
    at(h, root, 1, 0); at(h, added, 1, 4);
    check(h.field(root, 0).asInt() == 123, "automatic collection lost field");
    check(h.collections() == 1 && h.used() == 8, "automatic collection failed");
    check(log.str().find("reason=allocation") != std::string::npos, "missing automatic event");
    Value roots[] = {root, added};
    error(ErrorKind::OutOfMemory, [&] { h.allocate(Kind::Object, 2, roots, 2, nullptr); });
    at(h, root, 0, 0); at(h, added, 0, 4);
    check(h.field(root, 0).asInt() == 123 && h.used() == 8, "OOM retry corrupted survivors");
}
static void failedCopy() {
    Heap h(12);
    alloc(h, Kind::Object, 0);
    Value root = alloc(h, Kind::Object, 1);
    h.setField(root, 0, Value(77));
    Value badRoots[] = {root, Value::ref(-1)};
    error(ErrorKind::TypeError, [&] { collect(h, badRoots, 2); });
    at(h, root, 0, 3);
    check(h.field(root, 0).asInt() == 77 && h.used() == 7 && h.collections() == 0 && h.live() == 2,
          "failed copy changed committed heap");
    collect(h, &root, 1);
    at(h, root, 1, 0);
    check(h.field(root, 0).asInt() == 77 && h.used() == 4 && h.live() == 1, "retry after failed copy failed");
}
int main() {
    try { graph(); automatic(); failedCopy(); }
    catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
    std::cout << checks << " relocation checks passed\n";
}
