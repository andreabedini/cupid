# Run a script

Run a program's `main` from the shell with `cupid`, or make the file
executable so that it runs like any other script.

## Prerequisites

- an installed `cupid` (this guide assumes `/usr/local/bin/cupid`)
- a file containing a `Main` module

## Steps

### 1. Write the program

Create a file called `myecho`:

```haskell
module Main where
import System.Environment

main = do
  args <- getArgs
  putStrLn (unwords args)
```

### 2. Run it with cupid

```sh
cupid myecho Hello World
```

```
Hello World
```

`cupid` loads the file, runs `main` and exits.  `getArgs` returns the
words after the file name; options for `cupid` itself go before it.

### 3. Make it executable

<a id="2-make-it-executable"></a>To run the file by its own name, make its first line a `#!` line.
Haskell has no syntax for it, but Cupid reads a `#!` first line as a
blank line, so the rest of the file is an ordinary module:

```
#! /usr/local/bin/cupid
module Main where
import System.Environment

main = do
  args <- getArgs
  putStrLn (unwords args)
```

<a id="3-run-it"></a>Then make it executable and run it:

```sh
chmod 755 myecho
./myecho Hello World
```

```
Hello World
```

The kernel runs `/usr/local/bin/cupid ./myecho Hello World`, which is
step 2 again.

If you do not know where `cupid` is installed, write the line as
`#!/usr/bin/env cupid` and the shell finds it on your PATH.

## Run it from the prompt

To run `main` while you work on the program, load the file at the
prompt and use `:main`, which passes its arguments to `getArgs`:

```
Cupid> :load myecho
Main> :main Hello World
Hello World
```

After a change, `:reload` and run `:main` again.

## Passing more than one option

On Linux the `#!` line passes everything after the program name as a
single argument.  With `#! /usr/local/bin/cupid +o -h4M` that is the one
string `+o -h4M`, and Cupid warns about the space and the `-` inside it.
Use `-X` to have the string split into options:

```
#! /usr/local/bin/cupid -X+o -h4M
```

Everything after `-X` is re-read as an option string, so both `+o` and
`-h4M` take effect.

## Troubleshooting

### The prompt appears instead of the program running

**Cause**: every argument on the command line began with `+` or `-`,
so `cupid` found no file name and started the prompt.

**Fix**: put the script's name after the options.  In a `#!` line this
is done for you; from the shell write `cupid myecho`.

### `cupid: can't find "Main" module`

**Cause**: the file's module header names a module other than `Main`.

**Fix**: make the file's module `Main`.  To load a file that is not a
program at the prompt, use `cupid -i FILE`.

### The program runs but `getArgs` returns the wrong words

**Cause**: options were placed after the file name, where `cupid`
treats them as program arguments.

**Fix**: options go before the file name; arguments for the program go
after it.

## See also

- [Running cupid](../reference/cupid.md)
- [Options](../reference/options.md) for `+o`, `-h` and `-X`
