# Ghostbusters Reconnected

**Online multiplayer of *Ghostbusters: The Video Game* (2009) back on PC.**

Ghostbusters Reconnected is a **static recompilation** of the Xbox 360 multiplayer executable
(`ghost_360_MP.xex`, Title Update 2) into a native Windows x64 program, built with the
[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). The game's own PowerPC code is translated to C++
ahead of time and compiled; it is not an emulator. The PC release of the game never had multiplayer:
this project brings the console multiplayer to PC with the **game's original network code**. Xbox LIVE is replaced by direct connections between players: no server, no account.

A fan project, not affiliated with or endorsed by the rights holders. **No game files are included**:
you need your own copy of the Xbox 360 game and its Title Update 2. Version 1.0.0.

## Features

- All multiplayer modes and maps of the Xbox 360 version, Player and Ranked matches, up to 4 players.
- No server: create a match and others find it over LAN or a VPN (Radmin VPN, Hamachi, ZeroTier, Tailscale, ...).
- Native renderer at 60 FPS and high resolutions, with ambient occlusion, sharpening (CAS) and FXAA / SMAA /
  MSAA, or neural anti-aliasing: AMD FSR 3.1.6 / FSR 4 and NVIDIA DLSS DLAA (F8 menu).
- Keyboard and mouse with the PC version's layout, or a gamepad; Xbox 360 or PlayStation 3 button prompts.
- Local career: statistics, ranks, money, Most Wanted ghosts and post-job awards are kept on your PC.
- The 10 multiplayer achievements, shown as Xbox 360 achievements or PS3 trophies, plus a new one for
  earning all of them: **Who You Gonna Call?** (platinum trophy / mythic achievement).
- A launcher for all options, your profile and career, with backups.
- The **Ghoul/Mayor Heads** pre-order DLC from your own copy: the Mayor and the Ghoul as multiplayer characters.
- **Peck and the Zombie** as multiplayer characters: left in the game files but never released in the original build
  (a launcher box, off by default).

## Getting started

### What you need

- Your own **Ghostbusters: The Video Game for Xbox 360**: the disc as an `.iso` image or a folder of its
  files (with `ghost_360_MP.xex`).
- Its **Title Update 2**: the update package (a file like `TU_14KE1VK_0000004000000.00000000000G1`) or the
  `ghost_360_MP.xexp` taken from it.

Nothing is downloaded during the install: the game files come only from your copy.

### System requirements

| | Minimum | Tested on |
|---|---|---|
| OS | Windows 10 or 11, 64-bit | Windows 11 |
| GPU | Vulkan 1.2 with an up-to-date driver (native renderer); Direct3D 12 for the Xbox 360 GPU emulation | NVIDIA RTX 3070 Laptop, RTX 4060 Laptop (render scale x1.5-x2) |
| CPU | a recent 64-bit CPU; the game runs mostly on one thread, so single-core speed matters most | AMD Ryzen 7 7735HS |
| RAM | 8 GB (estimate) | |
| Disk | about 5 GB free (game files copied from your disc, shader cache) | |
| Network | LAN, or the internet through a VPN network (see below) | LAN, Radmin VPN |

Integrated graphics: choose render scale x1 (720p). AMD Radeon 680M holds 60 FPS there (with ambient occlusion);
Intel Iris Xe runs the game, but not at a steady 60 FPS.
Weaker hardware than the tested PCs has not been measured.

### Install

