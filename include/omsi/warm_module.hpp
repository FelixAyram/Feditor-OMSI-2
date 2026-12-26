#pragma once

// The program's own code, read from the disk before it is needed. Windows reads a program page by page, the first time
// each page runs: on a hard disk busy loading a map, a page first used then (the first AI car's state, the first engine
// start) held the editor's main thread for one or two seconds. A thread of its own asks for all of it at once.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <thread>
#include <vector>

namespace omsi {

// `mod`: a loaded .exe or .dll that stays loaded until the program ends.
inline void warm_module_async(const HMODULE mod) {
    if (!mod) return;
    try {
        std::thread([mod] {
            const auto* base = reinterpret_cast<const std::uint8_t*>(mod);
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
            if (nt->Signature != IMAGE_NT_SIGNATURE) return;
            std::vector<WIN32_MEMORY_RANGE_ENTRY> parts;
            const auto* s = IMAGE_FIRST_SECTION(nt);
            for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s) {
                const std::size_t n = (std::min)(s->Misc.VirtualSize, s->SizeOfRawData);
                if (!n || !(s->Characteristics & IMAGE_SCN_MEM_READ) || (s->Characteristics & IMAGE_SCN_MEM_DISCARDABLE)) continue;
                parts.push_back({const_cast<std::uint8_t*>(base + s->VirtualAddress), n});
            }
            if (parts.empty()) return;
            (void)PrefetchVirtualMemory(GetCurrentProcess(), parts.size(), parts.data(), 0);
            // (kept: what was only read ahead is the first memory Windows gives away)
            std::uint8_t sum = 0;
            for (const auto& p : parts)
                for (std::size_t o = 0; o < p.NumberOfBytes; o += 4096)
                    sum ^= *(static_cast<const volatile std::uint8_t*>(p.VirtualAddress) + o);
            static volatile std::uint8_t sink;
            sink = sum;
        }).detach();
    } catch (...) {
    }
}

} // namespace omsi
#endif
