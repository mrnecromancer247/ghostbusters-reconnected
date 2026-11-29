# Button prompts: Xbox 360 / PlayStation (gbmp.buttons)

Status (2026-11-29): work in progress.

## What exists

The 360 disc's `MP_XB2PKGART.PODLZX` also carries the PS3 button art:
`art\ui\playstation_buttons.tex` (256x256; the 360 one, `xbox360_buttons.tex`, is 128x128),
`art\ui\controller_layout_ps3.tex`, `art\ui_tw\MP_PS3_button_set.tex`, `MP_PS3_button_set_dark.tex`.

`src/gbmp_buttons.cpp`, setting `gbmp.buttons` = `xbox` (default) | `playstation`, startup only.
With `playstation` the paths are pointed at the PS3 textures before the code that reads them runs
(hooks on `sub_827659F8`, `sub_824900E8`, `sub_829E1600`, each applies once):

| What | Where | Change |
|---|---|---|
| Text/menu buttons | table `0x82ACA350` (ps2_controller, xbox_controller, xbox360_buttons, playstation_buttons); only `0x82ACA358` is read (`sub_827659F8`, a static initialiser) | pointer := `0x82ACA35C`'s |
| Controller layout | `0x82ABBC0C` (controller_layout_xb2) | pointer := `0x82ABBC10` (ps3) |
| MP HUD button sets | strings `0x820ACED8`, `0x820ACEB4` (immediates in `sub_824900E8`), `ui_tw\` copies at `0x82ABFF00`, `0x82AC07C0` | same-length string patch 360 -> PS3 |

`.rdata` is read-only on the host: writes go through `VirtualProtect` (the first try crashed with
an access violation at `0x1820ACED8`).

## Checked

- MP front end (emulated D3D12 and native renderer): "Back to Single Player" shows the red circle
  in place of B; the 256x256 atlas lines up (no UV problem).

## To do

- Check the match HUD (`MP_PS3_button_set`) and the controller layout picture in Options.
- Launcher: Input tab "Button style: Xbox / PlayStation" passing `--gbmp.buttons`.
- Optional: replace "Xbox LIVE" in the title's strings (string tables in the xex, length-prefixed,
  so through the string lookup, not in place).

Test run without the launcher (native renderer needs both GPU flags):
`run_gbmp.ps1 -Extra "--gpu.driver=null --gbmp.nr_primary=true --hid.vibration=false --gbmp.decouple=false --gbmp.buttons=playstation"`
