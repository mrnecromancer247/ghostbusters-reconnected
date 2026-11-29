# Button prompts (gbmp.buttons) and "Xbox" in the texts (gbmp.xbox_text)

Status (2026-11-29): both work; the launcher option for the buttons is still to do.

## Button prompts: Xbox 360 / PlayStation

The 360 disc's `MP_XB2PKGART.PODLZX` also carries the PS3 button art:
`art\ui\playstation_buttons.tex` (256x512; the 360 one, `xbox360_buttons.tex`, is 128x256),
`art\ui\controller_layout_ps3.tex`, `art\ui_tw\MP_PS3_button_set.tex`, `MP_PS3_button_set_dark.tex`.
The PS3 atlases have a different layout (Select/Start, sticks, d-pad pieces), so the cells come
from the PS3 build (BLUS30307 disc ELF `data/disc_MP.elf`, the same tables there).

`src/gbmp_buttons.cpp`, setting `gbmp.buttons` = `xbox` (default) | `playstation`, startup only.
Hooks `sub_827659F8` (static initialiser), `sub_824900E8` (HUD sprite list), `sub_829E1600`;
the data patches run once, writes through `VirtualProtect` (`.rdata` is read-only on the host).

| What | Where | Change |
|---|---|---|
| Text/menu buttons | path table `0x82ACA350` (ps2_controller, xbox_controller, xbox360_buttons, playstation_buttons); only `0x82ACA358` is read | pointer := `0x82ACA35C`'s |
| Text/menu button cells | table `0x82ACA360`, 24 x 40 bytes `{name, id, w, h, u0, u1, v0, v1, flags, ?}` | PS3 values by name (ELF file offset `0xDE13EC`, `0xDE22CC`); Back = PS3 Select; flags (360: arrow over the whole d-pad) cleared |
| Controller layout | `0x82ABBC0C` (controller_layout_xb2) | pointer := `0x82ABBC10` (ps3) |
| MP HUD texture names | strings `0x820ACED8`, `0x820ACEB4`, `ui_tw\` copies `0x82ABFF00`, `0x82AC07C0` | same-length 360 -> PS3 |
| MP HUD sprite list | filled by `sub_824900E8`, 59 x 20 bytes `{name, u0, v0, u1, v1}` | d-pad 8..11 / 20..23 -> PS3 pieces (PS3 ctor at ELF `0x531B78`); arrows 32..39 (drawn over the d-pad on 360) -> empty cell |
| MP HUD records in data | 32 bytes `{texture, 0, u0, u1, v0, v1, w, h}` at `0x82AC0268..02C8`, `0x82AC0BD0..0C30` | Back -> Select, arrows -> d-pad pieces, whole d-pad -> empty cell (PS3 ELF `0xEBC224..`); Y cell made whole (the 360 inset cut the triangle) |

The PS3 build draws one d-pad piece where the 360 draws the whole d-pad plus an arrow; the patches
do the same. The setting is local only (nothing goes over the network).

Checked: MP front end ("Back to Single Player" with the circle), "Round Over" (triangle, Prev /
Next with d-pad pieces). Not seen yet: the match HUD d-pad, the subtitle-bar prompts, the layout
picture in Options.

## "Xbox" in the texts

`src/gbmp_text.cpp`, setting `gbmp.xbox_text` (default false = replaced), startup only.

The UI texts are CSV files `world\<lang>\ui*.txt` (key,text) in LANGUAGE.PODLZX, plus memory files
(`ui_loading.txt`, registered by `sub_829DFC30`). The loader `sub_82779A20` (text manager at
`0x82AC0434`, vtable +8) reads each line into a 2056-byte stack buffer (sp + 912) and calls
`sub_82653A28` on the text after the comma (return `0x82779C5C`) or a continuation line
(`0x82779D40`) before storing it. The hook rewrites the text in that buffer after the call (only
from those two return addresses), so it may grow; every language and every reload goes through it.
The rules (`kRules`): phrase rules first ("Continue to Xbox LIVE" -> "Continue Online", "Loading
Xbox LIVE" -> "Loading Multiplayer", "on Xbox LIVE" -> "online", "Xbox 360 Controller" ->
"Controller", ...), then "Xbox LIVE" -> "online" (capital at a sentence start or before '-'),
"Xbox 360 " / "Xbox " removed. Four texts in `.rdata` are shortened in place at startup.

Not changed: the translation table of English key\0text\0 pairs (memory unit, Xbox Dashboard,
profile selection; rare dialogs), the SPA achievement / rich presence texts (not shown by the
title), file names and section keys (`xbox360_buttons.tga`, `[Sound (Xbox 360)]`).

The LANGUAGE*.PODLZX archives are native XMemCompress (`0x0FF512ED`); `tools/nr/podx` does not read
them (it writes garbage of ~26 GB).

## To do

- Launcher: Input tab "Button style: Xbox / PlayStation" passing `--gbmp.buttons`.
- Check the match HUD d-pad, the subtitle-bar prompts and the layout picture in Options.

Test run without the launcher (native renderer needs both GPU flags):
`run_gbmp.ps1 -Extra "--gpu.driver=null --gbmp.nr_primary=true --hid.vibration=false --gbmp.decouple=false --gbmp.buttons=playstation"`
