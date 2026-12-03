-- A search path that does not reach the Prelude is a mistake on the
-- command line: cupid stops instead of ignoring the option and running.
main :: IO ()
main = putStrLn "unreached"
