# 0011 - Achievement icons passed to ImGui as texture data, not as a backend ID

Approved by the project owner (2026-11-25, crash fix for 0009/0010). Apply after 0009 (the third
hunk touches the slide toast added there).

The achievements overlay (F7) and the achievement toast drew icons with `ImTextureRef(icon)`,
where `icon` is an `ImTextureData*`. ImGui 1.92 has no `ImTextureRef(ImTextureData*)` constructor;
the call resolved to the legacy `ImTextureRef(void*)` one, which stores the pointer as a
backend texture ID. The renderer then treated the `ImTextureData` as its own overlay texture
object: on D3D12 that is a virtual call through garbage, an access violation at
`0xffffffff00000000` as soon as an icon is drawn (on Vulkan it happened not to crash). Before
0010 no icon was ever loaded, so the path was never reached.

`ImTextureData::GetTexRef()` is used instead; ImGui resolves it to the uploaded texture's ID at
render time.

Files: `src/ui/overlay/achievement_overlay.cpp`, `src/ui/overlay/achievement_toast.cpp`.
