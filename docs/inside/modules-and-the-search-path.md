# Modules, files and the search path

How Cupid turns a module name into a file, what the current module is,
and why the default search path looks the way it does.

## One module per file

Cupid keeps each module in its own file and does not support mutually
recursive modules.  A file may be loaded by its path, in which case it
may contain a module of any name, or by its module name, in which case
Cupid has to find it.

To find module `M`, Cupid tries `dir/M.hs` and then `dir/M.lhs` for
each directory `dir` on the search path, in order.  A hierarchical name
is mapped to a path: `A.B.C` becomes `dir/A/B/C.hs`.  The suffix list is
the `-S` option and the search path the `-P` option.  A `.lhs` file is
a literate script, read as [The language Cupid
accepts](../reference/language.md) describes.

## Imports are chased

Loading a module loads the modules it imports, recursively.  A module
loaded by file name makes its own directory a root for its imports:
that root is tried before the search path, and a module found under it
passes the same root to its own imports.  So

```
Cupid> :load /path/to/project/Main.hs
```

resolves `import A.B.C` to `/path/to/project/A/B/C.hs` without the
project directory being on the search path, and an `import D` in
`A.B.C` to `/path/to/project/D.hs`.  Modules found on the search path
proper do not get this extra directory; their imports are resolved from
the search path alone.

## The default search path

On Linux and macOS it is:

```
.:{Home}/lib/cupid/packages/*:{Cupid}/packages/*
```

On Windows it is `.;{Cupid}\packages\*`, with no home entry.

The current directory comes first, so a project's own modules shadow
everything.  `{Cupid}` is the library directory and its `packages/`
holds the two shipped packages, `base` and `cupid`; `dir/*` means every
immediate subdirectory of `dir`, so each package's root is a search
directory and a module `Data.Map` is found as
`packages/base/Data/Map.hs`.  `:show paths` prints the search path
with `{Cupid}` and `{Home}` replaced by their values.

A library you add goes in one of the two `packages` directories: on
Linux and macOS, the one under your home directory for yourself, or
`{Cupid}/packages`, next to `base` and `cupid`, for everyone who uses
the installation.  A library is a directory of modules copied there;
there is no package database and nothing to register.  This is what
remains of the Cabal support of the 2006 release, which installed
packages into these directories.  Hugs also searched
`/usr/local/lib/hugs/packages`, a fixed place for libraries added to a
system whose Hugs came from a distribution; Cupid has no distribution
packages, so it does not.

Cupid refuses a search path or suffix list from which the `Prelude`
cannot be found, so `:set -P` cannot lock you out of the interpreter.

## The current module

Expressions at the prompt are evaluated in the scope of one module,
the current module, which the prompt names.  At start it is `Cupid`, an
empty module that exists only for this purpose.  `:load` and `:add`
make the last module loaded current; `:module` changes it to another
loaded module, and `:show modules` lists the loaded modules with the
current one marked.

The scope is the module's whole top level, not its export list, so
names the module does not export are usable at the prompt.  This is
deliberate: when experimenting, being able to poke at the internals
of the module you are writing is worth more than a faithful
simulation of what importers see.  It does mean that an abstract type
is not abstract at the prompt of its own module.

Only one module is current at a time.  To have several in scope, write
a module that imports them and make that one current.

## Why `Cupid.Prelude`

Haskell defines the `Prelude` and the standard libraries as mutually
recursive, which Cupid does not support.  Instead almost everything the
`Prelude` exports is defined in `Cupid.Prelude`, which the `Prelude` and
the library modules import.  This is why `:names` shows
`Cupid.Prelude.map` rather than `Prelude.map`, and why an error message
may mention `Cupid.Prelude`.

## See also

- [Options](../reference/options.md) for `-P` and `-S`
- [Add a library to the search path](../how-to/add-a-library.md)
- [Interpreter commands](../reference/commands.md) for `:load`,
  `:add` and `:module`
