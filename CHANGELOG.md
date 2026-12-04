# Changelog

Versioning: `0.<milestone>.<patch>` while Crossport is pre-1.0. The minor number is the roadmap milestone
being worked on. A feature commit that adds user-visible capability (a new flag, a new class of program
that runs) bumps the patch number; a fix does not. The version lives in `translator/Cargo.toml` and is
bumped in the same commit as the change. Releases are tagged by the maintainer, not by automation.

## Unreleased

## 0.7.31

- Ctrl-C and the other console signals are delivered (`shim/signal_console.c`): Ctrl-C as `SIGINT`, Ctrl-Break as `SIGQUIT`, closing the console window as `SIGHUP`, logoff and shutdown as `SIGTERM`. The default action ends the process with 128 plus the number (130 for Ctrl-C) instead of Windows' `0xC000013A`; an ignored signal is swallowed; a handler runs on a thread the shim makes and interrupts a blocking `sleep`, `poll` or `read` like any other signal from outside. `tools/ctrlc_check.py` starts the corpus case `ctrl_c` in a console of its own and types Ctrl-C for four cases (handler, ignore, default, a blocked read), and all four pass. The corpus runner has no console, so there the case only checks that the program runs.
- Known: `SIGSEGV` and `SIGPIPE` are not raised as signals, terminal modes (`termios`, `ISIG`) are not implemented, and only the main thread is interrupted.

## 0.7.30

- Signal masks: `sigprocmask`, `pthread_sigmask` and `sigsetmask` block signals, a blocked signal is pending until released (`sigpending`), and its handler runs inside the call that releases it. `sigaction` keeps its flags and mask: the action's mask and the signal itself are held back while the handler runs (`SA_NODEFER` lifts the second), and `SA_RESETHAND` restores the default. `sigsuspend`, `pause`, `sigwait`, `sigwaitinfo` and `sigtimedwait` work (`shim/signal_mask.c`). They replace stubs that accepted a mask and did nothing.
- `EINTR`: a handler that runs while the main thread is blocked interrupts the call (`shim/signal_block.c`). `sleep`, `usleep`, `nanosleep`, `clock_nanosleep`, `poll`, `ppoll`, `select`, `pause` and `sigsuspend` fail with `EINTR` and report the time left; `read` on a pipe, file or terminal and `waitpid` fail with `EINTR` unless the handler has `SA_RESTART`. `raise` of a signal with the default action now ends the process, as on Linux. The corpus case `signal_masks` checks 27 behaviours and matches Linux.
- Known: only the main thread is interrupted, socket reads and writes are not, and Ctrl-C is still not delivered.

## 0.7.29

- Quad-precision math: the 38 `f128` functions `ffmpeg` imports and their relatives (`shim/float128_math.c`), and `cabsl`, `cexpl`, `clogl`, `csinl`, `ccosl`, `csqrtl`, `cpowl` (`shim/complex_math.c`). The rounding functions are exact in quad precision; the others are computed in `long double`, so they are correct to 64 bits. A quad complex value is passed in memory, as a struct of two quads. The corpus case `float128_math` matches Linux, including the complex calls.
- `sched_getaffinity` and `sched_setaffinity`, and the two raw system calls `libnuma` makes (they return the byte count). They read and set the Windows process mask for the first 64 processors, and refuse a size that is not a multiple of eight bytes or an empty set, as the kernel does. They replace stubs; `ffmpeg` no longer prints the `libnuma` warning. The corpus case `sched_affinity` covers them.
- A program can open the path it was started by. `argv[0]` has no `.exe`, so it named no file and `cmake` could not find its data directory from it; the absolute `argv[0]` now maps to the executable. The corpus case `self_path` covers `stat`, `access`, `realpath` and `open` on it.
- Application sweep: all 169 invocations over 133 programs match Linux (164 before). `ffmpeg` translates and matches in both invocations. The sweep now stages ImageMagick's coders and configuration, so `convert xc:red` works, and lays `cmake` out as `<prefix>/bin` with `share/cmake-3.28` beside it, which is where `cmake` looks.
- `tools/gen-shim-def.py` exports the `QUAD1` and `QUAD2` macro families.

## 0.7.28

- Signals between a process and the processes it forked: `kill` delivers to the target's handler, to nothing when the signal is ignored, or to the default action, instead of ending the target with `TerminateProcess`. A pipe per forking process carries the signal numbers and a thread in the target runs the action (`shim/signal_mailbox.c`, design in `docs/DESIGN.md`). Parent to child and child to parent work; `SIGKILL` and processes outside the family are still ended. `waitpid` reports a child that exited with the default action of a signal the parent sent as killed by it. The corpus case `fork_signals` covers handlers, `SIG_IGN`, default actions, child to parent, a reaped child and `rsync`'s pattern.
- `rsync -a dir/ copy/` now copies the files and exits 0, matching Linux. Three defects stood in the way once the fork work let it get that far: `openat` from the root descriptor did not treat a drive name as a drive (`rsync` 3.2.8 changes directory by walking from `/`), `open` with `O_DIRECTORY` succeeded on a regular file instead of failing with `ENOTDIR`, and a clone of a clone was ended without a message by `BCryptGenRandom`, which `mkstemp` reaches through `/dev/urandom`. Forked children now draw random bytes from a ChaCha20 generator that their parent seeds (`shim/random_clone.c`). The corpus cases `fork_random` and `path_walk` cover them.
- Known: a handler runs on a helper thread, so a blocking call in the main thread is not interrupted with `EINTR`; `sigprocmask` and the `sigaction` mask are recorded and ignored.

