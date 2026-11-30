# Title updates of Ghostbusters: The Video Game (Xbox 360, 494707F4)

Checked 2026-11-30 from the owner's files: the disc image (`D:\Games\ghostbusters 360\*.iso`), Title
Update #1 (`work\TU_14KE1VK_0000004000000.0000000000081`) and Title Update #2
(`D:\Games\ghostbusters 360\TU_14KE1VK_0000004000000.00000000000G1`). The port runs disc + TU2
(`work\game\default.xex`, built by gbmp_setup). Updates are cumulative: TU2 applies to the disc version
directly and contains everything of TU1.

## Package contents

| File | TU1 | TU2 |
|---|---|---|
| `ghost_360_MP.xexp` (multiplayer executable) | 552,960 bytes | 3,481,600 bytes |
| `default.xexp` (single-player executable) | 514,048 bytes | same size, bytes differ (not examined) |
| `XB2UPDATE00.POD`, `XB2UPDATE01.PODLZX` | present | byte-identical to TU1 |

`XB2UPDATE01.PODLZX` (52 files) is single-player data: localized texts of every language
(`msglist_360`, `msglist_ps3`, `ui`, `pickups`, level dialogue, `pc_installer`) and a few campaign
levels (`hotel2.lvl`, `lost_island2.lvl`, `library1a/library2/timessquare1.dante`,
`timesSquare1_sectionA.sec`). The multiplayer executable does not use these archives.

## Multiplayer executable

| | Disc | TU1 | TU2 |
|---|---|---|---|
| PE time stamp | 2009-05-09 | 2009-05-26 | 2010-05-04 |
| Build string | `MP-Revision CL: 72999` | `MP-Revision CL: 73112` | — |
| Source tree (assert paths) | `c:\p4vug\proton\...` | same | `d:\ghost_mp\engine\...`, `d:\ghost_mp\ghost\...` |
| `.text` | 6.78 MB | 6.78 MB | 8.86 MB |
| Functions (`.pdata`) | 18,576 | 18,582 | 29,645 |
| `"PolarSlimer"` string | no | no | yes |

- **TU1** is a day-one patch built 17 days after the disc, before the June 2009 release, from the same
  branch. Matching functions by content (code with branch displacements and immediates masked) leaves
  19 TU1 functions without a disc twin. By the strings they reference: game rules sync
  (`CGameRules_WaitForSync`), the DLC manager (`XB2DLCManager.cpp`), returning from the other executable
  (`DEFAULT.XEX`, `returningFromSecondary`), an attack animation (`attackAni`), volumetric fog in
  `CGameView`, array growth / out of memory (`trarray.h`); the rest reference no strings.
- **TU2** is a full rebuild of the multiplayer executable a year later from another source tree (code
  +31 %, functions +60 %, ~8,800 new and ~3,400 removed strings, 350 relative assert paths such as
  `.\actors\...`, `.\quazal\...`). Its code layout differs everywhere, so it cannot be compared by
  address. Known change: the Polar Slimer dunk requirement is skipped by name
  (reports/achievements_test.md). DLC statistics, DLC textures and Quazal Net-Z were already on the disc.
  The Glutton Slimer job-count bug (reports/achievements_test.md) is still in TU2.
- Press of the time: the Xbox 360 multiplayer patch fixing achievements came about a year after release
  (Giant Bomb "Terminal Reality to patch Ghostbusters' multiplayer"; Escapist forum "Ghostbusters finally
  gets fixed on the 360"), i.e. TU2. The PS3 patch of August 2009 listed fixes for the Pay Day and
  "capture all Most Wanted ghosts" trophies.

## Method

- Disc executable: `ghost_360_MP.xex` read from the XDVDFS game partition (0xFD90000) of the ISO,
  decrypted and decompressed with `tools/applyxexp.py`'s `load_base` (AES through .NET when the Python
  `cryptography` module is missing).
- TU1 image: `tools/stfs_ex.py` on the TU1 package, then `tools/applyxexp.py` apply of
  `ghost_360_MP.xexp` to the disc executable.
- Function matching: `.pdata` extents of both images, each function's code normalized (branch
  displacements and 16-bit immediates masked) and matched as a multiset. The helper scripts were
  one-off (session scratchpad), not kept.
