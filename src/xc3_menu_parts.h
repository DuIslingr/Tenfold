// SPDX-License-Identifier: GPL-3.0-or-later
// The menu parts Xenoblade 3 draws, for the mouse (nxrt/menu_pointer.h).
//
// Its menus are trees of movie clips. Every frame an update goes over the clips and then each picture and text that is drawn works out the box it
// covers on screen; both are entry hooks in sites/sites-main.txt. A clip has named labels in its timeline: menus play "sel" / "sel_loop" on
// the entry that is selected and "unsel" / "wait" on the others, so the clips with a "sel" label are the ones that can be selected.
//
// Fields shared by clips, pictures and texts (Switch 2 Edition 3.0.0):
//   +264  u32   flags, bit 16 = not drawn          +1004 f32 opacity
//   +1024       the box on screen                  +1040 the box in its own space: +16 / +20 s16 left and width, +18 / +22 top and height
//   +24   u8    the type. Two are pictures out of a sheet, +280 ptr its file (LAHD): 7 has the number of the picture at +1520 (u16) and at +1522
//               whether it takes one, 1 (the button prompts) has the number at +1460 (u16) and how many there are at +1462 (0 = no sheet)
//   +1376 ptr   parent                             +1384 ptr timeline (clips): +0 strings, +8 labels (44 bytes each), +16 s32 count,
//                                                            +32 u16 the label playing
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "nxrt/abi.h"
#include "nxrt/hooks.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/menu_pointer.h"

namespace xc3::menu {

// The update of a clip: three kinds of clip, each with one for a clip inside another and one for a clip at the top. The menus use the first kind.
constexpr uint64_t kClipOffsets[] = {0x1165f40, 0x1164e40, 0x1168d80, 0x1168580, 0x115f1e0, 0x115e230};
constexpr uint64_t kBoxOffset = 0x1150280;      // x0: where the box goes, x1: float[16] to the screen, x2: the box in its own space
constexpr uint64_t kUiOffset = 0x1aca000 + 3704;   // -> -> +72 -> the screen's scales, +2060 across and +2064 down (they give -1..1)
constexpr uint64_t kKeepMs = 70;      // a part not drawn for this long (two frames at 30 fps) is gone

template <class T> inline T rd(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(static_cast<uintptr_t>(a)), sizeof v); return v; }

inline uint64_t now_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

struct Seen {
    nxrt::input::Part part;
    uint64_t ms = 0;
    bool clip = false;
    uint8_t type = 0;
    uint32_t cell = 0;   // for a picture out of a sheet: which one, + 1, and the sheet's columns, rows and count
    uint32_t cols = 0, rows = 0, count = 0;
    char label[20] = {};
};

struct State {
    std::mutex m;
    std::unordered_map<uint64_t, Seen> parts;
    uint64_t ui = 0;   // kUiOffset in the running game
    std::unordered_map<uint64_t, std::pair<bool, uint64_t>> can_select;   // by label table; looked at again now and then, the memory can be reused
    uint32_t order = 0;
    uint32_t frame = 1;   // the game goes over all parts in one go: a pause is the next frame
    uint64_t last = 0;
    uint64_t swept = 0;
};
inline State& state() { static State s; return s; }

constexpr uint64_t kPauseMs = 3;
inline void next_part(State& st, uint64_t ms) {   // called with the lock
    if (ms - st.last >= kPauseMs) ++st.frame;
    st.last = ms;
    ++st.order;
}

inline const char* label_at(uint64_t timeline, uint32_t i) {
    const uint64_t e = rd<uint64_t>(timeline + 8) + uint64_t{44} * i;
    return reinterpret_cast<const char*>(static_cast<uintptr_t>(rd<uint64_t>(timeline) + rd<uint32_t>(e + 12) + rd<uint16_t>(e + 20)));
}
inline bool is_sel(const char* label) { return std::strncmp(label, "sel", 3) == 0; }

// Holders that are no clip of the kinds above still tie their entries together: they are kept too, up to the top (the parent of the topmost
// part is null; the game climbs the same way to mark parts for an update, 0x71011506xx). Called with the lock.
inline void keep_parents(State& st, uint64_t parent, uint64_t ms) {
    for (int n = 0; parent && n < 64; ++n) {
        Seen& s = st.parts[parent];
        if (s.part.id && ms - s.ms <= (s.clip ? kKeepMs : 0)) return;   // it has climbed on from there already
        s = Seen{};
        s.ms = ms;
        s.part.id = parent;
        parent = s.part.parent = rd<uint64_t>(parent + 1376);
    }
}

