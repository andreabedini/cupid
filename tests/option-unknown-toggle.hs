-- On the command line, a toggle that does not exist is an error, even
-- grouped with one that does, and the program does not run.
main :: IO ()
main = putStrLn "unreached"
