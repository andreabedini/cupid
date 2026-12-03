# Interpreter commands

What the `cupid` prompt accepts.

## Synopsis

```
cupid [option ...]
cupid [option ...] -i file-or-module ...
```

Cupid reads its options (see [Options](options.md)), loads the `Prelude`
and, with `-i`, the modules named on the command line, and shows a
prompt.  Without `-i`, a name on the command line is a program to run;
see [Running cupid](cupid.md).  The prompt names the current module; at
the start this is the empty module `Cupid`, so the prompt is `Cupid>`.

At the prompt, the input is a Haskell expression, a definition or a
command, usually on one line.  Commands begin with `:` and are written
in full: `:load`, not `:l`.  Tab completes a command's name.  A word
that is only the start of a command is not taken as that command; Cupid
names the commands it could be:

```
Cupid> :l
Unknown command :l; did you mean :load?
```

`:?` and `:also` are other names for `:help` and `:add`.

Ctrl-C interrupts a load or an evaluation; Cupid prints
`{Interrupted!}` and returns to the prompt.  Ctrl-D at the prompt
leaves the interpreter.

## Input over several lines

An input can span several lines, in two ways:

- In the line editor, at a terminal, Shift-Tab or Ctrl-J starts a new
  line, and so does Enter after a `\` at the end of a line, which is
  dropped.  Enter anywhere else submits the whole input.
- A line that is `:{` starts a block, and a line that is `:}` ends it.
  The lines between are one input.  This also works when the prompt
  reads from a pipe.  Ctrl-C abandons the block, and so do Ctrl-D on an
  empty line and the end of the input.

```
Cupid> :{
Cupid| fact :: Integer -> Integer
Cupid| fact 0 = 1
Cupid| fact n = n * fact (n - 1)
Cupid| :}
Cupid> fact 20
2432902008176640000
```

The input follows the layout rule, as the top level of a module does: a
line that starts in the column of the first line starts a new
definition, and a line that continues one, or continues an expression,
is indented further:

```
Cupid> :{
Cupid| map (\x -> x * 2)
Cupid|     [1, 2, 3]
Cupid| :}
[2,4,6]
```

## Evaluation

### *expr*

Evaluate a Haskell expression, which may span several lines; see
[Input over several lines](#input-over-several-lines).

The value is converted to a string with `show` and printed:

```
Cupid> 1+2
3
```

If the expression has type `IO t`, the action is performed and its
result discarded:

```
Cupid> print (1+2) >> putStrLn "bye"
3
bye
```

The `-u` option switches to a built-in printer that works for any type
and shows exceptions inside partial results; the `+I` option prints the
result of an `IO` action.  See
[Evaluation and printing](options.md#evaluation-and-printing).

**Ambiguous types.**  Before evaluation, an ambiguous type variable `v`
is defaulted if every constraint on it has the form `C v`, every `C` is
a Haskell 2010 numeric class or one of `Eq`, `Ord`, `Show`, `Read`,
`Enum`, `Bounded` and `Ix`, and at least one `C` is numeric, `Show`,
`Eq` or `Ord`.  Haskell's rule for modules requires a numeric class;
the wider rule is what makes `reverse []` printable, since the `Show`
constraint from printing defaults the element type to `Integer`.  Any
other ambiguous variable is an error (`mempty`), and so is one for
which neither `Integer` nor `Double` has the instances (`minBound`).

### *definition*

Define names for the expressions that follow.  A line is a definition
when it is an equation, `lhs = rhs` or `lhs | guard = rhs`, or when it
starts with `let` and has no `in`:

```
Cupid> double x = 2 * x
Cupid> double 21
42
Cupid> fact 0 = 1; fact n = n * fact (n - 1)
Cupid> let half :: Double -> Double; half x = x / 2
Cupid> half (fromInteger (fact 5))
60.0
```

Separate the equations of a function with `;`, or put them on lines of
their own in one input; see
[Input over several lines](#input-over-several-lines).  A type signature
may come first, `f :: Int -> Int; f x = x + 1`, though on its own it is
an expression.  A fixity declaration, or a signature for several names
or with `forall`, needs `let`.

Each definition is checked when you type it, and one that fails is not
kept.  A later definition of a name hides the earlier one, but a
definition made before it keeps the one it saw, as in GHCi.  So the
equations of one function must be in the same input: `fact n = ...`
typed after `fact 0 = 1` replaces it.

The prompt reads each expression inside the definitions it uses, as if
they were written `let ... in` round it.  Two things follow:

- A value is not kept from one input to the next: `xs = [1..10^6]` is
  built again for every expression that uses `xs`.
- A variable defined without arguments gets the most general type, as in
  GHCi: after `x = 1`, `x` has type `Num a => a`.  The monomorphism
  restriction, which exists to keep such a value shared, does not apply
  to a definition made at the prompt, except a pattern binding such as
  `(a, b) = (1, 2)`.  It still applies to a `let` or `where` inside an
  expression.

Only values can be defined: `data`, `type`, `class`, `instance` and
`import` belong in a module.  `:type` sees the definitions; `:info`,
`:browse`, `:names` and Tab completion do not.  `:show bindings` lists
them, and `:load`, `:add`, `:reload`, `:edit`, `:find` and `:module`
forget them, since they can change the names the definitions refer to.
A definition cannot use `$$`.

### `:type` *expr*

Print the type of *expr* without evaluating it:

```
Cupid> :type 1+2
1 + 2 :: Num a => a
```

Defaulting is not applied unless the `+T` option is set.

### `:trace` *expr*

Evaluate *expr* as the prompt does, and print what the machine does on
the way: each name as evaluation enters it and, when a function is
applied to all its arguments, as it leaves, and in between each
instruction executed, at its address, where `:code` prints a label.  The
indentation is the height of the machine's stack.  The trace starts with
the code that prints the result, so the expression itself comes some
way in, and the result is printed among the trace as it is produced:

```
Cupid> :trace not True
...
                     Entering not
                      0x0078: LEVAL	1
                       Entering True
                      0x007A: TEST	True	0x0080
                      0x007D: CELL	False
                      0x007F: RUPDATE
                     Leaving not
