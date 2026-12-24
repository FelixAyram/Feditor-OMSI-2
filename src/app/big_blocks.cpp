// Large blocks of memory (512 KB and more) kept for the next one who asks instead of being given back to Windows.
//
// Reading a map unpacks thousands of pictures and meshes in vectors of 1-90 MB. The heap passes each straight to
// VirtualAlloc / VirtualFree: Windows hands over every 4 KB page anew, zeroed, one page fault at a time, and takes them
// all away again a moment later - with a lock on the whole process that the thread drawing the picture needs as well.
// Here a block goes back in a small store and out again as it is. Smaller ones go to the heap as always.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <cstdlib>
#include <new>

#include "app/big_blocks.hpp"

namespace {
constexpr std::size_t kBig = std::size_t{512} << 10;
constexpr std::size_t kHead = 128;                         // in front of what the caller gets
constexpr std::size_t kLargestKept = std::size_t{96} << 20;
constexpr std::size_t kKeep = std::size_t{256} << 20;      // all that lie in the store
constexpr int kSlots = 128;
constexpr std::uint64_t kMagic = 0x6B636F6C42676942ull;    // "BigBlock"

struct Head {
    std::uint64_t magic;
    void* self;
    std::size_t bytes; // of the whole block
};
struct Kept {
    void* at;
    std::size_t bytes;
    ULONGLONG since;
};
SRWLOCK g_lock = SRWLOCK_INIT;
Kept g_kept[kSlots];
int g_n = 0;
std::size_t g_bytes = 0;

bool store_on() {
    static const bool on = [] {
        char v[4] = {};
        return !(GetEnvironmentVariableA("FEDITOR_BIG_BLOCKS", v, sizeof v) == 1 && v[0] == '0');
    }();
    return on;
}
// quarter steps of a power of two: a block fits the next request of about that size
std::size_t round_up(std::size_t n) {
    std::size_t p = kBig;
    while (p * 2 <= n) p *= 2;
    const std::size_t step = p / 4;
    return (n + step - 1) / step * step;
}
void* big_new(const std::size_t n) {
    if (n > (~std::size_t{0} >> 2)) return nullptr;
    const std::size_t bytes = round_up(n + kHead);
    void* at = nullptr;
    if (bytes <= kLargestKept) {
        AcquireSRWLockExclusive(&g_lock);
        for (int i = g_n - 1; i >= 0; --i)
            if (g_kept[i].bytes == bytes) { // (the last one in: its pages are the likeliest to be in the CPU's cache)
                at = g_kept[i].at;
                g_bytes -= bytes;
                for (int k = i + 1; k < g_n; ++k) g_kept[k - 1] = g_kept[k];
                --g_n;
                break;
            }
        ReleaseSRWLockExclusive(&g_lock);
    }
    if (!at) at = VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!at) return nullptr;
    auto* h = static_cast<Head*>(at);
    h->magic = kMagic;
    h->self = at;
    h->bytes = bytes;
    return static_cast<char*>(at) + kHead;
}
// the block this pointer was handed out for; null: one of the heap's
Head* head_of(void* p) {
    if ((reinterpret_cast<std::uintptr_t>(p) & 0xFFFFu) != kHead) return nullptr;
    // (the start of the same 64 KB, committed with it in the heap's segments too)
    auto* h = reinterpret_cast<Head*>(static_cast<char*>(p) - kHead);
    return h->magic == kMagic && h->self == h ? h : nullptr;
}
void big_free(Head* h) {
    const std::size_t bytes = h->bytes;
    h->magic = 0; // (freed)
    void* drop[kSlots + 1];
    int n_drop = 0;
    if (bytes > kLargestKept) {
        drop[n_drop++] = h;
    } else {
        AcquireSRWLockExclusive(&g_lock);
        // the oldest make room
        int gone = 0;
        while (gone < g_n && (g_n - gone >= kSlots || g_bytes + bytes > kKeep)) {
            drop[n_drop++] = g_kept[gone].at;
            g_bytes -= g_kept[gone].bytes;
            ++gone;
        }
        if (gone > 0) {
            for (int k = gone; k < g_n; ++k) g_kept[k - gone] = g_kept[k];
            g_n -= gone;
        }
        g_kept[g_n++] = {h, bytes, GetTickCount64()};
        g_bytes += bytes;
        ReleaseSRWLockExclusive(&g_lock);
    }
    for (int i = 0; i < n_drop; ++i) VirtualFree(drop[i], 0, MEM_RELEASE);
}
} // namespace

namespace omsi {
void big_blocks_trim(const unsigned older_than_ms) {
    void* drop[kSlots];
    int n_drop = 0, w = 0;
    AcquireSRWLockExclusive(&g_lock);
    const ULONGLONG now = GetTickCount64();
    for (int i = 0; i < g_n; ++i) {
        if (now - g_kept[i].since >= older_than_ms) {
            drop[n_drop++] = g_kept[i].at;
            g_bytes -= g_kept[i].bytes;
        } else {
            g_kept[w++] = g_kept[i];
        }
    }
    g_n = w;
    ReleaseSRWLockExclusive(&g_lock);
    for (int i = 0; i < n_drop; ++i) VirtualFree(drop[i], 0, MEM_RELEASE);
}
} // namespace omsi

void* operator new(std::size_t n) {
    for (;;) {
        void* p = n >= kBig && store_on() ? big_new(n) : std::malloc(n ? n : 1);
        if (p) return p;
        const std::new_handler h = std::get_new_handler();
        if (!h) throw std::bad_alloc();
        h();
    }
}
void operator delete(void* p) noexcept {
    if (!p) return;
    if (Head* h = head_of(p))
        big_free(h);
    else
        std::free(p);
}
void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }
