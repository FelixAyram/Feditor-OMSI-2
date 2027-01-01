Vulkan backend DLLs for Feditor (--gfx vulkan, see docs/GFX_BACKENDS.md). Unmodified upstream x64 builds,
loaded at run time by full path; the editor never links against them.

d3d12.dll, d3d12core.dll  vkd3d-proton 3.1 (D3D12 -> Vulkan)
                          https://github.com/HansKristian-Work/vkd3d-proton/releases/tag/v3.1
                          LGPL-2.1-or-later. Source: the tag above. You may replace these files with your
                          own build of vkd3d-proton.
dxgi.dll                  DXVK 3.1.1 (DXGI on Vulkan, provides the swap chain for vkd3d-proton)
                          https://github.com/doitsujin/dxvk/releases/tag/v3.1.1
                          zlib/libpng licence.

Older builds of the same two projects, also unmodified, for drivers these do not start on. The editor tries them in this
order by itself and remembers the one that works (gfx_vulkan.txt next to the exe; delete it to begin again):

vulkan13\     vkd3d-proton 2.14.1 + DXVK 2.6.2 (Vulkan 1.3)
vulkan11\     vkd3d-proton 2.6    + DXVK 1.10.3 (Vulkan 1.1)
vulkan11min\  vkd3d-proton 2.0    + DXVK 1.10.3 (Vulkan 1.1, asks for the fewest extensions; some shadows are missing)

Source: the tags v2.14.1, v2.6, v2.0 and v2.6.2, v1.10.3 at the addresses above. Same licences.
(2.8 is left out on purpose: it draws stray shapes over the map on a Radeon RX 570.)

Where none of them starts the editor goes on with OpenGL, then WARP.
