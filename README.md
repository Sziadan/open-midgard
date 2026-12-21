# OpenMidgard

An open source recreation of the Ragnarok Online client, focused on the classic pre-Renewal, 2008-era experience.

OpenMidgard combines classic gameplay and packet behavior with modern rendering backends and a Qt 6 / QML interface. The goal is to preserve how the game plays while improving how the client looks, builds, and runs on modern systems.

## Progress showcase

[![Watch the latest OpenMidgard progress showcase](https://img.youtube.com/vi/WLjiZiYqHPY/hqdefault.jpg)](https://www.youtube.com/watch?v=WLjiZiYqHPY)

[Watch the latest showcase on YouTube](https://www.youtube.com/watch?v=WLjiZiYqHPY) · [Previous showcase](https://www.youtube.com/watch?v=ApS1wgUmgzE)

## Current status

The client is playable for the classic 2008-era game. You can log in, create or select a character, enter the world, move, fight, talk to NPCs, use shops, and manage inventory, equipment, and storage. Party, guild, mail, chat, and companion play work on the `packet_ver 23` server profile. A matching rAthena server needs the [source patches](#rathena-source-patches) described below.

- **Skills:** job skill trees, point assignment, shortcut bars, and casting are implemented. Skill effects, projectiles, damage and healing numbers, status effects, and companion animations are in place for this client.
- **Interface:** a shared Qt window theme covers Basic Info, Status, equipment, inventory, the skill tree, and the other gameplay windows. Equipment shows full item names and can use compact mode. Shortcut bars have up to three rows of nine slots, with configurable keybindings and item or skill drag and drop.
- **Rendering:** Vulkan on the Qt client, and Direct3D on Windows MSVC builds. Windows with MinGW and Qt is the day-to-day build. Linux builds and runs. The Apple Silicon macOS client is experimental and uses MoltenVK.

Storage-password prompts are not part of the 2008-09-10 packet profile.

Settings are stored in `open-midgard.ini` beside the executable (or in
`OPEN_MIDGARD_DATA_DIR`, when set). The client uses a persistent
`open-midgard.ini.lock` file to coordinate overlapping processes; do not
delete it while any client is running. Failed reads or replacements are
logged as errors instead of overwriting the existing settings.

### Debug logging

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

## Protocol target

The default client-originating map-server packet target is **`packet_ver 23` (`2008-09-10aSakexe`)**. Receive-side parsing also needs to match the packets actually sent by the server; this does not imply compatibility with every server configuration.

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

**Local deployment:** the MinGW development presets enable `RO_ENABLE_DEV_DEPLOY` by default, which copies the executable and Qt runtime to the developer-specific `D:/Spel/OldRO` directory. The commands above turn this off. To change the destination, pass `-DRO_DEV_DEPLOY_DIR=<absolute-path>` when configuring.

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

The executable is written to `build-linux-qt-vulkan/open-midgard`. Set `CMAKE_PREFIX_PATH` during configuration if Qt is installed outside the toolchain's search paths.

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

## Run the client

Provide a compatible runtime data directory containing the required GRF files or extracted `data/` files, together with the server connection configuration such as `data/clientinfo.xml`.

All three release packages include `data_hp.grf` with the Open Midgard login background, four loading screens, and the missing-item icon (`data\texture\openmidgard\missing_item.png`). Keep it alongside `data.grf` in your runtime data directory, including when you set `OPEN_MIDGARD_DATA_DIR` on Linux or macOS. For a source build, copy it from [assets/data_hp.grf](assets/data_hp.grf).

On Windows, the client resolves relative asset paths from the executable's directory. Place the built executable and its deployed runtime dependencies in your client data installation, keeping `qt.conf` and the deployed Qt directories together.

On Linux and macOS, you can select the runtime data root explicitly. Use the command for your platform.

```bash
# Linux
OPEN_MIDGARD_DATA_DIR=/path/to/runtime ./build-linux-qt-vulkan/open-midgard
# macOS
OPEN_MIDGARD_DATA_DIR=/path/to/runtime "./Open Midgard.app/Contents/MacOS/open-midgard"
```

For macOS, substitute `./build-macos/open-midgard`. `OPEN_MIDGARD_DATA_DIR` also selects the settings directory; it does not redirect Windows asset loading away from the executable directory.

### Graphics options

Open **Options → Graphics** from login or in game. The available controls depend on the selected renderer. Existing configurations retain their original look. **Reset page** restores the client defaults for the selected quality, effects, or color page.

- **Display** controls resolution, renderer, window mode, VSync and frame limit. Ground prompt skin is available in game.
- **Quality** controls render scale, anti-aliasing, sprite filtering and upscaling. Map scale and algorithm each default to **Match sprites**. An explicit map setting overrides that choice for terrain and scenery. Vulkan can generate mipmaps for these surfaces to reduce shimmer in motion. Map sharpness and anisotropic filtering affect the mipmapped result. Mipmaps increase texture memory and map loading work. Sharpening is a separate Vulkan scene filter.
- **Effects** controls actor shadows, fog and the opacity of scenery covering the local character. **Enhanced** shadows follow the terrain and respond to map lighting. Vulkan also offers subtle bloom, Hallucination waves and ambient occlusion (SSAO). **Classic** keeps the original SSAO sampling. High and Ultra use additional depth samples and smoothing. The strength control applies when SSAO is enabled.
- **Colors** adjusts Vulkan scene gamma, contrast and vibrancy. These adjustments, bloom and sharpening leave the Qt interface untouched.

Changes save automatically. Use **Restart** when prompted for changes to textures, shadow style, renderer or other startup settings. The live controls include sharpening, bloom, colors, fog strength, object opacity and SSAO quality and strength.

To regenerate the Vulkan screen shader after editing \`src/render3d/shaders/vulkan_post_ssao.frag\`, run \`python tools/generate_vulkan_screen_shader.py\` with the Vulkan SDK tools on PATH.

## Development and bug reports

Published notes:

- [Packet version alignment](PACKET_VERSION_ALIGNMENT.md)
- [rAthena source patches](rAthena_OpenMidgard_patch.md)
- [Standalone Qt UI preview tool](tools/qtui_preview/README.md)

Run the CTest cases that exercise your change while developing, for example `ctest --test-dir build-mingw-preset -R '^packet_server_sound_01d3_checks$' --output-on-failure`. Run the full suite for final verification. CTest and the client render previews mute sound effects by default. For a manually launched test client, set `OPEN_MIDGARD_MUTE_SOUND_EFFECTS=1` in its environment. Background music and saved audio settings are unaffected.

When reporting a bug, include the build/platform, renderer backend, steps to reproduce, and expected versus actual behavior. For gameplay issues, include the character's job, relevant skill/equipment, and server packet configuration when known. Windows builds write `debug_hp_<pid>.log`; if a crash produces files in `crash-dumps/`, include those alongside the matching log. Review logs and dumps for private information before sharing them.

## Repository layout

- `src/` — client source, including gameplay, networking, rendering, and Qt UI.
- `cmake/` — build configuration and deployment helpers.
- `tools/` — regression checks, audits, replay tooling, and UI previews.
- `third_party/` — third-party notices and bundled support files.

## License

See [LICENSE](LICENSE) for the GNU General Public License v3 text. Third-party components have their own notices; Qt build outputs include the notice bundle under `licenses/qt/`.
