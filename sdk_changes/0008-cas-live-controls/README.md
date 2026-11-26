# 0008 - CAS as a checkbox and a sharpness slider, applied at once

Approved by the project owner (2026-11-25). On top of 0005 (CAS present effect) and 0006.

## Change

- `src/gpu/xenos/xenos_settings.h`: `gpu.xenos.present_effect` (`bilinear` | `cas`) is replaced by
  the bool `gpu.xenos.present_cas` (default false), a checkbox in the settings overlay (F4).
  `gpu.xenos.present_cas_sharpness` (0..1) stays. Config files with `present_effect = 'cas'` need
  `present_cas = true` instead.
- `src/gpu/xenos/host/presenter.cpp`: the present config (CAS on / off, sharpness, dither, overscan)
  was built once when the presenter started, so changes in the overlay applied only after a restart;
  it is now rebuilt with each guest frame (30 times a second, a few setting reads).
- `src/ui/overlay/settings_overlay.cpp`: a floating-point setting with both a minimum and a maximum
  is shown as a slider (Ctrl+click types a value) instead of a number field; this covers
  `present_cas_sharpness` and every other bounded `f64` setting.

As in 0005, CAS works with `gpu.driver=d3d12` and while the window is at most 2x the guest output per
axis (otherwise the bilinear stretch is used); Vulkan keeps bilinear.
