# Changes to third-party dependencies other than the SDK

Each patch has its own folder with `NNNN.diff`, applied from the dependency's root
(`git -C deps\<name> apply ..\..\deps_changes\<name>\NNNN-...\NNNN.diff`). Pins are in README.md, step 2a.

| Dependency | Patch | Summary |
|---|---|---|
| XenosRecomp (gamboozino `ng2` @ a940b38) | 0001-binary-cache | an output path ending in `.bin` writes a binary shader cache ("GBSC" v1: entries + zstd SPIR-V) instead of C++, so the cache is built on the player's machine and loaded at run time (`work/gbmp/src/nr/nr_window.cpp`) |
| XenosRecomp | 0002-float16-vertex-halves | `16_16_FLOAT` / `16_16_16_16_FLOAT` vertex elements: x from the high half of the endian-swapped word (our FLOAT16_2 texture coordinates came out with u and v exchanged: every texture drawn transposed). Rebuild the shader cache after applying |
| XenosRecomp | 0003-relative-constant-mask | a relatively addressed constant array marks only its own registers (its constant table entry) in the shader's float constant mask, not the whole file: median 5 registers a shader instead of 256 for most; frame interpolation's matching 29 -> 5 ms a frame, smaller constant uploads. Rebuild the shader cache after applying |
| XenosRecomp | 0004-cube-operand-swizzle | the `cube` instruction takes its first operand with the operand's swizzle and the direction as (z, w, x) of it (the compiler writes `cube rD, rS.zzxy, rS.yxzz`), as Xenia does; the bare register gave the wrong direction where rS did not hold it in .xyz (light probe cube maps: objects lit from the wrong side). Rebuild the shader cache after applying |
| XenosRecomp | 0005-parallel-zstd | the binary cache's zstd (level 19) runs on one worker thread per core: the single-threaded compression was the last ~80 s of a 438 s build on a 12700H (now ~15 s, 362 s in all); same format, the cache need not be rebuilt |
| XenosRecomp | 0006-env-reflect | pixel shader fetches of the reflection cube `probeEnvMap` call `envReflect(..., cubeMapData, iPos)` (shader_common.h) instead of `tfetchCube`: mode 0 (default) is the same fetch; the renderer sets the mode and the frame's inverse view x projection in the shared constants (1760-1872) for debug views and, later, screen-space reflections. Rebuild the shader cache after applying |
| XenosRecomp | 0007-ssr | `envReflect` mode 3: screen-space reflections (`traceScreenReflection`): the pixel's world position from depth, the reflected ray marched through the previous frame's scene depth (projected with that frame's view x projection, 4-step binary refinement), the hit's colour blended over the cube by confidence (screen edges, distance); constants at 1872-1984 of the shared block. Rebuild the shader cache after applying |
