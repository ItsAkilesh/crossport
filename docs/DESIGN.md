<!--
  File: docs/DESIGN.md
  Purpose: Technical design for the Crossport ELF-to-PE static translator
  Author: Akilesh
  Date: 2026-12-06
-->

# Crossport Design

## 1. Translation layers

| Layer | Needed for Linux x86-64 to Windows x86-64? | Reason |
|---|---|---|
| Instruction set | No | Same ISA on both sides |
| Binary format (ELF to PE) | Yes | Windows only loads PE images |
| OS interface (Linux ABI to Win32/NT) | Yes | glibc, syscalls, graphics, and windowing calls must land on Windows implementations |

Crossport performs only the last two, ahead of time.

## 2. Pipeline

### 2.1 Unpack

Locate the end of the AppImage ELF runtime to find the SquashFS offset, then extract the AppDir. No FUSE and no mounting.

### 2.2 Analyze

Walk `DT_NEEDED` entries from the main executable to build the full dependency graph. Classify each library:

- **Bundled:** shipped inside the AppDir, translated to PE.
- **Host:** on the AppImage excludelist (glibc, libGL, libX11, and similar), replaced by a Crossport shim.

### 2.3 Relink (ELF to PE)

| ELF construct | PE result |
|---|---|
| Sections and segments | PE sections with matching protections |
| `R_X86_64_RELATIVE` | PE base relocations |
| `R_X86_64_GLOB_DAT`, `R_X86_64_JUMP_SLOT` | Import address table entries (GOT layout preserved, filled by the Windows loader) |
| Dynamic symbol table | PE export table |
| `.init_array`, `.fini_array` | Called from a generated `DllMain` or entry stub |

ELF uses a flat global symbol namespace with interposition, while PE binds each import to a named DLL. Crossport resolves every symbol once at translation time using ELF lookup order and bakes in explicit bindings. The resolution table is also embedded so the shim can serve runtime `dlopen` and `dlsym`.

### 2.4 Rewrite

- **Raw `syscall` instructions:** found statically and redirected into the shim through trampolines (the 2-byte `syscall` cannot be replaced in place by a 5-byte `call`). Most syscalls live in glibc, which is replaced entirely, so the remaining sites should be few. The corpus tooling measures this.
- **Thread-local storage:** Linux uses the `FS` segment for TLS; Windows uses `GS` for the TEB. All `%fs:` relative accesses and the `__tls_get_addr` model are rewritten to use Windows TLS slots.

### 2.5 Bind and package

Emit the translated `.exe` and DLLs, the shim DLLs, and the AppDir data files into a Windows bundle.

### 2.6 Milestone 1 implementation notes

- **Layout:** each `PT_LOAD` segment becomes one PE section at `RVA = vaddr + 0x1000`. The uniform shift leaves room for the PE headers and keeps every RIP-relative reference inside the program valid. Section alignment and file alignment are both 0x1000, so a section's file offset equals its RVA.
- **Relocations:** `R_X86_64_RELATIVE` slots are filled with `image base + bias + addend` and get a `DIR64` base relocation, so the Windows loader can move the image.
- **Imports:** every strongly imported symbol is imported from `crossport_libc.dll`. The GOT is not the IAT. The shim copies each loader-filled IAT entry into its GOT slot before the ELF code runs, which keeps the ELF code unchanged.
- **Weak imports** (`__gmon_start__`, `_ITM_*`, `__cxa_finalize`) resolve to null, so the C runtime's "is it present?" checks behave as they do on a static link.
- **Entry:** the PE entry is a 13-byte stub that passes a start-info table to `crossport_start`. That function binds the GOT, builds the initial stack the Linux kernel would (argc, argv, envp, auxv), and jumps to the ELF `_start`. `__libc_start_main` runs `DT_INIT`, `DT_INIT_ARRAY`, `main`, then `DT_FINI_ARRAY` and `DT_FINI` on exit.
- **Corpus build flags:** `-fno-stack-protector` (the canary reads `%fs:0x28`, which needs the TLS work of Milestone 3), `-mno-red-zone`, `-fcf-protection=none` and `-fno-plt`.

### 2.7 Milestone 2 implementation notes

