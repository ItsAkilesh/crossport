/*
 * File: site/src/content/distributions.ts
 * Purpose: The per-platform distributions, install steps and honest limits shown on the page
 * Author: Akilesh
 * Date: 2026-12-02
 *
 * Mirrors README.md ("One project, one distribution per platform", "Use Crossport on Windows") and
 * docs/DESIGN.md section 6; when those change, change this.
 */

export interface Distribution {
  readonly id: string;
  readonly platform: string;
  readonly translates: string;
  readonly status: string;
  readonly isAvailable: boolean;
}

export const DISTRIBUTIONS: readonly Distribution[] = [
  {
    id: "windows",
    platform: "Windows, x86-64",
    translates: "x86-64 AppImages into Windows PE files, keeping the machine code",
    status: "Under way: Milestones 0 to 9",
    isAvailable: true,
  },
  {
    id: "macos",
    platform: "macOS, Apple silicon",
    translates: "aarch64 AppImages into Mach-O arm64 files, natively",
    status: "Planned: Milestone 10",
    isAvailable: false,
  },
];

export interface InstallStep {
  readonly title: string;
  readonly command: string;
}

export const INSTALL_STEPS: readonly InstallStep[] = [
  { title: "Get the source", command: "git clone https://github.com/ItsAkilesh/crossport.git\ncd crossport" },
  { title: "Build the translator", command: "cargo build --release --locked --manifest-path translator/Cargo.toml" },
  { title: "Build the shim", command: "bash tools/build-shim.sh" },
  {
    title: "Convert an AppImage",
    command:
      "translator/target/release/crossport convert MyApp.AppImage --shim build/shim/crossport_libc.dll --out C:/Apps/MyApp",
  },
];

export const REQUIREMENTS: readonly string[] = [
  "Windows 10 or 11, 64-bit",
  "Git (it includes Git Bash)",
  "Rust, the stable toolchain",
  "A 64-bit mingw-w64 gcc on your PATH",
  "Python 3",
];

export const LIMITS: readonly string[] = [
  "KeePassXC (Qt 6) and gedit (GTK 3) show their windows and take input, but there is no D-Bus session bus, and dialogs and the clipboard for toolkit applications are not done.",
  "Sound is not done. The clipboard works for text. fork works as a process clone, but asynchronous signals, 128-bit float math (ffmpeg needs it) and the rest of the X11 client library are not done.",
  "Programs that make raw Linux system calls (rare outside the C library) are not translated; the translator warns about them.",
  "Electron, the JVM and other programs that generate machine code at run time are out of scope.",
  "A setup wizard and an AppImage launcher exist and a tagged release publishes them with a SHA-256 checksum, signed when a certificate is configured; no release has been cut yet, so for now you build Crossport once (installer/package.sh), then double-click AppImages or convert them by command. Updates are checked only when you ask (--check-update).",
];

export const AUTHOR_NAME = "Akilesh Srinivasa Kumar";

export const REPOSITORY_URL = "https://github.com/ItsAkilesh/crossport";
