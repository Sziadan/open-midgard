# OpenMidgard

An open source recreation of the Ragnarok Online client, focused on the classic pre-Renewal, 2008-era experience.

OpenMidgard combines classic gameplay and packet behavior with modern rendering backends and a Qt 6 / QML interface. It runs on Windows and Linux, with an experimental Apple Silicon build for macOS.

[Download a release](https://github.com/Sziadan/open-midgard/releases/latest) · [Run the client](#run-the-client) · [Build from source](#requirements) · [Server setup](#rathena-source-patches)

## Progress showcase

[![Watch the latest OpenMidgard progress showcase](https://img.youtube.com/vi/Bm-eB7HB7Hk/hqdefault.jpg)](https://www.youtube.com/watch?v=Bm-eB7HB7Hk)

[Watch the latest showcase on YouTube](https://youtu.be/Bm-eB7HB7Hk) · [Previous showcase](https://youtu.be/WLjiZiYqHPY) · [Earlier showcase](https://youtu.be/ApS1wgUmgzE)

## Current status

The client supports the classic pre-Renewal game on a compatible [packet version 23 server](#protocol-target). You can create a character, explore maps, fight monsters, use NPC shops, and manage equipment, inventory, and storage. Party, guild, mail, chat, and companion features are also available.

- **Movement and combat** — Long walks, attacks, and skill approaches use intermediate waypoints. Shift + right-click another player to follow them. Under **Options → Game**, you can configure automatic attacks and target snapping.
- **Skills and shortcuts** — Plan skill points in the job tree, see which skills are locked, and double-click a learned skill to use it at the selected level. Drag skills and items onto up to three rows of nine shortcuts.
- **Interface** — The Qt interface remembers window positions and sizes. You can switch to compact equipment view, inspect another player's shared equipment, copy chat text, and address mail from your friend list.
- **Graphics** — Adjust sprite and map filtering separately, choose classic or enhanced shadows, and switch between Legacy and Modern damage numbers. See [Graphics options](#graphics-options) for renderer-specific settings.

Storage-password prompts are outside the 2008-09-10 packet profile.

## Run the client

Start with a writable folder containing your own legally obtained Ragnarok Online game data and server configuration, such as `data/clientinfo.xml`. For a local rAthena server, check the [required source patches](#rathena-source-patches).

Choose your package from [GitHub Releases](https://github.com/Sziadan/open-midgard/releases). Keep the files from the same package together when updating.

| Platform | Package | How to start |
| --- | --- | --- |
| Windows x64 | `open-midgard-windows-qt-x64.zip` | Extract the contents into the game data folder and run `open-midgard.exe`. Keep `qt.conf` and the complete `thirdparty/` folder beside it. |
| Linux x64 | `open-midgard-linux-qt-vulkan.tar.gz` | Extract the package contents into the game data folder and run `./open-midgard`. This launcher sets the Qt library, plugin, and QML paths. For a separate data folder, see [below](#using-a-separate-game-data-folder). |
| macOS 15+ on Apple Silicon | `open-midgard-macos-arm64-experimental.dmg` | Follow the [experimental macOS instructions](#experimental-macos-client) to verify and copy the app. |

All three packages include `data_hp.grf` with the Open Midgard login background, four loading screens, the missing-item icon, and 20 extra clothing dyes for classic jobs. Keep this archive alongside `data.grf` in the game data folder. For a source build, copy it from [assets/data_hp.grf](assets/data_hp.grf).

To enable the extra dyes on rAthena, set `max_cloth_color: 27` in `conf/import/battle_conf.txt` and reload the battle configuration or restart the map server. Select IDs 8–27 at the Stylist. Everyone needs the updated archive to see the same colors. IDs 0–7 remain under the control of the original game data.

| ID | Color | ID | Color | ID | Color | ID | Color |
|---|---|---|---|---|---|---|---|
| 8 | Crimson | 13 | Lime | 18 | Sky | 23 | Orchid |
| 9 | Burgundy | 14 | Forest | 19 | Sapphire | 24 | Sakura |
| 10 | Coral | 15 | Emerald | 20 | Midnight | 25 | Ivory |
| 11 | Copper | 16 | Mint | 21 | Violet | 26 | Silver |
| 12 | Amber | 17 | Teal | 22 | Lavender | 27 | Obsidian |

### Using a separate game data folder

On Linux and macOS, set `OPEN_MIDGARD_DATA_DIR` to the folder containing the game data and server configuration. These examples assume you are in the extracted Linux package or the folder containing the Mac app.

```bash
# Linux release
OPEN_MIDGARD_DATA_DIR=/path/to/runtime ./open-midgard

# macOS release
OPEN_MIDGARD_DATA_DIR=/path/to/runtime "./Open Midgard.app/Contents/MacOS/open-midgard"
```

On Windows, the client resolves assets from the executable's directory even when `OPEN_MIDGARD_DATA_DIR` is set. Windows loads DLLs from `thirdparty/` using `thirdparty.manifest`. Qt plugins and QML modules live in `thirdparty/qt/`.

Settings are stored in `open-midgard.ini` beside the executable (or in
`OPEN_MIDGARD_DATA_DIR`, when set). The client uses a persistent
`open-midgard.ini.lock` file to coordinate overlapping processes; do not
delete it while any client is running. Failed reads or replacements are
logged as errors instead of overwriting the existing settings.

### Graphics options

Open **Options → Graphics** from login or in game. The available controls depend on the selected renderer. Existing configurations retain their original look. **Reset page** restores the client defaults for the selected quality, effects, or color page.

- **Display** controls resolution, renderer, window mode, VSync and frame limit. Ground prompt skin is available in game.
- **Quality** controls render scale, anti-aliasing, sprite filtering and upscaling. Map scale and algorithm each default to **Match sprites**. An explicit map setting overrides that choice for terrain and scenery. Vulkan can generate mipmaps for these surfaces to reduce shimmer in motion. Map sharpness and anisotropic filtering affect the mipmapped result. Mipmaps increase texture memory and map loading work. Sharpening is a separate Vulkan scene filter.
- **Effects** controls actor shadows, fog and the opacity of scenery covering the local character. **Damage numbers** switches between Legacy and Modern styles for damage and misses. **Enhanced** shadows follow the terrain and respond to map lighting. Vulkan also offers subtle bloom, Hallucination waves and ambient occlusion (SSAO). **Classic** keeps the original SSAO sampling. High and Ultra use additional depth samples and smoothing. The strength control applies when SSAO is enabled.
- **Colors** adjusts Vulkan scene gamma, contrast and vibrancy. These adjustments, bloom and sharpening leave the Qt interface untouched.

Changes save automatically. Use **Restart** when prompted for changes to textures, shadow style, renderer or other startup settings. The live controls include sharpening, bloom, colors, fog strength, object opacity and SSAO quality and strength.

## Protocol target

The client sends map-server packets using **`packet_ver 23` (`2008-09-10aSakexe`)** by default. The server must also send packets in a format the client can parse.

See [Packet Version Alignment](PACKET_VERSION_ALIGNMENT.md) for the profile, scope, and runtime overrides.

### rAthena source patches

The server edits for that client are in `tools/rathena/patches`, taken from rAthena commit `b8a07a165e` (2026-03-09). [rAthena_OpenMidgard_patch.md](rAthena_OpenMidgard_patch.md) describes each edit.

From an rAthena source root, in a shell that expands the glob:

```bash
git apply --check --whitespace=nowarn /path/to/open-midgard/tools/rathena/patches/*.patch
git apply --whitespace=nowarn /path/to/open-midgard/tools/rathena/patches/*.patch
```

A newer rAthena still applies when the surrounding lines are unchanged. From this repository, the helper below does the same check, skips a patch that is already present, and writes nothing if one patch does not match:

```text
python tools/rathena/apply_openmidgard_patches.py PATH_TO_RATHENA
```

The auction inventory patch in that document is applied separately.

### Optional Blacksmith and Stylist windows

Servers with standard scripts keep their usual NPC dialogs. Servers running Open Midgard can enable either window independently. The commands below check and install both NPC patches without changing the core patches.

```text
python tools/rathena/apply_openmidgard_patches.py PATH_TO_RATHENA --only blacksmith stylist --check
python tools/rathena/apply_openmidgard_patches.py PATH_TO_RATHENA --only blacksmith stylist
```

Omit either name to install just one window. See [NPC setup and rollback](rAthena_OpenMidgard_patch.md#optional-npc-windows) for prerequisites, clothing dye settings and reload commands.

## Requirements

- CMake 3.21 or newer for the checked-in presets (manual configurations require at least 3.20).
- A C++17 compiler and Git.
- A compiler-compatible Qt 6 desktop kit with Core, Gui, Qml, and Quick for the Qt interface.
- Vulkan development files for Linux, and Vulkan with MoltenVK for macOS. On Windows, set `VULKAN_SDK` to enable compilation of the Vulkan backend.
- Ragnarok Online client data and a compatible server for in-game testing. Supply your own legally obtained game assets; building the source does not supply a runtime data installation.

## Build on Windows

### MinGW + Qt 6

The checked-in development preset uses these installation paths:

- Qt: `C:/Qt/6.11.0/mingw_64`
- MinGW: `C:/Qt/Tools/mingw1310_64`

From the repository root:

```powershell
cmake --preset mingw-qt-x64 -DRO_ENABLE_DEV_DEPLOY=OFF
cmake --build --preset build-mingw-qt-x64 --parallel 6
```

The executable is written to `build-mingw-preset/open-midgard.exe`. Matching Qt libraries, plugins, QML modules, and notices are deployed into the build output automatically.

For a debug build:

```powershell
cmake --preset mingw-qt-x64-debug -DRO_ENABLE_DEV_DEPLOY=OFF
cmake --build --preset build-mingw-qt-x64-debug --parallel 6
```

The debug output is in `build-mingw-preset-debug/`.

If your Qt or compiler installation differs, use a local `CMakeUserPresets.json` or a manual configuration with your own paths. The development presets set the compiler, make program, and `PATH` as well as `RO_QT_ROOT`; changing only the Qt root does not change the compiler installation. The `mingw-qt-x64-ci` preset is also available for environments that already select their toolchain.

**Local deployment**

The MinGW development presets enable `RO_ENABLE_DEV_DEPLOY` by default, which copies the executable and Qt runtime to the developer-specific `D:/Spel/OldRO` directory. The commands above turn this off. To change the destination, pass `-DRO_DEV_DEPLOY_DIR=<absolute-path>` when configuring.

### Visual Studio 2022

The repository also provides Win32 and x64 MSVC presets:

```powershell
cmake --preset vs2022-x64 -DRO_ENABLE_DEV_DEPLOY=OFF
cmake --build --preset build-release-x64 --config Release --parallel
```

For Win32, use `vs2022-win32` and `build-release`. The corresponding output directories are `build64/Release/` and `build/Release/`.

The Visual Studio presets do not enable the Qt interface by default. To include it, configure with `-DRO_ENABLE_QT6_UI=ON -DRO_QT_UI_DEFAULT_ENABLED=ON` and set `RO_QT_ROOT` to a matching MSVC Qt kit. Native Direct3D 11 and Direct3D 12 backends are available only in Windows MSVC builds.

## Build on Linux

Install CMake, Ninja, a C++17 compiler, Qt 6 development packages including QML/Quick, and Vulkan development packages. Ensure the Qt QML runtime modules are installed too; some distributions package `QtQml.WorkerScript` separately.

```bash
cmake --preset linux-qt-vulkan
cmake --build --preset build-linux-qt-vulkan --parallel
```

From the repository root, launch the source build with `OPEN_MIDGARD_DATA_DIR=/path/to/runtime ./build-linux-qt-vulkan/open-midgard`. Set `CMAKE_PREFIX_PATH` during configuration if Qt is installed outside the toolchain's search paths.

To deploy to `$HOME/Games/OldRO` after linking, use the separate GNU Make preset. It replaces `open-midgard` and copies `LICENSE-lz4.txt` into that folder. The client uses the system Qt libraries.

```bash
cmake --preset linux-qt-vulkan-oldro
cmake --build --preset build-linux-qt-vulkan-oldro --parallel 4
```

To select another folder, add `-DRO_DEV_DEPLOY_DIR=/absolute/path/to/OldRO` to the configure command. The standard Linux preset keeps deployment disabled.

## Experimental macOS client

The Apple Silicon build targets macOS 15 or later. It is ad hoc signed for local testing and has no Apple Developer ID or notarization. Gatekeeper may block it. Intel Macs are outside this build's scope.

Download `open-midgard-macos-arm64-experimental.dmg` and its matching `.dmg.sha256` file from the same release. Verify them together in the download directory.

```bash
shasum -a 256 -c open-midgard-macos-arm64-experimental.dmg.sha256
```

Mount the image and copy both `Open Midgard.app` and `data_hp.grf` into a writable folder containing your game data and server configuration. Launch the copy there. Keep game files outside the app bundle. The disk image includes Qt and MoltenVK.

### Building on Apple Silicon

Use Xcode Command Line Tools, CMake 3.24 or newer, and a Qt macOS kit with Qt Quick and Vulkan support. CI uses Homebrew's Vulkan-enabled Qt build.

```bash
brew install ninja vulkan-headers vulkan-loader molten-vk qtbase qtdeclarative qtsvg qttools
export QT_ROOT="$(brew --prefix)"
cmake --preset macos-arm64-qt-vulkan -DCMAKE_PREFIX_PATH="$QT_ROOT"
cmake --build --preset build-macos-arm64-qt-vulkan --parallel 3
bash .github/scripts/package-macos.sh
```

The packaging script checks the app's architecture and linked libraries, launches a Qt and Vulkan smoke test, then writes the DMG and checksum to `build-macos-arm64-qt-vulkan/release/`. Test gameplay on a physical Mac before relying on this experimental build.

The **Experimental macOS client** workflow runs independently of the Windows and Linux release workflow. Manual runs produce test artifacts. Only a published release triggers the separate upload job.

## Diagnostics

### Debug logging

On Windows, each client process writes to `log/debug_midgard_<pid>.log` in the game data folder.

By default, the client logs errors and warnings, but not routine diagnostics.
Set any of these values to `1` under `[Debug]` in `open-midgard.ini` and restart:

- `LogInfo`: all informational diagnostics, including the categories below.
- `ActorTrace`: actor movement and billboard diagnostics, including the costly
  local-player palette comparison.
- `EffectTrace`: world-effect spawns and sound playback.
- `GameplayTrace`: gameplay and network traces.
- `RenderPerf`: view, overlay, game-mode and Qt rendering performance samples.
- `ReplayTrace`: skill replay traces, if the client was built with
  `RO_BUILD_SKILL_REPLAY_TESTS=ON`.

All default to `0`. These diagnostics can generate substantial file I/O;
`LogInfo` and gameplay tracing can also record chat text. Enable only what is
needed. `AssetLoadPerf` and `WorldTickPerf` are independently controlled by
their settings below.

### Profiling Vulkan frames

With `RenderPerf=1`, search the debug log for `[ViewPerfHiRes] GpuPass`.
On GPUs with timestamp support, the client reports average milliseconds per
frame every 120 presentations. `scene` covers the initial scene and uploads,
`screen` includes SSAO and color effects, and `smaaEdge` and `smaaWeights`
measure the two intermediate SMAA passes. `resolve` includes the final
SMAA blend, FXAA, or the scaled copy. `overlay` covers the remaining work
after the resolve. Skipped passes contribute zero. Frames drawn directly
to the swapchain are counted entirely under `scene`.

### Investigating asset-loading hitches

Set `AssetLoadPerf=1` under `[Debug]` in `open-midgard.ini` and restart the
client to log resource loads, non-player billboard composition, and effect-sprite
baking taking at least 2 ms to the process debug log. Set it to `0` to disable
logging. The legacy `RO_ASSET_LOAD_PERF=1` environment variable also enables it.
Resource entries include the read time; billboard and effect timings include
any nested resource loads. Vulkan upload and fence statistics require a build
configured with `RO_LOG_VULKAN_STATS=ON`. Logging itself performs file I/O and
can affect frame times.

### Experimental world timing

Set `ExperimentalWorldTick16=1` under `[Debug]` in `open-midgard.ini` and
restart the client to try a 16 ms world step. The default is `0` (24 ms).
This changes step-driven effects and other world behavior and may affect
performance or synchronization. Set it back to `0` and restart to revert.

For comparison, set `WorldTickPerf=1` under `[Debug]` to log
`[WorldTickPerf]` samples every 120 gameplay updates, including the selected
step, logic steps, actor passes, catch-up clamps, and average actor update
time. Set it to `0` to disable the samples. Compare similar scenes with each
clock; logging itself can affect timings.

## Development and bug reports

To regenerate the Vulkan screen shader after editing `src/render3d/shaders/vulkan_post_ssao.frag`, run `python tools/generate_vulkan_screen_shader.py` with the Vulkan SDK tools on your PATH.

### Reference documents

- [Packet version alignment](PACKET_VERSION_ALIGNMENT.md)
- [rAthena source patches](rAthena_OpenMidgard_patch.md)
- [Standalone Qt UI preview tool](tools/qtui_preview/README.md)

### Testing and reporting issues

Run the CTest cases that exercise your change while developing, for example `ctest --test-dir build-mingw-preset -R '^packet_server_sound_01d3_checks$' --output-on-failure`. Run the full suite for final verification. CTest and the client render previews mute sound effects by default. For a manually launched test client, set `OPEN_MIDGARD_MUTE_SOUND_EFFECTS=1` in its environment. Background music and saved audio settings are unaffected.

When reporting a bug, include the build/platform, renderer backend, steps to reproduce, and expected versus actual behavior. For gameplay issues, include the character's job, relevant skill/equipment, and server packet configuration when known. Windows builds write `log/debug_midgard_<pid>.log`; if a crash produces files in `crash-dumps/`, include those alongside the matching log. Review logs and dumps for private information before sharing them.

## Repository layout

- `assets/` — the Open Midgard artwork archive shipped with the client.
- `src/` — client source, including gameplay, networking, rendering, and Qt UI.
- `cmake/` — build configuration and deployment helpers.
- `tools/` — regression checks, audits, replay tooling, and UI previews.
- `third_party/` — third-party notices and bundled support files.

## License

See [LICENSE](LICENSE) for the GNU General Public License v3 text. Third-party components have their own notices; Qt build outputs include the notice bundle under `licenses/qt/`.
