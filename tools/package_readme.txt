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

1. Start GBReconnected_Setup.exe. Choose the disc and the title update (found by themselves when they lie
   in this folder), press Install. The game files are copied into game\ (a few minutes); nothing is
   downloaded.
2. The launcher starts: choose your gamertag (your XUID - player ID - is made for this PC), then let
   it build the shader cache (several minutes, once).
3. Play. Later starts: GBReconnected_Launcher.exe.

Playing together: in the game, Create Match to host; search for a match to join.
Let a player with a steady 60 FPS host: the host moves the ghosts for everyone.
Over the internet: all players join one VPN network, e.g. Radmin VPN (free, nothing to set up).
The search asks every network of the PC (LAN, Wi-Fi, Radmin VPN, Hamachi, ...). Tailscale has no broadcast: add the
host's address on the launcher's Network tab. UDP ports 1000 and 3100 must be allowed in the
firewall (Network tab -> Check firewall).

Keys: F11 or Alt+Enter - fullscreen; F8 - graphics menu; F4 - settings overlay.
Keyboard and mouse use the PC version's layout (launcher Input tab to change keys); a gamepad works too.
Settings: user_data\settings.toml; game log: user_data\logs\gbmp.log.
Third-party components: THIRD-PARTY-NOTICES.md. License: LICENSE (GPL-3.0-or-later).
