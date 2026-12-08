# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/), as described in
[Make a release](docs/contributing/make-a-release.md).

## [0.3.0] - 2026-12-08

### Added

- Search the documentation from the header
- Move the site to cupid-haskell.org
- Add :show modules and :show paths
- Rename :also to :add and keep :also as an alias
- Rename :? to :help and keep :? as an alias
- Edit lines with isocline and complete with Tab
- List completions in columns, as readline does
- Highlight Haskell syntax at the prompt
- Add --help and --version
- **Breaking:** Reject unknown options on the command line

  An unknown option on the command line, such as a toggle that Hugs had and Cupid dropped, now stops cupid with status 1 instead of giving a warning. Remove it from the command line; in CUPIDFLAGS it still only warns.

- Report command-line mistakes with exit status 2
- End the options with --, and refuse - as a file
- **Breaking:** Refuse option values that cannot be used

  A -P, -S, -c or numeric option whose value cannot be used now stops cupid with status 2 when it is on the command line.

- Say where to report a crash or internal error
- Show load errors without the "Error occurred" header
- **Breaking:** Exit 1 when a piped command at the prompt fails

  Cupid reading commands from a non-terminal exits with status 1 if any of them failed.

- **Breaking:** Write prompt commands in full

  One-letter abbreviations such as :l, :t and :q are no longer commands; write :load, :type and :quit.

- Accept definitions at the prompt
- Accept input over several lines at the prompt
- List a function's compiled code with :code
- Trace an evaluation with :trace, in every build
- **Breaking:** Remove the +D toggle

  `:set +D` and `+D` on the command line are rejected as an unknown toggle.

- Load only stubs built for this version
- **Breaking:** Drop the stub table entries no stub calls

  Stubs that cupid --ffi made for an earlier release are refused; run cupid --ffi and compile them again.


### Changed

- **Breaking:** Make isocline the only line editor, removing readline and libedit

  Meson rejects -Dreadline, -Dstatic-readline and -Dline-editor=readline; drop them to build with isocline, or use -Dline-editor=none to build without line editing.

- **Breaking:** Make a debug build the developer build, replacing -Dchecks

  Meson rejects -Dchecks=true; use -Dbuildtype=debug.

- **Breaking:** Make the stack pointer a long

  Stubs that cupid --ffi made for an earlier release are refused; run cupid --ffi and compile them again.


### Fixed

- **Breaking:** Drop /usr/local/lib/cupid/packages from the search path

  Libraries under /usr/local/lib/cupid/packages are no longer found. Move them to {Cupid}/packages, which :show paths expands, or add the directory with -P.

- Say that :gc reports the cells free, not those recovered
- Keep the decimal point when the line editor starts
- Complete names that contain non-ASCII letters
- Stop the highlighter hanging on a byte that does not decode
- Complete hierarchical module names after :module and :browse
- Show "Display all N possibilities?" before waiting for the answer
- Complete file names as :load reads them
- **Breaking:** Report uncaught exceptions on standard error

  The "Program error:" report of an uncaught exception goes to standard error, not standard output. Redirect standard error to keep it with the output.

- Exit when an uncaught exception cannot be written to stderr
- Report every mistake in an option string as an option mistake
- Forget the Names an expression at the prompt gave back
- Take let with no definitions at the prompt as defining nothing
- Let :{ be typed with the line editor
- Abandon a :{ block at once on Ctrl-C without the line editor
- Abandon a :{ block on Ctrl-C with the line editor
- Pick the definitions an expression at the prompt uses by scope
- Count a :trace that fails towards the exit status
- Check the format strings of Printf and FPrintf
- Define HsFFI.h's range macros from the C library

## [0.2.0] - 2026-11-10

### Added

- Shorten the startup banner to two lines
- Read literate scripts in the Bird-track form
- Bring back the literate script demo
- **Breaking:** Drop the Addr and ForeignObj types
- Present Inside Cupid as chapters to read in order
- Lead the home page with a Haskell session
- Redirect the documentation's old addresses

### Fixed

- Discard the rest of a prompt line that a command did not read
- Stop Interact programs at end of input, and Eliza on a blank line
- Make links between pages relative
- Rewrite only changed files in sync-docs.py

## [0.1.0] - 2026-10-27

### Added

- Type check f $ x as f x
- Accept tuple sections
- Accept type operators
- Derive Generic
- Derive via a type, and by the newtype strategy
- Make Applicative a superclass of Monad and give fail its own class
- Make Semigroup a superclass of Monoid
- Define the Prelude's folds by Foldable and Traversable
- Add the base modules and functions of the last two decades
- Add the base modules that transformers needs
- Give the Prelude's Word its instances, and Data.Bits FiniteBits
- Solve Typeable for every type from its structure
- Rewrite Control.Exception with the Exception class
- Add Data.Data, and derive Data
- Add GHC.Stack, and type synonyms for constraints
- Add standalone deriving, and derive Monad-like classes via a type
- Add polymorphic type synonyms and kinded forall binders
- Find the libraries next to the executable
- One `cupid` command: a file runs its `main`, `-i` loads files at the prompt, `--ffi` compiles foreign-import stubs

### Fixed

- Expand ~/ in :load, :also and :edit paths
- Expand a bare ~ in path arguments
- Reject a directory passed to :load
- Test for a regular file with S_ISREG in readable
- Accept a left section whose operand is an infix expression
- Improve the context of an instance used to reduce a constraint
- Infer derived contexts through functional dependencies
- Accept hiding an unexported name, and give Word its Bits with Data.Bits
- Keep bit indices, shift counts and pointer arithmetic defined in C
- Never derive Typeable via another type, and stop on recursive newtypes
- See through synonyms that drop their arguments when unifying
- Infer only contexts of classes applied to type variables
- Derive newtype a class of type constructors via the wrapped type less its parameters
- Print expressions the same way in every build
- Accept a top-level pattern binding that binds no variables
- Report a type and a class of one name as ambiguous
- Report C {} that omits a strict field of an unlabelled constructor
- Build the interpreter with MinGW-w64
- Check the C stack against its real size
- Tell GNU readline apart from WinEditLine
- Build the base library on Windows
- Close a handle once hGetContents has read all of it
- Keep the drive letter in a search path entry
- Quote the arguments of the programs Cupid runs
- Bound inferred-context reduction by the -c cutoff
- Read only a first-line #! as blank
- Make $$ work when input is piped
- Spell "arguments" in the :? help
- Link "Edit this page" to the main branch

[0.3.0]: https://github.com/andreabedini/cupid/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/andreabedini/cupid/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/andreabedini/cupid/releases/tag/v0.1.0

<!-- generated by git-cliff -->
