# Evaluate code at the prompt

Type a Haskell expression at the prompt and Cupid prints its value.  The
prompt takes one expression at a time, on one line, and keeps nothing
from one to the next.  Definitions you want to keep go in a file, which
you load once and reload as you change it.

## Evaluate an expression

Start `cupid` with no arguments.  At the `Cupid>` prompt, type an
expression and press Enter:

```
Cupid> 1 + 2
3
Cupid> map (*2) [1..5]
[2,4,6,8,10]
```

An expression of type `IO` is run rather than printed:

```
Cupid> putStrLn "hello"
hello
```

The action's result is discarded; `:set +I` prints it as well.

To see a type without evaluating anything, use `:type`:

```
Cupid> :type words
words :: String -> [String]
```

## Name parts of an expression

An expression can have local definitions, with `let` or `where`:

```
Cupid> let n = 10 in sum [1..n]
55
Cupid> take 5 squares where squares = [ x * x | x <- [1..] ]
[1,4,9,16,25]
```

The names last for that one expression.  A definition on its own, such
as `n = 10`, is a syntax error: the prompt takes expressions, not
declarations.

## Keep definitions in a file

Put the definitions in a module.  Create `Shapes.hs`:

```haskell
module Shapes where

import Data.Char

data Shape = Circle Double | Square Double
  deriving Show

area :: Shape -> Double
area (Circle r) = pi * r * r
area (Square s) = s * s
```

Load it with `:load`.  The prompt changes to the module's name, and
everything the module defines or imports is in scope:

```
Cupid> :load Shapes
Shapes> area (Square 3)
9.0
Shapes> map toUpper "circle"
"CIRCLE"
```

`cupid -i Shapes.hs` starts the interpreter with the module already
loaded.

After you change the file, `:reload` (or `:r`) loads it again.
`:edit` opens the file in your editor, at the line of the last error if
there was one, and reloads when the editor exits; [Make `:edit` open
your editor](configure-the-editor.md) sets which editor that is.

## Use a library module

The prompt sees what the current module sees.  With no file loaded that
is the Prelude, so a name from any other module, such as `toUpper` from
`Data.Char`, is undefined at the `Cupid>` prompt, even written in full as
`Data.Char.toUpper`.  Import the module in your file, as `Shapes.hs`
does above, and reload.

## Repeat the last expression

`$$` stands for the last expression typed, and evaluates it again:

```
Shapes> map area [Circle 1, Square 2]
[3.14159265358979,4.0]
Shapes> sum $$
7.14159265358979
```

## Leave the interpreter

Type `:quit`, or press Ctrl-D at the prompt.

## See also

- [Getting started with Cupid](../start/getting-started.md) goes through
  the prompt step by step
- [Interpreter commands](../reference/commands.md), including what
  differs from GHCi
- [Evaluation and printing](../reference/options.md#evaluation-and-printing)
  for `+I` and the other printing options
