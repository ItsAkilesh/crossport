<!--
  File: README.md
  Purpose: The single guide to Crossport: why it exists, how it works, what is built, how to install and use it, and how to run the harness.
  Author: Akilesh
  Date: 2026-12-02
-->

<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/logo/wordmark-dark.svg">
    <img alt="Crossport" src="docs/logo/wordmark-light.svg" height="96">
  </picture>
</h1>

<p align="center"><b>Native Linux apps, translated ahead of time into native Windows apps. No emulation, no virtual machine, no bundled browser.</b></p>

> **Nobody likes Electron apps.**
>
> Not the people who run them, with their chat client eating a gigabyte of RAM. Not the laptops
> whose fans spin up to show a to-do list. Developers ship a whole copy of Chromium because it is the
> only affordable way to be everywhere at once. So let us make the other way affordable: build it
> once, run it natively on every desktop, and keep the browser for browsing.
>
> <sub>Crossport is a working name and the project is at an early stage (version 0.7.27). It translates real command-line
> AppImages and stock Linux programs, and runs SDL2, Vulkan, OpenGL and EGL programs, a Qt application and a GTK application.
> A Windows installer and an AppImage launcher exist and a tagged release publishes them, but no release has been cut yet: see [Install Crossport with the installer](#install-crossport-with-the-installer) to build one, or [Use Crossport on Windows](#use-crossport-on-windows) for the command line.</sub>

[![CI](https://github.com/ItsAkilesh/crossport/actions/workflows/ci.yml/badge.svg)](https://github.com/ItsAkilesh/crossport/actions/workflows/ci.yml)
[![Rust](https://img.shields.io/badge/tooling-rust-000000?logo=rust&logoColor=white)](https://www.rust-lang.org)
[![Platforms](https://img.shields.io/badge/targets-linux%20%E2%86%92%20windows-0E7490)](#the-idea)
[![Milestones](https://img.shields.io/badge/milestones-8%20of%2011-1A7F37)](#what-you-get)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Website](https://img.shields.io/badge/website-itsakilesh.github.io%2Fcrossport-0E7490)](https://itsakilesh.github.io/crossport/)

<p align="center">
  <img src="docs/progress.svg" alt="Crossport progress: 8 of 11 milestones done" width="880">
</p>

<sub>Progress is generated from [docs/progress.json](docs/progress.json) by `python tools/gen_progress.py`.
Each cell is one roadmap task; the full list is in [docs/ROADMAP.md](docs/ROADMAP.md).
Milestones differ greatly in size; the graphics and toolkit milestones are the largest. See
"Beyond Milestone 10" in the roadmap.</sub>

Crossport takes an existing Linux AppImage and turns it into a native Windows application by
translating the executable format and the operating system interface, not the machine code. The app
runs at full speed, uses a normal amount of memory, and looks and behaves like any other program on
the machine.

If you also wish desktop software felt lighter, a star on the repo is the nicest encouragement.

## Why this exists

Cross-platform desktop software has quietly converged on one answer: ship a copy of Chromium with
every app. Electron and similar frameworks made portability easy, but users pay for it in memory,
disk space, startup time, battery life, and apps that never quite feel at home on their OS. A chat
client should not need the footprint of a web browser.

Developers choose Electron not because they want a browser in their app, but because building and
maintaining truly native apps for Linux, Windows, and macOS is expensive. Crossport attacks that
cost directly. The goal is near-native applications that run across platforms, without making every
developer pay the Chromium tax for portability.

## The idea

AppImage already proved that a Linux app can be packaged once and run on almost every distribution.
Crossport extends that idea across operating systems using **static binary translation**:

1. Take an existing AppImage.
2. Convert its ELF binaries into native Windows PE executables and DLLs.
3. Replace the small set of host-provided Linux libraries (glibc, graphics, display server) with
   shims implemented on Win32.
4. Produce a Windows-native bundle that the Windows loader runs directly.

The AppImage and its target run the same architecture (x86-64 for Windows, aarch64 for Apple silicon), so
the application's machine code executes as is. Crossport translates the **binary format** and the
**operating system interface**. Nothing is interpreted, emulated, or virtualized at runtime. That is why each
target platform has its own distribution; see [One project, one distribution per platform](#one-project-one-distribution-per-platform).

This is the same principle used by AnyPS5 (relinking console executables into native formats) and,
in the opposite direction, by Wine.

## How it works

```
AppImage
  | 1. Unpack: locate the SquashFS payload, extract the AppDir
  v
AppDir (ELF executable + bundled .so files)
  | 2. Analyze: build the dependency graph, classify each library
  |      bundled -> translate
  |      host    -> replace with a Crossport shim
  v
  | 3. Relink: each ELF object becomes a PE image (.exe / .dll)
  | 4. Rewrite: syscall sites and FS-relative TLS accesses
  | 5. Bind: resolve imports against translated DLLs and shims
  v
Windows-native bundle (.exe + DLLs + data)
```

See [docs/DESIGN.md](docs/DESIGN.md) for the technical design.

## What you get

Crossport is built in milestones, each with an exit criterion that a test can check. The full list
lives in [docs/ROADMAP.md](docs/ROADMAP.md).

- [x] **Milestone 0:** verification harness (Windows CI and a Linux-versus-Windows differential test)
- [x] **Milestone 1:** translate a dynamically linked "hello world"
- [x] **Milestone 2:** shared libraries relinked into DLLs
- [x] **Milestone 3:** thread-local storage and threads
- [x] **Milestone 4:** a corpus of command-line AppImages (Lua, SQLite, jq)
- [x] **Milestone 5:** Vulkan rendering in a window
- [x] **Milestone 6:** graphics core (X11 in process, OpenGL and EGL, SDL2 apps)
- [x] **Milestone 7:** real Qt and GTK applications (KeePassXC and gedit)
- [ ] **Milestone 8:** everyday use (installer, launcher, release workflow, optional signing and update check built; blocked on a signing certificate and a run on a clean machine)
- [ ] **Milestone 9:** hardening and breadth (in progress: fuzzing in CI and a growing corpus; performance report and a 50-app corpus to come)
- [ ] **Milestone 10:** the macOS distribution for Apple silicon, translating aarch64 AppImages (planned; needs Apple hardware)

## Contents

- [Why this exists](#why-this-exists)
- [The idea](#the-idea)
- [How it works](#how-it-works)
- [One project, one distribution per platform](#one-project-one-distribution-per-platform)
- [Scope](#scope)
- [Status](#status)
- [Use Crossport on Windows](#use-crossport-on-windows)
- [Run the test harness](#run-the-test-harness)
- [Repository layout](#repository-layout)
- [Technologies used](#technologies-used)
- [Thanks](#thanks)
- [License](#license)
- [Why Crossport?](#why-crossport)

## One project, one distribution per platform

Crossport is a single project, but it is not a one-size-fits-all package. Each target platform gets its own
distribution, and each distribution translates the AppImages built for that platform's own architecture:

| Distribution | Translates | Status |
|---|---|---|
| Windows, x86-64 | x86-64 AppImages into Windows PE files, keeping the machine code | Under way (Milestones 0 to 9) |
| macOS, Apple silicon | aarch64 AppImages into Mach-O arm64 files, natively | Planned (Milestone 10) |

There is no universal download, no fat bundle and no emulation (Rosetta 2 is not used). An application that
wants to reach both platforms publishes an x86-64 AppImage and an aarch64 AppImage, and each distribution
converts the one that matches it. The guide below, "Use Crossport on Windows", is for the Windows
distribution.

## Scope

**In scope (first):** ahead-of-time compiled x86-64 Linux applications distributed as AppImages,
starting with command-line tools, then Vulkan and GUI applications.

**Out of scope (for now):**

- Apps that generate machine code at runtime (JIT compilers such as V8, LuaJIT, the JVM). This
  includes Electron apps themselves. Crossport is not a way to run Electron apps elsewhere; it is a
  way to make Electron unnecessary for portability.
- Non-x86-64 targets such as Windows on ARM.
- macOS on Apple silicon is planned as Milestone 10, once the Windows path is proven. It is a separate
  distribution that translates aarch64 AppImages natively; see "One project, one distribution per platform".

## Status

Early, at version 0.7.27. Milestones 0 to 7 meet their exit criteria. Milestone 8 (everyday use) is built but
blocked on a signing certificate and a run on a clean machine, Milestone 9 (corpus growth and hardening) is in
progress, and Milestone 10 (macOS) needs Apple hardware.

What runs today:

- Real AppImages of Lua, SQLite and jq are unpacked, translated and match their Linux output byte for byte on all
  45 test invocations. `crossport convert` turns an AppImage into a runnable bundle in one step.
- Vulkan programs render and present through the Windows Vulkan loader. An unmodified Linux SDL2 (X11 driver) opens a
  window, draws and receives input, and OpenGL (GLX) and EGL programs, including OpenGL ES 2, render the same pixels
  as on Linux, all on an in-process X11 with no X server. The clipboard works for text.
- KeePassXC (Qt 6) and gedit (GTK 3) show their windows and take input; CI checks that the window has drawn contents.
- Stock Linux programs run translated: GNU coreutils, grep, sed, find, tar, bash, dash, zsh, make, perl, git and
  openssl, among others. The shim has a POSIX and GNU regex engine, local time zones with daylight saving, long
  double math, wide-string conversions, the `fts` directory walk and barriers, POSIX timers, complex math, run-time module loading (Ruby loads its C extensions) and `fork`, which is a
  copy-on-write process clone (0.7.18 to 0.7.27). `fish` and Graphviz `dot` translate.

**Compatibility survey (development corpus).** Of the 488 dynamically linked programs in Ubuntu's `/usr/bin`, 439 (90%) translate and
372 (76%) match Linux's `--version` output (33 more differ only in how the program name is shown, 28 differ in behaviour). We used this survey
and the sweep below to find and fix defects, so they show how far development got; they are not an estimate for programs we have never seen.
A "match" is one `--version` run with the same output and exit code, not proof that the program is fully supported.

**Independent holdout.** To measure that gap, 244 programs from other packages were chosen by a rule committed before any candidate was listed
and run with the same harness. 198 (81%) translate, 130 (53%) match Linux byte for byte and 161 (66%) match after normalizing the program's own
path in its output. Ahead-of-time translation of one program takes a median of 46 ms. The method, the rule and the raw results are described in the
paper (not yet published).

**Application sweep.** `tools/appsweep` runs real programs on Linux (in WSL) and translated on Windows and compares
standard output, standard error, exit code and every file written. The latest sweep (interpreters, shells, cmake,
gnuplot, archive and terminal tools) gives 163 of 169 selected invocations over 133 programs matching Linux (a workload-level result, not a general
compatibility rate). Four invocations differ (`rsync` copies correctly but exits 16 because cross-process signals are not delivered, `cmake` cannot find its root
directory because the sweep layout lacks a `bin` path, ImageMagick `convert` with an `xc:` pseudo-image) and the two `ffmpeg`
invocations do not translate, because it needs 128-bit float math. About 160 X11 client
functions are stubbed as "not available" so `convert`, `gnuplot` and `ffmpeg`-class programs can start. Known gaps:
asynchronous signals, 128-bit float math, the rest of the X11 client library, and only the forking thread exists in a
`fork` child.

What is not done: sound, D-Bus dialogs and the clipboard for toolkit applications, and the first signed
release; see docs/ROADMAP.md and [CHANGELOG.md](CHANGELOG.md).

The verification harness came first so every step has fast, objective feedback: a `difftest` runner
records a program's exit code, stdout and stderr, and CI compares the Linux run against the Windows
run.

## Use Crossport on Windows

There is no signed download yet (that is Milestone 8), so for now you build Crossport yourself. The next section
builds a normal Windows installer; the sections after it use the command line directly. Either way, you build the
two pieces once and then convert each AppImage you want to run. Everything stays in folders you choose: nothing is
installed system-wide, no registry keys are written and no administrator rights are needed.

### What works today

| Kind of AppImage | Status |
|---|---|
| Command-line tools (the corpus has Lua, SQLite and jq; 439 of 488 stock `/usr/bin` programs translate) | Works. Output matches Linux byte for byte for the corpus; 372 of the 488 match in the survey. `fork` works as a process clone, but asynchronous signals are not done. |
| C++ programs that use exceptions, threads, sockets, pipes or child processes | Works in the test corpus. |
| Vulkan programs (offscreen and in a window) | Works. Needs a Windows Vulkan driver. |
| SDL2 programs using the X11 driver (windows, software drawing, keyboard, mouse) | Works for the test programs. |
| OpenGL (GLX) and EGL programs, including OpenGL ES 2 | Works for the test programs. Needs an OpenGL driver. |
| Programs that talk over Unix-domain sockets (a D-Bus client, a local server and client) | Works in the test corpus. There is no session bus to connect to, so such programs fail cleanly with ENOENT. |
| Qt and GTK applications | **Partly.** KeePassXC (Qt 6) shows its window and takes the keyboard and mouse; gedit (GTK 3) shows its window and takes typed text; there is no D-Bus session bus, and dialogs and the clipboard are not done. Try `coverage` first. |
| Anything that draws text through X fonts or fontconfig, or uses sound | Not yet. Sound libraries are not provided, so audio is silent when they are stubbed. |
| Electron, the JVM and other apps that generate machine code at run time | Out of scope. |

Most graphical AppImages in the wild are Qt, GTK or Electron, so **many will not run yet.** Command-line
tools and SDL2, Vulkan and OpenGL programs are the ones to try.

### What you need

To run a converted app: Windows 10 or 11, 64-bit. The converted folder is self-contained (no Visual C++
redistributable, no Linux layer). Graphics programs also need the matching driver: a Vulkan driver (installed
with most GPU drivers) for Vulkan, and an OpenGL driver for OpenGL and EGL. See
[Graphics programs](#graphics-programs).

To build Crossport you also need:

- [Git](https://git-scm.com/download/win) (it includes Git Bash, which runs the build script)
- [Rust](https://rustup.rs) (the stable toolchain)
- A 64-bit mingw-w64 `gcc` on your `PATH`, for example from [WinLibs](https://winlibs.com) or MSYS2 (UCRT).
  `gcc --version` should mention `x86_64-w64-mingw32`.
- Python 3

### Install (build from source)

In Git Bash:

```bash
git clone https://github.com/ItsAkilesh/crossport.git
cd crossport

# 1. The translator (a few minutes the first time)
cargo build --release --locked --manifest-path translator/Cargo.toml

# 2. The shim: the Linux system interface, implemented on Windows (several minutes)
bash tools/build-shim.sh
```

That produces the two files you need:

- `translator/target/release/crossport.exe`
- `build/shim/crossport_libc.dll`

Optionally copy them to a folder of your own, for example `%LOCALAPPDATA%\Crossport`, and add that folder to
your `PATH`. The rest of this guide writes `crossport` for the translator and `crossport_libc.dll` for the
shim, so use their full paths if you did not do that.

### Install Crossport with the installer

`installer/` builds `Crossport-Setup.exe`, a wizard (welcome, licence, folder, options, progress, finish) that installs
Crossport itself, and `crossport-open.exe`, the launcher that turns an AppImage into an installed Windows app.
After the two build steps above (translator and shim), in Git Bash:

```bash
bash installer/package.sh build/installer
```

<p>
  <img src="docs/images/setup-1-welcome.png" alt="Crossport Setup: welcome page" width="31%">
  <img src="docs/images/setup-3-folder.png" alt="Crossport Setup: install folder page" width="31%">
  <img src="docs/images/setup-4-options.png" alt="Crossport Setup: options page" width="31%">
</p>

Run `build/installer/Crossport-Setup.exe`. It installs the translator, the shim and the launcher into
`Program Files\Crossport` (or a folder you pick, or your own account with "Install for me only", which needs no
administrator permission). Options: Start menu and desktop shortcuts, adding the folder to `PATH`, and opening
`.AppImage` files with Crossport (on by default). It adds an entry to Apps and features that removes everything it
installed. No apps or settings come with it.

Then download any x86-64 AppImage and double-click it. Windows 10 and 11 keep the default app per file type in a
protected setting that programs cannot change, so the first time, choose **Crossport** in the "How do you want to open
this file" box and select **Always** (or use Open with). The launcher then shows a small wizard:

1. the app's name and icon (read from the AppImage) and an editable name;
2. an install folder, `Program Files\Crossport\<app name>` by default with a Browse button, or a folder in your own
   account (no administrator permission);
3. Start menu and desktop shortcuts;
4. a progress page while it converts the app;
5. a result page, with a button to start the app now.

<p>
  <img src="docs/images/lua-1-name.png" alt="Launcher: name page" width="31%">
  <img src="docs/images/lua-3-shortcuts.png" alt="Launcher: shortcuts page" width="31%">
  <img src="docs/images/lua-5-result.png" alt="Launcher: installed" width="31%">
</p>

Administrator permission is requested only when the chosen folder needs it. Each app gets its own entry in Apps and
features and its own `uninstall.exe`, so removing Crossport never breaks an installed app. If an app cannot be
converted (a missing library, a program that is not position independent, raw system calls) the last page lists what
is unsupported and what to try, and nothing is left behind. VLC 3.0.11 stops this way today (its program is not
position independent), and KeePassXC reports its missing libraries.

When an app cannot be converted, the last page says why (here VLC 3.0.11):

<img src="docs/images/vlc-5-result.png" alt="Launcher: this app cannot be converted yet" width="48%">

Both programs also run without a window for scripts and tests:

```bash
Crossport-Setup.exe --silent --user --dir C:/Tools/Crossport --path
crossport-open.exe MyApp.AppImage --silent --user --desktop
crossport-open.exe --uninstall "C:/Tools/Crossport/MyApp" --quiet
```

The runtime pack (Linux libraries such as libstdc++ that AppImages expect from their host) is optional at build time:
`installer/package.sh build/installer --runtime <folder>` takes the output of `tools/runtime/fetch_pack.py`. When it
is given, the pack goes inside `Crossport-Setup.exe`, is installed in `<install folder>\runtime` and is passed to every
conversion by the launcher. The script also writes `SHA256SUMS.txt` beside the installer.

**Releases.** Pushing a tag `vMAJOR.MINOR.PATCH` runs `.github/workflows/release.yml`, which builds everything, packs
the installer with the runtime pack and publishes `Crossport-Setup.exe` and its SHA-256 checksum to a GitHub release.
The programs are Authenticode signed only when the maintainer has provided a certificate as a repository secret;
otherwise the release says it is unsigned and SmartScreen may warn about it. Windows also draws the wizard
bitmap-scaled on high-DPI screens for now. See [docs/RELEASING.md](docs/RELEASING.md) for how to cut a release and
provide the signing secrets.

**Updates.** Crossport never checks for updates by itself. `Crossport-Setup.exe --check-update` (or
`crossport-open.exe --check-update`) asks GitHub once for the latest release and, if it is newer, offers to open its
download page in your browser; `--quiet` only prints and exits with 10 when an update exists.

### Convert an AppImage and run it

Download an x86-64 Linux AppImage from the project that makes it, then convert it into a new, empty folder:

```bash
crossport convert MyApp-x86_64.AppImage --shim crossport_libc.dll --out C:/Apps/MyApp
```

`convert` unpacks the AppImage, translates its program and every bundled library into Windows files, copies
the shim next to them and writes a small `crossport.env` file holding the variables the AppImage's launcher
script would have set. When it finishes, the folder looks like this:

```
C:/Apps/MyApp/
  myapp.exe              the translated program (named after the AppImage's program)
  *.dll                  its translated libraries
  crossport_libc.dll     the shim
  crossport.env          environment for the program (APPDIR and the like)
  appdir/                the unpacked AppImage: data files, plugins, icons
```

Run `myapp.exe` from that folder (double-click it, or start it from a terminal to see its output). The
folder can be moved as a whole. To start it from the Start menu or the desktop, make a shortcut to the
`.exe` yourself, or use the installer above, whose launcher does this for you.

Conversion prints what it did. Two lines are worth reading:

- `program: ...` is the file the AppImage runs. If it starts through a shell script, Crossport takes the
  program from the `Exec=` line of the AppImage's desktop file.
- `N symbols nobody provides are bound to a stub that returns 0` appears only with `--stub-missing` (below).

### When conversion stops or the app misbehaves

| You see | What it means and what to do |
|---|---|
| `crossport: library libfoo.so.1 was not found` | The AppImage expects a library from its Linux host that it does not bundle (libstdc++ is a common one). Put Linux copies of such libraries in a folder and pass `--runtime <folder>` (repeatable), or add `--stub-missing`. |
| `--stub-missing` was used and the app starts but behaves oddly | A stubbed library or function returns 0 (null, false, empty) if it is called, without any error. The list the translator printed is the first place to look. The flag is a way to get a program running that never really needs the missing piece (a sound library it does not use, for example). |
| The translator reports symbols that no module and no shim provides | The shim does not implement some function the program uses. Run `crossport coverage` (see below) and open an issue with the list. |
| `crossport: access violation at myapp.exe+0x1234, reading 0x0` followed by `from ...` lines | The program crashed. The first line names the module, offset and kind of fault; the lines below are a rough call trail. Include them in a bug report. `python tools/ci/symbolize.py` turns offsets inside `crossport_libc.dll` into function names (it needs `nm` and `objdump` from mingw-w64). |
| A window opens but stays blank, or OpenGL or Vulkan setup fails | See [Graphics programs](#graphics-programs). |
| It runs on Linux but not here | The test harness below is how Crossport compares the two; a failing case is a useful bug report. |

To see how well Crossport covers an AppImage before converting it, unpack it and ask for a coverage report:

```bash
crossport unpack MyApp-x86_64.AppImage --out C:/Apps/MyApp-unpacked
crossport coverage --shim crossport_libc.dll --appdir C:/Apps/MyApp-unpacked --allow-missing C:/Apps/MyApp-unpacked/usr/bin/myapp
```

The report counts the C library functions the program and its libraries use against the ones the shim
implements. A program that uses functions the shim lacks will not translate in strict mode.

### Graphics programs

- **Vulkan** programs use the Vulkan driver that comes with your graphics card driver (`vulkan-1.dll`).
- **OpenGL and EGL** programs use the OpenGL driver of your graphics card (`opengl32.dll`).
- On a machine with no graphics driver (a virtual machine or a CI runner), the test suite uses a software
  renderer: the pinned Mesa build described in `tools/ci/install-opengl-windows.sh` provides `opengl32.dll`
  and `libgallium_wgl.dll`. Putting those two files next to the program's `.exe` makes it use them.
  Setting `GALLIUM_DRIVER=llvmpipe` selects Mesa's CPU renderer.
- Every window the program creates is an ordinary Windows window, and keyboard and mouse input arrive as
  X11 events, so SDL2 and similar libraries see the input they expect.

### Update and remove

- **Update:** `git pull`, then repeat the two build commands, then convert the AppImage again. A converted
  folder embeds the shim it was built with, so existing folders keep working but do not get fixes until you
  convert them again.
- **Remove:** delete the converted folder, the `crossport` clone and any folder you copied the tools to.
  Crossport itself writes nothing elsewhere. A converted application may of course keep its own settings and
  data where it chooses, as it would on Linux (under the home directory the shim reports).

### A note on licences

A converted folder contains the application's own code, translated, together with Crossport's shim (MIT).
The application's licence still applies to its part, so check it before sharing a converted copy. Crossport
does not host or distribute anyone's applications.

## Run the test harness

You need [Rust](https://rustup.rs), a C compiler (`gcc`) and a bash shell. On Windows, Git Bash and
a mingw-w64 `gcc` work.

```bash
git clone https://github.com/ItsAkilesh/crossport.git
cd crossport

# Unit tests for the runner
cargo test --manifest-path tools/difftest/Cargo.toml

# Build the "hello" corpus case natively and record its result
tools/run-case.sh hello linux      # or: tools/run-case.sh hello windows

# Compare two recorded results (exit code 0 means identical)
tools/difftest/target/release/difftest compare results/hello-linux.json results/hello-windows.json
```

CI runs the same steps on Linux and Windows and fails the build if the two results differ.

To translate the dynamically linked `hello_dyn` case on Windows, take the ELF that the Linux CI job
uploads (artifact `elf-corpus`), place it under `build/elf/` (so the program is `build/elf/hello_dyn/hello_dyn`), then:

```bash
tools/run-translated.sh hello_dyn     # builds the shim, translates, runs, records the result
```

To convert a whole AppImage in one step (unpack, translate its program and libraries, and write the
environment file the program needs), give `convert` the image, the shim and an empty output directory:

```bash
translator/target/release/crossport convert app.AppImage --shim build/shim/crossport_libc.dll --out build/app
build/app/app.exe        # the unpacked AppDir is in build/app/appdir
```

When the AppImage starts through a shell script, the program is taken from the `Exec=` line of its
desktop file. Libraries the AppImage expects from its host (libstdc++ and similar) can be supplied with
`--runtime <dir>`, a directory of Linux copies of them. A program that opens plugins with `dlopen` (Qt and GTK
programs do) needs `--plugin-dir <dir>` on `translate`; `convert` also scans the AppDir's `usr/plugins`.
The same holds for any module a program opens by a name it only builds at run time, such as the C extensions of a
language runtime (Ruby's `monitor.so`, `etc.so`, `stringio.so` under `/usr/lib/x86_64-linux-gnu/ruby/<version>`): copy the
`.so` files you expect it to load into one directory, put the libraries they need in a `--lib-dir`, and pass that directory
with `--plugin-dir`. Each becomes `<name>.so.dll` beside the executable, and `dlopen("any/dir/name.so")` finds it by its base name.
A module that was not translated this way fails with "cannot open shared object file". Name each file once: the bundle is flat.

You can also drive the translator directly:

```bash
translator/target/release/crossport analyze build/elf/hello_dyn/hello_dyn
translator/target/release/crossport translate build/elf/two_libs/two_libs --shim build/shim/crossport_libc.dll --lib-dir build/elf/two_libs --out build/bundle/two_libs
```

## Repository layout

| Path | Contents |
|---|---|
| `translator/` | AppImage unpacker, ELF analyzer, ELF-to-PE relinker, instruction rewriter |
| `shim/` | Linux ABI implemented on Win32 (libc, pthreads, Xlib and xcb, OpenGL, EGL, Vulkan) |
| `tests/corpus/` | Test applications and differential test definitions |
| `installer/` | The Windows setup wizard, the AppImage launcher (`crossport-open.exe`) and their install, uninstall and registry code |
| `tools/` | The `difftest` runner, corpus scripts, coverage dashboard (planned) |
| `third_party/` | Pinned Khronos registries (Vulkan, OpenGL) used to generate the shim's entry points |
| `site/` | The project page ([itsakilesh.github.io/crossport](https://itsakilesh.github.io/crossport/)): Vite, React, three.js and Glisse, built and deployed by `.github/workflows/site.yml` |
| `docs/` | Design, roadmap and logo |
| `CHANGELOG.md` | Versions and what changed |

## Technologies used

- [Rust](https://www.rust-lang.org) for the translator and tooling, with [object](https://crates.io/crates/object) for reading ELF and [serde](https://serde.rs) for result files
- [GitHub Actions](https://docs.github.com/actions) for the Linux and Windows runners
- C (`gcc` / mingw-w64) for the test corpus and the libc shim
- [iced-x86](https://crates.io/crates/iced-x86) to decode and re-encode the instructions that touch thread-local storage

## Thanks

- **AnyPS5:** relinks PS5 executables into native Linux/Windows formats and reimplements system
  libraries; the closest model for Crossport's method.
- **Wine:** the Windows ABI on Linux; the mirror image of Crossport's shim layer.
- **WSL1:** Linux syscalls translated inside the NT kernel.
- **Cygwin:** POSIX semantics on Win32, using the LP64 data model.
- **taviso/loadlibrary:** loads Windows DLLs into Linux processes with calling-convention thunks.
- **Cosmopolitan / APE:** single binaries that run natively on multiple operating systems.
- **AppImage:** for making "build once, run anywhere on Linux" a solved problem.

## License

[MIT](LICENSE). Use it, fork it, make it yours.

## Why Crossport?

### Why this exists

Electron won because it made one codebase run everywhere, not because anyone loves it. The cost
lands on every user, every day, in memory and battery. I want the same reach without the browser:
apps that start instantly, sip memory and feel native. Building the app once for Linux and
translating it is a path to that.

### Who this is for

- **Users** who are tired of apps that cost more RAM than the work they do.
- **Developers** who want to ship on Windows without maintaining a second native codebase or a
  bundled browser.
- **Systems tinkerers** who enjoy ELF, PE, loaders and ABIs and want to see how far static
  translation can go.

It is probably not for you if your app depends on a JIT, targets ARM, or needs macOS today. Those
are outside the first phases.

### Why the name

A *port* is what you do when you move software to another platform, and a port is also where two
things connect. Crossport is both: it carries an app across to another operating system, and the
logo shows the idea, a Linux plug sliding into a Windows socket. The name is a working one and may
change.
