# Running cupid

Run the interpreter: the prompt, a program, or the compiler for foreign
imports.

## Synopsis

```
cupid [option ...]
cupid [option ...] file [argument ...]
cupid [option ...] -i file-or-module ...
cupid [option ...] --ffi file [compiler-argument ...]
cupid --help
cupid --version
```

## Description

`cupid` chooses what to do from its arguments.

**With no file**, `cupid` loads the `Prelude` and shows the prompt, as
described in [Interpreter commands](commands.md).  It still reads
commands from standard input when that is not a terminal, and then
exits with status 1 if any of them failed: a command that gave an
error, an unknown command, or an expression that raised an exception or
called `exitWith` with a failure.  So a script of commands can be
checked like any other program.  At a terminal, leaving the prompt
gives 0 whatever happened before.

**With a file**, `cupid` loads *file*, which must contain a `Main`
module, runs `main`, and exits with the exit code of the action.  The
interpreter's own output about loading is suppressed.  An error in
loading goes to standard error, as it would be shown at the prompt:

```
ERROR "Main.hs":3 - Undefined variable "mian"
```

An exception that `main` does not catch also goes to standard error, after
`Program error:` and after what the program wrote to standard output.
Either gives an exit code of 1.  A file without
a `Main` module is an error:

```
cupid: can't find "Main" module; to load the file at the prompt instead, use cupid -i FILE
```

Modules that *file* imports are found first in the directory of *file*,
then on the search path.

**With `-i`**, `cupid` loads each *file-or-module* at the prompt without
running `main`, and shows the prompt.  The last one loaded is the
current module.  Several may be given.

**With `--ffi`**, `cupid` loads *file* and, for the module in it,
writes a C file with the same base name containing a stub for each
`foreign import`.  It then compiles that file with the C compiler Cupid
was built with, producing `Module.so` (`Module.dll` on Windows) next to
the source.  `Module` stands for the base name of *file*.  When `cupid`
later loads the module it loads the object as well.

The compile command is

```
cc -shared -fPIC -D__CUPID__ -I$CUPIDDIR/include -o Module.so Module.c compiler-argument ...
```

with the compiler and flags substituted for the target.  On failure the
whole command is printed.

Modules imported by *file* are loaded first, so a module with foreign
imports must have been compiled before any module that imports it is.

A `foreign import` string of the form `"header.h name"` adds
`#include "header.h"` to the generated C.  The generated code calls a
named function directly, and C23 does not allow implicit declarations,
so an import of a named function needs a header that declares it, unless
it is in `<stdlib.h>`, which the generated C always includes.  `wrapper`
and `dynamic` imports name no function.

**With `--help`**, or `-h` on its own, `cupid` prints a summary of
its usage and options on standard output and exits with status 0,
whatever else is on the command line.  `-h` followed by a number is the
heap size, as in [Options](options.md#-hnum).  **With `--version`**,
`cupid` prints `cupid` followed by its version number and exits with
status 0.  When a file is run, both count only before it, as the words
after it are the program's arguments.

`-i` and `--ffi` count only among the options before *file*, and are
read from the command line only: in `CUPIDFLAGS` or after `:set` the
word `-i` is an unknown toggle and gives a warning.  Giving both is an
error, as is `--ffi` with no file; see
[Mistakes on the command line](#mistakes-on-the-command-line).

## Arguments

| Position | Meaning |
|---|---|
| Before *file*, beginning with `+` or `-` | Options for the interpreter, as in [Options](options.md), and the mode flags `-i` and `--ffi` |
| `--` | Ends the options: the next argument is *file*, even if it begins with `+` or `-`.  `--` itself is dropped |
| *file* | The first argument that does not begin with `+` or `-`, or the one after `--` |
| After *file* | With no mode flag: arguments for the program, which `getArgs` returns. With `--ffi`: passed unchanged to the C compiler, such as extra sources, `-I`, `-l`, `-L` |

With `-i` every argument that does not begin with `+` or `-` is a file
or module to load, and options may come between them; after `--`,
every argument is one.  A `--` after the file to run is passed to the
program like any other argument.

When a program runs, `getProgName` returns *file*.

## Mistakes on the command line

These stop `cupid` before it loads anything:

- an argument for the interpreter that begins with `+` or `-` but names
  no option, such as `--bogus` or `-Z`
- an option whose value cannot be used, such as `-hx`, `-c0` or a `-P`
  path that does not reach the `Prelude`; see
  [Options](options.md#where-options-come-from)
- `-i` together with `--ffi`
- `--ffi` with no file
- `-` on its own, which elsewhere would mean standard input: `cupid`
  does not read a program from there, so give the file's name

`cupid` says what is wrong on standard error and exits with status 2:

```
cupid: unknown option --bogus
Run cupid --help for the usage and options.
```

## Exit status

| Status | Condition |
|---|---|
| 0 | `main` completed, or the prompt was left, or the stubs were compiled, or `--help` or `--version` printed |
| 1 | The file could not be loaded, or `main` raised an error, or the file has no `Main` module, or the C compiler failed, or a command read from standard input that is not a terminal failed |
| 2 | A [mistake on the command line](#mistakes-on-the-command-line) |
| *n* | `main` called `exitWith (ExitFailure n)` |

A program can exit with 1 or 2 itself, so these statuses tell `cupid`'s
own failures apart only from each other, not from the program's.

## Environment

`CUPIDFLAGS`, `CUPIDDIR` and `HOME`; see
[Environment variables](environment-variables.md).

## Files

| File | Role |
|---|---|
| `Module.c` | Stubs generated by `--ffi`; overwritten on each run |
| `Module.so` | The compiled object that Cupid loads with the module |
| `$CUPIDDIR/include/HsFFI.h` | Types and the interpreter API used by the stubs |

## Examples

Run a program with two arguments:

```sh
cupid Main.hs a b
```

Run a script with a bigger heap:

```sh
cupid -h4M myscript
```

Load two files at the prompt instead of running them:

```sh
cupid -i Stats.hs Main.hs
```

As the interpreter of an executable file, with one option:

```
#! /usr/local/bin/cupid -h4M
```

or with several options in one argument:

```
#! /usr/local/bin/cupid -X+o -h4M
```

Compile the stubs of a module, with an extra C source and the maths
library:

```sh
cupid --ffi Hyp.hs clib.c -lm
```

## See also

- [Interpreter commands](commands.md) for the prompt
- [Run a script](../how-to/write-a-script.md)
- [Call C functions from Haskell](../how-to/call-c-functions.md)
- [How Cupid runs a program](../inside/how-cupid-runs-a-program.md)
- [The language Cupid accepts](haskell-2010.md#8-foreign-function-interface)
  for the supported calling conventions and import forms