1. Download the latest zip from [Releases](https://github.com/mrnecromancer247/ghostbusters-reconnected/releases) and
   unpack it to a folder of your choice (not `Program Files`).
2. Start `GBReconnected_Setup.exe`. Choose the disc and the title update (if they lie in the same folder they
   are found by themselves) and press **Install**. The game files are copied into `game\` (a few minutes).
3. The launcher opens. Choose your **gamertag**: other players see it in the lobby, in matches and on the
   scoreboard. Your player ID (XUID) is made for this PC.
4. Let the launcher build the **shader cache** (several minutes, once). Without it the first matches stutter.
5. Press **Play**. Next time just start `GBReconnected_Launcher.exe`.

**Always start the game through the launcher** (`GBReconnected_Launcher.exe`), not by opening
`GBReconnected.exe` directly. The launcher passes the game your settings, network, gamertag and graphics options,
and checks the shader cache before every start.

If Windows says that `MSVCP140.dll` or `VCRUNTIME140.dll` is missing, run `vc_redist.x64.exe` from the zip once.

**Windows warnings.** The programs are not signed with a paid certificate, so Windows may warn about them:

- "Windows protected your PC" (SmartScreen): press **More info**, then **Run anyway**.
- **Smart App Control** (Windows 11) blocks unsigned programs without asking: it has to be turned off in
  *Windows Security → App & browser control → Smart App Control* to run the game (Windows does not let you
  turn it back on without resetting Windows).
- An antivirus may flag an unknown new program; the source code is all here, and the release zip is built from it.

**NVIDIA graphics: set the power mode (recommended, important on laptops).** The game runs at 60 FPS without
loading the GPU fully, so the NVIDIA driver may lower the GPU clock (an RTX 4060 Laptop stayed at 780 MHz),
and busy moments (proton streams hitting walls, explosions) then drop frames. Once after the install:

1. Open the **NVIDIA App** → *Graphics* → *Program Settings* (or the **NVIDIA Control Panel** →
   *Manage 3D settings* → *Program Settings*).
2. Add **both** programs from the game folder: `GBReconnected.exe` and `GBReconnected_Launcher.exe`.
3. For each of them set **Power management mode** to **Prefer maximum performance**.

AMD graphics: not tested. A similar setting may help if the GPU clock stays low there too (AMD Software:
Adrenalin Edition → *Gaming* → add the game → a performance-oriented profile).

### DLC

The game supports its three DLC packages, and one set of characters that is on the disc:

- **Ghoul/Mayor Heads** (`E77CD22A5F0C80C68E19597EC4A4D90771A3A0AD49`): the Mayor and the Ghoul as multiplayer
  characters (LB in the game lobby).
- **Gold Pack** (`D085F7D74F972E385B7DAF303D0D653248E8EF5A49`): the Golden Proton Pack.
- **Ghostbusters Jumpsuit** (`345CECE0FF92E8043D1DF6203B82F53CD3EFF20749`): the Ghostbusters II shoulder patch.
- **Peck/Zombie Heads**: Walter Peck and the Zombie as multiplayer characters. They stayed in the game files
  (key `zombie_peck_heads`, art on the disc) but were never released in the original build; no package is
  needed. Peck's head texture (the single player one) has no name badge: the game puts "PECK" together when it
  loads, from the Rookie's "ROOKIE" letters on the Zombie's badge, read from your own game files (native renderer).
  The other characters left in the files (Grant, Jason, the ethereal Ghostbusters) cannot be put
  together from the multiplayer assets: their heads have no textures.

Bring your own Xbox 360 packages: launcher → **Game** tab → **Add DLC...** and pick the file, a folder with it
or a `.zip`. It is copied to `dlc\` next to the game and used from the next start. Each one has an on/off box
in the launcher's DLC list, remembered between starts (`gbmp.gold_pack`, `gbmp.jumpsuit`, `gbmp.ghoul_mayor`, on
by default; `gbmp.peck_zombie`, off by default); the game itself turns the Gold Pack and the Jumpsuit on only in
its single player menu. A box only changes what you can pick: a player who plays Peck or the Zombie is seen as
such by everyone.

The Mayor, the Ghoul, Peck and the Zombie have no end-of-match gestures (air guitar, fist pump and 18 more):
their skeletons in the original game lack those 20 animations, and unfortunately they cannot be added as
simply as the side dodge was (the Ghostbusters' jump is used there), so it stays as it is.

Other players see your Gold Pack and shoulder patch even without the DLC: the art is on the disc. The original
Ghostbusters II patch shows black spots around the logo (its material borrows the Ghostbusters patch's colour
mask); the native renderer draws it clean.

### Known issues

- Integrated graphics Intel Iris Xe does not hold a steady 60 FPS (AMD Radeon 680M does, at render scale x1).
- NVIDIA laptops may hold the GPU at a low clock in this game: see **NVIDIA graphics** under Install.
- When the host leaves mid-match, a client takes over after a pause of a few seconds; once, with 4 players in
  a Player Match, it failed for everyone (not reproduced since).
- Windows only.
- Report problems on [GitHub Issues](https://github.com/mrnecromancer247/ghostbusters-reconnected/issues), with
  `user_data\logs\gbmp.log` attached.

### Playing together

1. **Be in one network before the match.** Everyone who plays together must be in the same network
   before anyone creates or searches for a match:
   - at home: the same LAN or Wi-Fi;
   - over the internet: the same VPN network, for example [Radmin VPN](https://www.radmin-vpn.com/)
     (free, nothing else to set up), [Hamachi](https://vpn.net/) or [ZeroTier](https://www.zerotier.com/).
     All players join the same network (name and password) in that program first.
   - [Tailscale](https://tailscale.com/) works too, but it has no broadcast, so the search cannot find the
     host by itself: add the host's Tailscale address on the launcher's **Network** tab.
2. **Let the game through the Windows firewall.** Other players reach you over UDP (ports **1000** and
   **3100**). Either:
   - at the first start of `GBReconnected.exe` Windows asks to allow it through the firewall: tick **Private** and
     **Public** and press **Allow**; or
   - open the launcher's **Network** tab, press **Check firewall** and, if something is red,
     **Allow the game through the firewall...** (asks for administrator rights).

   Then press **Check again**. The launcher shows one line for each kind of network Windows knows:
   **Domain**, **Private** and **Public**. Each should be **green**, saying "UDP to the game allowed" (or
   "firewall off"). A red "incoming UDP blocked" line means that players cannot reach you over a network of
   that kind. The launcher's button makes all three green; the Windows prompt covers only Private and Public,
   which is enough unless your PC is in a company domain.
3. **Check that every player reaches every other player.** The game is peer-to-peer: the clients exchange
   data not only with the host but also with each other directly. Before the match, every player pings every
   other player's address in the VPN program (Radmin VPN, Hamachi, ... show a ping for each member). If one
   pair cannot reach each other, the players may not see each other in the match (missing players, objects
   that exist for one player and not for another), and this leads to errors and crashes. Common causes: the
   Windows firewall (step 2), the VPN network set as **Public** in Windows, or two VPN programs at once (turn
   off the ones you do not play over, e.g. Tailscale next to Radmin).

   The launcher's **Network** tab helps with the first two:
   - **Check firewall** shows whether the game's UDP ports (1000 and 3100) are open for each kind of network,
     and **Allow the game through the firewall...** opens them;
   - the list of this PC's networks shows each network's Windows profile; next to a **Public** one (Radmin VPN
     and Hamachi often are), **Make Private...** turns it into a home (Private) network, so the firewall does
     not treat it as a strange network and does not block the other players.
4. **Mind the latency.** Do not expect a good game with a ping above **200 ms** between any two players: the
   ghosts and the other hunters jump and hits land late. The original game on the consoles played badly at such
   delays too. Play over the nearest players' network; a VPN relay (Radmin, Hamachi, ZeroTier, when a direct link
   fails) adds its own delay.
5. **Host and join.** In the game, the host chooses *Create Match* (Player or Ranked); the others search for
   a match. The search asks every network of the PC at once (LAN, Wi-Fi, Radmin VPN, Hamachi, ...).
   - Let a player with a steady 60 FPS host: the host moves the ghosts for everyone.
   - Every player needs a different XUID; the launcher makes one per PC, so do not copy `user_data\` between
     PCs.

### Controls

A **gamepad is recommended**: the game was made for one. Keyboard and mouse work too, with the layout of the
PC version of the game. Gamepad and keyboard can be used at the same time.

| Action | Xbox 360 | PlayStation 3 | Keyboard and mouse |
|---|---|---|---|
| Move | left stick | left stick | W A S D |
| Look / aim | right stick | right stick | mouse |
| Primary fire | RT | R2 | left mouse button |
| Secondary fire / slam | LT | L2 | right mouse button |
| Capture stream (hold) | LB | L1 | Shift |
| Vent the Proton Pack | RB | R1 | R |
| Interact / pick up the trap / revive | A | Cross | E |
| Jump / evade / sprint | B | Circle | Space |
| Throw the ghost trap | X | Square | F |
| PKE meter / paragoggles | Y | Triangle | X |
| Proton Pack (Blast Stream / Boson Dart) | d-pad up | d-pad up | 1 |
| Dark Matter Generator (Shock Blast / Stasis) | d-pad left | d-pad left | 2 |
| Plasm Distribution System (Slime Blower / Tether) | d-pad down | d-pad down | 3 |
| Composite Particle System (Meson / Overload) | d-pad right | d-pad right | 4 |
| Field guide | Back | Select | Tab |
| Pause menu | Start | Start | Escape |
| Menus: move / accept / back | d-pad / A / B | d-pad / Cross / Circle | arrows / Enter / Escape or Backspace |

The button pictures in the game's menus and hints follow the launcher's **Theme** tab: *Xbox 360* or
*PlayStation 3* (the PS3 pictures come from the PS3 version's art). The theme also sets the launcher's
colours and whether unlocks show as Xbox achievements or PS3 trophies.

The launcher's **Input** tab:

- **Controller:** which pad plays: the first one (default), any connected one, or a chosen one.
- **Vibration:** controller rumble on or off.
- **Input only while the game window has focus:** with two copies of the game on one PC, each reacts only
  while its own window is active.
- **Sticks:** extra left / right stick deadzone (0 % = only the game's own deadzone), for worn sticks that drift.
- **Keyboard and mouse:** on or off; mouse sensitivity; invert mouse look; every key can be changed (click
  the key of an action, then press the new key or mouse button). **Reset to Defaults** goes back to the layout above.

Other keys in the game: **F11** or **Alt+Enter** fullscreen, **F8** graphics menu, **F12** screenshot (into the `ScreenShots` folder next to the game; `ScreenShots\screenshot_format.txt` picks jpeg (default), png or bmp). (The SDK overlays, F3 / F4 / ` / F7, are only in the emulated GPU mode.)