inline int on_clip(::Ctx* c, uint64_t, void*) {
    const uint64_t n = c->x[0];
    const uint64_t ms = now_ms();
    Seen s;
    s.ms = ms;
    s.part.id = n;
    s.clip = true;
    s.part.parent = rd<uint64_t>(n + 1376);
    s.part.hidden = (rd<uint32_t>(n + 264) >> 16) & 1;
    s.part.alpha = rd<float>(n + 1004);
    State& st = state();
    const uint64_t tl = rd<uint64_t>(n + 1384);
    const int count = tl ? rd<int32_t>(tl + 16) : 0;
    const uint64_t table = tl ? rd<uint64_t>(tl + 8) : 0;
    std::lock_guard<std::mutex> l(st.m);
    if (table && count > 0 && count < 512) {
        auto& known = st.can_select[table];
        if (!known.second || ms - known.second > 2000) {
            known = {false, ms};
            for (int i = 0; i < count && !known.first; ++i) known.first = is_sel(label_at(tl, static_cast<uint32_t>(i)));
        }
        s.part.kind = table;
        s.part.selectable = known.first;
        const uint32_t cur = rd<uint16_t>(tl + 32);
        if (cur < static_cast<uint32_t>(count)) {
            const char* label = label_at(tl, cur);
            std::strncpy(s.label, label, sizeof s.label - 1);
            s.part.selected = known.first && is_sel(label);
            s.part.disabled = std::strncmp(label, "disable", 7) == 0;
        }
    }
    next_part(st, ms);
    s.part.order = st.order;
    s.part.frame = st.frame;
    st.parts[n] = s;
    keep_parents(st, s.part.parent, ms);
    if (ms - st.swept > 500) {
        st.swept = ms;
        std::erase_if(st.parts, [&](const auto& p) { return ms - p.second.ms > kKeepMs; });
        if (st.can_select.size() > 4096) st.can_select.clear();
    }
    return 0;
}

// The box a unit square covers after the transform `m` (columns), from `u0`, `v0` to 1. sx, sy: the screen's scales.
inline nxrt::input::Box covered(const float m[16], float u0, float v0, float sx, float sy) {
    nxrt::input::Box b{1e5f, 1e5f, -1e5f, -1e5f};
    for (const float u : {u0, 1.0f})
        for (const float v : {v0, 1.0f}) {
            const float x = (u * m[0] + v * m[4] + m[12]) * sx * 0.5f, y = (u * m[1] + v * m[5] + m[13]) * sy * -0.5f;
            b.x0 = std::min(b.x0, x); b.x1 = std::max(b.x1, x);
            b.y0 = std::min(b.y0, y); b.y1 = std::max(b.y1, y);
        }
    return b;
}

// The sheet a piece takes its picture from: the table of its pictures in the file, 0 = none, and the number of the picture.
inline uint64_t sheet_of(uint64_t n, uint32_t& number) {
    const uint8_t type = rd<uint8_t>(n + 24);
    if ((type != 7 && type != 1) || !rd<uint16_t>(n + (type == 7 ? 1522 : 1462))) return 0;   // only then the game reads the file too
    const uint64_t file = rd<uint64_t>(n + 280);
    if (!file || std::memcmp(reinterpret_cast<const void*>(static_cast<uintptr_t>(file)), "LAHD", 4) != 0) return 0;
    const uint32_t cells = rd<uint32_t>(file + 44);
    if (!cells || cells > 0x1000) return 0;
    number = rd<uint16_t>(n + (type == 7 ? 1520 : 1460));
    return file + cells;
}

// The pad button a piece is the picture of. The game draws them from icon_button.wilay and icon_button_y.wilay, the only two of its 9212 menu
// pictures with 32 pictures in 8 columns and 4 rows. The sticks and the pictures of several directions are no button to press.
inline uint64_t button_of(uint64_t n) {
    uint32_t i = 0;
    const uint64_t sheet = sheet_of(n, i);
    if (!sheet || rd<uint32_t>(sheet) != 32 || rd<uint32_t>(sheet + 8) != 8 || rd<uint32_t>(sheet + 12) != 4) return 0;
    using namespace nxrt::hid;
    constexpr int kNone = -1;
    static constexpr int kSheet[] = {kNone, kNone /* home */, kBtnMinus, kBtnPlus, kBtnX, kBtnY, kBtnA, kBtnB,
                                     kBtnStickL, kBtnStickR, kNone, kNone, kBtnL, kBtnR, kBtnZL, kBtnZR,
                                     kNone, kNone, kBtnUp, kBtnDown, kBtnLeft, kBtnRight, kBtnUp, kBtnDown,
                                     kBtnLeft, kBtnRight};
    return i < std::size(kSheet) && kSheet[i] != kNone ? uint64_t{1} << kSheet[i] : 0;
}

