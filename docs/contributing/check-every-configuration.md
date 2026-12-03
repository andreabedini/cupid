# Check every build configuration

Build and run the regression suite in each configuration the `profiling`
option and a debug build make, rather than only the one your build
directory happens to be set up with.

## Prerequisites

- meson, ninja, bison, python3 and a C compiler, as for an ordinary build
- a few minutes: four configurations

## Steps

### 1. Run the sweep

```sh
tools/check-configurations
```

It builds and tests the default configuration, `profiling` on its own, a
debug build (`-Dbuildtype=debug`), and both together, and prints a line
per configuration:

```
4 configurations, 4 at a time, under build-configurations

ok   default                        N tests, 0 failed
ok   profiling                      N tests, 0 failed
ok   debug                          N tests, 0 failed
ok   all                            N tests, 0 failed

4 configurations, 0 failed
```

The lines come out in the order the configurations finish, so the order
varies.

A configuration that fails prints the last forty lines of whichever
stage failed -- setup, build or test -- before the final count, and the
script exits non-zero.

### 2. Rerun after a change

The build directories under `build-configurations/` are kept, so a
second run rebuilds only what changed.  To repeat one configuration
while fixing it, name it:

```sh
tools/check-configurations all
tools/check-configurations profiling debug
```

`--list` prints the names.  `--jobs N` sets how many run at once, and
`--build-root DIR` puts the build directories somewhere else.

### 3. Choose a compiler

`CC` is passed through:

```sh
CC=clang tools/check-configurations
```

## Why four configurations are enough

There are only two things to combine, the `profiling` option and a debug
build, so the default, each alone and both together are every
configuration they can make.  Another option would end that: the default,
three alone and all together are five of the eight.  The one bug the
sweep was written after needed two options at once -- `profiling` and
what was then `tag-checks`, now part of a debug build -- and was caught
only by the run with all of them on.

## See also

- [Platforms and the build](../inside/platforms-and-the-build.md#every-configuration-is-tested) for why
  the suite runs under every option
- `.github/workflows/ci.yml`, which runs this on Linux and macOS with
  both gcc and clang
