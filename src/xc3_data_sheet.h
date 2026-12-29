// SPDX-License-Identifier: GPL-3.0-or-later
// The data sheets the game reads while it starts (data_sheet.bin and one per DLC, 26 MB of nested objects): 1.4 s and more on the main thread
// before the first picture. Most of it was looking fields up by name, 5 million times: the game goes over the fields of the object, each with
// its own small calls for two packed numbers and a seek. Here the same walk is one loop, which takes the whole down to 0.6 s. It leaves the
// reader exactly as the game's code does; at anything it does not expect it touches nothing and the game's code runs.
// Compared with the game's code on the four files (the same 156 MB of objects) and on 6 million random and damaged objects.
//   main+0xde7220(reader, place, name) -> found; the reader stands behind the field, `place` at its value
//   main+0xde6960(reader, name, &opened), main+0xde66b0(reader, name) -> a reader for the object or list in that field, in the caller's memory or new
//   main+0xd07900(name) -> the type registered under the name (MurmurHash3 of the name, then a list)
// XC3_SLOW_DATA_SHEET=1 keeps the game's code.
#pragma once
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "nxrt/abi.h"
#include "nxrt/dispatch.h"
#include "nxrt/hooks.h"

namespace xc3::data_sheet {

struct Text { const char* data; uint64_t size; };
struct Names { const Text* first; uint64_t count; };
struct Cursor { const uint8_t *at, *begin, *end; };        // where a reader stands in the file
struct Reader {
    uint64_t vtable;
    Cursor c;               // +0x08
    uint64_t file;          // +0x20
    const Names* names;     // +0x28  every name in the file, fields refer to them by number
    uint64_t count;         // +0x30  fields of this object
    uint64_t first;         // +0x38  where they begin, from the file's begin
    uint64_t next;          // +0x40  the field after the last one found
    Text name;              // +0x48  of the field read last
    uint32_t kind;          // +0x58  2: a list, 3: an object
};
static_assert(sizeof(Reader) == 0x60);
inline constexpr uint32_t kList = 2, kObject = 3;

// A packed unsigned number: the low half of the first byte says how, the high half is the number (8) or its size (1). False: not one of those.
inline bool number(const uint8_t*& p, const uint8_t* end, uint64_t& v) {
    if (p >= end) return false;
    const uint8_t b = *p;
    if ((b & 15) == 8) { v = b >> 4; ++p; return true; }
    if (b == 0x31 && end - p >= 2) { v = p[1]; p += 2; return true; }
    if (b == 0x21 && end - p >= 3) { uint16_t n; std::memcpy(&n, p + 1, 2); v = n; p += 3; return true; }
    if (b == 0x11 && end - p >= 5) { uint32_t n; std::memcpy(&n, p + 1, 4); v = n; p += 5; return true; }
    return false;
}

enum class Found { No, Yes, Unknown };   // Unknown: nothing was changed

// Looks from the field after the last one found to the end, then from the first field to the last one found.
inline Found find(Reader& r, Cursor& place, const Text& name) {
    if (r.kind != kObject) return Found::No;
    const uint64_t length = static_cast<uint64_t>(r.c.end - r.c.begin);
    if (r.c.at < r.c.begin || r.c.at > r.c.end || r.first > length) return Found::Unknown;
    const uint8_t* p = r.c.at;
    Text last = r.name;
    const uint8_t* value = nullptr;
    // 1: the field at p is the one, 0: another, -1: unknown
    const auto field = [&]() -> int {
        uint64_t n, size;
        if (!number(p, r.c.end, n) || n >= r.names->count || !number(p, r.c.end, size) || size > static_cast<uint64_t>(r.c.end - p)) return -1;
        value = p;
        p += size;
        last = r.names->first[n];
        return last.size == name.size && !std::memcmp(last.data, name.data, name.size);
    };
    const auto done = [&](uint64_t next) {
        r.c.at = p;
        r.name = last;
        r.next = next;
        place.at = place.begin + (value - r.c.begin);
        return Found::Yes;
    };
    if (length > static_cast<uint64_t>(place.end - place.begin)) return Found::Unknown;
    for (uint64_t i = r.next; i < r.count; ++i) {
        const int is = field();
        if (is < 0) return Found::Unknown;
        if (is) return done(i + 1);
    }
    p = r.c.begin + r.first;
    for (uint64_t i = 1; i <= r.next; ++i) {
        const int is = field();
        if (is < 0) return Found::Unknown;
        if (is) return done(i);
    }
    r.c.at = p;
    r.name = last;
    return Found::No;
}

// Goes over the start of a list (5, 13) or an object (6, 14): its kind and its number of entries. At any other value it stays and both are 0.
// False: the number is cut off, or in a form that is left to the game.
inline bool entries(const uint8_t*& p, const uint8_t* end, uint64_t& n, uint32_t& kind) {
    n = kind = 0;
    if (p >= end) return true;
    const uint8_t b = *p, how = b & 15;
    if (how != 5 && how != 6 && how != 13 && how != 14) return true;
    const uint8_t* q = p;
    const uint8_t as_number = static_cast<uint8_t>((b & 0xf0) | (how >= 13 ? 8 : 1));
    if (how >= 13) { n = b >> 4; ++q; }
    else if (as_number == 0x31 && end - p >= 2) { n = p[1]; q += 2; }
    else if (as_number == 0x21 && end - p >= 3) { uint16_t v; std::memcpy(&v, p + 1, 2); n = v; q += 3; }
    else if (as_number == 0x11 && end - p >= 5) { uint32_t v; std::memcpy(&v, p + 1, 4); n = v; q += 5; }
    else return false;
    kind = how == 5 || how == 13 ? kList : kObject;
    p = q;
    return true;
}
// Finds a field and fills in all but the vtable of a reader for what is in it. Unknown: nothing was changed.
inline Found open(Reader& r, const Text& name, Reader& o) {
    const Reader before = r;
    Reader n = {};
    n.c = r.c;
    const Found f = find(r, n.c, name);
    if (f != Found::Yes) return f;
    n.file = before.file;
    n.names = before.names;
    if (!entries(n.c.at, n.c.end, n.count, n.kind)) { r = before; return Found::Unknown; }
    n.first = static_cast<uint64_t>(n.c.at - n.c.begin);
    o = n;
    return f;
}

// ---- type names --------------------------------------------------------------------------------------------------------
struct Type { uint32_t hash; uint8_t other[0x14]; const Type* parent; const Type* before; };
static_assert(offsetof(Type, parent) == 0x18 && offsetof(Type, before) == 0x20);

inline uint32_t hash(const char* s) {   // MurmurHash3, 32 bits, seed 0
    const uint32_t n = static_cast<uint32_t>(std::strlen(s));
    const auto mix = [](uint32_t k) { return std::rotl(k * 0xcc9e2d51u, 15) * 0x1b873593u; };
    uint32_t h = 0;
    for (uint32_t i = 0; i < n / 4; ++i) {
        uint32_t k;
        std::memcpy(&k, s + 4 * i, 4);
        h = std::rotl(h ^ mix(k), 13) * 5 + 0xe6546b64u;
    }
    if (n & 3) {
        uint32_t k = 0;
        std::memcpy(&k, s + (n & ~3u), n & 3);
        h ^= mix(k);
    }
    h ^= n;
    h = (h ^ h >> 16) * 0x85ebca6bu;
    h = (h ^ h >> 13) * 0xc2b2ae35u;
    return h ^ h >> 16;
}
// The type of that hash; of several the one the others derive from is replaced by the one that derives from it.
inline const Type* type(const Type* newest, uint32_t h) {
    const Type* r = nullptr;
    for (const Type* t = newest; t; t = t->before) {
        if (t->hash != h) continue;
        const Type* p = t;
        while (r && p && p != r) p = p->parent;
        if (p) r = t;
    }
    return r;
}

template <class T> T* at(uint64_t a) { return reinterpret_cast<T*>(static_cast<uintptr_t>(a)); }

inline int on_find(::Ctx* c, uint64_t, void*) {
    const Found f = find(*at<Reader>(c->x[0]), *at<Cursor>(c->x[1]), *at<const Text>(c->x[2]));
    if (f == Found::Unknown) return 0;
    c->x[0] = f == Found::Yes;
    return 1;
}
inline uint64_t g_vtable = 0;
// x8: where the pair (reader, message) goes.
inline int on_open(::Ctx* c, uint64_t, void*) {
    Reader n;
    const Found f = open(*at<Reader>(c->x[0]), *at<const Text>(c->x[1]), n);
    if (f == Found::Unknown) return 0;
    uint64_t* const out = at<uint64_t>(c->x[8]);
    out[0] = out[1] = 0;
    if (f == Found::No) return 1;
    n.vtable = g_vtable;
    std::memcpy(at<Reader>(c->x[2]), &n, 0x5c);   // not the padding: the game leaves it as it is
    out[0] = c->x[2];
    return 1;
}
inline int on_open_new(::Ctx* c, uint64_t, void* alloc) {
    Reader n;
    const Found f = open(*at<Reader>(c->x[0]), *at<const Text>(c->x[1]), n);
    if (f == Found::Unknown) return 0;
    uint64_t* const out = at<uint64_t>(c->x[8]);
    uint64_t made = 0;
    if (f == Found::Yes) {
        const uint64_t back = c->x[30];
        c->x[0] = sizeof(Reader);
        nxrt::dispatch_call(c, reinterpret_cast<uintptr_t>(alloc));
        c->x[30] = back;
        made = c->x[0];
        n.vtable = g_vtable;
        std::memcpy(at<Reader>(made), &n, 0x5c);
    }
    out[0] = made;
    out[1] = 0;
    return 1;
}
inline int on_type(::Ctx* c, uint64_t, void* list) {
    // A type is added once, in front of the others, and never changed or taken away: what was found stays right until the first one is another.
    struct Known { const Type* newest; const Type* type; uint32_t hash; };
    static thread_local Known known[256] = {};
    const Type* const newest = *static_cast<const Type**>(list);
    const uint32_t h = hash(at<const char>(c->x[0]));
    Known& k = known[h & 255];
    if (!newest || k.newest != newest || k.hash != h) k = {newest, type(newest, h), h};
    c->x[0] = reinterpret_cast<uintptr_t>(k.type);
    return 1;
}

inline void install(uint64_t main_base) {
    nxrt::hook_add_entry(main_base + 0xde7220, on_find);
    g_vtable = main_base + 0x1a99278;
    nxrt::hook_add_entry(main_base + 0xde6960, on_open);
    nxrt::hook_add_entry(main_base + 0xde66b0, on_open_new, at<void>(main_base + 0x1488570));
    nxrt::hook_add_entry(main_base + 0xd07900, on_type, at<void>(main_base + 0x1b3a7b0));
}

}  // namespace xc3::data_sheet
