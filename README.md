English | [中文版](README_zh.md)

# YiCAD

YiCAD is an open-source 2D CAD application that provides core features found in mainstream CAD software. Built with **C++23** and **Qt 6.8**, it uses **OpenGL** for high-performance graphics rendering.

![YiCAD UI](screenshot.png)

Current version: **v0.20.0**

## Features

- **2D Drawing Entities**: Lines, arcs, circles, ellipses, polylines, splines, hatches, solids
- **Block System**: Block definitions, block references, block attributes, nested blocks
- **Dimensioning**: Linear, aligned, angular, radius/diameter dimensions
- **Text System**: Single-line text, multi-line text (MTEXT)
- **Layer Management**: Create, lock, freeze, and control layer visibility
- **Linetype / Color / Line Weight**: Rich entity property settings
- **Image Support**: Insert and manage raster images
- **Snap System**: Endpoint, midpoint, center, intersection, perpendicular, and more
- **Trim / Extend**: Trim and Extend operations
- **Undo / Redo**: Full undo/redo framework based on a command stack
- **Office Ribbon UI**: Modern ribbon interface powered by SARibbonBar
- **Command Line Input**: Quick command-line operations
- **Plugin System**: ABI v4 SDK for commands, Ribbon actions, file import/export filters, and custom entity types
- **DXF Import / Export**: Built-in runtime plugin powered by the bundled libdxfrw 2.2.0 source

## Build

### Build Overview

The complete build steps **must be executed in order**:

```
① Install Qt 6.8         ← Manual install, set Qt6_DIR env variable
② Clone external deps     ← git clone SARibbonBar and CDT sources
③ Build & install SARibbonBar ← cmake build, install to external/SARibbonBar/install-*/
④ Build & install CDT        ← cmake build, install to external/CDT/install-*/
⑤ Install Conan deps      ← conan install (auto-downloads Boost, Eigen, GLEW, etc.)
⑥ CMake configure & build ← cmake --preset + cmake --build
⑦ Install                 ← cmake --install (auto-collects all DLLs)
```

> **Dependency notes:**
> - Steps ②③④ all depend on ① (SARibbonBar compilation requires Qt headers)
> - Step ⑤ is independent of ②③④ and can run in parallel
> - Step ⑥ requires ①③④⑤ all ready (CMake needs Qt, SARibbonBar, CDT, and Conan toolchain)

### Dependencies

- **CMake** 3.21+
- **Visual Studio 2022** (Windows)
- **Conan 2** — C/C++ package manager for most third-party dependencies
- **Python 3** — the build compiles shaders with `tools/compile_shaders.py`
- **Qt 6.8** — Must be installed by the developer (see below)
- **SARibbonBar** — Must be built and installed separately (see below)
- **CDT** — Must be built and installed separately (see below)

### ① Install Qt 6.8

Qt 6.8 must be installed by the developer:

1. Install Qt 6.8.x from [Qt official](https://www.qt.io/download-qt-installer-oss) or an open-source mirror. Select the **MSVC 2022 64-bit** component.
2. Set the system environment variable `Qt6_DIR` to point to the Qt installation path:

```powershell
# Set permanently (requires terminal/IDE restart)
[System.Environment]::SetEnvironmentVariable("Qt6_DIR", "C:\Qt\6.8.0\msvc2022_64", "User")
```

**Qt6 lookup order:**
1. CMake default paths (`CMAKE_PREFIX_PATH`, system PATH, etc.)
2. System environment variable `Qt6_DIR`

If Qt is installed in a standard location (e.g. `C:\Qt\6.8.0\msvc2022_64`), setting the environment variable is sufficient.

### ② Clone External Dependencies

The `external/` directory holds third-party library sources. It is empty by default (only `.gitkeep`); you need to clone the dependencies manually:

```powershell
# Clone SARibbonBar
git clone https://github.com/czyt1988/SARibbon.git external/SARibbonBar
git -C external/SARibbonBar checkout b5d3818

# Clone CDT
git clone --branch 1.4.4 --depth 1 https://github.com/artem-ogre/CDT.git external/CDT
```

### ③ Build & Install SARibbonBar

YiCAD uses [SARibbonBar b5d3818](https://github.com/czyt1988/SARibbon) (MIT License) for the Office-style Ribbon UI.
SARibbonBar is not distributed with YiCAD source, and no modifications to SARibbonBar are required. Use a user-built, installed, or imported SARibbonBar, and specify its install prefix via `SARIBBON_DIR` in YiCAD's CMake configuration.

```powershell
# 1. Clone the upstream repo (if not already cloned)
git clone https://github.com/czyt1988/SARibbon.git external/SARibbonBar
git -C external/SARibbonBar checkout b5d3818

# 2. Build and install (Release + Debug)
cmake -G "Visual Studio 17 2022" -A x64 -S external/SARibbonBar -B external/SARibbonBar/build `
  -DCMAKE_PREFIX_PATH="$env:Qt6_DIR" `
  -DSARIBBON_INSTALL_IN_CURRENT_DIR=OFF
cmake --build external/SARibbonBar/build --config Release
cmake --build external/SARibbonBar/build --config Debug
cmake --install external/SARibbonBar/build --config Release --prefix external/SARibbonBar/install-qt6-release
cmake --install external/SARibbonBar/build --config Debug --prefix external/SARibbonBar/install-qt6-debug
```

After building, specify the install path in YiCAD's CMake configuration via `SARIBBON_DIR`:

```powershell
# Release build
"-DSARIBBON_DIR=external/SARibbonBar/install-qt6-release"

# Debug build
"-DSARIBBON_DIR=external/SARibbonBar/install-qt6-debug"
```

`SARIBBON_DIR` should point to the install prefix containing `include`, `lib`, `bin` subdirectories. YiCAD's lookup logic supports common header layouts such as `include/SARibbon/SARibbonBar.h`, `include/SARibbonBar/SARibbonBar.h`, or `include/SARibbonBar.h`.

> YiCAD has no official affiliation with or endorsement by czyt1988/SARibbon.

### ④ Build & Install CDT

YiCAD uses [CDT](https://github.com/artem-ogre/CDT) (v1.4.4, MPL-2.0 License) for constrained Delaunay triangulation.
CDT is not distributed with YiCAD source and must be obtained, built, and installed separately:

```powershell
# 1. Clone the upstream repo (if not already cloned)
git clone --branch 1.4.4 --depth 1 https://github.com/artem-ogre/CDT.git external/CDT

# 2. Build and install (Release + Debug)
cmake -G "Visual Studio 17 2022" -A x64 -S external/CDT/CDT -B external/CDT/build `
  "-DCDT_USE_AS_COMPILED_LIBRARY=ON"
cmake --build external/CDT/build --config Release
cmake --build external/CDT/build --config Debug
cmake --install external/CDT/build --config Release --prefix external/CDT/install-release
cmake --install external/CDT/build --config Debug --prefix external/CDT/install-debug
```

After building, specify the install path in YiCAD's CMake configuration via `CDT_DIR`:

```powershell
# Release build
"-DCDT_DIR=external/CDT/install-release/cmake"

# Debug build
"-DCDT_DIR=external/CDT/install-debug/cmake"
```

> CDT installs the library as `lib/CDT.lib`. Use separate install prefixes for Release and Debug to avoid Debug libraries overwriting Release ones, which causes MSVC runtime mismatch linker errors.

### ⑤ Install Third-Party Dependencies via Conan

Most third-party dependencies are installed via [Conan 2](https://conan.io/). Install Conan 2 first, then run:

The DXF plugin's `libdxfrw 2.2.0` dependency is bundled in the repository and
is not downloaded by Conan. CMake builds it as a static library linked into
`YiCadDxfPlugin.dll`.

```powershell
# Install Conan 2 (if not already installed)
pip install conan

# Install Release dependencies
conan install . --output-folder=build/conan-release --profile=profiles/windows-msvc-release --build=never --lockfile=conan.lock

# Install Debug dependencies
conan install . --output-folder=build/conan-debug --profile=profiles/windows-msvc-debug --build=never --lockfile=conan.lock
```

When Conan 2 uses `cmake_layout()`, the CMake toolchain is generated at `build/conan-<config>/build/generators/conan_toolchain.cmake`.

### Other Third-Party Libraries

| Library | Purpose | Source |
|---------|---------|--------|
| [SARibbonBar b5d3818](https://github.com/czyt1988/SARibbon) | Office Ribbon UI | Built separately |
| [Boost 1.90](https://www.boost.org/) | Quartic equation solving, etc. | Conan |
| [Eigen 3.4](https://eigen.tuxfamily.org/) | Linear algebra | Conan |
| [GLM 1.0](https://github.com/g-truc/glm) | Graphics math | Conan |
| [GLEW 2.2](https://glew.sourceforge.net/) | OpenGL extension loading | Conan |
| [volk 1.4.357.0](https://github.com/zeux/volk) | Vulkan function loading at run time (no link-time dependency on `vulkan-1.dll`); omitted with `-DYICAD_WITH_VULKAN=OFF` | Conan |
| [Vulkan-Headers 1.4.357.0](https://github.com/KhronosGroup/Vulkan-Headers) | Vulkan API headers (pulled in by volk; the Vulkan SDK is not needed to build) | Conan |
| [Vulkan Memory Allocator 3.3.0](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | GPU memory allocation for the Vulkan backend | Conan |
| [FreeType 2.13](https://www.freetype.org/) | Font rendering | Conan |
| [zlib 1.3](https://www.zlib.net/) | Compression | Conan |
| [minizip-ng 4.0](https://github.com/nmoinvaz/minizip) | ZIP archive | Conan |
| [muparser 2.3](https://beltoforion.de/en/muparser/) | Math expression parsing | Conan |
| [libdxfrw 2.2](https://github.com/LibreCAD/libdxfrw) | DXF parsing for the DXF plugin | Bundled source |
| [nlohmann/json 3.11](https://github.com/nlohmann/json) | JSON serialization | Conan |
| [pugixml 1.14](https://pugixml.org/) | XML parsing | Conan |
| [glslang 1.4.357.0](https://github.com/KhronosGroup/glslang) | Build-time shader compiler (GLSL 450 → SPIR-V); not linked into or shipped with YiCAD | Conan (`tool_requires`) |
| [SPIRV-Cross 1.4.357.0](https://github.com/KhronosGroup/SPIRV-Cross) | Build-time shader reflection and GLSL 430 generation for the OpenGL backend; not linked into or shipped with YiCAD | Conan (`tool_requires`) |
| [Mesa 26.2.4](https://github.com/pal1000/mesa-dist-win) (llvmpipe, lavapipe) | Software OpenGL and Vulkan for the render tests (`test_render`, `test_render_vulkan`) only; not linked into or shipped with YiCAD | `python tools/fetch_mesa.py` (pinned version and SHA-256) |

### ⑥ CMake Configure, Build & Install

Before building, ensure the following dependencies are ready:

1. **Qt 6.8** — Installed, `Qt6_DIR` environment variable set (see above)
2. **SARibbonBar** — Cloned, built, and installed to `external/SARibbonBar/install-qt6-release/` and `external/SARibbonBar/install-qt6-debug/` (see above)
3. **CDT** — Cloned, built, and installed to `external/CDT/install-release/` and `external/CDT/install-debug/` (see above)
4. **Conan dependencies** — Downloaded via `conan install` (see below)

`libdxfrw` does not require a separate installation step. Its bundled source is
configured and built automatically when the DXF plugin is enabled.

The project provides CMake presets (`CMakePresets.json`) to simplify configuration:

```powershell
# 0. Set Qt6_DIR environment variable (if not already set)
$env:Qt6_DIR = "C:/Qt/6.8.0/msvc2022_64"

# 1. Install Conan dependencies (Release example)
conan install . --output-folder=build/conan-release --profile=profiles/windows-msvc-release --build=never --lockfile=conan.lock

# 2. Configure with CMake preset (outputs to build/Release, toolchain/SARibbon/CDT paths are baked into the preset)
cmake --preset Release "-DCMAKE_PREFIX_PATH=$env:Qt6_DIR"

# 3. Build and install the Release runtime (without plugin development files)
cmake --build --preset Release-Runtime

# Optional: install the third-party plugin SDK
cmake --build --preset Release-PluginSDK

# Build output: build/Release/bin/YiCAD.exe
# Install output: build/Release/bin/YiCAD.exe + all third-party DLLs
```

This Release flow has been verified with Windows 11, Visual Studio 2022/v143,
Qt 6.8.0, CMake 3.26.3, and Conan 2.29.1. It completed dependency resolution,
CMake configuration, compilation, Runtime installation, and a launch smoke test.

The project presets deliberately do not fix a CMake generator. CMake reuses the
generator, platform, and toolset recorded in the build directory. If
`build/Release` was previously configured by another IDE or with different
generator options, refresh only the generated CMake state before configuring:

```powershell
cmake --fresh --preset Release "-DCMAKE_PREFIX_PATH=$env:Qt6_DIR"
```

Use `--fresh` when switching generators or resolving a generator/platform/toolset
cache mismatch; it is unnecessary for normal incremental builds.

**Install notes:**

Install components:

- `Runtime`: YiCAD executable, runtime libraries, resources, translations, and runtime licenses.
- `PluginSDK`: public headers, CMake package, SDK documentation, license, and standalone Demo sources.
- The `Debug-Runtime`, `Debug-PluginSDK`, `Release-Runtime`, and `Release-PluginSDK` build presets install their corresponding components automatically.
- Omitting `--component` installs both components.

Installing `Runtime` automatically copies the following dependencies to `build/<config>/bin/`:
- SARibbonBar.dll
- CDT.dll (if present)
- Conan-managed third-party DLLs (GLEW, FreeType, zlib, etc.)
- The DXF plugin manifest and `YiCadDxfPlugin.dll` (libdxfrw is linked into it statically)

This makes the application runtime directory self-contained. Plugin activation
still requires deploying its manifest and DLL directory to the discovery path
described below.

The DXF runtime files are produced as one deployable unit:

```text
build/<config>/bin/plugins/
  dxf.xml
  dxf/YiCadDxfPlugin.dll
```

The installed `bin/plugins` directory is the deployment source; the production
application loads plugins only from:

```text
C:\ProgramData\YiCAD\plugins
```

Copy `dxf.xml` to the first level of that directory and copy the `dxf` directory
beside it. YiCAD scans only first-level `*.xml` files and does not recursively
search subdirectories. With the supplied relative path, the resulting layout is:

```text
C:\ProgramData\YiCAD\plugins\
  dxf.xml
  dxf\YiCadDxfPlugin.dll
```

Each manifest is UTF-8 XML with exactly one empty `plugin` root element and one
unnamespaced `dll` attribute:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<plugin dll="dxf/YiCadDxfPlugin.dll"/>
```

No other attributes, namespaces, child elements, text, or DTD are allowed. The
`dll` value must identify an existing `.dll` file. It may be an absolute path,
or a relative path resolved from the directory containing the manifest. The
bundled libdxfrw source is linked into the DXF plugin and is not part of the
public Plugin SDK. See the [Plugin SDK guide](doc/PLUGIN_SDK.md),
[Demo plugin deployment guide](plugins/demo_plugin/README.md), and
[DXF plugin notes](plugins/dxf_plugin/README.md).

**Developing with CLion:**

1. After opening the project, CLion automatically detects `CMakePresets.json`
2. Select a preset in the CMake tool window (Debug/Release/RelWithDebInfo)
3. Build directory is automatically set to `build/<presetName>` (e.g. `build/Release`)
4. Build and install outputs are unified under `build/<presetName>/bin/`

The presets already include `CMAKE_TOOLCHAIN_FILE` (Conan toolchain), `SARIBBON_DIR`, and `CDT_DIR` — no extra arguments needed.

**Important:** Before using CLion, ensure the `Qt6_DIR` environment variable is set:
- Open Windows System Settings → Search for "Environment Variables"
- Add a user environment variable: `Qt6_DIR` = `C:\Qt\6.8.0\msvc2022_64`
- Restart CLion for the environment variable to take effect

In PowerShell, keep the quotes around `"-D...=..."` arguments, especially for paths ending in `.cmake` like `conan_toolchain.cmake`. Test programs are built in the build directory for verification, but `cmake --install` does not install `test_*` programs to `bin/`.

If MSBuild reports `MSB6001` with duplicate `PATH`/`Path` keys, start a clean
Developer PowerShell for Visual Studio 2022. To diagnose the current process:

```powershell
[System.Environment]::GetEnvironmentVariables().Keys |
  Where-Object { $_ -ieq "path" }
```

If both spellings are listed, normalize the environment before rerunning CMake.
Do not add a second PATH variable that differs only by letter case.

> **Note:** Linux support is planned for the future.

## Architecture Overview

The project uses an **MVC + command** architecture: business commands are `XxxCommand` objects run by a per-view command bus, with `XxxTool` view tools handling their events, and every command lives in an in-process extension.

| Layer | Path | Description |
|-------|------|-------------|
| **Base** | `YiCAD/src/base/` | Type system and serialization machinery (`core/`), logging and timing (`debug/`), vectors, computational geometry, KD-tree, R-tree (`geometry/`) |
| **Data Model** | `YiCAD/src/model/` | Document, Dm* entities (`entity/`) and entity data (`entity_data/`), symbol tables and spatial index (`table/`), undo/redo (`history/`), intersection and Delaunay triangulation (`algorithm/`), native file format (`io/`) |
| **Rendering** | `YiCAD/src/render/` | Drawing abstraction (`painter/`), OpenGL implementation (`opengl/`), the `GuiDocumentView` canvas (`view/`, QOpenGLWidget subclass, 4-layer rendering) |
| **Application** | `YiCAD/src/application/` | Command and view tool mechanism (command bus, registry, selection, snapping, `keyconfig.xml` command-line aliases), the extension framework (`framework/`) and the interactive view `UIView` (`view/`) |
| **UI** | `YiCAD/src/ui/` | Qt widgets, dialogs and the Ribbon registry |
| **Extensions** | `YiCAD/src/extensions/` | Business commands (draw, modify, measure, edit, view, dimension, block, text, hatch, ...) |
| **Shell** | `YiCAD/src/shell/` | Main window, entry point, C ABI plugin runtime (`plugin_runtime/`) |

### Module Dependencies

Arrows point from a module to the modules it uses. The partitions are the `yicad_collect_sources` calls in `YiCAD/CMakeLists.txt`.

```mermaid
flowchart TB
    Exe["YiCAD.exe<br/>shell/Main.cpp, shell/BuiltinExtensions.cpp"]
    Ext["YiCadExt_* (one per extension)<br/>extensions/*/"]
    Shell["YiCadShell<br/>shell/"]
    Ui["YiCadUi<br/>ui/"]
    Appl["YiCadApplication<br/>application/"]
    Render["YiCadRender<br/>render/"]
    Model["YiCadModel<br/>model/"]
    Base["YiCadBase<br/>base/"]

    Exe --> Ext
    Exe --> Shell
    Ext --> Ui
    Shell --> Ui
    Ui --> Appl
    Appl --> Render
    Render --> Model
    Model --> Base
```

- Dependencies are transitive: a module may also use whatever its arrows reach, so Application uses Render, Model and Base. Nothing points upward.
- Each layer is its own library, and CMake include paths enforce the direction: a library sees only its own headers and those of the layers below, so including a higher layer's header fails to compile. Base through Ui are static libraries; Shell is an OBJECT library because the Ribbon icon resources are compiled into it, and a static library would drop their unreferenced resource registration.
- Each extension is its own OBJECT library linking `YiCadUi`. It sees only its own headers and Ui and below, so it cannot include another extension and cannot see `shell/`. No core library references an extension; only `shell/BuiltinExtensions.cpp`, compiled into the executable, does. Extensions register commands, Ribbon entries and settings pages through `IExtensionContext` and reach the open drawings through `IExtensionContext::documentManager()`; they do not know the main window or the drawing tabs.
- `tools/check_layering.py` (run in CI) checks the two rules CMake cannot: header names are unique (includes use flat file names, so duplicates would shadow each other), and nothing outside `application/view/` includes the interactive view `UIView`, so commands and tools know the view only through `IDocumentView`/`GuiDocumentView`.
- The native file format code and the format registry `FilterRegistry` live in `model/io/`; plugin formats register into the registry too. The document reads and writes files itself (`DmDocument::readFile`/`writeFile`) without the host; the save policy (autosave, `.bak` backups, prompts when opening fails) is Application's `DocumentFileService`. The model knows neither the view (the document notifies it through `DmDocumentListener`) nor the host (the host service interface `GuiDialogFactoryInterface` lives in `application/`). `doc/LAYER_RESTRUCTURE_PLAN.md` records how the layering came about, step by step.

## Development

- **Code style**: UTF-8 with BOM encoding
- **Naming conventions**: `Dm*` (data model), `XxxCommand`/`XxxTool` (interaction commands and view tools), `UI*` (UI components), `GL*` (OpenGL), `Meta*` (serialization), `Filter*` (file formats)

## License

YiCAD contains derivative code, translations, and resources originating from QCAD Community Edition.
Those portions retain their original copyright notices and are released under the GNU General Public License version 3 (GPLv3).
All modifications and additions made by YiCAD are also released under GPLv3.

The full GPLv3 license text is at [`licenses/gpl-3.0.txt`](licenses/gpl-3.0.txt).
See the [`LICENSE`](LICENSE) file for detailed licensing information.

### Provenance

YiCAD is based on derivative code from the following upstream project:

| Project | Homepage | License |
|---------|----------|---------|
| QCAD Community Edition 2.0.5.0 | <https://github.com/qcad/qcad> | GPLv3 |

Key modifications by YiCAD include:
- Restructured project layout and namespaces (e.g. `RS_` → `Dm` prefix changes);
- Migrated to Qt 6.8 + C++23 + OpenGL rendering architecture;
- Added Office Ribbon-style UI (based on SARibbonBar);
- Extended and modified the data model, command system, and persistence layer.

### Third-Party Components

Third-party components are subject to their own licenses. See the [`LICENSE`](LICENSE) file and [`licenses/`](licenses/) directory for details.
Mesa (mainly MIT; the mesa-dist-win builds of llvmpipe and lavapipe also contain LLVM, Apache-2.0 with LLVM
exceptions) is used only to run `test_render` and `test_render_vulkan`; it is fetched into the ignored
`external/mesa/` directory and is neither linked into nor distributed with YiCAD.
volk (MIT), Vulkan Memory Allocator (MIT) and the Vulkan headers (Apache-2.0 OR MIT, used under MIT) are compiled
into YiCAD's Vulkan backend; their license texts are in [`licenses/`](licenses/). At run time the Vulkan backend
uses the `vulkan-1.dll` installed with the graphics driver; without it YiCAD falls back to OpenGL.
glslang (a combination of BSD-3-Clause, BSD-2-Clause, MIT and Apache-2.0, with parts under GPL-3.0-or-later with the
Bison exception) and SPIRV-Cross (Apache-2.0), together with their dependencies SPIRV-Tools (Apache-2.0) and
SPIRV-Headers (MIT), are Conan build-time tools: they compile the shaders during the build and are neither linked
into nor distributed with YiCAD.
The DXF plugin bundles modified libdxfrw 2.2.0 source under
`plugins/dxf_plugin/third_party/libdxfrw` under GPL-2.0-or-later. Its upstream
`COPYING` file is retained, and the GPLv2 text is also available at
[`licenses/gpl-2.0.txt`](licenses/gpl-2.0.txt) and installed with the Runtime.

### Disclaimer

YiCAD has no official affiliation with, authorization from, or endorsement by the QCAD project.