- The jump-table and address-taken-label check no longer slows translation of large programs: its lookup of "is this address in a code range" is a binary search over merged, sorted ranges, not a scan of every range for each `lea` in the code. Translating `git`, `openssl` and `curl` took about three times as long with the linear scan as before the check existed, and about 1.3 times as long with the search. The output is unchanged.
- `getopt`, `getopt_long` and `getopt_long_only` accept an option string that starts with `-`: each non-option argument is returned in order as option 1 with the argument in `optarg`. GNU `as` collects its input files this way, so a translated `as` ignored its input and wrote an empty object file without an error; the sweep did not notice because the object file was excluded from the comparison. `tests/corpus/getopt_messages` has four cases for it, and `as` now writes a byte-identical object. The sweep no longer excludes the outputs of `as`, `ar`, `potrace` and `pngcrush` (all byte-identical).
- ELF symbol versions: the translator reads `DT_VERSYM` and binds an unversioned reference to the default definition, as the dynamic linker does, instead of silently taking the first definition of a name (libstdc++ defines `std::condition_variable::wait` in two versions). A name with two different default definitions is refused with an error. The survey is unchanged (439 translate, 372 match). Versioned references (`.gnu.version_r`) are still bound by name only.
- `sync_file_range` and `syncfs` flush the file instead of returning success without writing. `docs/COMPAT_STUBS.md` lists every function that succeeds without its effect, by what a program loses.
- Sockets work in a forked child: socket I/O, readiness, `dup`/`dup2` of a socket, `socketpair` and closing all work without Winsock there, and `dup`/`dup2` of a socket works outside fork too (it used to leave the new descriptor without socket state, so every later read or write failed with a stale `errno`). `rsync -a dir/ copy/` now copies the files correctly.
- Other calls fixed for a forked child: relative paths, `localtime` (the zone in force at fork time), `setlocale` and the exit path (no locale-aware string compares).
- A new corpus test in `tests/corpus/fork` per case above (socket pair, `dup2`, file calls, a pair made in a child, `localtime_r`, `exit()` with handlers).

- The thread-local rewrite no longer moves a group that a jump could land inside: branch targets are collected across all code ranges (a split cold block can jump back into another range), and so are the addresses a computed jump can reach, found from RIP-relative `lea` of a label or of a `switch` jump table (its offsets are read while they point into code). A first version of this refused every function with a computed jump; that stopped `fish`, `cmake` and `libgomp` from translating, so it was replaced. The survey is unchanged (439 translate, 372 match).

## 0.7.27

- Graphviz `dot` translates. The shim provides `_rtld_global_ro`, the glibc loader's read-only data object (`shim/rtld_global.c`), with the fields the staged libraries read set for this platform.

## 0.7.26

- `fork` works (`shim/fork.c`, `fork_proxy.c`, `fork_pipe.c`; design recorded in `docs/DESIGN.md`). The child is a copy-on-write clone of the parent process, and spawns made by the child
  are routed through the parent. `rsync` and `ifne` no longer stop at `fork: Function not implemented`. The corpus case `fork` covers fork then wait, a pipe between parent and child, and fork then exec.
- POSIX timers (`shim/posix_timers.c`): `timer_create`, `timer_settime`, `timer_gettime`, `timer_getoverrun` and `timer_delete` with signal and thread notification, one-shot and interval,
  absolute and relative. Ruby's startup warning about `timer_create` goes away. The corpus case `posix_timers` compares them with Linux.
- Run-time modules load: the application sweep translates the extension directories of a program (`tools/appsweep/modules.py`) so that `dlopen` finds `.dll` files beside the program,
  which lets Ruby `require` its C extensions (`monitor`, `etc`, `stringio`, `strscan`). The corpus case `dl_module` loads two modules found by a path computed at run time.

## 0.7.25

- The thread-local rewrite no longer refuses a load-modify-store pair. Code such as `++variable` for an initial-exec or local-exec thread-local variable compiles to a short load and a short
  store a few bytes apart; each chose a group of neighbours for its stub and the two groups overlapped, so the translator stopped with "its group overlaps the previous one". The scan now
  merges overlapping groups into one run when the combined run is still safe to move (no branch target inside, only movable instructions, every access retargetable), and one stub covers both
  accesses. `fish` translates as a result.

## 0.7.24

- Programs that link the whole X11 client library can now start. About 160 Xlib, XRender, XFixes, XInput2, XRandR, XShm, Xdbe, Xcursor and Xrm entry points
  that the shim does not implement are bound to stubs that report "not available" (`shim/xlib_absent.c`). The extension-query functions return False, which is how a
  server says an extension is absent, so ImageMagick's `convert`, `gnuplot` and `ffmpeg` take their non-X paths when run headless.
- Small C library additions (`shim/libc_sweep5.c`): `swab`, `ftime`, `wctrans`, `towctrans`, `scalbn`, `llrint`, `versionsort64`, `__isoc23_vsscanf`,
  `__recvfrom_chk`, and no-op or failing forms of `mlockall`, `pthread_setcanceltype`, the process-shared attribute setters, `sched_getparam`, `shm_open` and a few lookups.
  The corpus case `libc_sweep5` compares them with Linux.
- `pthread_mutexattr_settype` accepts `PTHREAD_MUTEX_ADAPTIVE_NP` (as a normal mutex), which `dig` needs.

## 0.7.23

- The fourth application sweep (interpreters, shells, cmake, gnuplot, archive and terminal tools) found more missing functions; they now exist.
  Long double math (`sinl`, `powl`, `fmal`, `lroundl` and about fifty more, `shim/math_long.c`), wide-string conversions (`wcstol` family, `wcstod`,
  `wcscasecmp`), POSIX barriers, `pthread_mutex_consistent`, `gnu_dev_major/minor/makedev`, `preadv`/`pwritev`, message-catalog fallbacks, `execle`,
  `__libc_stack_end`, and the `fts_open`/`fts_read`/`fts_set`/`fts_close` directory walk in glibc's `FTS` and `FTSENT` layouts (`shim/fts.c`).
  The corpus case `libc_sweep4` compares them with Linux.