- **Module graph:** the executable is module 0; libraries follow in breadth-first `DT_NEEDED` order, which is also the ELF global symbol lookup order. Libraries are found in `--lib-dir` directories (default: the executable's directory) and written as `<soname>.dll`. `libc.so.6` is provided by the shim. Names from `DT_NEEDED` are validated to be plain file names before they touch the file system.
- **Initialisation order:** dependencies before dependents, the executable last (depth-first post-order); finalisers run in reverse. Cycles are reported with the offending path. Constructors run from the shim, not from `DllMain`, because `DllMain` runs under the Windows loader lock and a constructor that touches another DLL could deadlock.
- **Symbol resolution:** done once, at translation time, with ELF semantics: the first module in scope order that exports a name wins, even over the importer's own definition (interposition works). A symbol nobody defines is an error at translation time unless it is weak, in which case it resolves to null. The set of shim exports is read from the built DLL, so a missing libc function fails the translation, not the run.
- **Binding kinds:** a symbol defined by the importer becomes a base-relocated absolute pointer. A symbol defined by another library becomes a PE import by name (this works for data as well as functions). A symbol whose first definer is the executable becomes a startup binding to an address inside the executable, so libraries never import from the executable and the import graph stays acyclic.
- **Copy relocations:** `R_X86_64_COPY` is how a PIE executable references library data (for example a library's global counter). The executable gets its own copy, and by ELF scope rules every module then binds to that copy. The shim performs the copy at startup, after all bindings, from the library's definition (found through the IAT), like `ld.so`.
- **Start info:** every module carries a start-info table (version 2) with three record arrays: IAT bindings, bindings into the executable, and copies. Libraries export it as `__crossport_info`; the executable's table also lists the dependency DLLs in initialisation order. The contract lives in `translator/src/shim_abi.rs` and `shim/crossport_libc.c`.
- **Hardening:** the translator treats ELF input as hostile. Offsets use checked arithmetic, table sizes and module counts are capped, segment sizes are bounded, `PT_TLS` and TLS relocations are rejected with a clear error, and mutation sweeps over real binaries assert it never panics. Output is deterministic.

### 2.8 Milestone 3 implementation notes

- **Why the code is rewritten.** Linux reaches thread-local storage through `%fs`. Windows x64 resets a user-set FS base at the next context switch (measured: `wrfsbase` works, and the value is gone about 31 ms later), so translated code must never execute an `%fs` access.
- **Static TLS.** Every module's `PT_TLS` block gets a fixed negative offset from one per-thread pointer: the executable first (so its local-exec offsets are exactly right), then libraries. Because all modules are known at translation time, `TPOFF64`, `DTPOFF64` and `DTPMOD64` relocations become constants. `DTPMOD64` carries the module's block offset instead of an abstract id, so `__tls_get_addr` is `tp + module + offset` with no table.
- **Thread pointer.** It lives in a Windows TLS slot, read as `gs:[0x1480 + 8 * slot]`. The slot number is only known at startup, so stubs carry a placeholder displacement and the translator emits a fixup list. The shim patches the stubs, then makes the stub section executable and read-only. `.text` is never modified at run time.
- **Rewrite kinds.** Function ranges come from `.eh_frame`, so only real code is decoded. `%fs:0x28` (stack canary) is rewritten in place to a RIP-relative read of a per-module cell. Every other FS-relative access, whether local-exec absolute, initial-exec `%fs:0(%rbp)` or a thread-pointer read, becomes a 5-byte `jmp` to a stub that saves a scratch register, loads the thread pointer, runs the original instruction re-encoded against it, restores the register and jumps back. The stub never uses the stack (translated code may use the red zone) and never changes the flags; the scratch register is saved in `TEB.ArbitraryUserPointer`.
- **Fail closed.** The translator refuses, with the instruction's address, sites it cannot patch safely: shorter than 5 bytes, `%rsp`-relative, RIP-relative or vector-indexed operands, TLS descriptors, and a module that has no `.eh_frame` falls back to sweeping its executable segments. Per-module counts of canary and stub sites are printed by `crossport translate`.
- **Threads.** The shim implements pthreads on Win32 threads: create, join, detach, self, exit and attributes; normal, recursive and error-checking mutexes whose static initialisers work unchanged (a zeroed `pthread_mutex_t` is a valid unlocked `SRWLOCK`); condition variables; `pthread_once`; thread-specific keys with destructors; and a per-thread `errno`. A `pthread_t` is a heap object that outlives the Windows thread until it is joined or detached.
- **Dynamic loader.** `ld-linux-x86-64.so.2` (home of `__tls_get_addr`), `libpthread.so.0`, `libdl.so.2` and `librt.so.1` are provided by the shim, like `libc.so.6`.
- **Known limits.** Translated code must run on the main thread or a thread created by `pthread_create`; a foreign thread has no TLS block. TLS descriptors are not supported, and `dlopen` opens only the shim's libraries and plugins named at translation time (section 2.12). A process that already uses all 64 inline Windows TLS slots cannot start.
- **Verification.** CI translates `tls_basic` (all four TLS models and live canaries) and `threads`, stresses `threads` 200 times for identical output, and requires `canary_smash` to abort with exit 134 and glibc's message.

### 2.10 Milestone 6 groundwork (measured on a real Qt AppImage, 2026-10-29)

`crossport coverage --allow-missing` measured KeePassXC 2.8.0 (a Qt 5 AppImage, 52 MB) without running it.
What it showed, and what has been done about it:

- **AppRun is a shell script.** Graphical AppImages start through a launcher script that sets the
  environment and runs the real program. Crossport does not run scripts, so `unpack` now takes the program
  named by the `Exec=` line of the AppDir's `.desktop` file (it must be an ELF file under `usr/bin` and
  similar). The environment the script would have set (`QT_PLUGIN_PATH`, `LD_LIBRARY_PATH`, `APPDIR`) is
  not reproduced yet; Qt's `qt.conf` covers part of it.
- **Many libraries are not bundled.** The AppImage rules let an AppImage rely on the host for glibc,
  libstdc++, libgcc_s, libz, freetype, fontconfig, harfbuzz, libX11, libGL and EGL, and a few others. On
  Windows nothing provides them, so each must come from somewhere. See the open question in section 6.
- **C++ needs the unwinder to find translated code.** Exceptions are unwound with the DWARF tables in
  `.eh_frame`, which libgcc and libc++abi locate through `dl_iterate_phdr`, or `_dl_find_object` on glibc
  2.35 and newer. The shim implements both. It describes each translated module with two synthetic
  program headers, a `PT_LOAD` covering the image and a `PT_GNU_EH_FRAME` for the module's
  `.eh_frame_hdr`, whose address the translator records in the start info (version 4). The tables are
  position independent, so the unwinder reads them in place. `cxx_exceptions` tests it with the C++
  runtime linked statically.
- **Descriptors are no longer only files.** Event loops need pipes, eventfd, dup, fcntl, ioctl, poll,
  select, epoll, timerfd and sockets. A descriptor now has a kind (file, pipe, event, socket, epoll,
  timer) that decides how it is read, written and waited on. Win32 events serve eventfds, timerfds and
  sockets; pipes and consoles, which have none, are polled in short slices. epoll is built on the same
  poll engine and delivers level-triggered events (EPOLLONESHOT is honoured). Sockets are Winsock sockets
  kept non-blocking, with blocking emulated by waiting on the socket's event; Unix-domain paths go
  through the path mapper. `posix_io`, `sockets` and `event_loop` test them.

**Unix-domain sockets (0.7.13).** D-Bus needs `AF_UNIX` stream sockets, which Winsock has since Windows 10. The
shim keeps the socket descriptor kind and changes only the addresses (`sock_unix.c`). A pathname goes through the
path mapper; `/run` and `/var/run` map to `%TEMP%\crossport-run`, whose parent directories are created when a
program binds there (on Linux systemd makes `/run/user/<uid>`). Winsock has no abstract namespace, so a name that
starts with a NUL byte becomes a file in `%TEMP%\crossport-abs`, unsafe bytes written as `%xx` to stay under the 108
bytes of `sun_path`; the file is deleted when the binding socket closes, which is when a Linux name disappears. The
reverse mapping runs in `getsockname`, `getpeername`, `accept` and `recvfrom`. `connect` looks for the file first,
because Winsock reports a missing path as a refused connection and Linux as `ENOENT`. `socketpair` binds a listener
to a fresh private path, connects, accepts and deletes the file (`sock_pair.c`); it used a loopback TCP pair before,
which another local program could have joined. Refused on purpose: `SCM_RIGHTS` (`EOPNOTSUPP`), datagram and
seqpacket Unix sockets, and binding without a name. `SO_PEERCRED` reports the fixed user and group the shim shows
everywhere (1000) and the peer's pid when `SIO_AF_UNIX_GETPEERPID` exists. `unix_sockets` tests all of this.
- **Child processes.** The spawn family maps onto `CreateProcess`: `posix_spawn` and `posix_spawnp` with file
  actions for descriptors 0 to 2, `waitpid`, `kill` (signals other than 0 terminate the process and are reported to
  `waitpid`), `system` and `popen` through `cmd.exe /c`, and `exec*` as "run the program, then exit with its
  status". Arguments are quoted so they read back identically; a child given its own environment still gets
  `SystemRoot`. `process` tests it.
- **fork (0.7.26).** Windows has no fork, but ntdll's `RtlCloneUserProcess` clones a process: the child gets a
  copy-on-write copy of the whole address space (heap, stacks, thread-local slots, every DLL's data, so a plain
  call returns twice) and, with the inherit flag, the inheritable handles. `fork` marks every descriptor's handles
  inheritable for the call, clones, and restores the marks in the parent; the child keeps the descriptor table, so
  pipes and the standard streams work and EOF on a pipe arrives when both processes have closed their ends. The
  parent gets the child's id and registers it for `waitpid`; the child gets 0, an empty child table and the parent
  id for `getppid`. Options considered: (a) a Cygwin-style emulation (suspended child of the same image, copy the
  writable sections, heap and stack across, resume at the fork return) needs the same image base, a heap at a fixed
  address and control of the child's stack, which this shim's use of the process heap and native thread stacks does
  not give; (b) limiting fork to fork-then-exec as a spawn cannot give the child its memory. The clone is cheap and
  exact, and its cost is that Windows has not registered it with the Win32 subsystem server, so `CreateProcess`
  crashes in it. A clone therefore starts programs through its parent: at fork the parent starts a service thread
  for the child, and the child's `shim_process_start` sends it the command line, environment and its three stream
  handles over a pipe pair; the parent duplicates the handles, calls `CreateProcess` (or asks its own parent, when it
  is itself a clone) and duplicates the process handle back, so the child can `waitpid` it. `exec*`, `posix_spawn`,
  `system` and `popen` all take that path in a forked child. Two more consequences of the missing registration:
  `CreatePipe` fails in a clone once the parent has used it (a cached device handle is not inherited), so a clone
  builds pipes from uniquely named pipe instances, and the service thread is created without `DLL_THREAD_ATTACH`
  notifications, which crash in user32 and imm32. `vfork` is `fork`. `fork` tests all of this (wait status,
  copied memory, pipes, fork then exec with redirection, several children, a child that forks and execs). Where it runs:
  `fork` passes on Windows 11 and on the GitHub `windows-2025` image (Windows Server 2025). On the `windows-2022`
  image (Windows Server 2022, build 20348) every clone crashes at startup with an access violation in ntdll, so CI
  runs the translated job on `windows-2025`. Windows 10 shares that code base and has not been tested.
  Sockets in a clone (found by running `rsync`, which forks a receiver that talks to its parent over a socket pair):
  Winsock's tables are stale there, so a call on an inherited socket fails with `WSAENOTSOCK` and new sockets cannot be
  created. A clone therefore does socket I/O through `ReadFile` and `WriteFile` on the same handle, each with an
  `OVERLAPPED` of its own (the endpoint is opened for overlapped I/O); readiness is a one-byte read kept for the next
  read, because `WSAPoll` and the event notifications do not work; `dup` and `dup2` of a socket make a new descriptor with
  its own state (a plain `DuplicateHandle` copy is not a socket to Winsock, so outside a clone `WSADuplicateSocket`
  is used); and a clone's `socketpair` is a duplex named pipe. Other Windows calls that fault in a clone, and what the
  shim does instead: `GetTimeZoneInformation` and its conversions (the parent records the zone in force at fork time and
  the child reports it for every instant), the locale-aware string compare `lstrcmpA` and `lstrcmpiA` (replaced by
  `strcmp` and an ASCII comparison), and relative paths in `CreateFileW`, which open against a current-directory handle
  the clone does not have (a clone makes them absolute from the intact current-directory string).
  Known limits: only the forking thread exists in the child (locks held by other threads at that moment stay
  held, and a `pthread_t` of another thread cannot be joined); `pthread_atfork` handlers do not run; a child whose
  parent has exited cannot start programs; the clone's console access is untested (the corpus runs with redirected
  streams); `shutdown` and socket options on a clone's socket descriptors are unsupported; and a clone that itself forks
  cannot ask Windows for random bytes (see below).
  **Signals between processes (0.7.28).** `kill` used to end the target with `TerminateProcess`, so a program that tells
  its sibling to finish cleanly (`rsync`'s generator sends `SIGUSR2` to its receiver) saw the sibling die by a signal.
  Now each process that forks owns a mailbox, an anonymous pipe that the clone inherits, which a reader thread in that
  process drains (`signal_mailbox.c`). The parent keeps the write end of each child's pipe and each child holds the
  write end of its parent's, so a parent and its forked children can signal each other. The reader thread calls
  `shim_deliver_signal`: the registered handler runs on that thread, as a timer's already did, an ignored signal does
  nothing, and the default action ends the process with 128 plus the signal number (`SIGCHLD`, `SIGCONT`, `SIGURG` and
  `SIGWINCH` are ignored by default). The parent's `waitpid` reports a child that exits with 128 plus a signal it sent
  as killed by that signal. The reader is a thread, never an APC, which keeps the red-zone rule. `SIGKILL`, a process
  outside the family (a program started with `CreateProcess`, a grandparent) and a process with no mailbox still end by
  `TerminateProcess`. Limits: signals do not queue (each is one byte in a pipe, so duplicates are kept, but real-time signal data is not carried).
  **Masks and interrupted calls (0.7.30).** A signal mask is 64 bits. The main thread's mask is a variable that helper threads also read,
  because a signal from outside is handled as if the main thread received it; other threads keep theirs in a thread cell.
  A blocked signal becomes pending (one bit, no queue) and its handler runs inside the `sigprocmask`, `pthread_sigmask` or
  `sigsetmask` call that releases it, as on Linux. `sigaction` keeps the flags and the mask: while a handler runs its own mask and the signal
  itself are held back (unless `SA_NODEFER`), and `SA_RESETHAND` restores the default first. `sigpending`, `sigsuspend`, `pause`, `sigwait`,
  `sigwaitinfo` and `sigtimedwait` work on the same state. A handler that runs on a helper thread interrupts a blocking call in the main
  thread (`signal_block.c`): the call marks itself with `shim_block_begin` and waits on an event as well, and a finished handler signals
  that event and cancels a synchronous read in progress (`CancelSynchronousIo`). `sleep`, `usleep`, `nanosleep`, `clock_nanosleep`, `poll`,
  `ppoll`, `select`, `pause` and `sigsuspend` then fail with `EINTR` (`sleep` returns the seconds left, `nanosleep` the time left); `read` on a
  pipe, file or terminal and `waitpid` fail with `EINTR` unless the handler has `SA_RESTART`, when they start again. The interrupt is recorded
  only while a call is blocked, so a signal between two calls does not spoil the second. `signal()` installs with `SA_RESTART`, as glibc does.
  Limits: only the main thread is interrupted (a blocking call in another thread is not), a socket read or write is not interrupted, a signal
  between the end of a handler and the next blocking call is lost to `EINTR` as on Linux, and signals sent to another thread with `pthread_kill` are
  not directed. `signal_masks` tests all of this.
  **Ctrl-C and the other console signals (0.7.31).** The shim registers a console control handler (`signal_console.c`). Windows
  calls it on a thread of its own that has none of the state translated code expects, so it only decides: Ctrl-C is `SIGINT`,
  Ctrl-Break `SIGQUIT`, closing the window `SIGHUP`, logoff and shutdown `SIGTERM`. A signal with the default action ends the process
  at once with 128 plus the number (130 for Ctrl-C, what a shell reports), an ignored one is swallowed, and one with a handler is passed
  to a thread the shim makes, which runs the handler like any signal from outside, so the masks and `EINTR` above apply. A blocking
  `read` of a terminal or pipe is cancelled and fails with `EINTR`. A program that turns off `ISIG` still gets the signal: terminal modes
  (`termios`) are not implemented. A press of Ctrl-C needs a console, so `tools/ctrlc_check.py` starts `ctrl_c` in a console of its own
  and types Ctrl-C for the handler, ignore, default and read cases; the corpus runner has no console and runs the program without one.
  `fork_signals` tests handlers, `SIG_IGN`, the default action, child to parent, a reaped child and the `rsync` pattern.
  **Random bytes in a clone (0.7.28).** `BCryptGenRandom` terminates a process that is a clone of a clone (exit code 10,
  no message; found when `rsync`'s receiver, a grandchild, opened `/dev/urandom` for a temporary name), and
  `RtlGenRandom` fails there. The parent therefore draws a 256-bit seed for each child just before the clone, and the
  child expands it with ChaCha20, replacing the key after every request (`random_clone.c`). `fork_random` tests a
  parent, a child, a grandchild and a second child. **Walking a path from `/` (0.7.28).** `rsync` 3.2.8 changes
  directory by opening `/` and then one name at a time. `/` is the current drive's root here, so a drive name below a
  drive root now names that drive, and `O_DIRECTORY` on a name that is not a directory fails with `ENOTDIR` (it
  opened the file). `path_walk` tests both.
  **Quad precision and the programs that need it (0.7.29).** `ffmpeg` imports 38 functions that glibc names with an
  `f128` suffix (`sinf128`, `fmodf128`, `cabsf128`) and `cabsl`, `cexpl`, `csqrtl` and their relatives. A `_Float128` is
  passed in an SSE register under the System V convention, so the compiler does the passing for a shim function;
  mingw has no quad math, so the transcendental functions run in `long double` (64 bits of mantissa) and are widened.
  The rounding functions (`truncf128`, `floorf128`, `ceilf128`, `roundf128`, `rintf128`) work on the quad bits and are
  exact. A quad complex value travels in memory both ways, which is how a struct of two quads is passed, so the shim
  declares it as that struct (mingw has no `_Complex __float128`). Limit: apart from the rounding functions, results are
  correct to 64 bits, not 113 (`float128_math.c`, `float128_math`). **The program's own name as a path (0.7.29).** `argv[0]` is
  rewritten without `.exe`, so it named no file, and `cmake` finds its data directory by testing that path. The absolute
  `argv[0]` now maps to the executable (`self_path`). `cmake` also wants to be started from a directory named `bin`
  with `share/cmake-3.28` beside it, so the sweep lays its bundle out that way. **CPU affinity (0.7.29).**
  `sched_getaffinity` and `sched_setaffinity`, and the same two raw system calls (which `libnuma` makes, and which
  return the byte count), read and set the Windows process mask, the first 64 processors (`sched_affinity`).
- **File mappings.** `mmap` supports files (shared and private views, offsets that are not a multiple of
  Windows' 64 KiB granularity, `msync`, `mprotect`) and anonymous memory (`mremap`, `MADV_DONTNEED`).
  Unmapping part of a file view is accepted but does nothing. `mmap_files` tests it.
- **Wide characters and locales.** The shim's locale is one built-in UTF-8 locale. Multibyte and wide
  conversion, `isw*`/`tow*`, `locale_t` objects and the `_l` variants, `nl_langinfo`, and `iconv` between
  UTF-8, ASCII, Latin-1, UTF-16 and UTF-32 are implemented, which is what libstdc++ needs.
- **Breadth.** Measuring libstdc++, libgcc_s and KeePassXC (84 modules with a runtime pack of 30 Ubuntu
  libraries) found everyday functions still missing (strtok, getopt, getline, asprintf, qsort_r,
  drand48, tsearch, hsearch, single-precision libm, user and group lookups, name services) and they were
  added, with `libc_breadth` comparing them against glibc. Functions with no Windows counterpart
  (inotify, mounts, xattrs, SysV IPC) answer ENOSYS, or accept and ignore harmless requests, in
  `stubs.c`. With them, libstdc++ 12 and 14 and libgcc_s have no missing symbols, and KeePassXC's
  usage-weighted coverage went from 50% to 67%; what remains is X11, GL and EGL.
- **One step from AppImage to bundle.** `crossport convert app.AppImage --shim ... --out dir` unpacks,
  finds the program (through the desktop entry when AppRun is a script), translates it and its
  libraries, and writes `crossport.env`, which the shim applies at start (`APPDIR` and any variables a
  launcher would have set; `${BUNDLE}` is the bundle directory). The shim also sets `HOME`, `USER` and
  `LOGNAME` when Windows does not. Host libraries the AppImage lacks (libstdc++ and similar) come from
  `--runtime <dir>`, searched after the AppDir.
- **The shim must stand alone.** It is linked with `-static-libgcc` so it needs no MinGW runtime DLL (it
  did, until a child process started with a bare environment failed to load it), and it never uses
  compiler TLS (emulated TLS calls pthread functions that resolve to the shim's own SysV exports).
  Microsoft-convention code does not call SysV functions: older GCC releases crash compiling that mix.
- **Smaller pieces:** `dlopen`, `dlsym`, `dlerror` and `dladdr` answer for the shim's own libraries
  (`dlopen` of bundled plugins arrived in Milestone 7), `aligned_alloc`, `posix_memalign` and
  `memalign` (page-backed above 16-byte alignment), read-write locks, condition variables with
  monotonic clocks, random numbers (`getrandom`, `arc4random`), and the `_FORTIFY_SOURCE` variants of
  the string, read, poll, scanf and select calls.

### 2.11 Milestone 6: in-process Xlib

`shim/xlib/` provides libX11 on top of the xcb layer, with no X server. A `Display` is memory laid out like
Xlib's public part (checked against the real headers by `tests/shim/xlib_layout_check.c`). Every window and
pixmap is a drawable record with a 32-bit BGRX pixel buffer (the visual is 24-bit TrueColor, stored in 32
bits per pixel as on Xorg, which `XListPixmapFormats` reports so toolkits size their buffers correctly);
drawing writes the buffer and the window's `WM_PAINT` copies it to the screen, asking the program for an
`Expose` only when the buffer is new or resized. Win32 messages become wire-format events in one queue, and
each display converts them to `XEvent`s, dropping events the window did not select and `ConfigureNotify`s
that report an unchanged size. Focus, enter and leave events come from the matching Win32 messages.

- **Input:** Windows scancodes map to evdev keycodes plus 8, with a US keysym table; `XLookupString` handles
  Shift, Caps Lock and Control. There is no input method (`XOpenIM` returns NULL).
  Windows reports key and button state after an event and X reports it from before, so the converter undoes
  the change for the key or button that caused the event. A window's position is its client origin in every
  call and event, as in X. XTest (`xlib_xtest.c`) turns `XTestFake*` calls into real input (`SendInput`,
  `SetCursorPos`), after bringing one of the program's windows to the foreground. A pointer move is
  delivered by Windows as a low-priority message, so the call dispatches the program's messages before it
  returns, which keeps injected events in order. `xlib_input` compares the result with Xvfb.
- **Properties:** a table keyed by window and atom, kept in wire form and widened to 8-byte longs for
  format-32 reads. `PropertyNotify` is posted when selected. The title and `WM_PROTOCOLS` properties also
  reach the xcb layer.
- **Waiting:** the display descriptor is an eventfd that is readable exactly while events are pending, and
  `poll` pumps window messages while it waits, so toolkit event loops block instead of spinning.
- **Not provided:** extensions answer absent (so clients use the core protocol), selections answer "no
  owner", and cursors and most window-manager hints are accepted and ignored.
- **Drawing:** rectangles, 1-pixel lines, points, area copies and images (ZPixmap 32 and 24 bit, XYBitmap).
  Arcs, polygons, text and fonts are not done.

`sdl2_input` runs libSDL2's keyboard, text, pointer and wheel handling on the shim, driven by XTest, and matches
Linux. `xlib_draw` compares drawing with a real server under Xvfb in CI. `sdl2_window` runs the unmodified Linux
libSDL2 (X11 driver, window-surface path) and matches Linux pixel for pixel, including a hash of the whole
surface. SDL2 uses libraries the machine may not have (libasound and similar), so that case translates with
`--stub-missing`: a library or symbol that nobody provides is bound to a shim function that returns 0 and
the translator lists what it stubbed. A stubbed symbol fails quietly, so a case that needs one must say so.

OpenGL (`shim/gl/`) follows the WGL passthrough decision in section 6. `tools/gen-gl-thunks.py` reads the
pinned `gl.xml` and emits one thunk per desktop command, which resolves its real entry point on first use
(`opengl32.dll` exports GL 1.1; later commands come from `wglGetProcAddress`, which needs a current context,
so a thunk with no target yet is retried on its next call). Commands that take or return function pointers
(the debug-message callbacks) are written by hand and never call the program back. GLX is one framebuffer
configuration and one visual, because a window gets one Win32 pixel format: double-buffered RGBA, 8 bits per
channel, 24-bit depth, 8-bit stencil. GLX creates contexts without a drawable, so they are made on a hidden
window with that format and bind to real windows later. A window an OpenGL context draws to is flagged so the
software pixel buffer is never copied over it. `gl_window` matches Linux (Mesa under Xvfb) against Windows
(Mesa llvmpipe's `opengl32.dll`, staged by `tools/ci/install-opengl-windows.sh`) frame for frame.

EGL (`egl_*.c`) is the same layer under a different API: one display and one configuration, window surfaces
(an X window) and pbuffers (a hidden window of the requested size), and contexts made through the same
bootstrap window. A program that binds the OpenGL ES API gets a context through WGL's ES profile
(`WGL_EXT_create_context_es2_profile`), so a driver without it refuses with `EGL_BAD_MATCH`; OpenGL ES 1 is
not offered. Choosing a configuration filters on what a program can ask for (sizes are minimums, and
multisampling, pixmaps or ES 3 find nothing), so a program falls back as it would on a smaller driver. The
error code is per thread, kept in a thread cell. `egl_window` matches Linux on a window surface, a pbuffer and
an ES 2 context.

Crashes in translated code are reported by `shim/crash.c`: the exception kind, the faulting module and offset,
and a rough call trail. Windows cannot unwind through translated frames (they have no unwind data), so a
vectored handler does the reporting instead of the unhandled-exception filter. `tools/ci/symbolize.py` turns
the shim offsets in a report into function names.

The clipboard is bridged for text (`xlib_clipboard.c`, `xlib_selection.c`). When a program takes CLIPBOARD, the shim
asks it for UTF8_STRING like any requestor (a pseudo window stands in) and puts the answer on the Windows clipboard.
When nobody in the process owns CLIPBOARD but Windows holds text, requests are answered from it and a pseudo owner is
reported. `GetClipboardSequenceNumber` tells when another program has replaced a published copy, and the owner is then
sent `SelectionClear`. Other formats (images, files) are not bridged.

The runtime pack is built by `tools/runtime/`: `pack-spec.json` names packages and suites, `pin_pack.py` writes
`pack.json` (URL and SHA-256 of every package, from a dated snapshot), and `fetch_pack.py <pack.json> <cache>
<out>` verifies and unpacks the libraries; pass `<out>` to `--runtime`.

A real SDL2 program is part of the corpus: `tests/corpus/apps/sdl2_tests` builds SDL 2.30.9 and its `testautomation`
harness from pinned source, packages them as an AppImage, and runs the suites on Linux under Xvfb and translated on
Windows. The Render and Video suites found two real gaps (`XQueryTree` and the text-property calls, whose stubs left
their outputs unset, so SDL freed garbage). A stub that returns success without writing its outputs is the pattern
to avoid.

Milestone 6 is complete; Qt and GTK applications are Milestone 7.

### 2.12 Milestone 7: the red zone and plugins

**The red zone.** x86-64 Linux code may keep data in the 128 bytes below its stack pointer, and real AppImages
are built that way (the corpus uses `-mno-red-zone`, except `red_zone`). Windows writes below a thread's stack
pointer in three cases: it runs an APC or I/O completion routine, it dispatches an exception, or the thread
calls into the kernel and a callback comes back (window messages, hooks). The audit:

- *Callbacks and window messages* happen inside a call into the shim. A function that makes a call keeps nothing
  live below its stack pointer (only a leaf function does, and a leaf function makes no calls), so they are safe.
  Window procedures only record events; they never run translated code.
- *APCs* arrive only while a thread is in an alertable wait or has requested a completion routine. The shim uses
  none (`SleepEx`, the `Ex` waits, `ReadFileEx`, `QueueUserAPC`, `SuspendThread` and the like), and
  `tools/ci/check_alertable.py` fails the build if one appears.
- *Signals* are never delivered asynchronously: `raise` and `abort` call the handler on the raising thread.
- *Exceptions*: a hardware fault in translated code is reported and ends the process; nothing resumes translated
  code after one.
- *What is left* is code outside Crossport: a debugger, an overlay or an antivirus product that queues a special
  user APC on a running thread, or injects a thread. Nothing in a user-mode program can stop that.

So the decision recorded in section 6 needed no separate message threads: the shim already runs translated code
only on threads that never enter an alertable wait. `red_zone` (built with the red zone, and failing to build if
the compiler stops using it) runs leaf functions on three threads while the main thread sends and receives X11
events, and prints checksums that must match Linux's.

**Raw system calls.** Section 2.4 says raw `syscall` instructions are redirected into the shim. They are not yet:
the translator counts them per module and warns, and a program that executes one misbehaves. A redirect that used
a `call` would also write the return address into the red zone of the leaf function that executed it, so the
redirect must be a jump with the return address kept in a register or a per-thread cell. The corpus, the SDL
harness and the libstdc++ runtimes contain none.

**The xcb requests.** A toolkit speaks xcb, not Xlib. `xlib_xcb_core.c`, `xlib_xcb_window.c` and `xlib_xcb_draw.c`
carry out each request when it is made and keep its reply, with the sequence number as the cookie, until the
program collects it. They share the tables the Xlib layer keeps (properties, pixel buffers), so a window made either
way is the same object. XKEYBOARD is the one extension that answers (`xcb_xkb.c`,
`xcb_xkb_map.c`, `xcb_xkb_names.c`): libxcb-xkb sends through `xcb_send_request`, so the requests are answered in the
wire layout (UseExtension, PerClientFlags, GetState, GetControls, GetMap, GetNames and the empty compat and indicator
maps) from one US keymap, which is what libxkbcommon-x11 needs to build Qt's keymap. Modifier changes become
XkbStateNotify events for a client that selected them. What is not there: selection transfers
(ownership is tracked, a conversion is answered as empty), XKB group switching, Xlib's XKB descriptor structures
(`XkbGetMap` answers NULL), and every other extension. The exported
`xcb_create_window` and `xcb_change_property` register the pixel buffer and store the property; the Xlib layer
reaches the plain forms (`xcb_window_create`, `xcb_property_effects`) because it does that itself.

**The window thread.** Win32 delivers a window's messages only to the thread that created it, and a toolkit reads
events on a different thread than the one that made its windows. `xcb_ui.c` therefore starts a thread of the shim's
own, the first time a window is made, that creates every window and runs the message loop. Creating, destroying
and focusing a window (and the pointer capture) run there; `ShowWindow`, `SetWindowPos` and the like are made from
the caller's thread and carried out by the window thread. The window procedure turns messages into X events on that
thread, and the event queue wakes waiters with a condition variable and the display's poll descriptor with an
arrival hook. The rule from section 2.11 still holds: never call a Win32 function that waits for the window thread
while holding the Xlib lock, because the window procedure takes it too.

**What a toolkit expects of its process (found with KeePassXC).** `readlink("/proc/self/exe")` returns
`CROSSPORT_PROGRAM`, which `convert` sets to the program's original place inside the AppDir, because toolkits find
`../share`, `../lib` and `../plugins` from it. glibc keeps `pthread_self()` at `%fs:0x10` and Qt reads it inline, so the
thread control block holds the same pthread object `pthread_self()` returns (a mismatch makes Qt queue every slot
call). A window must report MapNotify (`xcb_map_window`) before a toolkit paints it. `/dev/urandom` is a descriptor
kind that reads the system generator. fontconfig reads a `fonts.conf` that `convert` writes beside the program,
listing the Windows fonts directory. For finding such gaps: run with `CROSSPORT_TRACE=1` (drawing requests and
paints), `CROSSPORT_DUMP_WINDOWS=<directory>` (every window that painted is written to
`window-<id>.ppm` about twice a second, so a run that a timeout kills still leaves its last picture; the corpus checks
them with `tools/corpus/window_check.py`), and under `gdb` from MinGW, which resolves the exported names of translated libraries
(`libQt6Core.so.6!_ZN7QObject6senderEv`) and so can count calls and read arguments.

**What GTK expects (found with gedit).** A JuNest AppImage keeps a whole Arch root in `.junest`; `unpack` moves
its children up beside `AppRun`, so the program is `usr/bin/gedit` as in any AppDir. GLib, GTK and gdk-pixbuf
find their data through absolute paths (`/usr/share/glib-2.0/schemas`), so the AppDir stands in for the system
root: a path under `/usr`, `/etc`, `/lib`, `/lib64`, `/opt` or `/var` that exists nowhere else is looked up inside
`APPDIR`. The X extension libraries (`libXext`, `libXrandr`, `libXi`, `libXfixes`, `libXrender` and the rest) are
provided by the shim, since they call Xlib's private wire interface; the display has no extensions, so they answer
"not present", except `XAddExtension`, which cairo needs to get a surface. cairo draws through `XPutImage` after
`XInitImage`. `dlsym` on the program handle searches all loaded modules, as one global scope does on Linux
(GtkBuilder finds `*_get_type` functions that way). The main thread's stack is 8 MiB and committed up front,
because Windows grows a stack only one guard page at a time and a frame larger than a page would fault.

**Short thread-local accesses.** An FS-relative instruction shorter than the 5-byte jump that redirects it
(a 4-byte `mov %fs:0x28(%rdx),%eax`, for instance) is moved into a stub with its neighbours. The group is the
smallest straight-line run of at most three instructions on each side that is at least 5 bytes, contiguous, has no
direct branch landing inside it, and holds nothing but ordinary instructions and conditional jumps. The stub
saves the scratch register, loads the thread pointer, runs the group (FS accesses retargeted, jumps re-encoded
with their original targets), restores the register and jumps back. Two accesses that each use a base and an index
cannot share a stub. When no group is safe the translator fails and shows the instruction.

What the group rule does and does not establish. Branch targets are collected over every code range of the
module, so a jump from a compiler-split cold block back into another range is seen. The places a computed jump
(`jmp *%rax`) can land are found from the instructions that name them: a RIP-relative `lea` of an address inside code
(a label whose address is taken) counts, and so does every entry of a `switch` jump table that such a `lea` points to
(entries are read as 32-bit offsets from the table, up to 4096, while they point into code). A group never hides any
of these. Not recovered: a table whose entries are absolute addresses or are reached without a `lea`, a code address
built any other way (an arithmetic offset from a function address, say), a branch into a group from another module,
and one from code the unwind ranges do not cover. The invariant claimed is therefore: no direct branch and no jump
table entry or address-taken label known from the module's own unwind ranges lands inside a moved group. It is not a
proof that every accepted rewrite is safe. (The first version of this check refused any function that contains a
computed jump; that was too strict and is gone, since it stopped `fish`, `cmake` and `libgomp` from translating.)

**Plugins.**

Qt and GTK open their plugins with `dlopen`, so plugins are translated ahead of time like everything else.

- **Which files.** `--plugin-dir <dir>` (repeatable) names directories scanned, recursively and without following
  links, for ELF shared objects. `convert` adds the AppDir's `usr/plugins` when it exists. A file that is already a
  startup library is skipped. More than 128 plugins is an error (the wrong directory, usually). The bundle is
  flat, so two plugins with one file name are refused.
- **Graph.** Plugins, and libraries only they need, come after the startup modules (`ModuleGraph::lazy_start`).
  Startup order and the executable's module list never include them. Each lazy module records the lazy modules
  to initialise before it (`lazy_init`), and its start-info table lists them, dependencies first.
- **Scope.** Every module has a lookup scope (`ModuleGraph::scopes`): all startup modules, then for a plugin itself
  and the lazy libraries it needs. Interposition by the program still wins, as in ELF, and two plugins exporting one
  name do not see each other.
- **Run time.** `dlopen("dir/libx.so")` maps the base name to `libx.so.dll` beside the executable (`plugin_load.c`),
  loads the libraries its start info lists, then `shim_activate_module` adds it to the module table, patches its
  thread-local stubs, binds its imports, and runs its constructors. The table is the one the unwinder and crash
  reports read, so exceptions and reports cover plugins. `dlsym` on the handle reads the DLL's exports.
- **Limits.** Threads that exist when a plugin opens see zeroed thread-local storage for it (later threads get its
  template), `dlclose` does not unload, and `dlsym` does not search a plugin's libraries.
- **Modules named only at run time.** A program may build the path of a shared object while it runs (Ruby loads
  `monitor.so` from `/usr/lib/x86_64-linux-gnu/ruby/3.2.0` after `require`). Translation cannot see such a name, so the
  user supplies the directory: the same `--plugin-dir` makes each `.so` a `<name>.so.dll` beside the executable, and
  `dlopen` of any path ending in that base name finds it. Translating a `.so` on first `dlopen` instead would need the
  whole translator (parser, relinker, PE writer, run-time imports) inside the shim, a write-and-load cycle at run time
  and a second code path to verify, so it is not done. The application sweep lists such modules in
  `tools/appsweep/modules.py`. `dl_module` covers the path computed at run time.
- **Verification.** `dl_plugin` runs on Linux and translated on Windows with the same output: a missing library,
  construction order, calls into the program, same-named exports, reopening, and a thread-local counter.

## 3. Shim ABI

Translated code keeps Linux conventions internally. Only the boundary into shims needs care.

- **Calling convention:** shim exports use `__attribute__((sysv_abi))`; internal calls into Win32 use the Microsoft x64 convention. GCC and Clang generate the thunks.
- **Data model:** Linux is LP64, Windows is LLP64. Shims use Linux type definitions and struct layouts (`stat`, `dirent`, `timespec`, and others).
- **`long double`:** 80-bit on Linux; handled explicitly at the boundary.

### Shim set (driven by the AppImage excludelist)

1. glibc and pthreads on Win32/NT (largest component)
2. Vulkan: near passthrough to `vulkan-1.dll`
3. OpenGL: vendor WGL driver or Mesa Zink
4. X11 / xcb / Wayland client libraries on Win32 windowing (hardest component)

## 4. Known limits

- **JIT code** is generated at runtime and cannot be statically translated. JIT-based apps are out of scope.
- **`fork()`** is a copy-on-write process clone (section 2.10, "fork"). Only the forking thread exists in the child, `pthread_atfork` handlers do not run, and a child cannot start programs once its parent has exited.
- **GNU `grep` and `find`** need glibc's regex API (`re_compile_pattern`, `re_search` and friends) and a few group-database
  calls, and do not translate yet. Stock `du`, `wc`, `cat`, `head` and `tr` do (CHANGELOG 0.7.17).
- **Signals** map imperfectly onto structured exception handling.
- **Filesystem semantics** (case sensitivity, `/proc`, `/dev`, symlinks, permission bits) require emulation in the shim.

## 5. Verification harness

Built before the translator, because agents and humans both need fast, objective feedback.

- **Windows CI:** every translated binary runs on real Windows automatically.
- **Differential testing:** run the original on Linux and the translation on Windows, then compare stdout, stderr, exit code, and files written.
- **Coverage dashboard:** count glibc symbols and syscall sites used across the corpus versus those implemented.
- **Crash diagnostics:** preserve symbol information through translation so `cdb` crash addresses map back to original ELF functions.

## 6. Open decisions

### Decided

- **Translator language:** Rust, with the `object` crate (pinned) for reading ELF. The PE image is written by Crossport itself.
- **libc shim base (Milestone 1):** written from scratch in C. Adapting newlib or mingw-w64 can be revisited at Milestone 4, when the surface grows.
- **Output form:** a loose bundle directory (`.exe`, DLLs, data). A single-file executable can come later.
- **Project license:** MIT.
- **Milestone 5 sample (decided 2026-10-29):** offscreen first. The sample renders to an image, reads it
  back and writes a PPM, so Linux and Windows output can be compared byte for byte with no window. A
  windowed triangle comes second.
- **Milestone 5 window surface (decided 2026-10-29):** a minimal xcb shim (connect, create window, map)
  backed by one Win32 window, with `VK_KHR_xcb_surface` implemented on top of `VK_KHR_win32_surface`. It
  is the seed of the Milestone 6 X11 work.
- **Milestone 5 CI driver (decided 2026-10-29, revised the same day):** Mesa lavapipe on both runners,
  because hosted runners have no GPU. SwiftShader was the first choice, but it publishes no binaries, so
  it would have meant building it from source on both operating systems. Linux gets lavapipe from the
  distribution packages; Windows gets the LunarG Vulkan runtime (the loader) and the mesa-dist-win
  lavapipe build, each pinned and checksum-verified by `tools/ci/install-vulkan-windows.sh`. The two
  Mesa versions can differ, so the sample prints only driver-independent output: colour probes in
  sixteenths and a hash of which pixels the triangle covers.

- **Milestone 6 OpenGL backend (decided 2026-11-01):** WGL passthrough. The shim exports libGL, libGLX and
  libEGL and forwards to `opengl32.dll` through WGL, with one thunk per command generated from a pinned
  `gl.xml` (as the Vulkan layer is from `vk.xml`). There is no new runtime dependency. CI runners have no
  GPU, so Windows CI uses a pinned, checksum-verified Mesa llvmpipe `opengl32.dll`, as Milestone 5 does
  with lavapipe. ANGLE and Mesa Zink were considered and not chosen (a large pinned dependency to ship and
  keep patched, and a second native API to build, respectively).

- **Distributions (decided 2026-11-04):** Crossport is one project with a separate distribution for each
  target platform, and each translates AppImages built for its own platform's architecture. The Windows
  x86-64 distribution translates x86-64 AppImages. The macOS Apple silicon distribution (Milestone 10)
  translates aarch64 AppImages (aarch64 ELF to arm64 Mach-O), natively, with no emulation. There is no
  universal package, and Rosetta 2 is not used: the Rosetta route (x86-64 Mach-O run by Apple's translator)
  was considered and rejected, because the runtime translation would be Apple's, it costs speed, and Apple has
  announced that Rosetta will be reduced. An app that wants both platforms publishes an x86-64 AppImage and an
  aarch64 AppImage. The shim is therefore a portable core plus one backend per target.

- **Host libraries (decided 2026-11-04):** the runtime pack is built from pinned, checksum-verified Ubuntu
  packages (the newest libstdc++ and libgcc_s, because an AppImage built with a newer GCC needs the newer
  symbols, and the oldest LTS for the rest), fetched by a script like `tools/ci/install-vulkan-windows.sh`.
  Libraries inside the AppImage always win over the pack, and anything that touches the operating system is
  implemented by the shim. Crossport does not host binaries. A library nobody supplies is bound to
  `--stub-missing`.
- **Red zone (decided 2026-11-04):** translated code runs only on threads that never enter an alertable wait, and the shim never queues
  an APC (CI enforces it), so Windows never dispatches one onto a thread that is using the 128 bytes below
  `rsp`. Window messages arrive inside shim calls, never between the instructions of a leaf function, so separate
  message threads proved unnecessary (section 2.12). Exceptions are the exception: the vectored crash
  handler only reports and never resumes translated code.
- **Core X fonts (decided 2026-11-04):** `XLoadQueryFont` and the other server-side font calls are not
  implemented and fail cleanly. Toolkits draw text with freetype and fontconfig from the runtime pack, which
  is what Milestone 6 and 7 programs use. Revisit if a real program needs core fonts.

- **Installer technology (decided 2026-11-05):** a native Rust wizard under `installer/`, which is both the
  Crossport setup program and the launcher that opens an `.AppImage`; both share one library for paths,
  registry entries, shortcuts, uninstall manifests and the conversion report. Options considered:
  - *MSIX package:* needs a trusted signing certificate to install at all, installs only under
    `WindowsApps` (never `Program Files\Crossport` or a chosen path), has no path picker, and cannot register
    an install per AppImage from a launcher. It may return later as an optional Store or winget package of
    Crossport itself.
  - *WiX MSI with a Burn bootstrapper:* a solid package for Crossport itself, but heavy XML, an extra
    toolset to pin, and MSI is a poor fit for one install per AppImage created at run time, so the launcher
    would still be a second technology.
  - *Inno Setup:* the quickest wizard for Crossport itself, but a closed-source Pascal toolchain to pin, and
    the launcher would again be separate.
  - *Rust wizard (chosen):* one codebase and toolchain for both parts, no extra tools in CI, logic testable
    without a GUI. The cost is writing the wizard and the install and uninstall steps ourselves.
  An app installs to `Program Files\Crossport\<app>` (machine scope, elevation requested only then) or to
  `%LOCALAPPDATA%\Programs\Crossport\<app>` (user scope, no elevation). Registration follows the scope:
  `HKLM` for machine, `HKCU` for user.

### 2.9 Milestone 5 implementation notes

- **Entry points.** `libvulkan.so.1` is provided by the shim. `tools/gen-vulkan-thunks.py` reads the
  pinned registry (`third_party/vulkan/vk.xml`) and emits one `LIBC_FN` thunk per command, which calls the
  real entry point in `vulkan-1.dll`. Vulkan's types are fixed width, so the only difference between the
  two sides is the calling convention, and the thunk bridges that. Registry types map to ABI classes
  (pointers, 32 and 64-bit integers, floats); a command that takes a struct by value fails generation.
- **Loading.** `vulkan-1.dll` is loaded on first use, so programs that never use Vulkan do not need it.
  Core commands are bound from the loader's exports; extension commands come from
  `vkGetInstanceProcAddr` with the first instance the program created. With no loader, result-returning
  commands fail with `VK_ERROR_INITIALIZATION_FAILED`.
- **GetProcAddr.** `vkGetInstanceProcAddr` and `vkGetDeviceProcAddr` return the shim's SysV thunks, never
  the real Microsoft-convention pointers, and return null for anything the real loader does not provide.
- **Known limit.** Function pointers the program passes into Vulkan (allocation callbacks, the debug
  messenger callback) are called by the driver with the Microsoft convention and are not yet thunked in
  that direction.

- **D-Bus (decided 2026-11-09):** a session bus daemon of our own, `crossport-bus`, a small Rust program with no
  dependencies (`bus/`). Qt and GTK talk to a session bus for single-instance handling, notifications, screen
  saver inhibition, portals and the secret service; without one they run with those features missing. The options
  were: (a) translate Ubuntu's `dbus-daemon` with Crossport itself, (b) implement the bus inside the shim, (c) write
  a daemon. (a) gets real behaviour for free but ties the bus to the Linux build's configuration and dependencies
  (policy files, systemd and audit stubs, credential passing) and can only be tested through CI; (b) puts a
  message router in every program's address space and gives each program its own bus, which is wrong for
  programs that talk to each other; (c) is one process per user session, written once, tested against real
  libdbus clients on Linux CI and on Windows. The daemon listens on `127.0.0.1` with the `nonce-tcp` transport:
  Windows' Rust standard library has no Unix sockets, and the nonce (a random file only the user can read, which
  the client sends first) keeps other users of the machine out. Clients authenticate with EXTERNAL or ANONYMOUS and
  the nonce is the real check. It supports the methods of `org.freedesktop.DBus` that toolkits call (Hello,
  RequestName and its queueing, ReleaseName, NameHasOwner, GetNameOwner, ListNames, AddMatch, RemoveMatch, GetId,
  Ping), match rules with sender, interface, member, path and string arguments, unicast and broadcast routing,
  `NameOwnerChanged`, and errors for calls whose service is missing or dies. It does not pass file descriptors,
  activate services, or enforce policy. The shim starts it on demand and sets `DBUS_SESSION_BUS_ADDRESS`
  (section 2.13).

- **Signals between processes (decided 2026-12-04):** a pipe mailbox per forking process, read by a thread in the target
  (the notes on `fork` above, "Signals between processes"). The options were: (a) named events or pipes keyed by process id, which
  would reach any shim process but cannot be opened in a clone (named objects fail there), so the `fork` family that
  needs signals most would be left out; (b) an APC or a suspended-thread context change on the target's main thread,
  which would interrupt blocking calls as Linux does but breaks the red-zone decision above; (c) inherited anonymous
  pipes (chosen), which work in clones and need no new privilege, at the cost of reaching only a process's parent and
  forked children and of running the handler on a helper thread.

### Open

Nothing is open at the moment.
