-- Definitions at the prompt: a function, several equations, a let with a
-- signature, guards, where, an operator and a pattern binding.  A later
-- definition hides an earlier one, and what was defined before keeps the
-- old one.  A definition that does not type-check is not kept.  Loading,
-- reloading or changing module forgets them all.
module Main where

double :: Int -> Int
double n = 2 * n
