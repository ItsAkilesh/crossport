/*
 * File: site/src/content/updates.ts
 * Purpose: The latest changes and the installer screenshots shown on the page, taken from CHANGELOG.md, docs/ROADMAP.md and installer/README.md
 * Author: Akilesh
 * Date: 2026-12-02
 *
 * Mirrors CHANGELOG.md (0.7.5 to 0.7.27 and the installer entry); when those change, change this. The screenshots
 * are the ones in docs/images, copied to public/screens, including the gedit window.
 */

export interface Update {
  readonly version: string;
  readonly title: string;
  readonly summary: string;
}

export const UPDATES: readonly Update[] = [
  {
    version: "0.7.31",
    title: "Ctrl-C reaches the program",
    summary:
      "Ctrl-C, Ctrl-Break, closing the console and shutdown arrive as SIGINT, SIGQUIT, SIGHUP and SIGTERM. A program with a handler runs it, an ignoring one carries on, and one with the default action ends with status 130, as a shell reports.",
  },
  {
    version: "0.7.30",
    title: "Signal masks and interrupted calls",
    summary:
      "Blocked signals wait until they are released, sigaction's mask and flags apply, and a handler that runs during sleep, poll, read or waitpid makes the call fail with EINTR, or restart with SA_RESTART. sigsuspend, pause and sigwait work.",
  },
  {
    version: "0.7.29",
    title: "ffmpeg runs: quad-precision math, CPU affinity and the program's own path",
    summary:
      "The _Float128 math functions and the long double complex functions exist, sched_getaffinity works, and a program can open the path it was started by, which cmake uses to find its data. All 169 invocations in the application sweep now match Linux.",
  },
  {
    version: "0.7.28",
    title: "Signals between a process and its forked children",
    summary:
      "kill now runs the target's handler, ignores the signal, or applies its default action, instead of ending the process. rsync's local copy matches Linux and exits 0. Forked children draw random bytes from a generator seeded by their parent, because Windows ends a clone of a clone that calls its own.",
  },
  {
    version: "0.7.27",
    title: "Graphviz dot translates",
    summary:
      "The shim provides _rtld_global_ro, the glibc loader's read-only data object, with the fields the staged libraries read.",
  },
  {
    version: "0.7.26",
    title: "fork, POSIX timers and run-time modules",
    summary:
      "fork works as a copy-on-write clone of the process, with spawns made by the child routed through the parent, so rsync and ifne get past fork. POSIX timers (timer_create and its relatives) exist. dlopen finds translated modules beside a program, which lets Ruby load its C extensions.",
  },
  {
    version: "0.7.25",
    title: "Overlapping thread-local accesses",
    summary:
      "Code such as ++variable on a thread-local variable compiles to a load and a store a few bytes apart. The translator now merges the overlapping groups into one stub when that is safe, instead of stopping, and fish translates.",
  },
  {
    version: "0.7.24",
    title: "Programs that link the whole X11 client library start",
    summary:
      "About 160 Xlib, XRender, XFixes, XInput2, XRandR, XShm, Xdbe, Xcursor and Xrm functions the shim lacks are bound to stubs that report not available, and extension queries answer False. ImageMagick convert, gnuplot and ffmpeg take their non-X paths when run headless. Also more small C library functions.",
  },
  {
    version: "0.7.23",
    title: "Long double math, fts, barriers and wide conversions",
    summary:
      "The fourth application sweep (interpreters, shells, cmake, gnuplot, archive and terminal tools) found more missing functions, and they now exist: about fifty long double math functions, the wcstol family and wcstod, POSIX barriers, preadv and pwritev, and the fts directory walk in glibc's layout. Of 171 invocations, 154 match Linux, 7 differ and 10 programs do not translate.",
  },
  {
    version: "0.7.22",
    title: "Local time zones, and a bound on zero-filled memory",
    summary:
      "localtime, mktime, ctime and tzset used UTC for every program. The zone now follows TZ as glibc does, or the Windows time zone with its daylight saving rules, so a translated date prints local time. The translator also bounds a module's zero-filled part at 64 MiB after the fuzzer found a tiny file that demanded 2.6 GB.",
  },
  {
    version: "0.7.21",
    title: "C++ locales and the wide printf family",
    summary:
      "locale_t now has glibc's layout, so C++ programs that convert case through std::ctype work. printf formats wide strings and long doubles, swprintf and its relatives exist, and getopt_long_only matches GNU as. A third sweep of binutils, compressors, XML, PDF and image tools matches Linux on 135 of 140 invocations.",
  },
  {
    version: "0.7.20",
    title: "glibc's option messages",
    summary:
      "getopt prints glibc's messages for unknown, ambiguous and incomplete options, which fixed 13 programs in the survey. Exit statuses keep their low eight bits, the environment table ends at the first NULL entry, and fopencookie works.",
  },
  {
    version: "0.7.19",
    title: "Stock GNU Make, bash, perl, git and openssl run",
    summary:
      "A successful open no longer leaves errno set to EMFILE, statx exists, and semaphores, timed locks and many small calls were added. A second sweep of 105 invocations matches Linux on 100. Remaining gaps: fork, the X11 client library for ffmpeg and ImageMagick, and a glibc loader data symbol.",
  },
  {
    version: "0.7.18",
    title: "A real regex engine, and a survey of 488 programs",
    summary:
      "POSIX and GNU regular expressions replace a stub that always failed, checked against glibc on 100 patterns. A survey of Ubuntu's dynamically linked /usr/bin programs drove the missing functions: the group and password databases, alarm, tmpfile, obstacks and more. Stock grep, sed, find, tar, diff and sort run translated.",
  },
  {
    version: "0.7.15",
    title: "gedit (GTK 3) runs and takes typing",
    summary:
      "A GTK application now starts: gedit 51.0 draws its window with the GTK theme and shows what you type. It needed JuNest AppImages and packed relocations in the translator, the AppDir standing in for the system root, stood-in X extension libraries, XInitImage, dlsym over every module, an 8 MiB committed stack and scan codes for injected keys. D-Bus, dialogs and the clipboard are not done.",
  },
  {
    version: "0.7.13",
    title: "Unix-domain sockets for D-Bus",
    summary:
      "Unix sockets map /run paths and abstract names onto Windows files, socketpair is a real pair of sockets, and peer credentials and poll, select and epoll work, so libdbus can connect to a session bus or fail with the right error when there is none. Descriptor passing is refused.",
  },
  {
    version: "0.7.10",
    title: "A check that the window has contents",
    summary:
      "A debug switch makes the in-process X11 save each window's pixels as pictures, and the KeePassXC start test now fails if no window of a useful size has drawn contents. CI keeps the pictures, so a person can look at what the test saw.",
  },
  {
    version: "0.7.9",
    title: "Indirect functions, and PNG icons without CRC errors",
    summary:
      "Functions that a library picks at load time (GNU indirect functions, which Ubuntu's zlib uses for crc32) now resolve to the chosen implementation. Before, every checksum was wrong and KeePassXC's PNG icons failed with IHDR: CRC error.",
  },
  {
    version: "0.7.8",
    title: "XKB: Qt finds its keyboard",
    summary:
      "The in-process X server has the XKEYBOARD extension. Qt's xcb platform finds it, reads a US keymap through libxkbcommon-x11, and is told when Shift, Caps Lock, Control or Alt change, so keys make the right text. Checked against a real X server by the xkb_requests test.",
  },
  {
    version: "0.7.7",
    title: "KeePassXC shows its window",
    summary:
      "KeePassXC 2.8.0 (Qt 6) runs translated: Qt's xcb platform paints the main window and a dialog, with text, icons and menus, on the in-process X11, and the keyboard and mouse reach it. Still open for Qt: icon themes beyond the built-in ones, auto-type, a check that the window's contents are right, and GTK.",
  },
  {
    version: "0.7.6",
    title: "A real Qt application starts",
    summary:
      "KeePassXC 2.8.0 (153 modules with its plugins) starts on Windows, brings up Qt's xcb platform and answers --version and --help as on Linux. Downloads of pinned files are retried on network failures.",
  },
  {
    version: "0.7.5",
    title: "The xcb requests a toolkit makes",
    summary:
      "About 100 xcb functions on top of the shim's windows, properties, pixel buffers and keyboard tables, checked against a real X server by the xcb_requests test.",
  },
  {
    version: "Installer",
    title: "A setup wizard and an AppImage launcher",
    summary:
      "installer/ builds crossport-setup, which installs Crossport, and crossport-open, which converts an AppImage into an installed Windows app. Not yet done: code signing, update checks, a release download, the runtime pack inside the installer.",
  },
];