### Graphics

On the Xbox 360 the multiplayer runs at 30 FPS at console resolution. Ghostbusters Reconnected draws the game
with a **native Vulkan renderer**: the game's Direct3D calls are taken over and drawn on your GPU directly
(no emulation of the Xbox 360 GPU), with the game's own shaders translated for Vulkan on your PC. On top of
the original picture:

- **60 FPS**: the game's engine runs at 60 Hz, as in the PC version of the game;
- **higher resolution**: render scale up to x3 (2160p);
- **21:9 widescreen**: more of the arena at the sides in matches, the HUD at the screen's edges, menus 16:9 with
  black bars;
- **ambient occlusion** (GTAO), **sharpening** (AMD FidelityFX CAS) and **anti-aliasing**: FXAA, SMAA or MSAA,
  or **neural anti-aliasing** (see below);
- about half the GPU power of the Xbox 360 GPU emulation for the same picture.

The launcher always starts the game on the native renderer (since 1.0.9 the Xbox 360 GPU emulation is no longer
offered: a host at the emulation's 30 FPS made the ghosts and projectiles move in steps for players at 60).

The launcher's **Graphics** tab:

- **Screen:** windowed or fullscreen, and the monitor.
- **Video adapter:** the video card (useful on laptops with two GPUs).
- **Resolution:** aspect ratio 16:9 or 21:9, and render scale x1 (720p), x1.5 (1080p), x2 (1440p) or x3 (2160p);
  at 21:9 the scales are named by the screens they suit: 1680x720, 2560x1080, 3440x1440, 5120x2160, and the HUD
  is at the screen's edges or in the 16:9 area at the centre (closer to the eye on a large screen).
- **Image:** ambient occlusion (quality and strength), sharpening (strength), anti-aliasing (off, FXAA,
  SMAA, MSAA, FSR 3.1.6, FSR 4 or NVIDIA DLSS DLAA with preset E / K), the NVIDIA DLSS download, FPS counter.
- **Shader cache:** its state and a button to build it again. It is built once from your game files
  (several minutes) and rebuilt only when the shader compiler changes in an update.

The **F8** menu in the game has the same image options plus their quality levels, MSAA samples (2x / 4x), the
neural anti-aliasing's sharpness (each type its own), the aspect ratio (a window takes its shape) with the HUD's place, the resolution and the ping of the other players; changes apply at once and are saved for the
next start (also shown in the launcher). Lowering the resolution there shows at once whether a slow scene is
limited by the video card. The frame rate is always 60 FPS (there is no frame limit option any more).

**V-Sync** (F8 menu, where a mode the display or driver does not offer is grey, and the launcher's Graphics tab). The game's speed is the same in all of them:

| V-Sync | What it does |
|---|---|
| On | No tearing; a frame that is late waits for the next refresh |
| Adaptive (default) | As On while the game keeps 60 FPS; when the FPS drops, frames are shown at once: shorter hitches, with some tearing at those moments |
| Off | Lowest delay, the picture may tear |

#### Neural anti-aliasing (Neural AA)

Temporal anti-aliasing by a neural network or AMD's upscaler at full resolution: the cleanest edges and the
least shimmer, far smoother than FXAA / SMAA. One type at a time, instead of FXAA / SMAA / MSAA:

| Type | For | Default sharpness |
|---|---|---|
| DLAA E (NVIDIA DLSS, the CNN model) | NVIDIA RTX 20 / 30 | 0.20 |
| DLAA K (NVIDIA DLSS, the transformer model) | NVIDIA RTX 40 / 50 (runs on RTX 20 / 30 too, heavier there) | 0.20 |
| FSR 3.1.6 (AMD) | any dedicated GPU | 0.85 |
| FSR 4 (AMD, machine learning) | AMD Radeon RX 9000 | 0.85 |

**They are heavy.** All of them cost much more GPU time than SMAA, and the cost grows with the resolution: at
x3 (2160p) a mid-range card (an RTX 3060 / 3070, a Radeon RX 6600 / 6700) can drop well below 60 FPS. On a
weaker card do not use them at 4K: use x1.5 / x2, or SMAA. **Especially as the host:** the host's frame rate
is the match's pace for everyone (the ghosts, the physics and the other players' updates come from it), so a
host that drops frames makes the match worse for all players. If the game lags, turn Neural AA off first.

- Types a GPU does not run are grey in the F8 menu and hidden in the launcher (FSR 4 only on RX 9000; DLAA only
  on an RTX GPU with DLSS downloaded). On integrated GPUs (Intel Iris Xe / UHD, AMD Vega) Neural AA is off:
  FSR 3.1.6 took a quarter to a third of the frames on an Iris Xe (60 -> 42 FPS at 720p).
- **NVIDIA DLSS is not in the package.** The game itself has no NVIDIA code: DLSS runs through a separate plugin,
  `gbmp_dlss.dll` (MIT, holds NVIDIA's NGX library), published with each release as its own file. The launcher's
  *Download DLSS library* button (shown when the PC has an RTX GPU) puts it next to the game together with
  NVIDIA's `nvngx_dlss.dll` from [github.com/NVIDIA/DLSS](https://github.com/NVIDIA/DLSS) (NVIDIA's license);
  *Remove DLSS* deletes both.

**How 21:9 works.** The game builds its picture for the wider view itself (Hor+: the same height, more at the
sides), but still draws it into its own 16:9 frames, which are stretched to 21:9 when shown. So the pixels the
game draws are not square: each is 1.33 screen pixels wide. Proportions are right (characters are not stretched;
the HUD is squeezed before and comes out as drawn), only the horizontal detail is a quarter lower than the label
says - at 2560x1080 the game draws 1920x1080. For full horizontal detail take one scale higher (x2 at 2560x1080
draws 2560 wide).

### Profile, achievements and trophies

Your Ghostbusting career is kept on your PC, per player (XUID). As on Xbox LIVE, it is saved **only in Ranked
Matches**: career money and rank (with the suit colours that come with it), Most Wanted ghosts, post-job
awards and the other statistics. The career is saved at the end of every successfully completed Ranked job;
an achievement is saved the moment it unlocks.

**Achievements / trophies.** The 10 multiplayer achievements of the Xbox 360 version, plus
**Who You Gonna Call?** for earning all of them. They pop up in the game as Xbox 360 achievements or as
PS3 trophies, after the launcher's **Theme** tab; Who You Gonna Call? is a mythic achievement / platinum
trophy.

#### Which achievements can be earned in Player Matches

Up to version 1.0.3 we wrote that the career achievements unlock **only in Ranked Matches**. The original
game's code shows that this is not so for all of them. At the start of every match the game reads the saved
career and adds to it in memory what happens in the match, and several achievements are checked against
that sum in any match. Only saving is limited to Ranked: what is earned in a Player Match counts towards an
achievement during that match, but it is not added to the career afterwards.

So an achievement can unlock in a Player Match while the saved career (and so the launcher's counter) stays
below the target, for example *It's a Living* after 50 ghosts in one Player Match with 0 saved. From the next
version the launcher shows an unlocked achievement with all its conditions met, and the descriptions say
where each one can be earned. Copies of 1.0.0 .. 1.0.3 get the new descriptions as soon as the new launcher
opens; unlocked achievements and saved statistics are not touched.

| Achievement | Description | Where | Why |
|---|---|---|---|
| Loans Paid Off | Earn more than $100,000 career money. | **Ranked only** | The game skips this check in Player Matches. |
| On the Payroll | Successfully complete one campaign. | Player or Ranked | Checked at the end of a campaign with no failed job; uses no saved statistic. Not tested in a Player Match yet. |
| Egon's Guinea Pig | Use one of every pickup (both power-ups and equipment). | Player or Ranked | Checked at every pickup: the 8 kinds of the saved career plus this match. Tested: unlocks in a Player Match. |
| Payday! | Be the overall top earner in each campaign setting. | **Ranked only** | Needs a campaign won as top earner in all 4 locations; one campaign gives one location and a Player Match saves none. |
| It's a Living | Trap or destroy 50 ghosts. | Player or Ranked | Checked at every ghost: the saved career plus this match. Tested: unlocks in a Player Match. |
| Wanted! | Defeat three Most Wanted Ghosts. | **Ranked only** | Most Wanted ghosts do not appear in Player Matches. |
| Employee of the Month | Be top earner in each job type. | **Ranked only** | Needs top earner in all 6 job types, kept only in the saved career. |
| No Job Too Big | Defeat all Most Wanted Ghosts. | **Ranked only** | As Wanted!, all 20 ghosts. |
| Gozer's Most Wanted | Successfully complete each job in every location. | **Ranked only** | Needs every job of every map (12 maps, 48 jobs), kept only in the saved career; the launcher's Maps and jobs table shows which are done. |
| Overachiever | Get over $2,500,000, over 30 post-job awards and 50 completed jobs. | **Ranked only** | The game skips this check in Player Matches, like Loans Paid Off. |
| Who You Gonna Call? | Become an absolute Ghostbuster: earn all the others. | Anywhere | Added by this package: unlocks once the other 10 are unlocked. |

Even for the three that can be earned in a Player Match, the progress made there is not kept: there the
target has to be reached within one match, on top of what Ranked Matches have saved.

The launcher's **Profile** tab shows:

- **Player:** your gamertag and XUID.
- **Ghostbusting career (Ranked):** rank, career money and the other statistics.
- **Achievements** (Trophies with the PS3 theme): each one with a progress bar; hold the mouse over it to see
  what is done and what is missing.
- **Most Wanted ghosts:** the 20 ghosts with the game's pictures, captured ones marked; hold the mouse over a
  ghost to see what makes it appear.
- **Post-job awards:** the 45 awards of the wrap-up screen after a job (Overachiever needs 30 of them).

The launcher reads the profile again **every time the game closes**, so after a session the progress is up to
date (*Reload* reads it at any time).

**Reset.** The Profile tab can start parts of the career over, for example to earn the achievements again:
*Most Wanted*, *Money and rank*, *All statistics*, *Achievements* (or *Trophies*) and *Everything*. Before any
reset a backup of the statistics and achievements is written to `user_data\backups`.

- To earn everything again from the start, reset **Everything**.
- Resetting only the achievements keeps the statistics: the achievements they already meet come back as
  soon as the game checks them again (at the end of the next job or campaign, the next pickup or trap; the
  Most Wanted ones at the next start).

### Where things are

- Settings: `user_data\settings.toml`; game log: `user_data\logs\gbmp.log` (launcher: *Open logs folder*).
- Career and achievements: `user\` (the **Profile** tab can reset them; a backup goes to `user_data\backups`).
- **Updates:** when a newer release is out, the launcher shows *Update available* at the top right. *Update*
  downloads it from GitHub, replaces only the program files that changed and restarts the launcher; settings,
  profile, game files and the shader cache stay (the cache is rebuilt only if the shader compiler changed).

---

# For developers

The recompiled code is generated from your own XEX and is not part of this repository. Multiplayer only:
the campaign (`default.xex`) is not used. Goal of the network work: the original Net-Z / DOEntity code
(214 CRPCs) unchanged, with XNet, XSession and LIVE statistics answered locally and over direct UDP.

> XEX files, images, POD/PODLZX archives, videos, achievement texts/icons, generated code and third-party
> sources are excluded (`.gitignore`).

## Status

| Step | What | Status |
|---|---|---|
| 1 | Analysis of the v2 XEX, choice of ReXGlue | done (outside this repo; see HANDOFF, netcode_findings) |
| 2 | Build the rexglue CLI, init + codegen: 62,315 functions | done, `reports/step2_report.md` |
| 3 | Fix jump table at 0x82914D98 via the manifest, 0 unsealed functions | done, `reports/step3_report.md` |
| 4 | Build SDK and project, run to the MP menu (setjmp/longjmp, LIVE sign-in) | done, `reports/step4_log.md` |
| 5.0 | Profile (per-instance XUID/gamertag), windowed mode, 2 instances | done, `reports/step5_net.md` |
| 5.1 | Network reconnaissance: XSession, XNet, VDP sockets | done |
| 5.2 | Direct UDP without a server: instance 1 finds and joins instance 0's lobby | done (one PC, loopback) |
| 5.3 | Match: Player Match campaign played, client leave/rejoin | done (one PC, loopback) |
| 5.3b | Ranked Match crash (unfilled XSessionArbitrationRegister result) | fixed; Ranked campaign played, Most Wanted ghosts appear |
| 5.3c | LIVE statistics (Most Wanted, career cash, ranks) stored locally per XUID | done; persists across restarts |
| 5.4 | Two PCs on a LAN (host and client from a copied build, `dist/`) | joined and played, 2026-11-25; needs a different `gbmp.xuid` on each PC (the same XUID makes the client resolve the host to itself: "match failed") and `gbmp.public_ip` when a VPN adapter (Radmin, WARP) is present |
| 5.5 | Launcher `GBReconnected_Launcher.exe`; no Host/Join: `gbmp.net_mode=auto`, match search on every network adapter (LAN, Radmin, Hamachi, ...), host answers with the address of the adapter the search came in through | done 2026-11-26, `reports/launcher.md`; two instances on one PC found each other through LAN and Radmin and played |
| 5.6 | Smooth ghosts on clients (see below) | done 2026-11-28, `reports/remote_turn.md`; 4 players over Radmin: smooth, ~11 KB/s in, ~6 KB/s out per client |
| 5.7 | Players on PCs with several networks (home LAN + Radmin) see each other in any join order | done 2026-11-28, `reports/step5_net.md` 5.4; checked with three copies on one PC |
| 5.8 | Host migration: the host leaves mid-match, a client takes over | done 2026-11-26, `reports/launcher.md` section 7: Ranked and Player matches went on after a 4-8 s pause; one Player Match run with 4 players failed and was not reproduced |

### Smooth ghosts on clients

On the host every ghost moved smoothly, but on clients ghosts jerked: they crawled behind, then jumped
forward. Two causes, both in the original game:

1. **The host sent a ghost's movement rarely.** The ghost movement property uses its own dead-reckoning rule
   (`sub_821EDC80`): send only when the client's prediction (last position + velocity × time) is off by more
   than ~0.1 unit standing, ~1 unit at speed. That gave 3-8 updates a second, unevenly, sometimes nothing for
   0.8-2.3 s. The values themselves are right: the host sends the ghost's real position and physics velocity,
   not an AI target.
2. **The client could not keep up.** The client's own steering (`sub_821F83F0`) moves a copy at most ~0.4
   units a frame, while a ghost under a capture stream moves up to 3.4. The copy fell 3-5 units behind until
   the hard correction (5 units) snapped it forward: a sawtooth.

The fix:

- **Host** (`gbmp.ghost_send_hz`, default 60): the movement of ghosts the host owns is sent every frame,
  not by the dead-reckoning rule. Clients receive 45-50 updates a second per ghost. Ghostbusters (players)
  keep the original rule.
- **Client** (`gbmp.ghost_snap_distance` 0 + `gbmp.ghost_smooth_ms` 33.34): each frame a ghost copy is placed
  at a smoothed point that runs on with the received velocity and is pulled toward the real position (33.34 ms
  time constant), instead of steering behind it and snapping. A jump of more than 20 units (spawn,
  teleport) is taken at once. Applied to ghosts and other enemy copies only: Ghostbuster copies keep the
  original code (with it they showed white smoke around the other player and the trap lost its light).
- Cost (measured 2026-12-11 with these defaults and `physics_send_hz` 30): about 6-7 KB/s out per client on
  the host (peaks 12-25 KB/s at the start of a job); the packet rate is unchanged, Net-Z puts more in each.

All three settings set to the original values (`ghost_send_hz=0`, `ghost_snap_distance=5`,
`ghost_smooth_ms=0`) give back the original behaviour.

### Client shots that did no damage

The host decides the damage. A client's shot reached it as a direction only and was fired again at the host's
ghosts, which are already elsewhere when there is ping, so shots that hit on the client's screen could miss on the
host. With `gbmp.shot_compensation` (default on) the client also tells the host which ghost the shot went at and
how exactly, and the host fires it at its own ghost the same way. It covers the Dark Matter Blast, both triggers
of the Composite Particle System and the Boson Dart (which often did not go off on the host at all). The host and the client both need this version (1.1.9 or later);
`shot_compensation=false` gives back the original behaviour. Tested with two copies on one PC at an artificial
120 ms ping. Code and measurements: `gbmp_shotaim.cpp`.

The proton beam (`gbmp.beam_compensation`, default on, since 1.2.5): the client tells the host how much its beam hurt
each enemy, and the host adds what its own copy of the beam missed. Without it small running enemies hardly noticed a
client's beam: at 90 ms the host counted 90 of 920 hits on thieves carrying a relic. Three bosses whose damage depends
on the part that is hit are left out. The host and the client both need it.

The slime tether (`gbmp.tether_wait`, default on, since 1.2.5): a tether whose second end a client put on a ghost with
open sky behind it stuck but did not pull, because the host dropped it before the message that names the ghost came. The
host now waits up to 2 s for that message; only the host needs it. Both were tested with two copies on one PC at 90 ms.

## Repository layout

- `work/gbmp/` — the ReXGlue project: `gbmp_manifest.toml` (analysis fixes: jump table, setjmp/longjmp), `CMakeLists.txt`, `src/`:
  - `main.cpp`: app and registration of the `gbmp.*` settings;
  - `gbmp_settings.*`: settings (instance, XUID, gamertag, network);
  - `gbmp_hooks.cpp`: LIVE sign-in, privileges, XUID/name/membership tier;
  - `gbmp_trace.cpp` + `gbmp_nettrace.inc`: tracing of XAM/kernel/XMsg/XNet/sockets;
  - `gbmp_transport.*`: transport layer (XNADDR, peer table, port/address translation, session directory, traffic stats);
  - `gbmp_xnet.inc`: XNet and XSession without a server (search, join, arbitration, stats messages);
  - `gbmp_stats.*`: local LIVE statistics store keyed by the title's XVC2 stats schema;
  - `gbmp_focus_input.inc`: gamepad input only for the focused window.
- `work/gbmp/launcher/` — `GBReconnected_Launcher.exe` (Dear ImGui on SDL3 + Direct3D 11): graphics (screen, renderer, image), network, profile (statistics, achievements, Most Wanted, post-job awards, resets with backup), game folder, input (keyboard keys with Reset to Defaults) and theme; starts `GBReconnected.exe` with them. Built by `launcher_build.bat`. Third-party components: `THIRD-PARTY-NOTICES.md`.
- `sdk_changes/` — patches to the ReXGlue SDK (diff + README each): 0001 WSAWaitForMultipleEvents (fWaitAll), 0002 socket address hooks, 0003 socket traffic hook, 0005 CAS present effect, 0006 frame pacing (display vblank source, frame latency limit, pacing event log), 0007 separate D3D12 / Vulkan shader storage files, 0008 CAS checkbox and sharpness slider in the settings overlay (F4), 0009 achievement toast animation (bottom centre) and unlock sound, 0010 achievement icon paths, 0011 achievement icon crash fix (texture ref), 0012 only_listed in achievements.toml, 0013 hid.user_device (pad of user 0). 0004 exists only on branch `fps-wip`.
- `tools/` — Python analysis scripts: XEX imports, function probe/disassembler, crash symbolization from the map file, xexp patching, stats schema dump (`spa_stats.py`), window snapshots.
- `reports/` — step reports, logs (except large ones), screenshots `reports/run/*.png`.
- `*.bat`, `run_gbmp.ps1` — build and run. **They hard-code `D:\DEV\GB360_MP_recompilation_ReXGlue` and the Visual Studio 18 Community path**; adjust them for another location.

## Requirements

Windows, Visual Studio 2026 (18) with Clang (tested clang 22.1.3), CMake ≥ 3.25 (tested 4.4.4), Ninja, Git, Python 3, Vulkan SDK ≥ 1.4.313 (needed at configure time even for D3D12). If the Vulkan SDK has no VMA component, use the VulkanMemoryAllocator v3.3.0 header in `deps/` (see below). All `cmake` calls run in an x64 environment (`vcvars64.bat`; the bat files do this). Windows Smart App Control blocks freshly built unsigned binaries (`rexglue.exe`, `GBReconnected.exe`); it had to be turned off on the test machine.

## How to reproduce

1. **SDK at commit ebac1cf + patches**
   ```bat
   git clone --recursive https://github.com/rexglue/rexglue-sdk.git rexglue-sdk
   cd rexglue-sdk
   git checkout ebac1cf
   git submodule update --init --recursive
   git apply ..\sdk_changes\0001-wsawaitformultipleevents-waitall\0001.diff
   git apply ..\sdk_changes\0002-socket-address-hooks\0002.diff
   git apply ..\sdk_changes\0003-socket-traffic-hook\0003.diff
   git apply ..\sdk_changes\0005-cas-present-effect\0005.diff
   git apply ..\sdk_changes\0006-frame-pacing\0006.diff
   git apply ..\sdk_changes\0007-separate-shader-storage\0007.diff
   git apply ..\sdk_changes\0008-cas-live-controls\0008.diff
   git apply ..\sdk_changes\0009-achievement-sound\0009.diff
   git apply ..\sdk_changes\0010-achievement-icon-path\0010.diff
   git apply ..\sdk_changes\0011-achievement-icon-texref\0011.diff
   git apply ..\sdk_changes\0012-achievement-only-listed\0012.diff
   cd ..
   ```
2. **VMA (if missing from the Vulkan SDK)**
   ```bat
   git clone --depth 1 --branch v3.3.0 https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git deps\VulkanMemoryAllocator
   ```
2a. **Native renderer dependencies** (branch `native-render`; needed by the gbmp build from stage 1 on):
   ```bat
   git clone --branch ng2 https://github.com/gamboozino/plume.git deps\plume
   git -C deps\plume checkout e1fdf55
   git -C deps\plume submodule update --init --depth 1
   git -C deps\plume apply ..\..\deps_changes\plume\0001-ffx-device-features\0001.diff
   git -C deps\plume apply ..\..\deps_changes\plume\0002-fsr4-device-features\0002.diff
   git -C deps\plume apply ..\..\deps_changes\plume\0003-per-present-mode\0003.diff
   git clone --branch ng2 https://github.com/gamboozino/XenosRecomp.git deps\XenosRecomp
   git -C deps\XenosRecomp checkout a940b38
   git -C deps\XenosRecomp submodule update --init --depth 1
   git -C deps\XenosRecomp apply ..\..\deps_changes\xenosrecomp\0001-binary-cache\0001.diff
   git -C deps\XenosRecomp apply ..\..\deps_changes\xenosrecomp\0002-float16-vertex-halves\0002.diff
   git -C deps\XenosRecomp apply ..\..\deps_changes\xenosrecomp\0003-relative-constant-mask\0003.diff
   git -C deps\XenosRecomp apply ..\..\deps_changes\xenosrecomp\0004-cube-operand-swizzle\0004.diff
   git -C deps\XenosRecomp apply ..\..\deps_changes\xenosrecomp\0005-parallel-zstd\0005.diff
   git clone https://github.com/KhronosGroup/Vulkan-Headers.git deps\Vulkan-Headers
   git -C deps\Vulkan-Headers checkout e3b1eec08173d6b825cd3ac88c885a63b621504a
   git clone https://github.com/iryoku/smaa.git deps\smaa
   git -C deps\smaa checkout 71c806a838bdd7d517df19192a20f0c61b3ca29d
   rem AMD FSR SDK 2.4.0 (FSR 3.1 upscaler: ffx-api headers + amd_fidelityfx_loader_vk.dll / amd_fidelityfx_upscaler_vk.dll, MIT)
   curl -L -o fsr.zip https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/archive/refs/tags/v2.4.0.zip
   tar -xf fsr.zip -C deps && ren deps\FidelityFX-SDK-2.4.0 FidelityFX-SDK && del fsr.zip
   rem NVIDIA DLSS SDK 310.9.16 (NVIDIA RTX SDKs license): only for the separate DLSS plugin gbmp_dlss.dll
   git clone --depth 1 --branch v310.9.16 https://github.com/NVIDIA/DLSS.git deps\DLSS
   tools\nr\build_xenosrecomp.bat
   ```
   The shader cache is built from your own game files (after step 4):
   `powershell -ExecutionPolicy Bypass -File tools\nr\build_shader_cache.ps1`.
3. **Build and install the SDK**: `step2_build.bat` (configure preset `win-amd64` with `-DREXGLUE_VMA_INCLUDE_DIR=...` and build the CLI), then `step4_sdk.bat` (full Release build + `cmake --install` into `rexglue-sdk\out\install\win-amd64`).
4. **Game files (your own)**:
   - `ghost_360_MP.xex` from the disc + `ghost_360_MP.xexp` from TU2 → v2 XEX. The simplest way: build the launcher
     (`launcher_build.bat`) and run `GBReconnected_Setup.exe --source <disc .iso or folder> --update <TU package or .xexp>` next
     to a gbmp build (it writes `game\` and `metadata\`; reports/launcher.md section 10). The recipe: apply the
     patch (`tools/applyxexp.py ghost_360_MP.xex ghost_360_MP.xexp out.img` gives `.img` + `.hdr`), then set the
     header's file format info (option 0x3FF) to size 8, no encryption, no compression and append the image. The
     result is an XEX2 without encryption or compression, SHA1 `316f5f542fb408c137c4fc66ef734da619bd6e71`.
   - Put it at `work\game\default.xex`, next to the disc files (`*.POD`, `*.PODLZX`, `ghost_360.fpt`, `nxeart`, `xbox_banner.tga`, folder `video\`).
5. **Codegen and project build**
   ```bat
   cd work\gbmp
   ..\..\rexglue-sdk\out\install\win-amd64\bin\rexglue.exe codegen gbmp_manifest.toml
   ..\..\rexglue-sdk\out\install\win-amd64\bin\rexglue.exe init achievements ..\game\default.xex metadata
   python -I ..\..\tools\achievements_mp_only.py metadata
   cd ..\..
   step4_gbmp.bat configure
   step4_gbmp.bat build
   ```
   (`achievements_mp_only.py` keeps the 10 multiplayer achievements, ids 131..140, so the F7 overlay counts x / 10. `rexglue init` for the project is not needed: the manifest, CMake files and `src/` are in the repo. A full compile of the 141 generated files at -O3 takes a long time.)
6. **Run**
   - One instance: `powershell -File run_gbmp.ps1 -Name run01 -Instance 0 -Extra "--kernel.headless=true"`.
   - Network play on one PC:
     ```
     run_gbmp.ps1 -Name h -Instance 0 -NoWait -Extra "--kernel.headless=true --gbmp.net_mode=host --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1"
     run_gbmp.ps1 -Name c -Instance 1 -NoWait -Extra "--kernel.headless=true --gbmp.net_mode=join --gbmp.join=127.0.0.1:3100 --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1"
     ```
     Host: Create Match (Player or Ranked). Client: Player Match → find → join. Gamepad input goes only to the focused window.

## Releasing

1. Raise the version in `work/gbmp/src/gbmp_version.h`. If players must rebuild the shader cache although the
   shader compiler is unchanged (e.g. the renderer reads the cache differently), also raise
   `GBR_SHADER_CACHE_REVISION`: the launcher's cache stamp records it, so Play rebuilds the cache.
2. Build the game (`step4_gbmp.bat build`) and the launcher (`launcher_build.bat`), commit and push.
3. `powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 [-Changes changes.md] [-Publish]`: makes the
   package zip and the release text (`dist
elease_notes_<version>.md`). It compares the shader compiler with the
   latest release and checks the revision; when either changed, the text says that the first Play rebuilds the
   shader cache. With `-Publish` it creates the GitHub release `v<version>` with the zip, and every installed
   launcher offers the update.

## Settings (`gbmp.*`)

| Setting | Default | Meaning |
|---|---|---|
| `gbmp.instance` | 0 | instance number (default XUID/gamertag, port offset 10·N) |
| `gbmp.xuid` / `gbmp.gamertag` | `0x0009000047420001+N` / `GBPlayer<N+1>` | player profile |
| `gbmp.net_mode` | `auto` | `auto` (Create Match hosts, a match search asks every adapter's broadcast address, loopback and `gbmp.join`) / `host` / `join` / `off` |
| `gbmp.join` | — | host addresses `IP[:dir_port]`, comma-separated, that a search asks directly (networks without broadcast, e.g. Tailscale) |
| `gbmp.bind_ip` / `gbmp.public_ip` | `0.0.0.0` / route to the first `gbmp.join` address, else first non-loopback IPv4 | socket address / address in the own XNADDR (peers are reached at the address their packets come from; a host tells each client its address on that client's network; a peer that does not answer at its XNADDR address is probed at its other addresses and the other players are asked where they reach it). The launcher's "Network for the game" sets `public_ip` |
| `gbmp.port` | 1000 (+10·N) | real port of the title's VDP socket (the title sees 1000) |
| `gbmp.dir_port` | 3100 (+10·N) | session directory port |
| `gbmp.ghost_send_hz` | 60 | host: movement updates a second for the ghosts it owns (0 = the original dead-reckoning rule, 3-8 a second) |
| `gbmp.ghost_snap_distance` | 0 | client: distance at which a ghost copy is put on its target (0 = every frame; 5 = original) |
| `gbmp.ghost_smooth_ms` | 33.34 | client: time constant of the smoothed ghost position (0 = off) |
| `gbmp.physics_send_hz` | 30 | host: movement updates a second for moving physics objects (thrown objects, ghosts' energy balls; 0 = the original rule, 3-4 a second) |
| `gbmp.hunter_aim_hz` | 30 | each player: aim (upper body) updates a second for the own Ghostbuster (0 = the original 15 a second, 1° steps) |
| `gbmp.focus_input` | true | gamepad input only for the focused window |
| `gbmp.late_frame_start` | false | start each frame (pad read, simulation, render) as late as its recent cost allows before the next Flip: about 14 ms less input latency, same 30 Hz simulation; less headroom for GPU-thread stalls |
| `gbmp.late_frame_margin_ms` | 6 | time kept free before the next Flip is due, on top of the slowest of the last 60 frames |
| `gbmp.frame_log` | false | per-second frame timing lines (`gbmp-frametime`) |
| `gbmp.pacing_ab` / `gbmp.pacing_ab_seconds` | — / 30 | measurement only: switch settings in turn (`a=b,c=d;e=f`) and mark them in `gpu.pacing_log` |

gbmp also sets two SDK defaults at the title layer (a config file or the command line still wins): `app.cache_root = <exe dir>\cache` (without it the SDK keeps no compiled shaders between runs and every session stutters on each new effect) and `gpu.vblank_source = display` (SDK patch 0006).

Set the environment variable `GBMP_TRACE=0` to silence the `gbmp_trace` logging. LIVE statistics are stored in `<app.user_root>\gbmp_stats2\<XUID>.txt`.

## Launcher

`GBReconnected_Launcher.exe` sits next to `GBReconnected.exe` and keeps its settings in `user_data\settings.toml`
(portable). Play starts the game with them as `--setting=value` arguments; `gbmp.toml` and the .bat
files still work without it. Players do not choose Host or Join: in the game, Create Match hosts and
a match search finds hosts on every network of the PC. Details, the meaning of the profile data
(rank table, Most Wanted bits) and the checks: `reports/launcher.md`.

The header shows the icon, the title, the version and, when GitHub has a newer release of
`gbmp::names::kGitHubRepo` (one request to api.github.com at start), "Update available: x.y.z" and an
Update button: it downloads the release's .zip, unpacks it with Windows' tar.exe, replaces only the files whose
bytes differ (a file in use is renamed to `.old` first and deleted at the next start; `user_data`, `user`, `game`,
`metadata` and `cache` are never written) and restarts the launcher (`src/update_check.cpp`;
`GBR_UPDATE_TEST=<version>|<zip>` tests it without a release). The Theme tab (Xbox 360 / PlayStation 3) sets the launcher's colours (green / blue), the game's button prompts and the achievement notifications (`gbmp.buttons`); with PlayStation 3 the Profile tab says Trophies. The frame rate is always 60 FPS (the F8 menu's frame limit 30 was removed on 2026-12-11; an old
`frame_limit = 30` in GBReconnected_graphics.toml is ignored, `--gbmp.native_hz=30` still sets it for tests). Achievement 141 "Who You Gonna Call?" (every other one; added by this package, `src/gbmp_achievements.cpp`, its icon drawn by `launcher/art/make_platinum_icon.py`) is a platinum trophy / mythic achievement. The display
options (windowed / fullscreen, monitor) are on the Graphics tab.

## Frame pacing of the Xbox 360 GPU emulation

With the emulation (`gpu.driver` d3d12 / vulkan; the native renderer runs at 60 FPS) the title runs at 30 FPS, simulation included (one simulation step per Flip, every second guest
vblank). Measured on one PC (60 Hz monitor, RTX 3070 Laptop), see `reports/smooth30.md`:

- **60 Hz monitor (tested):** keep `gpu.vsync=true` (default) and `gpu.vblank_source=display`
  (gbmp default). Every frame is then shown for exactly 2 refreshes; with the plain timer source the
  phase drifts and every few minutes frames are shown for 1 or 3 refreshes for a while (judder).
- **120 Hz / 240 Hz (not tested):** `display` uses every 2nd / 4th display vblank, so each frame
  stays 4 / 8 refreshes; expected to be as even as 60 Hz.
- **144 / 165 Hz and other rates that are not a multiple of 60 (not tested):** 30 FPS cannot be
  shown evenly (144 / 30 = 4.8 refreshes per frame); `display` falls back to the timer. Switch the
  monitor to 120 Hz (or 60 Hz) for this game, or use VRR below.
- **VRR (G-Sync / FreeSync, not tested):** with fullscreen and VRR active, each Present starts a
  refresh, so `gpu.vblank_source=timer` (steady 33.33 ms on the host clock) should give even frames
  at any maximum refresh; `display` would tie the frames to the fixed maximum rate instead.
- Sharpening as in Xenia: settings overlay (F4) -> `gpu.xenos.present_cas` (AMD FidelityFX CAS,
  D3D12) and `gpu.xenos.present_cas_sharpness` (0..1), applied at once; "Save to config" keeps them.
- **Never use `gpu.vsync=false`**: the SDK then runs the guest vblank at 1 kHz and the title's
  simulation speeds up (88-104 steps per second measured).
- `gpu.driver=d3d12` (default) is smoother than `vulkan` on this machine: with warm shader storage
  6 GPU-thread stalls per match against 18; picture identical.
- The first match after a fresh install or a new GPU driver, and the first match on each of
  `gpu.driver=d3d12` / `vulkan`, stutters while shaders are compiled and stored in `<exe dir>\cache`
  (one file per backend since patch 0007); later matches load them.
- Resolution scale 3 on the test laptop (RTX 3070 Laptop): the GPU is at 100 % already in the menu
  and the title drops to ~25 FPS (GPU frame ~41 ms); scale 2 runs at 30 FPS with ~60 % GPU load.
  `gpu.d3d12.render_target_path=rov` made the menu at scale 3 fit (59 %, 30 FPS), but its first match
  stalled on pipeline compilation and was not evaluated further; `rtv` (default) is kept.
- Remaining single hitches of 0.15-0.9 s at wave changes ("Wave Complete!") are the title loading
  content (`MP_XB2SET`, `MP_XB2SOUND`) on its own thread, not presentation.

## Credits

- [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) by Tom Clay: the recompiler and Xbox 360 runtime this
  is built on, itself derived from [Xenia](https://xenia.jp) (BSD-3-Clause)
- [ng2recomp](https://github.com/gamboozino/ng2recomp) by gamboozino and contributors: the native renderer is
  ported from its Vulkan renderer, with its forks of plume and XenosRecomp and its map of the XDK Direct3D
  functions (GPL-3.0)
- [Unleashed Recompiled](https://github.com/hedge-dev/UnleashedRecomp) by hedge-dev: the renderer ng2recomp's
  follows (GPL-3.0)
- [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) by hedge-dev: the shader translator (MIT)
- [plume](https://github.com/renderbag/plume) by renderbag: the Vulkan layer (MIT)
- [pgr4-native](https://github.com/shaunsingh/pgr4-native) by shaunsingh: the method for finding the
  Direct3D entry points and the device's register shadow (MIT)
- [libmspack](https://www.cabextract.org.uk/libmspack/) by Stuart Caie: the LZX decoder for the game's
  archives and the title update (LGPL-2.1)
- [XeGTAO](https://github.com/GameTechDev/XeGTAO) by Intel and "Practical Real-Time Strategies for Accurate
  Indirect Occlusion" by Jorge Jimenez et al.: the ambient occlusion follows them (MIT)
- [SMAA](https://github.com/iryoku/smaa) by Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro
  and Diego Gutierrez (MIT); FXAA 3.11 by Timothy Lottes and AMD FidelityFX CAS: the anti-aliasing and
  sharpening follow their descriptions
- [AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) (MIT): FSR 3.1.6 / FSR 4
  through `amd_fidelityfx_loader_vk.dll` / `amd_fidelityfx_upscaler_vk.dll`
- [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS) (NVIDIA RTX SDKs license): only in the separately downloaded
  DLSS plugin `gbmp_dlss.dll` and NVIDIA's `nvngx_dlss.dll`, not in the game's package
- [SDL3](https://github.com/libsdl-org/SDL) (zlib), [Dear ImGui](https://github.com/ocornut/imgui) by Omar
  Cornut (MIT), [toml++](https://github.com/marzer/tomlplusplus) by Mark Gillard (MIT),
  [stb_image](https://github.com/nothings/stb) by Sean Barrett (MIT / public domain),
  [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler) (NCSA) and
  [{fmt}](https://github.com/fmtlib/fmt) (MIT)
- Fonts: [Oswald](https://github.com/googlefonts/OswaldFont) by The Oswald Project Authors and
  [IBM Plex Sans](https://github.com/IBM/plex) by IBM (SIL Open Font License 1.1)
- [RPCS3](https://rpcs3.net) and the PlayStation 3 version of the game: a reference for how the game should
  look where the Xbox 360 GPU emulation differs
- [crackdown-xbox360-recompiled](https://github.com/saulob/crackdown-xbox360-recompiled) by saulob: an example
  of a launcher for a ReXGlue title (read only, nothing taken)
- Program icon: made from the icon of *Ghostbusters: The Video Game Remastered* (Saber Interactive, Mad Dog
  Games), recoloured
- The players who tested matches over LAN and Radmin VPN

Licenses and what each part is used for: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

*Ghostbusters* is a trademark of Columbia Pictures Industries, Inc. *Ghostbusters: The Video Game* was
developed by Terminal Reality and published by Atari. This project is not affiliated with or endorsed by
any of them.

## Legal

This repository contains only original code, patches and reports. Game code and assets come only from your own legally obtained copies; code generated from the XEX is not included. Note: `tools/applyxexp.py` contains the publicly known Xbox 360 retail AES key (constant `RETAIL`) needed to decrypt the XEX.
