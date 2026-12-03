-- Input over several lines at the prompt, between :{ and :}: definitions
-- with a signature first, a where on lines of its own and a let, an
-- expression and a :type whose later lines are indented, and the error
-- for a line of an expression that is not.  A block the input ends in
-- is abandoned.
module Main where
