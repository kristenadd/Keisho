```
██╗  ██╗███████╗██╗███████╗██╗  ██╗ ██████╗
██║ ██╔╝██╔════╝██║██╔════╝██║  ██║██╔═══██╗
█████╔╝ █████╗  ██║███████╗███████║██║   ██║
██╔═██╗ ██╔══╝  ██║╚════██║██╔══██║██║   ██║
██║  ██╗███████╗██║███████║██║  ██║╚██████╔╝
╚═╝  ╚═╝╚══════╝╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝
           継 承  ( k e i s h ō )

       A SEGA MODEL 1, 2 & 3 EMULATOR
```

# Building

Requirements:

- CMake 3.24 or newer, and Ninja
- A C++20 compiler
- `glslc` (from shaderc or the Vulkan SDK) — used at build time to compile and
  lint the shaders
- SDL3, pugixml, miniz, the LZMA SDK, stb_image, Dear ImGui (with its SDL3
  backend) and — for the Vulkan backend — VulkanMemoryAllocator
- libcurl, for the game picker's artwork scraping. Optional: without it the
  picker still lists and launches every game, just with no downloaded art or
  descriptions.
- HarfBuzz and SheenBidi, which shape translated overlay text (Arabic, Hebrew,
  the Indic scripts, Thai, ...). HarfBuzz comes from the system on Linux and
  is built from `3rdparty/` on Windows and macOS; SheenBidi is always built
  from `3rdparty/`.
- fontconfig on Linux, so translations can use the system's fonts. Optional:
  without it, languages that need more than Latin-1 fall back to English.
- For the OpenGL / OpenGL ES backends (built by default): the system GL/GLES
  and EGL libraries (Mesa on Linux). No extra headers are needed — SDL3
  provides GL loading.
- For the Vulkan backend (off by default): Vulkan 1.3 headers and loader.

Each dependency is taken from the system when `find_package` locates it, and
otherwise built from the copy bundled under `3rdparty/`. Most of those are git
submodules; the LZMA SDK and stb_image have no git repository of their own, so
their sources are committed directly. A recursive checkout therefore builds
with no network access at configure time — nothing is downloaded on the fly.
Clone accordingly:

```sh
git clone --recurse-submodules https://github.com/Keisho-Emu/Keisho.git
# or, in an existing checkout:
git submodule update --init --recursive
```

The Musashi 68000 core and the ymfm FM library have no system-package form, so
they always come from `3rdparty/`. `glslc` is the one build-time tool that must
be on `PATH` (it runs on the build host, not the target).

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The default build produces a binary with the software renderer and the OpenGL
4.3 core desktop backend — no Vulkan driver or SDK required, which is what
lower-end ARM boards want. Add Vulkan with `-DSM2_BUILD_VULKAN=ON`.

