-- - on its own would mean standard input, and cupid does not read a
-- program from there, so it is a mistake on the command line.
main :: IO ()
main = putStrLn "unreached"