...
```

The trace ends with the evaluation, or at an error or an interrupt.

### `:main` *argument* ...

Run `main` from the current module with `getArgs` returning the
arguments.  The same effect is available from any module that imports
`System.Environment`:

```
Main> withArgs ["a", "b"] main
```

### `:set` [*option* ...]

Set options; see [Options](options.md).  With no arguments, list the
options and their current values.  Options set this way last until the
interpreter exits; put them in `CUPIDFLAGS` to make them permanent.

### `:quit`

Exit.

## Loading modules

Cupid keeps one module per file.  A file may be named by its path or,
if it is on the search path, by its module name.  See
[Modules, files and the search path](../inside/modules-and-the-search-path.md)
for how names are resolved.

The **current module** is the one whose scope expressions are
evaluated in.  Unexported names of the current module are visible at
the prompt.

### `:load` [*file-or-module* ...]

Forget every module except the empty module `Cupid`, the `Prelude` and
what it uses, then load the named files or modules.  The last one
loaded becomes the current module.

A file named by its path may hold a module of any name.  To include a
space in a file name, precede it with a backslash or wrap the name in
double quotes, with the same escapes as in
[`CUPIDFLAGS`](options.md#where-options-come-from).

With no arguments, `:load` only forgets.

### `:add` *file-or-module* ...

Load additional files or modules without forgetting the loaded ones.
The last one loaded becomes the current module.  `:also`, the name Hugs
used, is another name for `:add`.

### `:reload`

Reload the first loaded module whose file has changed since it was
read, and every module loaded after it.  If no file has changed,
nothing is read.  Use this after editing a file.

### `:module` [*module*]

Make *module* the current module.  It must already be loaded:
`:module` loads nothing, and for a module that is not loaded it says so
and, if the search path has a file for it, suggests `:add`.  With no
argument, return to the last module loaded.

### `:edit` [*file*]

Start the editor on *file*.  With no argument, edit the file last
edited or last named in an error message, at the line of the error;
failing that, the file of the last module loaded.  When the editor
exits, Cupid reloads the modules.  The editor is chosen by the `-E` option or
the `EDITOR` environment variable; see
[Make `:edit` open your editor](../how-to/configure-the-editor.md).

### `:find` *name*

Edit the file that defines the type or value *name*, at its definition.
Classes are not found.

## Information

### `:help`

Print a summary of the commands.  `:?`, the name Hugs used, is another
name for `:help`.

### `:names` [*pattern* ...]

List the names in scope that match any of the patterns.  A pattern is
like a shell file pattern: `*` matches any string, `?` any character,
`[chars]` any of the characters (with `a-z` for a range) and `\c` the
character `c` itself.  With no pattern, list every name in scope.

```
Cupid> :names ma*
Cupid.Prelude.many Cupid.Prelude.map Cupid.Prelude.mapAccumL
Cupid.Prelude.mapAccumR Cupid.Prelude.mapM Cupid.Prelude.mapM_
Cupid.Prelude.mappend Cupid.Prelude.max Cupid.Prelude.maxBound
Cupid.Prelude.maximum Cupid.Prelude.maximumBy Cupid.Prelude.maybe
(12 names listed)
```

### `:info` [*name* ...]

Describe each name: its type, or for a class or type constructor its
definition, constructors and instances.  Qualified names may refer to
anything defined or imported in any loaded module.

```
Cupid> :info Maybe
-- type constructor
data Maybe a

-- constructors:
Nothing :: Maybe a
Just :: a -> Maybe a

