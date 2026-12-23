# Known limits

- The C library covers the functions needed by the tests and Clang.  
  For the limits of
  signals, see [Signals](../development/signals.md#signals).
- Unicorn can miss unaligned accesses on `ARM` and unaligned `movaps` on `x86_64`.  
  `--check-align` covers selected 32-bit `ARM` instructions only.
- Native 32-bit `ARM` needs a CPU that runs `AArch32` and a kernel built with `CONFIG_COMPAT`.  
  Where only
  some cores run `AArch32` (the Dimensity 9000), the kernel moves the program to them itself
  (`allow_mismatched_32bit_el0`).
- Natively, 32-bit programs that are not PIE need a low `vm.mmap_min_addr` (see [Native mode](native-mode.md#mode-selection)).
- Under Unicorn and with `--green-threads`, `open` of a FIFO that waits for the other end stops all threads of
  the program.
- Up to 4096 threads can run at a time in 64-bit programs.  
  Other programs take thread stacks (512 KB by
  default, as on Darwin) from 1 GB of address space that the heap shares, so they get fewer than 2000.  
  `pthread_cancel` is deferred only (see [Threads](../development/threads.md#threads)).  
  `armv6`, `armv7` and `armv7s` lack `__thread`.
- The runtime's image table holds the executable, libSystem and 254 dylibs.  
  Beyond that,
  initializers, thread-local storage and unwinding can fail.  
  See [dlopen and the image list](../development/linking.md#dlopen-and-the-image-list)
  for what `dlopen` supports.
- Terminal settings can be changed on a Linux host only, and they are not restored after `SIGKILL`
  (see [Terminals](../development/processes.md#terminals)).  
  A nested run whose parents have ended counts as the outermost one.
- `arm64e`: `--native` does not authenticate pointers, and under Unicorn only programs for macOS do
  (see [`arm64e`](../development/architectures.md#arm64e-and-pointer-authentication)).
- An `x86_64h` executable requires native execution on `x86_64` Linux with the [required CPU features](native-mode.md#missing-cpu-features). Unicorn lacks AVX support.

## macOS hosts

All guest programs use Unicorn on a macOS host. See [running on macOS](../building/macos.md) for setup.

- Pseudo-terminals, terminal settings and extended attributes are unavailable.
- `kqueue` reports no vnode events.
- Process and system queries such as `task_info` and `sysctl` are incomplete.
- Tests that expect users listed in `/etc/passwd` fail.
