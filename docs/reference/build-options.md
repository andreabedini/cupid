# Build options and install layout

The meson options that configure a Cupid build, and where `ninja install`
puts things.

## Setting options

Options are given as `-Dname=value` to `meson setup`, or changed later
with `meson configure build -Dname=value`.  `meson configure build`
with no arguments lists every option with its current value.

## Cupid options

| Option | Type | Default | Meaning |
|---|---|---|---|
| `cupiddir` | string | `libdir/cupid` | Directory for the Cupid libraries |
| `libraries` | boolean | `true` | Build the Haskell libraries and the tests |
| `line-editor` | `isocline`, `none` | `isocline` | Line editing, history and Tab completion at the prompt, with isocline, which meson downloads and builds as a subproject; `none` reads plain lines |
| `char-encoding` | `utf8`, `locale`, `none` | `utf8` | Encoding for character I/O; see [Character encoding](../inside/character-encoding.md) |
| `profiling` | boolean | `false` | Heap profiler: the `-d` option, output in `profile.hp` for hp2ps |

The platform facts are not options: they are written down in
`src/sysdeps.h` and the generated `src/platform.h`, and the type widths
and constants for the base library are computed at build time by
`libraries/tools/mksysconfig.c`.

## Standard meson options used

| Option | Default | Meaning |
|---|---|---|
| `prefix` | `/usr/local` | Install prefix |
| `bindir` | `bin` | Programs, under the prefix |
| `libdir` | `lib`, `lib64` or `lib/<triplet>`, as meson detects | Parent of the default `cupiddir` |
| `buildtype` | `debugoptimized` | Compiler optimisation and debug info.  `debug` also keeps assertions enabled and checks at the type checker's entry points that a type, kind or predicate has that shape and that a table handle is in its table, reporting a failure as an internal error naming the function (see `src/tagcheck.h`) |
| `c_std` | `c2x` | The C dialect, C23 under the name meson 1.3 accepts; the sources need it |

## Install layout

With the default prefix, on a system where `libdir` is `lib`; elsewhere
read `libdir` for `lib` in the paths under `lib/cupid`:

| Path | Contents |
|---|---|
| `/usr/local/bin/cupid` | The interpreter |
| `/usr/local/lib/cupid/packages/cupid/` | `Cupid.Prelude` and the other `Cupid.*` modules |
| `/usr/local/lib/cupid/packages/base/` | The `base` library, with the `Prelude` module |
| `/usr/local/lib/cupid/include/HsFFI.h` | Header for FFI stubs |
| `/usr/local/lib/cupid/demos/` | Example programs |
| `/usr/local/lib/cupid/docs/` | This documentation |
| `/usr/local/lib/cupid/README.md`, `License`, `Credits` | |
| `/usr/local/share/man/man1/cupid.1` | Manual page |

`ninja -C build install` honours `DESTDIR`.  The library directory,
`/usr/local/lib/cupid` above, can be moved with `-Dcupiddir=DIR`; the
default for [`CUPIDDIR`](environment-variables.md#cupiddir) follows it.
It is the `{Cupid}` of the default search path, whose
`{Cupid}/packages/*` entry is the only system-wide one: a library copied
into `packages/`, next to `base` and `cupid`, is found by everyone who
uses the installation.  See
[Add a library to the search path](../how-to/add-a-library.md).

## Build tree layout

| Path | Contents |
|---|---|
| `build/src/cupid` | The program |
| `build/src/config.h`, `platform.h` | Generated headers |
| `build/libraries/cupiddir/` | The assembled libraries, in install layout |
| `build/libraries/mksysconfig` | The generator for the platform-dependent library parts |

## Targets

| Command | Effect |
|---|---|
| `ninja -C build` | Build everything |
| `ninja -C build install` | Install |
| `ninja -C build clang-tidy` | Run the curated static analysis |

## See also

- [Build Cupid on Linux and macOS](../start/build-on-linux-and-macos.md)
- [Platforms and the build](../inside/platforms-and-the-build.md)
  on why nothing is probed
