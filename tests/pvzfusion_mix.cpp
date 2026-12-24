// Test-only ABI fixture. The registration, tuple constructor, ordering,
// disassembly and lookup routines all come from the typed IDA object.
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

using Word = long long;
using Table = std::map<Word, Word>;
static_assert(sizeof(Word) == sizeof(void *));
static Table first, second, inverse;
static std::set<int> members;
static unsigned writes;
struct Class {
    char pad[184]{};
    void *statics{};
    char tail[32]{};
    uint32_t initialized{};
    void *storage{};
};
static_assert(offsetof(Class, statics) == 184 && offsetof(Class, initialized) == 224);

extern "C" {
#define PF_SLOT(name, value) extern Word name;
#include "mix_slots.inc"
#undef PF_SLOT
}
struct alignas(8) Slot {
    Word *address;
    Word token;
    Word handle;
};
static Slot slots[] = {
#define PF_SLOT(name, value) {&name, value, 0},
#include "mix_slots.inc"
#undef PF_SLOT
};
static Class types[2];
static Word tables[] = {Word(&first), Word(&second), Word(&inverse)};
static Word sets[] = {Word(&members)};

static Slot &lookup(void *p) {
    for (auto &slot : slots)
        if (slot.address == p) return slot;
    std::abort();
}

extern "C" {
// Resolve only the original tokens in this isolated test state.
void pfz_0036FA60(void *address) {
    auto &slot = lookup(address);
    assert(*slot.address == slot.token || *slot.address == slot.handle);
    *slot.address = slot.handle;
}
void pfz_00324C30(Word handle) {
    auto &type = *reinterpret_cast<Class *>(handle);
    assert(&type == &types[0] || &type == &types[1]);
    assert(type.storage);
    type.statics = type.storage;
    type.initialized = 1;
}
[[noreturn]] void pfz_0036FCC0() {
    std::fputs("Unexpected IL2CPP null reference\n", stderr);
    std::abort();
}

// Host implementations of the generic collection operations used by this test.
void pfz_01518660(Word obj, Word key, int value, Word method) {
    assert(method == lookup(&qword_1836ACCC8).handle);
    (*reinterpret_cast<Table *>(obj))[key] = value;
    ++writes;
}
void pfz_015694F0(Word obj, int key, Word value, Word method) {
    assert(method == lookup(&qword_1836DACB0).handle);
    (*reinterpret_cast<Table *>(obj))[key] = value;
}
bool pfz_01559EA0(Word obj, int key, Word method) {
    assert(method == lookup(&qword_1836DAB20).handle);
    return reinterpret_cast<Table *>(obj)->contains(key);
}
bool pfz_015135C0(Word obj, Word key, int *value, Word method) {
    assert(method == lookup(&qword_1836ACA70).handle);
    auto &table = *reinterpret_cast<Table *>(obj);
    auto it = table.find(key);
    *value = it == table.end() ? 0 : static_cast<int>(it->second);
    return it != table.end();
}
bool pfz_01564DC0(Word obj, int key, Word dest, Word method) {
    assert(method == lookup(&qword_1836DABE8).handle);
    auto &table = *reinterpret_cast<Table *>(obj);
    auto it = table.find(key);
    Word value = it == table.end() ? 0 : it->second;
    std::memcpy(reinterpret_cast<void *>(dest), &value, sizeof(value));
    return it != table.end();
}
bool pfz_0184BDE0(Word obj, int key, Word method) {
    assert(method == lookup(&qword_183689CF0).handle);
    return reinterpret_cast<std::set<int> *>(obj)->contains(key);
}

// Imported original IDA functions.
void pfz_0051C190(Word);
void pfz_0051E640(Word);
void pfz_0051AD50(Word);
void pfz_0051D950(Word);
void pfz_0051D630(Word);
void pfz_0051E700(Word);
void pfz_00515250(int, int, int, Word);
bool pfz_0051F150(int, int, int *, bool, Word);
bool pfz_0051F2B0(int, int, int *, Word);
bool pfz_0051F0C0(int, Word, Word);
}

int main() {
    for (auto &slot : slots) {
        assert(*slot.address == slot.token && (slot.token & 1));
        slot.handle = Word(&slot);
    }
    // Deliberately start with empty collections. This does not exercise
    // production class constructors, static field initialization or Unity.
    types[0].storage = tables;
    types[1].storage = sets;
    lookup(&qword_18367F4A0).handle = Word(&types[0]);
    lookup(&qword_1836AB0A0).handle = Word(&types[1]);
    pfz_0051C190(0);
    pfz_0051E640(0);
    pfz_0051AD50(0);
    pfz_0051D950(0);
    pfz_0051D630(0);
    pfz_0051E700(0);
    struct Row { int a, b, result; };
    constexpr Row original[] = {
#include "mix_expected.inc"
    };
    assert(writes == 2 * sizeof(original) / sizeof(Row));
    assert(!first.empty() && first == second && !inverse.empty());
    for (const auto &r : original) {
        int value = -1;
        assert(pfz_0051F150(r.a, r.b, &value, true, 0) && value == r.result);
        assert(pfz_0051F2B0(r.a, r.b, &value, 0) && value == r.result);
        int pair[2]{};
        assert(pfz_0051F0C0(r.result, Word(pair), 0));
        assert(pfz_0051F150(pair[0], pair[1], &value, true, 0) && value == r.result);
    }
    unsigned flipped = 0;
    for (const auto &r : original) {
        int value = -1;
        if (pfz_0051F150(r.b, r.a, &value, true, 0)) continue;
        assert(!value);
        assert(pfz_0051F150(r.b, r.a, &value, false, 0) && value == r.result);
        ++flipped;
    }
    assert(flipped);
    std::printf("PASS ARM64 MixData with test collections: %zu registrations, %zu keys, %zu inverse keys, %u reverse lookups\n",
                sizeof(original) / sizeof(Row), first.size(), inverse.size(), flipped);
    // Sentinel inputs exercise the original AddRecipe and the set membership branch.
    int value = 0;
    assert(!pfz_0051F150(-17,-19,&value,false,0));
    members.insert(-23);
    pfz_00515250(-17,-19,-23,0);
    assert(pfz_0051F150(-17,-19,&value,true,0) && value == -23);
    assert(pfz_0051F150(-19,-17,&value,true,0) && value == -23);
    Word key = 0;
    assert(!pfz_0051F0C0(-23,Word(&key),0));
}
