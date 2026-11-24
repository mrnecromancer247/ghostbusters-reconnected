# GB360 MP recompilation — state (2026-11-24)

English version of `HANDOFF.md` (the step 1 handoff written before this repository's work started).

## Goal
The original online multiplayer of Ghostbusters (Xbox 360, MP build) "as it was". MP only, no campaign. No Xenia. gbforge rejected (client lag even at ~0 ms). Communication: Russian, brief and technical.

## Done
- `ghost_360_MP.xex` (disc, v1) + `ghost_360_MP.xexp` (TU2, cumulative from the disc) → patched **v2** image (`data/mp_v2.img`, header `.hdr`). All 57 patch blocks verified by SHA1. Script `tools/applyxexp.py`:
  `python3 -I applyxexp.py ghost_360_MP.xex ghost_360_MP.xexp out.img`
- STFS extraction bug fixed (`tools/stfs_ex.py`): after the first group of 170 blocks there is an L1 table (page 171), L0 tables at 0,172,343,…
- v1→v2: .text 6.7→8.9 MB, built from d:\ghost_mp (v1 from c:\p4vug\proton). **CRPCs (214) and DO classes (15) are identical**; the Net-Z library is newer: XNATTraversalEngine, NATEcho, BandwidthCounter, SessionClock, packet loss/time discontinuity detection, PRUDPEndPoint. Use v2 for the reconstruction.
- Most Wanted: v2 adds the stat `mostwanted_ghost_captured2`; the mask of the first 20 ghosts = `captured | (captured2 << 18)` (constants 20/18/2/39 in `.rdata` at VA 0x82098c60..6c). Explains the bug "the last 2 ghosts never appeared" (storage of bits 18–19). Whether TU1 or TU2 introduced it is unknown (no TU1; v1 xex ver 0x1, v2 0x201).
- XB2UPDATE00/01 from TU2: only credits/subtitles/localization + hotel2.lvl, lost_island2.lvl, library*.dante. No MP tuning.
- The PC exe (ghost.exe) **contains no Net-Z/Quazal/sockets**; only network/*.cpp wrappers and 56 CRPCs (campaign) remain. Porting MP code to PC = writing a new network engine.
- PS3: the patch PKG was decrypted (`tools/pkgx.py`); the patch SELF (NPDRM) did not open with RPCS3 keys. The disc SELF `ghost_ps3_MP_disc.self` was decrypted (`tools/unself.py`, `data/disc_MP.elf`): stripped (no symbols/RTTI), the same 214 CRPCs and Net-Z strings. Of little use.
- Image analysis tools: `idx.py` (function/xref index → idx.pkl, adjust paths to your image), `find.py "string"` (string xrefs), `ppcdis.py` (disassembler, capstone), `pe.py`.

## Owner decisions (do not revisit)
- No Xenia; no search for the Epic effect-start hook; no bridge/tunnel prototype and no note to the gbforge author.
- Single-player missions are not needed; default.xex/default.xexp are not needed.

## Implementation paths (recommendation)
1. **ReXGlue** (github.com/rexglue/rexglue-sdk, Xenia-derived static recompiler, Clang 18+/C++23/CMake 3.25+): recompile `ghost_360_MP.xex` v2 → the original Net-Z/DOEntity/CRPC is kept. Replace XNet/XBL with direct UDP (host + clients by IP). Networking/audio in ReXGlue are undocumented, viability unverified.
2. Fallback: own network layer on top of PC+TwoPlayer at the 56 CRPC points (deterministic by input rather than copying native structures like gbforge).
3. Moving the MP code into the PC exe — the hardest, not recommended.

## Next step
Clone rexglue-sdk (`GIT_LFS_SKIP_SMUDGE=1 git clone --depth 1`), build a decrypted/decompressed xex from `mp_v2.img`+`.hdr` (PE image and imports needed), run the analysis: function count, unresolved jump tables, XNet/XBL imports; then run the MP menu.

## Open
- Original send rate/format of the unreliable buffer (look at the new v2 functions: BandwidthCounter, SessionClock).
- Whether TU1 contains fixes missing from TU2 (needs the TU1 package, if any).
