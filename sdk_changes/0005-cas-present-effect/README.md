# 0005 - CAS present effect (AMD FidelityFX Contrast Adaptive Sharpening)

Approved by the project owner (2026-11-25; not network related).

## Change

ReXGlue's presenter only stretches the guest output bilinearly. This patch brings back Xenia's CAS
resampling as a single pass straight to the host output (no intermediate image):

- New settings (`gpu.xenos`): `present_effect` = `bilinear` (default) | `cas` (replaced by the bool `present_cas` in 0008);
  `present_cas_sharpness` 0..1 (additional sharpness, default 0).
- With `cas`, while the host output is at most 2x the guest output per axis (any downscale
  included), the CAS resample shader replaces the bilinear pass; beyond that the bilinear stretch
  stays. Dithering (`present_dither`) uses the dither variant of the shader.
- D3D12 only (`SupportsCasResample()`); the Vulkan presenter keeps bilinear.

Files: `src/gpu/xenos/xenos_settings.h`; `src/gpu/xenos/host/presenter.h/.cpp` (config, effects
`kCasResample(Dither)`, `CasResampleConstants`, flow choice); `src/gpu/xenos/host/d3d12/d3d12_presenter.h/.cpp`
(second root signature with 5 pixel shader constants, two pipelines).

## Shaders

Sources from Xenia (`src/xenia/ui/shaders`, BSD) in `src/gpu/xenos/host/shaders/source/`, with
the AMD FidelityFX-CAS headers (`ffx_a.h`, `ffx_cas.h`, MIT, LICENSE.txt alongside) under
`source/ffx_cas/`. Compiled with the Windows SDK fxc (10.0.26100.0) into
`shaders/bytecode/d3d12_5_1/guest_output_ffx_cas_resample(_dither)_ps.h`:

```
fxc /D SHADING_LANGUAGE_HLSL_XE=1 /I source /T ps_5_1 /O3 /Qstrip_reflect /Qstrip_debug /Qstrip_priv /Gfp
    /Fh bytecode/d3d12_5_1/<name>_ps.h /Vn <name>_ps source/<name>.ps.xesl
```

## Measured (one PC, 2026-11-25)

CAS costs about nothing: frame time stutters were the same with `bilinear` and `cas` at resolution
scale 2; the stutters come from the resolution scale (x1: 5 % of seconds with an interval over
40 ms, x2: 14-16 %) and shader compilation right after loading.
