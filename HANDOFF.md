# Ghostbusters Reconnected (gbmp) - state (2026-11-24)

**FPS work is on hold: all of it is on branch fps-wip, the plan is in reports\fps_plan.md.**

## Goal
The original online multiplayer of Ghostbusters (Xbox 360, MP build) "as it was". MP only, no campaign. No Xenia. gbforge was rejected (client lag even at ~0 ms). User: M; Russian-speaking, prefers short, technical answers.

## Done
- `ghost_360_MP.xex` (disc, v1) + `ghost_360_MP.xexp` (TU2, cumulative from the disc) -> patched image **v2** (`data/mp_v2.img`, header `.hdr`). All 57 patch blocks verified by SHA1. Script `tools/applyxexp.py`:
  `python3 -I applyxexp.py ghost_360_MP.xex ghost_360_MP.xexp out.img`
- STFS extraction bug fixed (`tools/stfs_ex.py`): after the first group of 170 blocks there is an L1 table (page 171); L0 tables at 0, 172, 343, ...
- v1 -> v2: .text 6.7 -> 8.9 MB, built from d:\ghost_mp (v1 from c:\p4vug\proton). **CRPC (214) and DO classes (15) are identical**; the Net-Z library is newer: XNATTraversalEngine, NATEcho, BandwidthCounter, SessionClock, packet loss / time discontinuity detection, PRUDPEndPoint. Use v2 for the reconstruction.
- Most Wanted: v2 adds the statistic `mostwanted_ghost_captured2`; the mask of the first 20 ghosts = `captured | (captured2 << 18)` (constants 20/18/2/39 in `.rdata` at VA 0x82098c60..6c). Explains the bug "the last 2 ghosts did not appear" (storage of bits 18-19). Which of TU1/TU2 introduced it is unknown (no TU1; v1 xex version 0x1, v2 0x201).
- XB2UPDATE00/01 from TU2: only credits / subtitles / localizations + hotel2.lvl, lost_island2.lvl, library*.dante. No MP tuning.
- The PC exe (ghost.exe) **contains no Net-Z / Quazal / sockets**; only the network/*.cpp wrappers and 56 CRPCs (campaign) remain. Porting the MP code to PC = writing the network engine again.
- PS3: the patch PKG was decrypted (`tools/pkgx.py`); the patch SELF (NPDRM) did not open with the RPCS3 keys. The disc SELF `ghost_ps3_MP_disc.self` was decrypted (`tools/unself.py`, `data/disc_MP.elf`): stripped (no symbols / RTTI), the same 214 CRPCs and Net-Z strings. Of little use.
- Image analysis tools: `idx.py` (function / xref index -> idx.pkl, adjust the paths to your image), `find.py "string"` (string xrefs), `ppcdis.py` (disassembler, capstone), `pe.py`.

## User decisions (do not revisit)
- No Xenia; no search for the Epic effect-start hook; no bridge/tunnel prototype and no note to the gbforge author.
- Single-player missions are not needed; default.xex / default.xexp are not needed.

## Implementation paths (recommendation)
1. **ReXGlue** (github.com/rexglue/rexglue-sdk, Xenia-derived static recompiler, Clang 18+ / C++23 / CMake 3.25+): recompile `ghost_360_MP.xex` v2 -> the original Net-Z / DOEntity / CRPC are kept. Replace XNet/XBL with direct UDP (host + clients by IP). Networking / audio in ReXGlue are not documented; viability not checked.
2. Fallback: an own network layer on top of PC + TwoPlayer at the 56 CRPC points (deterministic from input, not by copying native structures like gbforge).
3. Moving the MP code into the PC exe - the hardest, not recommended.

## Next step
Clone rexglue-sdk (`GIT_LFS_SKIP_SMUDGE=1 git clone --depth 1`), build a decrypted / decompressed xex from `mp_v2.img` + `.hdr` (needs the PE image and imports), run the analysis: how many functions, unresolved jump tables, XNet/XBL imports; then start the MP menu. Opus is better for the hard parts.

## Open
- The original send rate / format of the unreliable buffer (look at the new v2 functions: BandwidthCounter, SessionClock).
- Whether TU1 contains fixes missing from TU2 (needs the TU1 package, if any).