On **macOS** the default is not enough: Apple's desktop OpenGL tops out at 4.1,
below this renderer's 4.3 floor, so a windowed build needs
`-DSM2_BUILD_VULKAN=ON` (MoltenVK). See the [macOS](#macos) section for a
step-by-step guide.

`Release` (`-O3`) is the default and what you want for running games. For
debugging, use `-DCMAKE_BUILD_TYPE=Debug` (unoptimised, with symbols; also
turns Vulkan validation on by default when the Vulkan backend is built).

Useful options: `-DSM2_ENABLE_VALIDATION=ON` (default in Debug),
`-DSM2_WERROR=ON`, `-DSM2_BUILD_TESTS=OFF`, `-DSM2_LTO=ON` (link-time
optimisation for release configs; what the CI release builds use).

## Graphics backends

Up to three renderers are available, chosen at runtime with
`--graphics-backend software|vulkan|opengl`:

- **software** — the CPU rasteriser (also the correctness oracle). Always
  built. It presents through whichever GPU backend was compiled in.
- **vulkan** — the Vulkan backend. Opt-in at build time.
- **opengl** — whichever OpenGL flavour the binary was built with.

Every GPU backend is a build-time choice. Software is always built; the rest
are gated by CMake options so a build only carries what its target needs:

| Option | Default | Backend |
|--------|:-------:|---------|
| `SM2_BUILD_VULKAN`         | OFF | Vulkan 1.3 (needs the Vulkan headers + loader) |
| `SM2_BUILD_OPENGL_DESKTOP` | ON  | OpenGL 4.3 core (desktop x86_64, macOS) |
| `SM2_BUILD_OPENGL_ES`      | OFF | OpenGL ES 3.1 (ARM devices, e.g. Raspberry Pi 5) |

`SM2_BUILD_OPENGL_DESKTOP` and `SM2_BUILD_OPENGL_ES` are mutually exclusive — a
binary carries one GL flavour. Vulkan can be combined with either.

```sh
# Default: software + OpenGL 4.3 core, no Vulkan required
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release

# Desktop with Vulkan as well
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DSM2_BUILD_VULKAN=ON

# ARM / GLES (e.g. Raspberry Pi 5): software + OpenGL ES 3.1
cmake -S . -B build-gles -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DSM2_BUILD_OPENGL_DESKTOP=OFF -DSM2_BUILD_OPENGL_ES=ON
```

The floor is OpenGL 4.3 core / OpenGL ES 3.1 — the renderer uses compute
shaders and storage buffers, which do not exist below that line. On X11 the
GLES backend forces the EGL path automatically (GLX cannot provide a GLES
context); it also works under Wayland.

## Linux dependencies

```sh
# Debian / Ubuntu — default build (software + OpenGL)
sudo apt install cmake ninja-build build-essential \
                 glslc \
                 libgl-dev libgles-dev libegl-dev \
                 libpugixml-dev libcurl4-openssl-dev \
                 libfontconfig-dev libharfbuzz-dev \
                 libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
                 libxi-dev libxfixes-dev libxss-dev libxrender-dev libxtst-dev \
                 libasound2-dev libpulse-dev libudev-dev \
                 libwayland-dev libwayland-bin libxkbcommon-dev libdecor-0-dev

# Add these only if building the Vulkan backend (-DSM2_BUILD_VULKAN=ON)
sudo apt install libvulkan-dev vulkan-validationlayers \
                 libvulkan-memory-allocator-dev
```

`libcurl` is optional (drop it to build without artwork scraping).
Debian/Ubuntu has no packages for miniz, the LZMA SDK, stb_image or a Dear ImGui
with the SDL3 backend; those come from `3rdparty/` automatically, so nothing
extra is needed as long as the submodules are checked out.

There's also no `libsdl3-dev` package on current Ubuntu (24.04), so SDL3
always builds from the vendored `3rdparty/SDL` submodule here — and *that*
build silently drops video/audio/input backends it can't find headers for,
rather than failing. The X11, Wayland and ALSA/PulseAudio/udev packages above
exist so SDL3 actually builds in with all of them; skip them and you'll get a
working binary that's mysteriously missing a windowing or audio backend
rather than a build error.

```sh
# Arch / Manjaro — default build (software + OpenGL)
sudo pacman -S --needed base-devel cmake ninja shaderc mesa sdl3 pugixml miniz curl \
                        fontconfig harfbuzz

# Add these only if building the Vulkan backend (-DSM2_BUILD_VULKAN=ON)
sudo pacman -S --needed vulkan-headers vulkan-icd-loader \
                        vulkan-validation-layers vulkan-memory-allocator
```

`mesa` provides the GL, GLES and EGL libraries and `shaderc` provides `glslc`;
`curl` is optional (artwork scraping). Arch has no package for the LZMA SDK,
stb_image or a Dear ImGui with the SDL3 backend; those come from `3rdparty/`
automatically.

## macOS

On macOS you want the **Vulkan backend**, built on top of MoltenVK. This is not
optional in practice: Apple's desktop OpenGL is capped at 4.1, and this
renderer needs OpenGL 4.3 core (for compute shaders and storage buffers). The
default OpenGL backend therefore cannot create a context on macOS, and because
even the software renderer presents its frame through a GPU backend, a
Vulkan-less build can only run headless (`--boot-test`). Build with
`-DSM2_BUILD_VULKAN=ON` and you get a working window, with either the Vulkan or
the software renderer selectable at runtime.

Step by step, from a clean machine:

1. **Install the Xcode command-line tools** (the C++20 compiler and system
   headers):

   ```sh
   xcode-select --install
   ```

2. **Install [Homebrew](https://brew.sh)** if you don't have it, then the build
   tools and dependencies:

   ```sh
   brew install cmake ninja pkg-config \
                shaderc \
                sdl3 pugixml curl \
                vulkan-headers vulkan-loader molten-vk
   ```

   - `shaderc` provides `glslc`, which compiles and lints the shaders at build
     time and is required for every build.
   - `vulkan-headers`, `vulkan-loader` and `molten-vk` are the Vulkan backend's
     dependencies. `molten-vk` is the driver that runs Vulkan on Metal.
   - `curl` is optional — it powers the game picker's artwork scraping. Drop it
     and everything still lists and launches, just without downloaded art.
   - miniz, the LZMA SDK, stb_image and Dear ImGui (with its SDL3 backend) have
     no Homebrew formula, so they are built from `3rdparty/` automatically.

   Alternatively, install the [LunarG Vulkan SDK](https://vulkan.lunarg.com/sdk/home)
   instead of the three `vulkan-*` / `molten-vk` formulae. It is not on a
   default search path, so source its environment once **before configuring**
   so `find_package(Vulkan)` can locate the headers and loader:

   ```sh
   . ~/VulkanSDK/setup-env.sh    # or wherever the SDK lives
   ```

   This is a configure-time step only. The build records where the loader was
   found and bakes it into the binary, so the finished executable runs without
   any environment set up first.

3. **Clone with submodules** (see the top of this document):

   ```sh
   git clone --recurse-submodules https://github.com/Keisho-Emu/Keisho.git
   cd Keisho
   ```

4. **Configure and build** with Vulkan enabled:

   ```sh
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
       -DSM2_BUILD_VULKAN=ON
   cmake --build build
   ctest --test-dir build
   ```

5. **Run**, selecting a renderer. Both present through MoltenVK:

   ```sh
   ./build/bin/keisho --graphics-backend vulkan   vf2.zip
   ./build/bin/keisho --graphics-backend software vf2.zip
   ```

   Confirm MoltenVK was found with `./build/bin/keisho --list-gpus`; it should
   name your Metal device. Nothing needs to be sourced to run the binary — on
   macOS the build records the loader's path in the executable. If `--list-gpus`
   reports that no Vulkan devices were found, `molten-vk` is missing: install it
   (`brew install molten-vk`) and reconfigure so it is picked up.

6. **Package** (optional). The build links against Homebrew's libraries, so an
   app to hand to someone else needs them copied in. With `dylibbundler`
   installed (`brew install dylibbundler`):

   ```sh
   cmake --install build --prefix install
   cmake/macos-bundle.sh install/Keisho.app
   ```

   That copies the dylibs and MoltenVK into `Contents/Frameworks`, registers
   MoltenVK with the bundled Vulkan loader and signs the app ad hoc, so it runs
   on a Mac without Homebrew or the Vulkan SDK. The release dmg is made this way.

## iOS and iPadOS

Keisho runs on iPhone and iPad (iOS 16 or newer) as a normal app, built from
the same tree with CMake's iOS support. What differs from macOS:

- **No JIT.** iOS gives an app no executable memory, so Model 3's PowerPC runs
  on its IR interpreter. Model 1 and 2 are interpreters everywhere anyway. On an
  M3 Max the interpreter holds 2–3.6x real time on the Model 3 sets; recent
  iPhones and iPads (A17 Pro and newer, M-series) are in the same range per core.
- **Vulkan only**, through a statically linked MoltenVK (iOS's OpenGL ES stops
  at 3.0, below the renderer's floor). The software renderer is selectable too.
- **Every dependency is built from `3rdparty/`.** Homebrew's libraries are
  macOS builds and are ignored. libcurl is left out, so the game list runs
  without downloaded artwork.
- **On-screen controls, or a game controller.** As on Android, a multi-touch
  gamepad laid out for each cabinet (steering and pedals, twin sticks, light
  gun, buttons) is drawn over the game while no controller is connected; any
  MFi, Xbox, PlayStation or Switch pad iOS supports hides it. *Settings > Input
  > On-screen gamepad* turns it always on or off and sets its opacity and size.
- **Touch runs the menus, and nothing is typed.** Tap a game to select it and
  tap again to play. During a game the on-screen gamepad's *SETTINGS* button
  opens the settings; with the gamepad hidden, a tap anywhere does. Their
  footer has *Resume* and *Game list* buttons. Settings and lists scroll by
  dragging. The on-screen keyboard is never raised: the game list has no search
  box there, and fields are shown rather than edited.
- **ROMs go in Files.** By default Keisho reads *On My iPhone* (or *iPad*)
  *> Keisho*, its own Documents folder, which first launch seeds with a note so
  that Files lists it; the Finder's device page over USB reaches it too. Any
  other folder Files can see (iCloud Drive, *On My iPhone*, another app's) can be
  chosen in *Settings > Paths > Browse...*, which opens the Files picker; Keisho
  keeps a bookmark to reopen it on later launches. Add sets while Keisho is in
  the background; the list rescans when it comes back.

### Prerequisites

Xcode with the iOS platform installed, the Homebrew tools from the macOS
section (`cmake ninja shaderc` — only `glslc` is used from it), and MoltenVK
for iOS. Download `MoltenVK-all.tar` from the
[MoltenVK releases](https://github.com/KhronosGroup/MoltenVK/releases) (the
`-ios` tarball has no Simulator slice) and unpack it into `3rdparty/ios/`, so
that this exists (the folder is gitignored):

```
3rdparty/ios/MoltenVK/MoltenVK/static/MoltenVK.xcframework/ios-arm64/libMoltenVK.a
3rdparty/ios/MoltenVK/MoltenVK/static/MoltenVK.xcframework/ios-arm64_x86_64-simulator/libMoltenVK.a
3rdparty/ios/MoltenVK/MoltenVK/include/
```

Or pass `-DSM2_MOLTENVK_DIR=/path/to/MoltenVK/MoltenVK` to point at another
copy.

### Simulator

```sh
cmake -S . -B build-ios-sim -G Ninja -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build-ios-sim
xcrun simctl install booted build-ios-sim/bin/Keisho.app
xcrun simctl launch --console-pty booted io.github.keisho-emu.keisho
```

The Simulator's GPU cannot draw with a base vertex, so a Simulator build uses
32-bit ImGui indices and merges the overlay's draw lists (see
`render/vk/vulkan_backend.cpp`). Device builds do not.

### Device

Signing needs your Apple developer team (a free personal team works for your
own devices), so device builds go through the Xcode generator:

```sh
cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
    -DSM2_IOS_TEAM=<your team id> \
    -DSM2_IOS_BUNDLE_ID=com.example.keisho
open build-ios/keisho.xcodeproj
```

In Xcode pick the `keisho` scheme and your device, then Run. The team id is
under *Membership* at developer.apple.com, or in Xcode's *Signing &
Capabilities* tab, where it can also be set by hand. A personal team needs a
bundle id of your own, hence `SM2_IOS_BUNDLE_ID`. A Ninja build for
`-DCMAKE_OSX_SYSROOT=iphoneos` also compiles and links, but is only signed ad
hoc, which a device will not install.

Without a debugger attached, iOS keeps the app from mapping executable memory,
which is why the interpreter is always used there. Running from Xcode does not
change that: the build never asks for the JIT.

## Apple Vision Pro

The visionOS build is the iOS port with a different window and optional stereo
3D. Everything in the iOS section applies (interpreter only, Vulkan through
MoltenVK, a game controller, ROMs in the app's Documents folder), with these
differences:

- **A floating window.** Keisho runs as one window in the Shared Space. The
  window keeps the picture's shape: choose *4:3* or *16:9* (or *Square pixels*)
  in *Settings > Picture > Aspect*, and the window changes shape to match
  while keeping its size. Dragging the corner then resizes it in that shape
  only. *Stretch* lets the window take any shape.
- **Stereo 3D** (*Settings > Stereo 3D*, off by default). The 3D is drawn a
  second time for the right eye, with each vertex shifted by its view depth, so
  the scene has real depth behind the window. Nothing comes out of it in Model 1
  and 2 games; in Model 3 games, geometry right in front of the camera (the
  nearest road) comes out a little, as limiting it bends those polygons. The 2D
  layers (HUD, text) stay on the window's surface, except a Model 1 or 2 game's
  scrolling backdrop behind the 3D (the sky, distant hills), which sits at
  infinity behind the scene. *Depth* sets how far apart the eyes' views of
  distant objects are. The left eye is the ordinary frame, so captures and gun
  line-of-sight are unchanged. Both eyes are shown by a RealityKit plane over
  the window (`osd/vision_stereo.swift`, `data/visionos/StereoMaterial.usda`),
  which takes a side-by-side frame from Vulkan through `VK_EXT_metal_objects`.
  The menus are drawn flat: the stereo layer hides while they are open. The
  stereo picture is shown two to three frames later than the flat one, and it
  costs a second 3D pass per frame. The software renderer has no right eye and
  shows the same picture to both eyes.
- **visionOS 26.5 or newer**, because MoltenVK 1.4.2's visionOS slices are
  built for it.
- **Swift** is enabled for this build only, for the RealityKit layer.

### Prerequisites

As for iOS, but the MoltenVK xcframework must also contain the visionOS
slices that `MoltenVK-all.tar` ships:

```
3rdparty/ios/MoltenVK/MoltenVK/static/MoltenVK.xcframework/xros-arm64/libMoltenVK.a
3rdparty/ios/MoltenVK/MoltenVK/static/MoltenVK.xcframework/xros-arm64_x86_64-simulator/libMoltenVK.a
```

The visionOS platform and its Simulator runtime must be installed in Xcode.

### Simulator

```sh
cmake -S . -B build-visionos-sim -G Ninja -DCMAKE_SYSTEM_NAME=visionOS \
    -DCMAKE_OSX_SYSROOT=xrsimulator -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build-visionos-sim
xcrun simctl install booted build-visionos-sim/bin/Keisho.app
xcrun simctl launch --console-pty booted io.github.keisho-emu.keisho
```

The Simulator draws one view, the left eye, so stereo shows there as an
ordinary picture.

### Device

```sh
cmake -S . -B build-visionos -G Xcode -DCMAKE_SYSTEM_NAME=visionOS \
    -DSM2_IOS_TEAM=<your team id> \
    -DSM2_IOS_BUNDLE_ID=com.example.keisho
open build-visionos/keisho.xcodeproj
```

Then pick the `keisho` scheme and your Vision Pro, and Run, as for iOS.

## Windows

Windows builds with **MSVC** (Visual Studio 2022's toolchain) and Ninja. SDL3
has no system package on Windows, so it is built static from the vendored
`3rdparty/SDL` submodule automatically — the finished build is a single
self-contained folder (`keisho.exe` + `games.xml`) with no DLLs to ship
alongside it.

> The Windows build is exercised on CI on every push — it compiles, links and
> starts headless — but interactive in-game rendering has not yet been
> confirmed on real Windows hardware. Treat it as provisional until that check
> is done.

You need:

- **Visual Studio 2022** with the "Desktop development with C++" workload (the
  MSVC compiler and the Windows SDK), or the standalone Build Tools.
- **CMake 3.24+** and **Ninja** (both ship with recent Visual Studio, or install
  them separately).
- The **[Vulkan SDK](https://vulkan.lunarg.com/sdk/home#windows)** if building the
  Vulkan backend. It also provides `glslc`, which every build needs to compile
  and lint the shaders. Its installer sets `VULKAN_SDK` for you.

Clone with submodules (see the top of this document), then, from a **x64 Native
Tools Command Prompt for VS 2022** (so `cl.exe` and the SDK are on `PATH`):

```bat
cmake -S . -B build -G Ninja ^
    -DCMAKE_BUILD_TYPE=Release ^
    -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl ^
    -DSM2_BUILD_VULKAN=ON
cmake --build build
ctest --test-dir build
```

Drop `-DSM2_BUILD_VULKAN=ON` for a software + OpenGL 4.3 build with no Vulkan
dependency. The executable and `games.xml` land in `build\bin`. `cmake --install
build --prefix <dir>` lays out a self-contained folder you can zip and run
anywhere.

Everything else — miniz, the LZMA SDK, stb_image, pugixml and Dear ImGui — is
built from `3rdparty/` on Windows too, so a recursive checkout needs nothing
else fetched. `libcurl` is optional: without it the game picker runs offline.
To get artwork scraping, install a static libcurl with vcpkg and point CMake at
it (this is what the CI build does):

```bat
vcpkg install curl:x64-windows-static-md
cmake -S . -B build -G Ninja ^
    -DCMAKE_BUILD_TYPE=Release ^
    -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake ^
    -DVCPKG_TARGET_TRIPLET=x64-windows-static-md ^
    -DSM2_BUILD_VULKAN=ON
```

## Cross-compilation (Buildroot, Yocto, Batocera, embedded)

Keisho builds for `x86_64`, `aarch64` and `riscv64`. Cross-compiling needs no
special dependency handling: pass a toolchain file and build.

```sh
# GLES backend shown, typical for an ARM target:
cmake -S . -B build \
    -DCMAKE_TOOLCHAIN_FILE=/path/to/toolchain.cmake \
    -DCMAKE_BUILD_TYPE=Release \
    -DSM2_BUILD_OPENGL_DESKTOP=OFF -DSM2_BUILD_OPENGL_ES=ON \
    -DSM2_BUILD_TESTS=OFF
cmake --build build
```

`m68kmake` (a small C program that generates the 68000 opcode table) has to run
on the build host, not the target. CMake handles this automatically: it is
configured and built as a separate host-toolchain sub-project during the build,
so there is no manual pre-build step and no flag to pass, native or cross.

`CMAKE_BUILD_TYPE` and its optimisation flags (`-O3` for `Release`) are a
CMake-level setting, so they apply to the target compiler the toolchain file
selects — a cross build gets the same optimisation as a native one, for its
own architecture. There is no `-march=native` anywhere, so a build stays
portable across the boards it targets.

The target sysroot may provide any of the dependencies below; each one CMake
does not find there is built from the copy under `3rdparty/` instead, so a
recursive checkout cross-compiles with no network access:

- SDL3, pugixml, miniz, the LZMA SDK, stb_image and Dear ImGui
- libcurl, if artwork scraping is wanted (optional; omit for an offline picker)
- the GL/GLES and EGL libraries, if a GL backend is built (the usual case)
- Vulkan 1.3 headers (`vulkan/vulkan.h`), loader (`libvulkan.so`) and
  VulkanMemoryAllocator, only if `-DSM2_BUILD_VULKAN=ON`
- `glslc` on the host PATH (it runs at build time, not on the target)

The Musashi 68000 core and the ymfm FM library always come from `3rdparty/`,
having no system-package form.

## Android (`arm64-v8a`)

The Gradle project under `android/` drives CMake against the Android NDK
(`compileSdk 35`, `minSdk 24`, `ndkVersion 29.0.14206865` for full C++20 libc++ support) and syncs SDL 3.4.14
Java bindings from `3rdparty/SDL/android-project` at build time. Every native dependency
builds offline from `3rdparty/`, and `glslc` is located automatically inside
the NDK's `shader-tools/` folder (or from `VULKAN_SDK` / `PATH`).

Gradle passes:

- `-DANDROID_PLATFORM=android-24` and `-DANDROID_STL=c++_static`
- `-DSM2_BUILD_OPENGL_DESKTOP=OFF -DSM2_BUILD_OPENGL_ES=ON -DSM2_BUILD_VULKAN=ON`
- `-DSM2_BUILD_TESTS=OFF`
- 16 KB ELF page alignment (`-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384`) and `useLegacyPackaging = false`

Build steps:

1. Ensure submodules are initialised (`git submodule update --init --recursive`).
2. Create `android/local.properties` with `sdk.dir=/path/to/Android/Sdk` (ignored by git).
   On Windows, the CMake host build for `m68kmake` uses Visual Studio 2022 if `cl`/`gcc`
   is not already on `PATH`.
3. Build with JDK 17+:

```sh
cd android
./gradlew assembleRelease        # Windows: .\gradlew.bat assembleRelease --console=plain
```

4. Output APK: `android/app/build/outputs/apk/release/app-release.apk`. Verify 16 KB ZIP alignment and install with:

```sh
zipalign -c -v -P 16 4 android/app/build/outputs/apk/release/app-release.apk
adb install -r android/app/build/outputs/apk/release/app-release.apk
```
