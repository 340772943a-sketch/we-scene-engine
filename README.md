# WE Scene Engine

Open-source C++20 / OpenGL 3.3 renderer for **Wallpaper Engine Scene** wallpapers (`scene.pkg` / `scene.json`) and **KDE Plasma 6 (Wayland)** desktop wallpaper plugin (`com.we.sceneengine`).

一个基于 C++20 / OpenGL 3.3 的 **Wallpaper Engine Scene 场景壁纸**渲染引擎及 **KDE Plasma 6 Wayland** 桌面壁纸插件，支持实时着色器、2D/3D `.mdl` 模型、骨骼动画、粒子系统、SceneScript 与 `project.json` 动态配置。

> Licensed under the **GNU General Public License v3.0 (GPLv3)** — see [LICENSE](LICENSE).
> This repository contains **zero** copyrighted Steam Workshop / Wallpaper Engine assets; users provide their own locally installed wallpapers.

---

## Showcase / 渲染实例

*Screenshots below are rendered live by `we-scene-engine` from community Steam Workshop scenes. All artwork and scene design copyright belongs to their respective original creators.*  
*以下截图均由 `we-scene-engine` 实时渲染自社区创意工坊壁纸，美术与创意版权归原作者所有。*

1. **3D Perspective + 3D `.mdl` Meshes + SceneScript (`3509243656` 三体实时演算)** — [HD Still (1280×720)](docs/screenshots/three_body_3d.jpg)  
   Real-time 3-body physics across 185 SceneScripts, 8K Milky Way skybox dome, 3D stars/planet/compass ring, particle halo, and live HUD:  
   ![Three-Body 3D Render](docs/screenshots/three_body_3d.gif)

2. **2D Puppet `.mdl` Skeletal Skinning + Post-Processing (`3409595232` 长安雪)** — [HD Still (1280×720)](docs/screenshots/miku_changan_snow.jpg)  
   38-bone GPU-skinned 2D puppet animation, depth parallax, water waves, foliage sway, snow particles, and real-time clock:  
   ![Miku Changan Snow Render](docs/screenshots/miku_changan_snow.gif)

3. **Particle `ropetrail` Star Trails + 3D Orbital Rings + Water Ripples (`3354366708` 星河沉梦)** — [HD Still (1280×720)](docs/screenshots/starry_river_trails.jpg)  
   Curved ribbon particles, 3D `.mdl` rings around the moon, audio spectrum bars, water ripple refraction, and date/weekday clock:  
   ![Starry River Trails Render](docs/screenshots/starry_river_trails.gif)

---

## Features / 核心特性

- **Scene Rendering & Transpiler (着色器与场景渲染)**:
  - Wallpaper Engine GLSL 1.2/300es -> OpenGL 3.3 Core transpiler with built-in blending (`common_blending.h`), blur (`common_blur.h`), and perspective helpers.
  - Supports multi-pass effects, `composelayer`, `fullscreenlayer`, `solidlayer`, object-level `colorBlendMode`, and separable Bloom.
- **2D Puppet & 3D Perspective Models (2D 骨骼动画与 3D 模型)**:
  - Parses `.mdl` (`MDLV0016` / `MDLV0023`, 16-bit & 32-bit indices, up to 128 bones) for both 2D GPU-skinned puppet meshes (`loop` / `mirror` / `single` animation layers) and 3D perspective meshes with depth testing.
  - Supports 3D perspective cameras (`"camera"` nodes and `fov` / `nearz` / `farz`), 3D Euler transforms, and orthographic 2D scenes.
- **SceneScript Runtime (脚本运行时)**:
  - Embedded Qt6 `QJSEngine` runtime supporting `Vec2`, `Vec3`, `WEMath`, `shared`, `scriptProperties`, `engine.userProperties`, audio buffers, cursor events (`cursorDown` / `cursorUp` / `cursorMove`), and parent-child transform propagation.
- **Mouse Interaction & Parallax (鼠标互动与视差)**:
  - Real-time cursor tracking & left-click/drag support in both window/desktop mode and headless `--offscreen --mouse-port` mode (driving `g_PointerPosition`, `g_ParallaxPosition`, `cameraParallax`, `depthparallax`, and interactive SceneScripts).
  - Passive Qt Quick `HoverHandler` / `PointHandler` capture in the KDE Plasma 6 plugin — preserves native desktop icons and right-click context menu.
- **Media, Text & Particles (媒体、时钟与粒子)**:
  - Static images, FFmpeg hardware-agnostic video textures (capped at ≤1080p for GPU efficiency), and direct LZ4 RGBA8888 `.tex` spritesheet decoding.
  - Text & real-time clock/date/weekday layers.
  - GPU-instanced particle systems (including `vortex`, `controlpointattract`, and `ropetrail` ribbons).
- **Audio Reactivity (音频响应)**:
  - Real-time PulseAudio/PipeWire `@DEFAULT_MONITOR@` FFT spectrum capture (16 / 32 / 64 bands) driving both shader uniforms and SceneScript / particle overrides.
- **KDE Plasma 6 Wayland Plugin (`kde-plugin/`)**:
  - Preserves native desktop icons and right-click context menu via atomic shared-memory (`/dev/shm`) offscreen rendering into Qt Quick `WallpaperItem`.
  - Automatically parses each wallpaper's `project.json` into interactive controls (sliders, checkboxes, combos, color pickers, plus raw JSON editing with per-wallpaper save & reset-to-default).