-- instances:
instance Semigroup a => Semigroup (Maybe a)
instance Semigroup a => Monoid (Maybe a)
instance Foldable Maybe
instance Traversable Maybe
instance Functor Maybe
instance Applicative Maybe
instance Monad Maybe
instance MonadFail Maybe
instance Alternative Maybe
instance MonadPlus Maybe
instance Eq a => Eq (Maybe a)
instance Ord a => Ord (Maybe a)
instance Read a => Read (Maybe a)
instance Show a => Show (Maybe a)
```

With `+k` set, classes and type constructors are shown with their
kinds.  With no argument, `:info` lists the loaded files.

### `:code` *name* ...

List the code compiled for each named function: the instructions of the
machine that runs it, which [How code is compiled and
run](../inside/how-code-is-compiled-and-run.md) explains.  The listing
starts with the function's name and arity.  A jump target is a label,
`L1`, `L2` and so on, and a jump to the shared instruction that reports a
failed match says `FAIL`.  A local function is compiled as a function of
its own, under a name the compiler invents, and its listing follows that
of the function it came from:

```
Cupid> :code map
map, arity 2
        LOAD    1
        LOAD    2
        CELL    v1325
        MKAP    1
        RUPDAP

v1325, arity 2
        LEVAL   1
        TEST    []  L1
        CELL    []
        RUPDATE
L1:     TEST    :  FAIL
        LOAD    3
        ROOT    1
        MKAP    1
        LOAD    4
        LOAD    2
        MKAP    1
        CELL    :
        MKAP    1
        RUPDAP
```

The invented names, such as `v1325`, change as the libraries do.  A
constructor or a primitive has no code of its own, and `:code` says so.
Qualified names are looked up as `:info` looks them up.

### `:browse` [`all`] [*module* ...]

List the names exported by each module, which must be loaded, with
their types.  With `all`, list every name in scope inside the module
rather than only the exports.  With no module, describe the current
module.

### `:show` *item*

Show part of the interpreter's state.  *item* is one of:

- `bindings`: the definitions made at the prompt, as they were typed.
- `modules`: the modules loaded with `:load` and `:add`, and the
  modules they import, each with its file.  The current module is
  marked `(current)`.  The `Prelude` and the modules it uses are always
  loaded and are not listed.
- `paths`: the working directory, then the search path one directory
  per line, with `{Cupid}` and `{Home}` replaced by their values.

With no argument, list the items.

```
Cupid> :load Main.hs
Main> :show modules
Shapes  ./Shapes.hs
Main    Main.hs  (current)
```

### `:version`

Print the version:

```
Cupid> :version
-- Cupid Version 0.1.0
```

## Other commands

### `:!` [*command*]

Run *command* with the C library's `system`, which on Unix is
`/bin/sh -c`, whatever `SHELL` says; `!command` also works.  With no
argument, on Unix, start the shell named by `SHELL`, or `/bin/sh` if
that is unset.  Cupid does not read `SHELL` on Windows.

### `:cd` *dir*

Change the working directory.  A bare `~` or a leading `~/` is replaced
by the home directory, as in `:load`, `:add` and `:edit`.

### `:gc`

Force a garbage collection and report how many cells are free after it.

### `:xplain` *context*

Explain how the first constraint of *context* is resolved, printing
each entailment tried and each instance used, then `Sat` or `not Sat`.
Several constraints need parentheses, and those after the first are
ignored.

## Differences from GHCi

The commands look like GHCi's, and `:load`, `:reload`, `:type`,
`:info`, `:browse`, `:main`, `:cd` and `:!` do much the same.  These
are the places where a GHCi habit does not carry over:

| In GHCi | In Cupid |
|---|---|
| `x = 1` or `let x = 1` defines `x` for the session | The same, but only values: no `data`, `class` or `instance`.  `:load`, `:reload` and `:module` forget the definitions, and each expression evaluates afresh the ones it uses.  See [*definition*](#definition) |
| `:{` and `:}` enter several lines | The same.  The line editor also starts a new line with Shift-Tab or Ctrl-J |
| `it` is the last value | `$$` is the last expression, evaluated again; see [`-r`](options.md#-rstr) |
| An `IO` action's result is shown unless it is `()` | The result is discarded unless `+I` is set |
| `import M` at the prompt puts `M` in scope | A syntax error.  `:add M` loads `M` and makes it the current module; to keep your own module's names in scope too, import `M` in your module |
| `:module + A B` puts several modules in scope | `:module` takes one module, which must be loaded, and the scope is that module's top level.  To use names from several, load a module that imports them all |
| `:show imports` and the other `:show` items | Only `:show bindings`, `:show modules` and `:show paths`.  The scope is the current module, which `:show modules` marks |
| `:kind T` | Not a command.  `:info T` describes `T`, and shows its kind when `+k` is set |
| `:set -XExtension` turns on an extension | Every extension is always on except overlapping instances, which need `+o`; `-X` re-reads an option string.  See [Language extensions](extensions.md) |
| `:set +s` shows time and bytes allocated | `+s` shows reductions and cells allocated |

## See also

- [Options](options.md)
- [Getting started with Cupid](../start/getting-started.md)
- [Differences from Hugs 98](differences-from-hugs.md)