## 0.7.22

- The translator bounds the zero-filled part of a module (`p_memsz` beyond `p_filesz`) at 64 MiB. The fuzzer found a 13 KB file naming a 128 MB
  zero-filled segment that made the translator need 2.6 GB; it now ends in a "limit exceeded" error. The input is a regression fixture.
- Local time works. `localtime`, `localtime_r`, `mktime`, `ctime` and `tzset` used UTC for every program. The zone is now chosen as glibc chooses it,
  as far as Windows allows (`shim/timezone.c`): `TZ` set to UTC, GMT or empty gives UTC; a fixed POSIX zone such as `EST5` or `IST-5:30` gives that
  offset; anything else, including `TZ` unset, uses the Windows time zone with its daylight-saving rules at the instant asked about, so a translated `date`
  prints this machine's local time (`-0500 EST` in winter, `-0400 EDT` for a July date). `tm_gmtoff`, `tm_zone`, `tm_isdst`, `timezone`, `daylight` and
  `tzname` are filled. Windows names zones rather than abbreviations, so the abbreviation comes from a short table for the common zones and is `+HH` or
  `+HHMM` otherwise. tz database names such as `America/New_York` are not read (the shim carries no tz database): they fall back to the Windows zone.
  New corpus case `time_zone` compares five fixed zones with glibc: localtime, `mktime` round trips and normalisation, `strftime` `%z` `%Z`, `ctime`
  and the `tzset` variables are identical.

## 0.7.21

- C++ locales work. `locale_t` was a 4-byte stub, but libstdc++ reads the `__ctype_b`, `__ctype_tolower` and `__ctype_toupper` pointers straight out
  of glibc's 232-byte `struct __locale_struct`, so any C++ program that converted case through `std::ctype<char>` (qpdf, among them) crashed on a
  garbage table pointer. The object now has glibc's layout. New corpus case `cxx_locale` (facets, case conversion, stream imbuing, the global locale
  from the environment, and the exception for an unknown locale name) is identical to Linux.
- `printf` formats wide arguments: `%ls`, `%lc`, `%S` and `%C` were read as narrow, so a wide string printed its first character. A precision counts
  bytes and never splits a character.
