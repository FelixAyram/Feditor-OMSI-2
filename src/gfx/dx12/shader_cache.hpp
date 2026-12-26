#pragma once
// D3DCompile with a copy of every result on disk (<exe>/shader_cache, the folder of o3d/internal.hpp's compile_shader),
// named by a hash of all that goes into it. The sky, the shadow maps and the picture passes were compiled again at every
// start, and the sky each time the anti-aliasing changed.
#include <windows.h>

#include <d3dcompiler.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

namespace omsi::gfx::dx12::shader_cache {

constexpr std::uint64_t kSeed = 1469598103934665603ull;

inline std::uint64_t mix(std::uint64_t h, const void* p, std::size_t n) {
    const auto* b = static_cast<const unsigned char*>(p);
    for (std::size_t i = 0; i < n; ++i) {
        h ^= b[i];
        h *= 1099511628211ull;
    }
    return h;
}
inline std::uint64_t mix(std::uint64_t h, const char* s) { return mix(h, s ? s : "", s ? std::strlen(s) + 1 : 1); }

inline std::filesystem::path file_of(std::uint64_t key) {
    static const std::filesystem::path dir = [] {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::filesystem::path p = std::filesystem::path(buf).parent_path() / L"shader_cache";
        std::error_code ec;
        std::filesystem::create_directories(p, ec);
        return p;
    }();
    char name[40];
    std::snprintf(name, sizeof(name), "%016llx.cso", static_cast<unsigned long long>(key));
    return dir / name;
}

inline bool read(std::uint64_t key, ID3DBlob** out) {
    std::FILE* f = _wfopen(file_of(key).c_str(), L"rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    ID3DBlob* blob = nullptr;
    bool ok = n >= 64 && SUCCEEDED(D3DCreateBlob(static_cast<SIZE_T>(n), &blob));
    if (ok) {
        // (the container says its own size at byte 24: a file cut short is not used)
        std::uint32_t whole = 0;
        ok = std::fread(blob->GetBufferPointer(), 1, static_cast<std::size_t>(n), f) == static_cast<std::size_t>(n) &&
             std::memcmp(blob->GetBufferPointer(), "DXBC", 4) == 0;
        if (ok) std::memcpy(&whole, static_cast<const char*>(blob->GetBufferPointer()) + 24, 4);
        ok = ok && whole == static_cast<std::uint32_t>(n);
    }
    std::fclose(f);
    if (!ok) {
        if (blob) blob->Release();
        return false;
    }
    *out = blob;
    return true;
}

inline void write(std::uint64_t key, ID3DBlob* blob) {
    if (!blob) return;
    const std::filesystem::path path = file_of(key);
    std::filesystem::path tmp = path;
    tmp += L"." + std::to_wstring(GetCurrentThreadId()) + L".tmp";
    std::FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return;
    const bool ok = std::fwrite(blob->GetBufferPointer(), 1, blob->GetBufferSize(), f) == blob->GetBufferSize();
    std::fclose(f);
    std::error_code ec;
    if (ok) std::filesystem::rename(tmp, path, ec);
    if (!ok || ec) std::filesystem::remove(tmp, ec);
}

inline HRESULT compile(const char* source, const D3D_SHADER_MACRO* defs, const char* entry, const char* target, UINT flags,
                       ID3DBlob** out, ID3DBlob** errors) {
    std::uint64_t key = mix(kSeed, "v1"); // (apart from compile_shader's own names)
    key = mix(key, source);
    for (const D3D_SHADER_MACRO* m = defs; m && m->Name; ++m) key = mix(mix(key, m->Name), m->Definition);
    key = mix(mix(key, entry), target);
    key = mix(key, &flags, sizeof(flags));
    if (read(key, out)) return S_OK;
    const HRESULT hr = D3DCompile(source, std::strlen(source), nullptr, defs, nullptr, entry, target, flags, 0, out, errors);
    if (SUCCEEDED(hr)) write(key, *out);
    return hr;
}

} // namespace omsi::gfx::dx12::shader_cache
