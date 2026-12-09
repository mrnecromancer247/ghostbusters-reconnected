Ghostbusters Reconnected 1.0.0 - multiplayer for Ghostbusters: The Video Game (2009, Xbox 360) on PC,
static recompilation (ReXGlue) of the console multiplayer; not an emulator. A fan project, not affiliated with the rights holders.

What you need: your own copy of the game for Xbox 360 and its Title Update 2
  - the disc as an image (.iso) or as a folder of its files (with ghost_360_MP.xex);
  - the title update package (a file like TU_14KE1VK_0000004000000.00000000000G1)
    or ghost_360_MP.xexp taken from it.
Windows 10/11 x64, a GPU with Vulkan (or Direct3D 12 for the emulation), up-to-date GPU driver,
about 5 GB of free disk space.
If Windows says a DLL is missing (MSVCP140.dll, VCRUNTIME140.dll): run vc_redist.x64.exe from this
folder (Microsoft Visual C++ Redistributable 2015-2022, x64) once.
Windows warnings: the programs are not signed, so SmartScreen may say "Windows protected your PC":
press More info, then Run anyway. Windows 11's Smart App Control blocks unsigned programs and has to
be turned off (Windows Security -> App & browser control) to run the game.

1. Start GBReconnected_Setup.exe. Choose the disc and the title update (found by themselves when they lie
   in this folder), press Install. The game files are copied into game\ (a few minutes); nothing is
   downloaded.
2. The launcher starts: choose your gamertag (your XUID - player ID - is made for this PC), then let
   it build the shader cache (several minutes, once).
3. Play. Later starts: GBReconnected_Launcher.exe.

DLC: the game supports Ghoul/Mayor Heads (the Mayor and the Ghoul as multiplayer characters), the Gold
Pack (Golden Proton Pack) and the Ghostbusters Jumpsuit (Ghostbusters II shoulder patch). Launcher ->
Game tab -> Add DLC... and pick your Xbox 360 packages (the file, a folder with it or a .zip); they are
copied to dlc\ and used from the next start. Peck and the Zombie are on the disc and need no package.
Each has an on/off box in the launcher's DLC list, remembered between starts (Peck/Zombie is off by
default); a box only changes what you can pick, everyone sees the characters the others play. Other players see the Gold Pack and the patch even without the DLC.
The Mayor, the Ghoul, Peck and the Zombie have no end-of-match gestures (missing from their original
skeletons; they could not be copied over from the multiplayer assets). The black spots around the
Ghostbusters II patch logo (an original game bug) are fixed in the native renderer.

Playing together:
1. Before the match, everyone who plays together must be in one network: the same LAN / Wi-Fi, or over
   the internet the same VPN network (Radmin VPN - free, nothing else to set up; Hamachi; ZeroTier).
   Tailscale has no broadcast: add the host's Tailscale address on the launcher's Network tab.
2. Let the game through the Windows firewall (UDP ports 1000 and 3100): at the first start Windows asks
   to allow the game through the firewall: tick Private and Public, press Allow; or launcher -> Network tab ->
   Check firewall -> Allow the game through the firewall. Then Check again: the Domain, Private and
   Public lines should be green ("UDP to the game allowed"); Private and Public are enough unless the
   PC is in a company domain. A red "incoming UDP blocked" line: players cannot reach you over that
   kind of network.
3. In the game, the host chooses Create Match; the others search for a match (every network of the PC
   is asked at once). Let a player with a steady 60 FPS host: the host moves the ghosts for everyone.

Keys: F11 or Alt+Enter - fullscreen; F8 - graphics menu; F4 - settings overlay.
Keyboard and mouse use the PC version's layout (launcher Input tab to change keys); a gamepad works too.
Settings: user_data\settings.toml; game log: user_data\logs\gbmp.log.
Third-party components: THIRD-PARTY-NOTICES.md. License: LICENSE (GPL-3.0-or-later).
Problems: https://github.com/mrnecromancer247/ghostbusters-reconnected/issues (attach user_data\logs\gbmp.log).
