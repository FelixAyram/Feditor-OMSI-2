#pragma once
// Which texture every descriptor of the renderer's heap shows (written by gl_dx12_hooks.hpp, read by far_textures.cpp:
// a texture put in another's place has all of its views written again). The main thread makes and copies them; the
// lock is for the odd one that does not.
#include <d3d12.h>

#include <mutex>
#include <unordered_map>
#include <vector>

namespace omsi::gfx::dx12::views {

struct Table {
    std::mutex mu;
    SIZE_T first = 0;
    UINT stride = 0;
    std::vector<ID3D12Resource*> slot;                 // the renderer's heap, by descriptor
    std::unordered_map<SIZE_T, ID3D12Resource*> other; // (the interface's pictures)
};
inline Table& table() {
    static auto* t = new Table();
    return *t;
}

// The renderer's heap (first = 0: gone).
inline void set_heap(const SIZE_T first, const UINT count, const UINT stride) {
    auto& t = table();
    std::lock_guard<std::mutex> lk(t.mu);
    t.first = first;
    t.stride = stride;
    t.slot.assign(first ? count : 0u, nullptr);
    t.other.clear();
}

inline ID3D12Resource* get_locked(Table& t, const SIZE_T cpu) {
    if (t.stride && cpu >= t.first && (cpu - t.first) / t.stride < t.slot.size()) return t.slot[(cpu - t.first) / t.stride];
    const auto it = t.other.find(cpu);
    return it == t.other.end() ? nullptr : it->second;
}
inline void put_locked(Table& t, const SIZE_T cpu, ID3D12Resource* r) {
    if (t.stride && cpu >= t.first && (cpu - t.first) / t.stride < t.slot.size()) t.slot[(cpu - t.first) / t.stride] = r;
    else if (r) t.other[cpu] = r;
    else t.other.erase(cpu);
}

inline void made(const SIZE_T cpu, ID3D12Resource* r) {
    auto& t = table();
    std::lock_guard<std::mutex> lk(t.mu);
    if (t.stride) put_locked(t, cpu, r);
}
inline void copied(const SIZE_T dst, const SIZE_T src, const UINT count) {
    auto& t = table();
    std::lock_guard<std::mutex> lk(t.mu);
    if (!t.stride) return;
    for (UINT i = 0; i < count; ++i) put_locked(t, dst + static_cast<SIZE_T>(i) * t.stride, get_locked(t, src + static_cast<SIZE_T>(i) * t.stride));
}

} // namespace omsi::gfx::dx12::views
