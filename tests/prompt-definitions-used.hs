-- An expression at the prompt is checked with only the definitions it
-- uses.  A name bound inside it, by a lambda, a case, a let, a generator
-- or a function's arguments, does not use the definition of that name,
-- and an older definition hidden by a newer one is not used either, so
-- neither adds its constraints to the expression's type.  A field name in
-- a record pattern binds nothing.
module Main where

data R = R { fld :: Int }
