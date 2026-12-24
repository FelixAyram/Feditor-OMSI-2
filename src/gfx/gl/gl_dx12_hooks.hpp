#pragma once
// SRV creation / descriptor copies of the D3D12 renderer, routed through here so the OpenGL mirror
// (gl_mirror.hpp) follows which texture every descriptor slot shows. Plain pass-through when the
// OpenGL backend is off. `dev` is an ID3D12Device* or a ComPtr of one.
#include <d3d12.h>

#include "gfx/dx12/texture/views.hpp"
#include "gfx/gl/gl_mirror.hpp"

template <class Dev>
inline void omsi_gl_copy_descriptors(Dev& dev, UINT count, D3D12_CPU_DESCRIPTOR_HANDLE dst,
                                     D3D12_CPU_DESCRIPTOR_HANDLE src, D3D12_DESCRIPTOR_HEAP_TYPE type) {
    dev->CopyDescriptorsSimple(count, dst, src, type);
    if (type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV) omsi::gfx::dx12::views::copied(dst.ptr, src.ptr, count);
    if (omsi::gfx::gl::mirror::enabled() && type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV)
        omsi::gfx::gl::mirror::on_copy(dst.ptr, src.ptr, count, dev->GetDescriptorHandleIncrementSize(type));
}

template <class Dev>
inline void omsi_gl_create_srv(Dev& dev, ID3D12Resource* resource, const D3D12_SHADER_RESOURCE_VIEW_DESC* desc,
                               D3D12_CPU_DESCRIPTOR_HANDLE cpu) {
    dev->CreateShaderResourceView(resource, desc, cpu);
    omsi::gfx::dx12::views::made(cpu.ptr, resource);
    if (omsi::gfx::gl::mirror::enabled()) omsi::gfx::gl::mirror::on_srv(cpu.ptr, resource);
}
