-- A REPL session for :show and for the errors :module gives for a module
-- that is not loaded.  Loading this chases ScriptAux, so :show modules
-- lists two modules besides the Prelude's.
module Main where

import ScriptAux

main :: IO ()
main = print (auxValue + 1)