---

## Dependencies & License Compatibility / 依赖与许可证说明

All build and runtime dependencies are compatible with **GPLv3**:

| Component | License | Usage |
|---|---|---|
| Qt6 (`Core`, `Gui`, `Widgets`, `OpenGL`, `OpenGLWidgets`, `Qml`) | LGPLv3 / GPLv3 | Window/GL context, QImage text, SceneScript (`QJSEngine`), Plasma plugin |
| LayerShellQt (`LayerShellQt::Interface`) | LGPLv3 / BSD | Standalone `--desktop` Wayland background layer |
| nlohmann_json | MIT | Parsing `scene.json`, `project.json`, materials, particles |
| FFmpeg (`libavformat`, `libavcodec`, `libavutil`, `libswscale`) | LGPLv2.1+ / GPLv2+ | Video wallpaper decoding |
| PulseAudio (`libpulse`, `libpulse-simple`) | LGPLv2.1+ | Desktop audio loopback FFT |
| liblz4 | BSD-2-Clause | Direct RGBA8888 `.tex` spritesheet decompression |
| [RePKG](https://github.com/notscuffed/repkg) *(optional runtime tool)* | MIT | Invoked externally as a subprocess to unpack `.pkg` / `.tex` assets |

---

## Build & Install / 编译与安装

### Prebuilt Packages (Releases) / 预编译安装包

Download prebuilt packages from [GitHub Releases](https://github.com/340772943a-sketch/we-scene-engine/releases):
从 [GitHub Releases](https://github.com/340772943a-sketch/we-scene-engine/releases) 下载对应格式安装包（`.pkg.tar.zst` 与 `.deb` 会同时安装 `we-scene-engine` 引擎与 KDE Plasma 6 插件）：

- **Arch Linux** (`.pkg.tar.zst`):
  ```bash
  sudo pacman -U we-scene-engine-*.pkg.tar.zst
  ```
- **Debian / Ubuntu / KDE Neon** (`.deb`):
  ```bash
  sudo apt install ./we-scene-engine_*_amd64.deb
  ```
- **Portable AppImage** (`.AppImage` — pair with the KDE Store KPackage or `kpackagetool6 -i com.we.sceneengine-*.tar.gz`):
  ```bash
  chmod +x we-scene-engine-x86_64.AppImage
  mkdir -p ~/.local/bin && cp we-scene-engine-x86_64.AppImage ~/.local/bin/we-scene-engine
  ```

### 1. Build Engine Binary

Install build dependencies (Arch Linux example):

```bash
sudo pacman -S cmake ninja pkgconf qt6-base qt6-declarative layer-shell-qt nlohmann-json ffmpeg libpulse lz4
```

Configure, build, and install:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=~/.local
cmake --build build -j"$(nproc)"
cmake --install build
```

Make sure `~/.local/bin` is in your `PATH` (or set `WE_SCENE_ENGINE_BIN=/path/to/we-scene-engine`).

### 2. Optional: RePKG for `.pkg` Wallpapers

To load packed `scene.pkg` Workshop directories directly, build or install [notscuffed/repkg](https://github.com/notscuffed/repkg) (MIT) and either:
- Place `RePKG` in your `PATH`, OR
- Set `WE_REPKG_BIN=/path/to/RePKG`, OR
- Pass `--repkg /path/to/RePKG` on the CLI, OR
- Keep it at `~/repkg/RePKG/bin/Release/net8.0/RePKG`.

*(Pre-unpacked directories containing `scene.json` work out of the box without RePKG.)*

### 3. Install KDE Plasma 6 Wallpaper Plugin

Install via KDE Store (**Get New Plugins...** -> search **WE Scene Engine**) or manually via `kpackagetool6`:

```bash
kpackagetool6 --type Plasma/Wallpaper --install ./kde-plugin
# Or update an existing installation:
kpackagetool6 --type Plasma/Wallpaper --upgrade ./kde-plugin
```

Right-click the KDE desktop -> **Desktop and Wallpaper** -> set Wallpaper Type to **WE Scene Engine**, pick a Steam Workshop (`431960`) scene wallpaper, customize `project.json` options if desired, and click **Apply**.  
The plugin provides a **bilingual (English / Chinese)** settings UI and **automatically downloads & extracts** the portable renderer core on first use if `we-scene-engine` is not already installed system-wide.

---

## CLI Usage / 命令行用法

```bash
# Preview in a normal window
we-scene-engine /path/to/workshop/431960/<id>

# Standalone Wayland background (LayerShellQt)
we-scene-engine /path/to/workshop/431960/<id> --desktop --fps 30

# Render offscreen frame buffer for integrations
we-scene-engine /path/to/workshop/431960/<id> --offscreen /dev/shm/we-scene --fps 30

# Override project.json properties & capture a PNG screenshot
we-scene-engine /path/to/workshop/431960/<id> --props '{"clock": true}' --screenshot out.png
```

---

## Credits / 作者与致谢

- Project Author & Maintainer: **[340772943a-sketch](https://github.com/340772943a-sketch)**
- Architecture & Pair-Programming AI: **[Google Antigravity](https://github.com/google-antigravity) ([Gemini](https://github.com/gemini-code-assist))**
- Scene Package Unpacking Tool: **[notscuffed/repkg](https://github.com/notscuffed/repkg)** (MIT)

