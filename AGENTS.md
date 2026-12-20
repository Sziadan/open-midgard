# Building Open Midgard

On this Linux PC, use the following commands from the repository root for normal client builds.

```bash
cmake --preset linux-qt-vulkan-oldro
cmake --build --preset build-linux-qt-vulkan-oldro --parallel 4
```

After linking, the preset replaces `$HOME/Games/OldRO/open-midgard` and copies `LICENSE-lz4.txt` alongside it. On this PC the destination is `/home/sziadan/Games/OldRO/`. Use the non-deploying preset if the user requests a build without installation.
