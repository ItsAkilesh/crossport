# Functions that succeed without doing what the name says

Generated from the source on 2026-12-01 (version 0.7.27 plus the commits after it). The shim exports 5,661 names (the export table of the 0.7.27 build); this lists the ones
that return success, or an empty result, without the effect a Linux program expects. A program that checks the result sees success, so these
are the places where a compatibility result can be misleadingly good. They are grouped by what a program loses.

## Counts

| Kind | Count | Where |
|---|---|---|
| Functions whose whole body is `return 0` (explicit) | 41 | various, listed below |
| `STUB_ZERO`: ignore arguments, return 0 | 219 | `xlib_absent.c` 164 (Xlib and extension calls, "not available"), `stubs.c` 55 |
| `STUB_FAIL`: fail with `ENOSYS` | 115 | `stubs.c` (inotify, mount, semaphores, `clone`, `setgid`, ...) |
| `STUB_NULL`: return `NULL` | 11 | `stubs.c` (`getmntent`, `fmemopen`, `open_memstream`, ...) |

Counted with a script over `shim/*.c` at the final commit (macro uses, not the macro definitions). So 260 functions (41 plus 219) succeed or return an
empty result without their effect.

`STUB_FAIL` and `STUB_NULL` fail visibly (`ENOSYS`, `NULL`) and are the safe kind. The rest need a judgement.

## Silent success that loses something

| Function | What a program expects | What happens | Effect |
|---|---|---|---|
| `flock`, `lockf`, `lckpwdf`, `ulckpwdf` | mutual exclusion between processes | returns success, locks nothing | two processes can both "hold" the lock; data races, not an error |
| `pthread_mutexattr_setpshared`, `pthread_condattr_setpshared`, `pthread_rwlockattr_setpshared` | a process-shared object | accepted; the object is process-local | cross-process synchronization silently does not work |
| `pthread_mutexattr_setrobust`, `pthread_mutexattr_setprotocol` | owner-death recovery, priority inheritance | accepted, ignored | no recovery when an owner dies; no inheritance |
| `__register_atfork` (`pthread_atfork`) | handlers run around `fork` | accepted, never run | state a handler should protect is not protected in a forked child |
| `posix_spawnattr_setflags`, `setpgroup`, `setsigdefault`, `setsigmask` | child gets the process group or signal state | accepted, ignored | the child starts with Windows' defaults |
| `pthread_sigmask`, `sigprocmask`, `sigsetmask` | block signals | accepted, nothing blocked | only matters for signals the shim can deliver (see `kill` below) |
| `setrlimit`, `setpriority`, `nice`, `personality` | limit or priority change | accepted, ignored | limits are not enforced |
| `setpgid`, `tcsetpgrp`, `tcflush`, `tcflow` | process-group and terminal control | accepted, ignored | job control does not work |
| `mlock`, `mlockall`, `munlock*`, `posix_fadvise*`, `posix_madvise`, `malloc_trim`, `malloc_info` | hints | accepted, ignored | none, they are hints (`mlock` gives no residency guarantee) |
| `chown`, `lchown`, `fchownat`, `lchmod` | change owner | accepted, nothing changes | Windows files have no Unix owner; a program that later reads the owner back sees a different one |
| `pthread_setcancelstate`, `pthread_testcancel` | cancellation control | accepted | `pthread_cancel` itself fails with `ENOSYS`, so this is consistent |
| Xlib and extension functions in `xlib_absent.c` | the X feature | return 0 ("no", `NULL`, `False`) | the display reports no extension, so toolkits take their fallback path; calls a program makes unconditionally return an empty result |

## Fixed in this revision

- `sync_file_range` returned success without writing; it now flushes the whole file (`fsync`), stronger than asked.
- `syncfs` returned success without writing; it now flushes the file the descriptor names. Windows has no file-system-wide flush, so this is weaker than Linux's `syncfs` and says so.

## Signals between processes

`kill(pid, sig)` to another process ends that process (and the parent's `waitpid` reports the signal); the target's handler never runs, and
`SIGUSR1` and `SIGUSR2` have no handler delivery across processes. `rsync` tells its receiver to finish with `SIGUSR2`, copies the data correctly,
and then exits with status 16 for that reason. Delivering signals between a parent and a forked child would need a mailbox of anonymous
objects inherited at `fork`, because named kernel objects do not work in a forked child (see `docs/DESIGN.md`, "fork").

## Why most are left as they are

Changing a success into `ENOSYS` makes a program that only sets an attribute it never relies on stop working, and the differential tests
compare against Linux, where these calls succeed (`libc_sweep5` calls the process-shared attribute setters and expects 0). The safer course
here is the documented limit above plus the compatibility results naming the affected programs, not a silent behaviour change just
before a release. Where a failure would be unambiguous and cheap (a durability call that must not claim to have written), it was fixed.
