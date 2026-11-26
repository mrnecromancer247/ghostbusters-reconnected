# 0007 - Separate shader storage files for D3D12 and Vulkan

Approved by the project owner (2026-11-25). Not network related. Independent of 0001-0006.

## Problem

Both backends keep the guest shader ucode in `<cache_root>/shaders/shareable/<title>.xsh`, but with
different format versions (`ShaderStoredHeader::kVersion` 0x20201219 in D3D12, 0x20261017 in
Vulkan). A backend that opens a file with the other version resets it to empty, so every switch of
`gpu.driver` erased the other backend's shader cache, and the next run on it stuttered again while
everything was compiled (seen in reports/smooth30.md: the D3D12 file went from 272 KB to 908 bytes).
The pipeline files were already separate (`.rtv/.rov.d3d12.xpso`, `.fbo.vk.xpso`).

## Change

`src/gpu/xenos/d3d12/pipeline_cache.cpp`: `<title>.d3d12.xsh`;
`src/gpu/xenos/vulkan/pipeline_cache.cpp`: `<title>.vk.xsh`.

An existing `<title>.xsh` is no longer read. To keep it, rename it after the backend that wrote it
(bytes 4-7 of the file: `20 20 12 19` = D3D12, `20 26 10 17` = Vulkan).

Checked: D3D12 run (739 shaders and 721 pipelines loaded from storage) -> Vulkan run (writes its own
file) -> D3D12 run (the same 739 / 721 loaded, its file unchanged).