- `%Lg`, `%Lf` and the other long-double conversions no longer crash: the argument is read from the System V overflow area at its 16-byte boundary.
- The wide printf family (`swprintf`, `wprintf`, `fwprintf`, `vswprintf`, `vfwprintf`, the `_chk` forms) exists. New corpus case `wide_printf`
  (also covers long double formatting, `expl`, `logl`, `sqrtl`, `roundl`, `modfl` and `rand_r`, whose sequence matches glibc's for a given seed).
- `getopt_long_only` reads `-o` as the short option when it is one (GNU `as` assembles with `as -o file`), and falls back to short options when a
  longer word matches no long option. `getopt_messages` now has five long-only cases.
- `rand_r`, long-double math, `fgetpos` and `fsetpos`, `feclearexcept` and `fetestexcept`, `timespec_get`, the thread-cancel hooks and `gethostbyname2_r`.
- `setlocale(LC_ALL, "")` returns `C.UTF-8` when `LC_ALL` or `LANG` names it (it always returned `C`); 7-Zip prints the locale it runs in.
- The application sweep has a third set: binutils (`nm`, `objdump`, `readelf`, `size`, `strings`, `strip`, `ar`, `ld`, `objcopy`, `as`), compressors (`pigz`,
  `brotli`, `lzop`, `lzip`, 7-Zip), XML and PDF tools (`xmllint`, `xsltproc`, `xmlstarlet`, `pdfinfo`, `pdftotext`, `qpdf`), image and audio tools
  (`optipng`, `pngcrush`, `gifsicle`, `exiv2`, `cwebp`, `sox`), `cal` and `datamash`: 140 invocations of 112 programs, 135 match Linux. Left: `rsync`
  (`fork`), ImageMagick and `ffmpeg` (the X11 client library) and `dot` (a glibc loader data symbol).

## 0.7.20

- Option parsing prints glibc's messages: quoted names (`unrecognized option '--version'`, `invalid option -- 'x'`), the candidates after
  `is ambiguous; possibilities:`, `doesn't allow an argument`, `requires an argument`, and silence when the option string starts with `:`.
  Plain `getopt` no longer treats `--word` as a long option (it reads `-` as an invalid short option, as glibc does), and a missing long-option
  argument returns `?` unless the option string starts with `:`. `optopt` starts at 0 and is never reset, as in glibc. In the survey this
  was 13 programs whose output differed. A new corpus case, `getopt_messages`, compares 17 invocations with glibc.
- An exit status keeps its low eight bits: `exit(300)` ends with 44 and `exit(-1)` with 255. New corpus case `exit_status`.
- The environment table ends at the first NULL entry. `mount` (util-linux) empties the environment by writing into `environ`, and the next
  `getenv` read a NULL entry and crashed.
- `fopencookie`: stdio streams over functions the program supplies (read, write, seek, close), as a descriptor of a new kind. New corpus
  case `cookie_stream`, which also covers `memccpy` and `posix_fallocate`.
- Legacy Xlib calls (`XSetStandardProperties`, `XSetNormalHints`, `XAllocColor`, `XGrabServer`, `XGetDefault`), `gethostbyaddr`,
  `getservbyport`, and refusals for `mkfifo` and `openpty`.
- Survey of the 488 `/usr/bin` programs: 390 translate (126 at the start of 0.7.17) and 342 match Linux on `--version` (95 before the
  `argv[0]` fix). The 17 that still differ in behaviour all depend on data or services the survey does not provide (apt configuration,
  groff data, `/proc/net`, a D-Bus service), except `aa-exec`, which crashes on Linux.

## 0.7.19

- A successful open no longer leaves `errno` set to `EMFILE`. The descriptor allocator set it before looking for a free slot, so every program
  that reads `errno` after an unrelated, expected failure (GNU make does) reported "Too many open files". Stock GNU Make 4.3 now runs
  translated. A new corpus case, `make_startup`, repeats make's start-up calls and checks `errno`.
- `statx` is implemented (it was an `ENOSYS` stub). Current coreutils `stat`, `ls`, `du` and `cp` call it first.
- `rewinddir` restarts the listing (it did nothing), and `telldir` and `seekdir` exist.
- POSIX unnamed semaphores (`sem_init`, `sem_wait`, `sem_trywait`, `sem_timedwait`, `sem_post`, `sem_getvalue`, `sem_destroy`), timed mutex and
  read-write locks, `pthread_tryjoin_np` and `pthread_timedjoin_np`, the reentrant hash table (`hcreate_r`, `hsearch_r`, `hdestroy_r`), the
  argz vector functions, `confstr`, `imaxdiv`, `tcsetpgrp`, `sigsuspend`, `wait3`, `futimes`, `closefrom`, termios speeds, base64 for the
  resolver, and the small calls shells, `tmux` and `htop` import. Empty answers for the network and password databases and refusals for
  SysV message queues, `daemon` and `forkpty`.
- The second application sweep (105 invocations of 80 programs, adding shells, make, git, perl, openssl, ssh-keygen, tmux, htop, xxd,
  dos2unix, more coreutils): 100 match Linux. Stock bash, dash, zsh, GNU make, perl, git and openssl run translated. `ffmpeg` and
  ImageMagick's `convert` need the X11 client library beyond what the shim implements, `dot` needs a glibc loader data symbol,
  and `rsync` needs `fork`.
- Survey of Ubuntu's 488 dynamically linked `/usr/bin` programs: 341 translate (126 at the start of 0.7.17) and 304 match Linux on `--version`.

## 0.7.18

- A real POSIX regular-expression engine replaces the `regcomp` stub that always failed (`shim/regex_*.c`): basic and extended syntax, the GNU
  extensions (`\w \s \b \B \< \>`, back-references in both syntaxes), bracket expressions with character classes, `REG_ICASE`,
  `REG_NEWLINE`, `REG_NOSUB`, `REG_NOTBOL`, `REG_NOTEOL`, sub-matches, glibc's error messages, and the leftmost-longest rule. The GNU
  interface (`re_compile_pattern`, `re_search`, `re_match`, `re_set_syntax`) sits on the same engine. A new corpus case, `regex_posix`,
  compares 100 patterns with glibc: matches, sub-matches and error messages are identical. Matching is byte-wise, so a multibyte
  UTF-8 character is several bytes to `.`.
- The functions a survey of Ubuntu's 488 dynamically linked `/usr/bin` programs found missing, most needed first: the group and
  password databases (`getgrgid`, `getgrnam`, `getpwent`, `initgroups`, `getlogin` and friends), BSD error printing (`err`, `warn`
  families), `alarm` and `setitimer` (a timer-queue timer raises SIGALRM), `clock_nanosleep`, `tmpfile`, `mkdtemp`, `mkstemps`,
  `cfmakeraw`, the IPv6 address constants, GNU obstacks, wide-string functions, older names (`creat`, `__xstat`, `_IO_getc`), fortified
  forms, thread stack queries, and honest refusals (ENOSYS or EPERM) for kernel-module, mount, pty and system-administration calls.
  A new corpus case, `libc_gaps`, compares them with Linux. After this, 236 of the 488 programs translate (126 before), 202 match
  Linux on `--version` (95 before the `argv[0]` fix), and stock GNU `grep`, `sed`, `find`, `tar`, `diff` and `sort` run translated.
- `mincore` fails with `ENOMEM` for unmapped pages. Programs probe the end of a mapping with it, and an always-successful answer
  made GNU `grep` and `diff` loop forever.
- A directory can be opened for reading (tar, find and ls do); it failed with `EISDIR`.
- `.def` generation exports array data symbols such as `tzname`; the pattern missed any declared with `[2]`.
- Translator: a thread-local access whose displacement does not fit one byte failed to encode ("Invalid memory_displ_size"), which
  stopped `fd` (Rust) from translating; iced calls a 32-bit displacement in 64-bit addressing size 8. The absolute `mov %fs:...,%rax`
  forms (opcodes A0 to A3) are converted to the ordinary ModRM form first. Both have unit tests.
- A new tool, `tools/appsweep`, runs 43 real programs (58 invocations: calculators, archivers, editors, pagers, SQLite, jq, ripgrep, fd,
  curl, rsync, text tools) on Linux and translated and compares standard output, standard error, exit code and every file written.
  56 of 58 match; `rsync` needs `fork`, and `curl` against a closed local port reports after Windows' own connect timeout.
- Still missing: `fork`, `fopencookie`, `hcreate_r` and `hsearch_r`, 

## 0.7.17

- Stock GNU command-line tools translate. Ubuntu 24.04's own `du`, `wc`, `cat`, `head` and `tr` run translated and match
  Linux (`du -sb` of a 3,800-file tree reports the same byte count). They had failed only on a handful of glibc
  extensions, which the shim now provides (`shim/gnu_ext.c`): `error`, `rawmemchr`, `freopen`, `mbrtoc32`, `__freading`,
  `__fwriting`, `__fpurge` and `sysinfo`.
- `setlocale` accepts `C.UTF-8` and `C.utf8`, and a query returns the locale last set. Before, only `C` and `POSIX`
  were accepted, unlike glibc 2.35 and newer.
- A new corpus case, `gnu_ext`, compares these functions with Linux.
- `argv[0]` is a Linux-style path: forward slashes and no `.exe`. It was the Windows path with backslashes, so the usual
  way of finding a program's own name (the last `/`, as in gnulib's `last_component` and glibc's `basename`) returned the whole path,
  and `du --version` printed `D:\...\du.exe`. A compatibility survey of 488 programs found 23 that differed only in this. A new corpus
  case, `argv_name`, compares it with Linux.
- The session bus's directory is created before the daemon is started in it. A machine that had never run the daemon failed
  with `ERROR_DIRECTORY` and a program found no bus (the Windows CI runner showed it; machines that had run the daemon before did not).
- Still missing for GNU `grep` and `find`: glibc's regex API (`re_compile_pattern`, `re_search` and friends),
  `mincore`, `sigaltstack`, `getgrnam`, `getgrgid`, `endgrent` and `rpmatch`. `xargs` translates but needs `fork` to
  start its children.

## 0.7.15

- gedit 51.0 (GTK 3, a JuNest AppImage built from Arch Linux packages) starts, draws its window with the GTK theme,
  and takes the keyboard: typing "hello from crossport" shows the text, marks the document modified and moves the
  cursor. It is in the app corpus as `gedit` (`version` and `gui-start`). What it needed, found by running it:
  - `crossport convert` accepts a JuNest AppImage: the `.junest` directory holds a whole Arch root, so its
    children are moved up beside `AppRun` and the image is read as an ordinary AppDir (`usr/bin/gedit`).
  - RELR packed relative relocations (`DT_RELR`, `.relr.dyn`) are applied; the Arch toolchain emits them.
  - The X extension libraries (`libXext`, `libXrandr`, `libXi`, `libXfixes`, `libXcomposite`, `libXdamage`,
    `libXinerama`, `libXrender`, `libXcursor`) are stood in for by the shim, because they sit on Xlib's private
    wire interface and the in-process display offers no extensions. Their entry points answer "not present".
    `XAddExtension` returns a record (cairo registers its display hooks with it and fails without), and
    `_XLockMutex_fn`, `_XUnlockMutex_fn` and `_Xglobal_lock` exist as data.
  - `XInitImage` prepares an image a library described itself, which cairo's Xlib surfaces do before drawing.
  - The AppDir stands in for the system root: an absolute path below `/usr`, `/etc`, `/lib`, `/lib64`, `/opt` or
    `/var` that exists nowhere else is looked up inside `APPDIR`. GLib, GTK and gdk-pixbuf name `/usr/share` and
    `/usr/lib` in their own data, and a colon-separated search path cannot hold a Windows drive letter.
  - `dlsym` on the program handle searches every loaded module, as the single global symbol scope of Linux does.
    GtkBuilder finds `gedit_multi_notebook_get_type` that way.
  - `getauxval` answers `AT_SECURE`, `AT_PAGESZ`, `AT_CLKTCK` and the hardware-capability entries (GLib aborts
    without `AT_SECURE`).
  - The main thread has an 8 MiB stack committed up front, and so do created threads. Windows grows a stack one
    guard page at a time, so a frame of more than a page (gdk-pixbuf has one of 64 KiB) crashed; Linux grows it.
  - An injected key press with no scan code (SendInput by virtual key, remote tools) gets its scan code from
    `MapVirtualKey`; before, every such key was keycode 8 and GTK ignored it.
  - Xlib clients see no XKB (`XkbQueryExtension` says no) until `XkbGetMap` exists: GDK found the extension, asked
    for the whole keyboard description and aborted. Qt still gets XKB through the xcb requests.
  - `crossport convert` scans the GTK, GIO and gdk-pixbuf plugin directories and the application's own plugins.
- Not yet: D-Bus (gedit runs without a session bus), spell-check providers (enchant backends are left out), the
  file chooser and other dialogs, clipboard, window-manager hints beyond title and size.
- `prctl` answers: `PR_SET_DUMPABLE` is remembered and read back, `PR_SET_NAME` succeeds and any other option fails
  with `EINVAL`. KeePassXC no longer warns `Unable to disable core dumps`. Tested in `posix_io`.

## Unreleased: hardening (Milestone 9 security work, no version bump)

- Fuzzing: `fuzz/` holds eight targets for hostile input (ELF analysis, translation with a hostile executable or
  library, the shim export reader, the AppImage and SquashFS reader, `convert`, the command line), seed corpora built
  from the test fixtures, and a stable-Rust driver for local runs. `.github/workflows/fuzz.yml` runs a 60 second smoke
  run per target on pull requests and a long scheduled run. `docs/THREAT_REVIEW.md` reviews how the translator handles
  hostile input.
- Fixed: an address in an ELF file (a symbol, relocation, entry point, array or code range) near the top of the 64-bit
  range overflowed the arithmetic that places it in the PE image and panicked a debug build (a release build produced
  a wrong address). Analysis now rejects any address beyond the 256 MiB module image limit.
- Fixed: an archive entry whose name is not UTF-8 made the SquashFS reader panic on Windows; `unpack` and `convert`
  now report a malformed archive instead.

## 0.7.13

- Unix-domain sockets work well enough for a D-Bus client (libdbus-1 in KeePassXC and GTK applications): a program can
  connect to a session bus, or fail the way it does on Linux when there is none.
  - Addresses: a path under `/run` or `/var/run` (`/run/user/1000/bus`) is a file under `%TEMP%\crossport-run`, made
    on demand; an abstract name (a leading NUL byte, as D-Bus uses) is a file named after it under
    `%TEMP%\crossport-abs` and deleted when its socket closes. `getsockname`, `getpeername`, `accept` and
    `recvfrom` map the names back, so the program sees the address it bound.
  - `connect` to a path that does not exist fails with `ENOENT` (Winsock says "refused"); a second `bind` to a name in
    use fails with `EADDRINUSE`.
  - `socketpair` is a real pair of `AF_UNIX` sockets on a private path, not a loopback TCP pair that any local
    program could connect to. Only `SOCK_STREAM` is supported.
  - `SO_PEERCRED` answers with the peer's process id (when Windows reports it), user id and group id; `SO_PASSCRED`
    is accepted. `sendmsg` with `SCM_RIGHTS` fails with `EOPNOTSUPP`: descriptors cannot be passed between Windows
    processes this way, so a D-Bus connection must not negotiate file-descriptor passing.
  - poll, select and epoll treat these sockets like any other.
- `unix_sockets` joins the corpus: a client and a server in one process over a path, a `/run/user` path and an abstract
  name, a connect that finds no bus, and a `socketpair` with poll, select, epoll, peer credentials, a quarter megabyte
  of data and hangup. It runs on Linux and translated on Windows with the same output.
- Not yet: `SOCK_DGRAM` and `SOCK_SEQPACKET` Unix sockets, passing descriptors, autobind (binding with no name), and a
  session bus to talk to (nothing on Windows provides one).

## 0.7.10

- The corpus checks that a toolkit window really has contents. `CROSSPORT_DUMP_WINDOWS=<directory>` makes the shim
  write the pixels of every window that has painted to `window-<id>.ppm`, about twice a second while it paints (a run
  stopped by a timeout never reaches an exit handler, so the dump does not wait for one). A corpus test with a
  `window_check` entry (`keepassxc/gui-start`) runs with it, and `tools/corpus/window_check.py` decides: some window of
  at least 200x150 must use eight or more colours, with 1% of its pixels different from its most common colour; a
  window that never painted is one flat colour and fails. It also writes a PNG beside each dump, which CI uploads as
  the `app-windows-pictures` artifact, so a person can see what the test saw (the KeePassXC window shows the welcome
  page, logo and buttons).
- Found while building it: the check needed the window's pixels from the xcb path, so the dump follows painted
  windows instead of the Xlib "mapped" flag, which only Xlib's `XMapWindow` sets.

## 0.7.9

- GNU indirect functions work. A symbol of type `STT_GNU_IFUNC` holds a resolver that returns the real function, and
  an `R_X86_64_IRELATIVE` slot holds what a resolver returns. The translator used to bind a call to the resolver
  itself, so the translated Ubuntu zlib 1.2.11 (which selects `crc32_z` this way) returned the resolver's code
  address as every checksum, and libpng in KeePassXC reported `IHDR: CRC error` for its PNG icons. Each resolver now
  gets a small trampoline in the module (sections `.cifunc` and `.cifdt`) that saves the argument registers, runs the
  resolver on the first call, caches the answer and jumps to it; later calls cost one indirect jump. Symbols that
  share a resolver share a trampoline, a variadic target still sees its vector-register count, and a module may
  have at most 4096 resolvers.
- Two corpus cases: `zlib_crc` (crc32 and adler32 of every length up to 600 at 16 alignments, against a bitwise
  reference, through the system `libz.so.1`) and `ifunc` (an exported, a local and a variadic indirect function
  called through the PLT, through a pointer and from inside their library).

## 0.7.8

- XKB: the in-process X server now has the XKEYBOARD extension, so Qt's `xcb` platform finds it (`XKeyboard
  extension not present` is gone) and builds its keymap with libxkbcommon-x11. libxcb-xkb sends its requests
  through `xcb_send_request`, and the shim answers them at the wire level, in the protocol's layout:
  - UseExtension, PerClientFlags, GetState, GetControls, GetDeviceInfo and SelectEvents, which is what
    `xkb_x11_setup_xkb_extension` and `xkb_x11_get_core_keyboard_device_id` need.
  - GetMap (the four canonical key types, one group of symbols and the modifier map), GetNames (component, type,
    level, group and key names as atoms) and empty compat and indicator maps, which is what
    `xkb_x11_keymap_new_from_device` reads. The keymap is the US layout the core protocol already reports.
  - XkbStateNotify: a client that selects it gets an event whenever Shift, Lock, Control or Alt changes, so a
    toolkit's own keymap state follows the keyboard and Shift or Caps Lock change the text a key makes.
  - Xlib: `XkbQueryExtension` and `XQueryExtension("XKEYBOARD")` report the extension; `XkbUseExtension`,
    `XkbLibraryVersion`, `XkbGetState`, `XkbGetIndicatorState`, `XkbLockGroup`, `XkbLatchGroup`,
    `XkbLockModifiers`, `XkbLatchModifiers`, `XkbSelectEvents`, `XkbSelectEventDetails` and `XkbBell` answer;
    `XkbGetMap` still answers NULL (the keymap is read through the xcb requests, not Xlib's descriptor
    structures), so GTK's use of it is for Milestone 7's GTK step.
  - `xkb_requests` joins the corpus: it sends the extension's requests and compares the answers with Xvfb.
- Not yet: XkbStateNotify for Xlib clients, group switching (one layout), compose files beyond what
  libxkbcommon finds in the runtime pack.

## 0.7.7

- KeePassXC 2.8.0 shows its window: the Qt `xcb` platform runs on the in-process X11, paints the main window and the
  "check for updates" dialog with text, icons and menus, and receives the keyboard and the mouse. Found by running
  the converted app and following each failure to its cause:
  - `crossport convert` writes a `qt.conf` beside the program inside the AppDir when the app has none, a
    `fonts.conf` that points fontconfig at the Windows fonts directory, and `CROSSPORT_PROGRAM` in `crossport.env`.
    `QT_PLUGIN_PATH` alone cannot work: Qt splits it at every colon and a Windows path has one after the drive.
  - `readlink("/proc/self/exe")` answers with the program's original place inside the AppDir, so the `../share`,
    `../lib` and `../plugins` that toolkits and applications look for next to their program resolve as on Linux.
    Before, Qt guessed the path from `argv[0]` and the current directory and failed when they were on different drives.
  - The thread pointer read inline (`%fs:0x10`, glibc's `pthread_self`) now equals what `pthread_self()` returns.
    Qt compared the two, decided every object lived in another thread, and queued every slot call: a deleted
    button stayed in its dialog's lists and the next layout crashed.
  - `/dev/urandom` and `/dev/random` open and read from the system generator (Botan seeds itself there).
  - Mapping a window with `xcb_map_window` reports MapNotify, and unmapping reports UnmapNotify. A toolkit treats
    a window as exposed only after its MapNotify and paints nothing before that. Xlib keeps reporting its own.
  - `CROSSPORT_TRACE=1` prints the drawing requests and paints of the X layer to stderr.
- A startup run of KeePassXC joins the corpus (`keepassxc/gui-start`: it must still be running after 40 seconds,
  as it is on Linux under Xvfb).
- Not yet: XKB (keys that need a keymap), icon themes beyond the built-in ones, auto-type, a check that
  the window's contents are right, and GTK.

## 0.7.6

- A real Qt application runs: KeePassXC 2.8.0 (Qt 6, 153 modules with its plugins) starts translated on Windows,
  brings up Qt's xcb platform on the in-process X11, and answers `--version` and `--help` as on Linux. It has no
  keyboard yet (XKB is absent) and was not shown a window.
- Downloads of pinned files are retried on network failures.

## 0.7.5

- The xcb requests a toolkit makes: about 100 functions on top of the shim's windows, properties, pixel buffers and
  keyboard tables. Replies are kept under their sequence number until collected. Properties round trip with the
  wire protocol's offsets, types and deletion; windows, pixmaps and graphics contexts can be made and drawn to
  (`xcb_put_image`, `xcb_get_image`, `xcb_copy_area`); atoms have names; `xcb_send_event` reaches the program's own
  queue; every extension is reported absent. The setup now carries a depth, a visual and pixmap formats.
  `xcb_requests` compares the answers with a real X server.
- A window can be as small as X allows: Windows' minimum window size is lowered by the window procedure.

## Installer (separate crate, not versioned with the translator)

- `installer/` adds a native Windows setup wizard (`crossport-setup`) and an `.AppImage` launcher (`crossport-open`).
  Setup installs Crossport to a folder of the user's choice, with Start menu and desktop shortcuts, a PATH entry,
  the `.AppImage` association and an uninstall entry in Apps and features. The launcher reads the name and icon from
  an image, runs `crossport convert` into `Program Files\Crossport\<app>` (or a per-user folder that needs no
  elevation), registers the app with its own uninstaller, and shows a readable report when an app is unsupported.
  A failed conversion leaves nothing behind, and an uninstall refuses to run while the app is open.
- Releases: pushing a tag `vMAJOR.MINOR.PATCH` runs `.github/workflows/release.yml`, which builds the translator, the shim
  and the installer and publishes `Crossport-Setup.exe` with `SHA256SUMS.txt`. The tag becomes the programs' version.
- The runtime pack goes inside the installer (`installer/package.sh --runtime`), is installed in `<folder>\runtime` and
  is passed to every conversion.
- Optional Authenticode signing (`tools/ci/sign-windows.ps1`), run only when the secret `CROSSPORT_SIGN_PFX_BASE64`
  exists; the setup program finds its payload in a file signed after packing. See `docs/RELEASING.md`.
- `--check-update` (both programs): one WinHTTP request to the GitHub releases API on request, never in the background,
  allowlisted host and path, 8 second timeouts, no redirects; offers to open the release page.
- Not yet done: the first release, a real signing certificate, reproducible translation.

## 0.7.4

- A window thread: every X window now belongs to one shim thread that runs the message loop, so events arrive
  whatever the program's own threads are doing. Toolkits create windows on one thread and read events on another;
  a Win32 window only receives messages on the thread that made it, which would have left Qt without events.
  Creating, destroying and focusing a window run on that thread (other calls are carried out for the caller), a
  thread waiting for an event sleeps on a condition variable, and a poll on the display descriptor wakes when an
  event arrives.

## 0.7.3

- Images Windows accepts: when ELF segments leave a gap between them, the section before the gap now runs up to the
  next one. Windows refuses an image whose sections are not contiguous (`0xC000007B`), which hit 7 of the 153
  modules of KeePassXC (zlib, expat, freetype, fontconfig, harfbuzz, libusb, wayland-client) and would have hit
  other programs.
- `unpack` keeps the read and execute bits of files on a Unix host, so a prebuilt AppImage can be run in place.
- KeePassXC 2.8.0 joins the corpus (a prebuilt image, converted with the runtime pack and Qt's plugin path set by
  `convert`); `libX11-xcb` is provided by the shim.

## 0.7.2

First results from a real Qt application, KeePassXC 2.8.0 (Qt 6, 142 modules with its plugins):

- A thread-local access shorter than a jump (for example `mov %fs:0x28(%rdx),%eax`, 4 bytes) used to stop the
  translation. It now moves into a stub together with its neighbours: the shortest straight-line run of up to
  three instructions on each side that is long enough, has no branch landing inside it, and may include
  conditional jumps (re-encoded to reach their targets). Two adjacent short accesses share one stub.
- "Nobody provides this symbol" now respects scopes: a symbol that only a plugin defines no longer looks provided
  to a library loaded at startup, so `--stub-missing` binds it instead of the translation failing.
- Rewrite errors name the module and show the instruction's bytes.

## 0.7.1

- Red zone: audited and enforced. Nothing in the shim enters an alertable wait or queues an APC, and a check in
  CI (`tools/ci/check_alertable.py`) keeps it that way, so Windows never runs asynchronous code on the stack
  below a translated thread's stack pointer. `red_zone` runs red-zone leaf functions on several threads while
  the X11 layer dispatches events, and matches Linux.
- The translator now counts raw `syscall` instructions in each module and warns about them; they are not
  translated, and until now nothing said so.

## 0.7.0

Milestone 7 starts with the plugin loading toolkits need.

- `dlopen` opens translated plugins. `--plugin-dir <dir>` (repeatable; `convert` also scans the AppDir's
  `usr/plugins`) names directories whose shared objects are translated as DLLs of their own, with the libraries
  only they need. Opening one loads those libraries first, binds the plugin, runs its constructors, and gives
  `dlsym` its exported functions. A plugin looks symbols up in the program and its libraries first, then in itself
  and its own libraries, so two plugins that export one name each use their own.
- Plugins reach the program's exported functions and can use thread-local variables; C++ exceptions unwind
  through them and crash reports cover them. `dlclose` still leaves a plugin loaded.

## 0.6.12

- A real SDL2 program runs: SDL 2.30.9's own test harness, built from source, packaged as an AppImage and
  translated, passes the Platform, Rect, Pixels, Surface, Render, Keyboard and Events suites exactly as on Linux,
  and the Video suite with the same two failing cases as on Linux.
- Window titles: `XmbTextListToTextProperty`, `Xutf8TextListToTextProperty`, `XStringListToTextProperty` and
  `XSetTextProperty` are implemented; before, SDL freed a garbage pointer when it set a title and the program
  crashed. `XQueryTree` answers with the flat window tree the shim keeps.

## 0.6.11

- Runtime pack: `tools/runtime/pack-spec.json` lists the Ubuntu packages that supply freetype, fontconfig, glib,
  harfbuzz, libxkbcommon and the libstdc++ and libgcc_s runtimes; `pin_pack.py` resolves them against a dated
  Ubuntu snapshot (checking the index against the suite's InRelease hash) into `pack.json`; `fetch_pack.py`
  downloads each package, verifies its SHA-256 and unpacks the shared libraries into one directory for
  `--runtime`. Crossport hosts nothing.

## 0.6.10

- Clipboard: text copied in a Windows program can be pasted in a translated one, and text a translated program copies
  can be pasted in Windows. The shim converts between UTF-8 with LF and Windows' UTF-16 with CRLF, answers requests for
  `CLIPBOARD` from the Windows text when no program owns it, and sends `SelectionClear` to a translated owner when
  another Windows program replaces its copy. Only plain text is bridged.

## 0.6.9

- Faster drawing: `XPutImage`, `XCopyArea`, `XGetImage` and rectangle fills copy whole rows when the pixels are 32-bit
  and the operation is a plain copy. At 1080p, `XPutImage` takes 1.9 ms per frame instead of 12.6, `XCopyArea` 1.8
  instead of 8.3, and a full fill 0.7 instead of 2.5.
- Polygons are filled at pixel coordinates, as X does, and now match a real server pixel for pixel.
- `XTestFakeMotionEvent` waits until the window has reported the move, so injected events keep their order.

## 0.6.8

- Xlib drawing: `XFillPolygon` follows the X fill rule exactly (pixel centres, both fill rules, relative
  coordinates), `XDrawRectangles` is added, and arcs (`XDrawArc`, `XFillArc` and their array forms) are drawn
  approximately. The drawing code is split into primitives, entry points and polygons.
- Selections: `SelectionClear` is sent as Xorg sends it, to the previous owner when the selection passes to
  another client or is released.

## 0.6.7

- Selections: the clipboard conversation between the windows of one process works. Ownership, `SelectionClear`,
  `SelectionRequest` and `SelectionNotify` follow the X protocol, so a program such as SDL2 can set and read its
  clipboard. Windows' own clipboard is not connected yet.
- The input samples park the pointer away from their window first, because Windows keeps the pointer where
  the previous program left it.

## 0.6.6

- SDL2 input: an unmodified Linux SDL2 program receives keyboard, text, pointer and wheel events through the shim
  and sees the same events, scancodes, keycodes, modifiers and coordinates as on Linux.

## 0.6.5

- Input: `libXtst.so.6` is provided by the shim. A program can inject keys, pointer moves, clicks and wheel
  notches into its own display, and they reach it through Windows input and the window procedure. Window
  positions are now where X puts them (the client area's origin), key and button events carry the state from
  before the event as X reports it, and input events carry root coordinates. A sample matches Linux event for
  event.

## 0.6.4

- EGL on Windows: `libEGL.so.1`, `libGLESv2.so.2` and `libGLESv1_CM.so.1` are provided by the shim on the same
  WGL layer. It offers one display and configuration, window and pbuffer surfaces, OpenGL and OpenGL ES 2
  contexts (through WGL's ES profile), surfaceless contexts and `eglGetProcAddress`. An EGL sample matches
  Linux output.

## 0.6.3

- OpenGL on Windows: `libGL.so.1`, `libGLX.so.0` and `libOpenGL.so.0` are provided by the shim on top of
  `opengl32.dll` (WGL). Every OpenGL command is forwarded by a thunk generated from the pinned registry, and
  GLX provides visuals, framebuffer configurations, contexts (including OpenGL 3.0+ attributes), buffer swaps
  and `glXGetProcAddress`. A GLX sample matches Linux output pixel for pixel.

## 0.6.2

- An unmodified Linux SDL2 program (X11 driver, window surface) opens a window, draws and exits on Windows,
  and its output matches Linux pixel for pixel. This needed `XListPixmapFormats`, a correct
  `XWithdrawWindow`, and the `sdl2_window` case translating with `--stub-missing`.

## 0.6.1

- Crash reports: an unhandled exception in a translated program now prints its kind, the faulting module and
  offset, the address and access type, and a rough call trail on stderr (shim/crash.c).
- CI runs its jobs in parallel with caches, and a manual run can name a single corpus case.

## 0.6.0

- `--stub-missing` for `translate` and `convert`: libraries and symbols that nobody provides are bound to
  a shim stub that returns 0, and the translator lists what it stubbed.
- In-process Xlib and xcb in the shim: windows, events, keyboard, properties, drawing, images.
- SDL2 window sample added to the corpus (Milestone 6).
