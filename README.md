# Cooper-Software

The primary CuPk package source for **CooperOS 1.1.0**.  Packages install
under `\software\application\<belonging>\` and are built from freestanding C++
CuEx programs that use the native CuKernel `int 0x80` system call ABI.

## Layout

```
Cooper-Software/
  LICENSE                  Apache License 2.0
  lib/libcu.hpp            freestanding syscall wrappers and string helpers
  lib/start.cpp            _start, exit(code), and memory primitives
  packages/coreutils/      echo cat ls cp rm mkdir pwd
  packages/system/         help cup cuinstaller
  packages/editor/         edit
  tools/build.py           build every package into build/packages/*.cupk
  tests/test_packages.py   build + cuco round-trip tests
  build/                   generated output (ignored)
```

Each package directory contains a `package.json` source manifest:

```json
{
  "name": "coreutils",
  "version": "0.1.0",
  "arch": "x86_64",
  "description": "CooperOS core command-line utilities: ...",
  "relying": [],
  "programs": ["src/echo.cpp", "src/cat.cpp"],
  "auto": []
}
```

* `name` is the CuPk **belonging**: the install identity and directory.
* `relying` is a list of dependency lines (`name`, `name >= 1.2.0`, ...).
* `programs` lists C++ sources; each source stem becomes `<stem>.cuex` under
  `prog/` in the CuPk.
* `auto` optionally lists `.cush` AutoRun scripts.

`tools/build.py` maps the manifest to `cuco.build_cupk(belonging=name,
arch=arch, version=version, rely=relying, prog={"<stem>.cuex": bytes},
auto=..., description=...)`.

## Requirements

* Python 3.10+.
* The CuKernel checkout, for `tools/cuco`, `tools/mxa` and `tools/linker`.
* LLVM/Clang and lld.

Tool discovery uses environment overrides with these defaults:

| Variable | Default |
|----------|---------|
| `CXX` | `F:\LLVM\bin\clang++.exe` |
| `LD` | `F:\LLVM\bin\ld.lld.exe` (recorded, unused) |
| `CULINKER` | `J:\CuKernel\tools\linker\culinker.py` |
| `CUKERNEL_ROOT` | `J:\CuKernel` |

The build adds `<CUKERNEL_ROOT>/tools/cuco` and `<CUKERNEL_ROOT>/tools/mxa`
to `sys.path` and imports `cuco`.  A missing directory or import is reported
as a build error.

## Build

```console
$ python tools/build.py --check          # package table, validates manifests
$ python tools/build.py                  # build every package for x86_64
$ python tools/build.py --package coreutils
$ python tools/build.py --keep-clang     # keep build/obj/*.o
$ python -m unittest discover -s tests -v
```

Every build removes `build/` first, compiles `lib/start.cpp` and each program
with:

```
--target=x86_64-unknown-none-elf -std=c++20 -ffreestanding
-fno-exceptions -fno-rtti -fno-pic -fno-pie -fno-stack-protector
-fno-builtin -mcmodel=large -mgeneral-regs-only
-mno-mmx -mno-sse -mno-sse2 -mno-avx -mno-avx2 -mno-80387
-O2 -Wall -Wextra -Wpedantic -Werror
```

then links with CuLinker (`--entry _start --image-base 0x10000000000
--arch x86_64 --sys cu`).  Output is deterministic: `SOURCE_DATE_EPOCH`
defaults to `315532800` (1980-01-01T00:00:00Z), and identical sources produce
byte-identical `.cupk` files.

The driver verifies each CuEx before packing: the MXA container must verify,
`root/magic` must start with `CUEX\0\0\0\0`, byte 44 must be `1` (arch
`x86_64`) and byte 46 must be `1` (system ABI `cu`).  The packaged CuPk is
parsed again with `cuco` to check its metadata and `prog/` members.

> Toolchain note: if the CuKernel `tools/linker/culinker.py` in the working
> tree has the known CuMagic packer bug (`pack expected 15 items`), the build
> prints a warning and retries the link with an in-memory compatibility shim
> that writes the documented 64-byte header (arch at 44, sys at 46).  Kernel
> files are never modified.  A fixed CuLinker is used normally.

## Programs

`coreutils`:

| Program | Behaviour |
|---------|-----------|
| `echo` | writes the raw `CU_SYS_ARGS` string plus a newline |
| `cat` | `CU_SYS_OPEN`/`CU_SYS_READ`/`CU_SYS_WRITE`; one or more paths |
| `ls` | `CU_SYS_LIST` on each argument or on `CU_SYS_GETCWD`; prints `d name/` or `f name` |
| `cp` | reads the source in 8 KiB chunks and rewrites the destination with `O_CREAT|O_TRUNC|O_WRONLY` |
| `rm` | `CU_SYS_UNLINK` for each path |
| `mkdir` | `CU_SYS_MKDIR` for each path |
| `pwd` | `CU_SYS_GETCWD` |

`system`:

| Program | Behaviour |
|---------|-----------|
| `help` | lists `/disk1/system/commands` with `CU_SYS_LIST` |
| `cup list` | scans `/disk1/software/application`, printing each package and its `version` file |
| `cup info NAME` | prints `version`, `belonging`, `arch`, `rely`, `description`, and `prog/` members |
| `cup install` | prints that installation is performed by CuInstaller/the kernel package service and exits 2; no success is fabricated |
| `cuinstaller` | validates `/disk1/system/settings.cfg`, prints the module checklist, accepts `Administrator=`/`User=`/`Guest=` names (or positionals), creates `/disk1/system`, writes `settings.cfg` and `users.tab`, then reports that raw-disk installation is not available in user mode and exits 3 |

`editor`:

| Program | Behaviour |
|---------|-----------|
| `edit FILE [LINE...]` | reads up to 64 KiB into a buffer, prints it, appends each argument as a line until a lone `.`, then saves with `O_CREAT|O_TRUNC`; uses read, write and seek |

## Limitations

* **x86_64 only.**  The repository builds `x86_64` packages; a manifest that
  declares `aarch64` or `all` is rejected by the build driver.
* **User-mode installation.**  `cup install` and `cuinstaller` cannot install
  packages or format disks from ring 3.  `cup install` exits 2 with a precise
  message.  `cuinstaller` writes only `/disk1/system/settings.cfg` and
  `/disk1/system/users.tab`, then exits 3 with a precise raw-disk message; it
  does not claim to format a disk.
* **No console input syscall.**  The native ABI has no stdin.  `echo`/`cat`
  never read it; `edit` takes appended lines from its arguments; `cuinstaller`
  takes account names from `Administrator=NAME`, `User=NAME`, `Guest=NAME` or
  positional arguments.
* **Password hashes.**  `cuinstaller` does not generate SHA-256 password
  hashes in user mode.  It writes `!password-unset` placeholders and tells the
  operator to set passwords with the kernel account service.
* **Fixed discovery paths.**  `help`, `cup` and `cuinstaller` use the documented
  `/disk1/...` layout.  The kernel resolves `/system/...` to `/disk1/system/...`.

## Tests

`tests/test_packages.py` runs the build, checks `--check`, parses every
`.cupk` with `cuco`, asserts the manifest metadata and exact `prog/` member
names, opens each CuEx member with `mxa` to check the arch/sys bytes, and
rebuilds once to confirm byte-identical output.  QEMU and a booted kernel are
not required.

## License

Apache License 2.0; see `LICENSE` (copied from the CuKernel repository).
