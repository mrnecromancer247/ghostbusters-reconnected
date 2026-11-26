# Changes to third-party dependencies other than the SDK

Each patch has its own folder with `NNNN.diff`, applied from the dependency's root
(`git -C deps\<name> apply ..\..\deps_changes\<name>\NNNN-...\NNNN.diff`). Pins are in README.md, step 2a.

| Dependency | Patch | Summary |
|---|---|---|
| XenosRecomp (gamboozino `ng2` @ a940b38) | 0001-binary-cache | an output path ending in `.bin` writes a binary shader cache ("GBSC" v1: entries + zstd SPIR-V) instead of C++, so the cache is built on the player's machine and loaded at run time (`work/gbmp/src/nr/nr_window.cpp`) |
