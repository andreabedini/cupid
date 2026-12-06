# Compatibility between releases

What a new release of Cupid promises to keep working, and so what counts
as a breaking change.

## Versions

Versions follow [Semantic Versioning](https://semver.org/), `A.B.C`.  A
release that makes a breaking change raises `B` while the version is
0.x, and `A` from 1.0.0 on.  A release that raises only `C` makes no
breaking change.  The changelog marks each breaking change with
**Breaking:**.

## What a breaking change is

A change is breaking if something you wrote, which worked as these pages
describe in the previous release, now fails or gives a different result,
so you have to change it.  What you wrote can be a Haskell program, a
command line or `CUPIDFLAGS`, a script that runs `cupid` or pipes
commands into it, a library installed where these pages said to put it,
or a build of Cupid itself.

Two rules keep this narrow:

- Only what these pages describe is promised.  A change that makes
  Cupid do what they already said, or what the Haskell Report says where
  they don't differ from it, is a fix, even if a program relied on the
  old behaviour.  So is a fix for one of the [known
  bugs](language.md#known-bugs).
- Only taking something away is breaking.  Refusing what was accepted,
  or giving it a different meaning, is breaking.  Accepting what was
  refused is not.

## What is promised

**Programs.**  A program that loads and runs as [the language
reference](language.md) describes keeps doing so, with the same result.

**Libraries.**  The modules in [the libraries](libraries.md) keep the
names they export, with the same types and meanings.  Nothing is added
to the `Prelude`, neither a name nor an instance of one of its classes
for one of its types, since every module imports it without an import
list.  Other modules can gain names and instances in any release; see
[Imports and new releases](libraries.md#imports-and-new-releases) for
how to import them so that this does not break your program.

**The command line and the prompt.**  The [options](options.md),
[environment variables](environment-variables.md) and [interpreter
commands](commands.md), with their syntax and their meaning.

**Results a script can check.**  The [exit status](cupid.md#exit-status)
and whether output goes to standard output or standard error.

**Where Cupid looks for files.**  The default search path and the
[install layout](build-options.md#install-layout), so a library
installed where these pages said is still found.

**Foreign-function stubs.**  A stub library that `cupid --ffi` made
(see [Call C functions from Haskell](../how-to/call-c-functions.md))
records the version of the interface between stubs and interpreter that
it was built for, and the interpreter refuses one built for another:
"This version of Cupid does not support FFI version *n*".  A release
that changes that version is breaking: run `cupid --ffi` and compile
the stubs again.

**Building Cupid.**  The [build options](build-options.md) and the
standard meson options it says are used.

## What is not promised

- The wording of messages, banners and the prompt, and the layout of
  what `:info`, `:browse` and the like print, even where these pages
  quote them.  Check the exit status and the stream instead.
- New names and instances in modules other than the `Prelude`.
- Speed and memory use.
- Anything these pages don't describe, including behaviour left over
  from Hugs.
- The pages under [Inside Cupid](../inside/README.md), the C source and
  its internal interfaces, and the options in `meson.options` that
  [Build options](build-options.md) does not list.