export interface Screenshot {
  readonly file: string;
  readonly caption: string;
  readonly alt: string;
}

export const TOOLKIT_SCREENSHOTS: readonly Screenshot[] = [
  {
    file: "keepassxc-window.png",
    caption: "KeePassXC 2.8.0 (Qt 6) translated and running on Windows",
    alt: "The KeePassXC welcome window with its toolbar, menus and icons",
  },
  {
    file: "gedit-typing.png",
    caption: "gedit 51.0 (GTK 3) translated and running on Windows, after typing a line",
    alt: "The gedit window with the text hello from crossport typed in, and the document marked modified",
  },
];

export const SETUP_SCREENSHOTS: readonly Screenshot[] = [
  { file: "setup-1-welcome.png", caption: "Setup: welcome", alt: "Crossport Setup, welcome page" },
  { file: "setup-3-folder.png", caption: "Setup: install folder", alt: "Crossport Setup, install folder page" },
  { file: "setup-4-options.png", caption: "Setup: options", alt: "Crossport Setup, options page" },
];

export const LAUNCHER_SCREENSHOTS: readonly Screenshot[] = [
  { file: "lua-1-name.png", caption: "Launcher: name", alt: "Launcher, name page" },
  { file: "lua-3-shortcuts.png", caption: "Launcher: shortcuts", alt: "Launcher, shortcuts page" },
  { file: "lua-5-result.png", caption: "Launcher: installed", alt: "Launcher, app installed" },
  { file: "vlc-5-result.png", caption: "Launcher: an app that cannot be converted yet", alt: "Launcher, this app cannot be converted yet" },
];

export const INSTALLER_FACTS: readonly string[] = [
  "Setup installs the translator, the shim and the launcher to a folder you choose, with Start menu and desktop shortcuts, a PATH entry, the .AppImage association and an entry in Apps and features.",
  "The launcher reads the app's name and icon from the image, runs crossport convert, registers the app with its own uninstaller, and shows a readable report when an app is unsupported.",
  "An install is machine scope (all users) under Program Files or a folder you cannot write to, otherwise your own account; only machine scope asks for elevation.",
  "A failed conversion leaves no folder, registry key or shortcut behind, and an uninstall refuses to run while the app is open.",
  "Not code signed, and the wizard is not DPI aware yet, so Windows scales it.",
];