inline int on_box(::Ctx* c, uint64_t, void*) {
    if (c->x[2] != c->x[0] + 16) return 0;      // the first pass adds pieces up for their clip: x0 is not the piece's own box
    const uint64_t n = c->x[0] - 1024, own = c->x[2];
    State& st = state();
    const uint64_t scale = rd<uint64_t>(rd<uint64_t>(rd<uint64_t>(st.ui)) + 72);
    float m[16];
    std::memcpy(m, reinterpret_cast<const void*>(static_cast<uintptr_t>(c->x[1])), sizeof m);
    const int left = rd<int16_t>(own + 16), top = rd<int16_t>(own + 18), w = left + rd<int16_t>(own + 20), h = top + rd<int16_t>(own + 22);
    Seen s;
    s.ms = now_ms();
    s.part.id = n;
    s.part.parent = rd<uint64_t>(n + 1376);
    s.part.alpha = rd<float>(n + 1004);
    s.part.buttons = button_of(n);
    s.type = rd<uint8_t>(n + 24);
    if (const uint64_t cells = sheet_of(n, s.cell)) {
        ++s.cell;
        s.count = rd<uint32_t>(cells);
        s.cols = rd<uint32_t>(cells + 8);
        s.rows = rd<uint32_t>(cells + 12);
    }
    if (w > 0 && h > 0)
        s.part.box = covered(m, static_cast<float>(left) / static_cast<float>(w), static_cast<float>(top) / static_cast<float>(h), rd<float>(scale + 2060), rd<float>(scale + 2064));
    std::lock_guard<std::mutex> l(st.m);
    auto& at = st.parts[n];
    if (at.clip && s.ms - at.ms <= kKeepMs) return 0;   // a clip draws nothing itself, its pieces do
    next_part(st, s.ms);
    s.part.order = st.order;
    s.part.frame = st.frame;
    if (at.part.id == n && at.part.frame != st.frame) { s.part.order0 = at.part.order; s.part.frame0 = at.part.frame; }
    else { s.part.order0 = at.part.order0; s.part.frame0 = at.part.frame0; }
    at = s;
    keep_parents(st, s.part.parent, s.ms);   // `at` may be stale after this
    return 0;
}

inline void install(uint64_t main_base) {
    state().ui = main_base + kUiOffset;
    for (const uint64_t o : kClipOffsets) nxrt::hook_add_entry(main_base + o, on_clip);
    nxrt::hook_add_entry(main_base + kBoxOffset, on_box);
}

// What is on screen now. A holder that is no clip itself still ties its entries together, so missing parents are added.
inline void snapshot(std::vector<nxrt::input::Part>& out) {
    out.clear();
    State& st = state();
    const uint64_t ms = now_ms();
    std::unordered_set<uint64_t> have;
    {
        std::lock_guard<std::mutex> l(st.m);
        for (const auto& [id, s] : st.parts)
            if (ms - s.ms <= kKeepMs) { out.push_back(s.part); have.insert(id); }
    }
    for (size_t i = 0, n = out.size(); i < n; ++i)
        if (const uint64_t p = out[i].parent; p && have.insert(p).second) { nxrt::input::Part h; h.id = p; out.push_back(h); }
}

// For the log, when a click found no entry: what can be selected on screen with all it draws, and the pieces under the pointer.
inline void log_parts(float x, float y) {
    std::vector<nxrt::input::Part> v;
    snapshot(v);
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.order < b.order; });
    std::unordered_map<uint64_t, std::string> label;
    std::vector<Seen> icons;
    {
        State& st = state();
        std::lock_guard<std::mutex> l(st.m);
        for (const auto& [id, s] : st.parts) {
            label[id] = s.label;
            if (s.cell && s.ms + kKeepMs >= now_ms()) icons.push_back(s);
        }
    }
    const nxrt::input::PartTree tree(v);
    NXLOG_I("mouse", "%zu menu parts drawn", v.size());
    int lines = 0;
    for (const auto& s : icons) {
        if (++lines > 30) break;
        const auto& b = s.part.box;
        NXLOG_I("mouse", "  icon %llx in %llx type %u picture %u of %u (%ux%u) button %llx box %.3f,%.3f-%.3f,%.3f opacity %.2f", (unsigned long long)s.part.id,
                (unsigned long long)s.part.parent, s.type, s.cell - 1, s.count, s.cols, s.rows, (unsigned long long)s.part.buttons, b.x0, b.y0, b.x1, b.y1, s.part.alpha);
    }
    lines = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        const auto& p = v[i];
        const auto& b = tree.box(i);
        const bool under = b.valid() && b.holds(x, y);
        if (p.hidden || !b.valid() || (!p.selectable && !p.buttons && !(under && p.box.valid())) || ++lines > 60) continue;
        NXLOG_I("mouse", "  %s%s part %llx in %llx kind %llx box %.3f,%.3f-%.3f,%.3f opacity %.2f \"%s\" button %llx", p.selected ? "S" : p.selectable ? "s" : "-",
                under ? "*" : " ", (unsigned long long)p.id, (unsigned long long)p.parent, (unsigned long long)p.kind,
                b.x0, b.y0, b.x1, b.y1, p.alpha, label[p.id].c_str(), (unsigned long long)p.buttons);
    }
}

}  // namespace xc3::menu
