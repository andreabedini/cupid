-- On the command line an option whose value is not a number is a
-- mistake: cupid stops before it loads anything and says which option
-- it was, rather than failing to load the Prelude.
main :: IO ()
main = putStrLn "unreached"
