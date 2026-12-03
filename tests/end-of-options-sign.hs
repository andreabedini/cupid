-- -- ends the options: the word after it is the file, even when it
-- begins with + or -, as a file name may.  Here it is +q, so cupid tries
-- to load a file called +q rather than reading the toggle.
main :: IO ()
main = putStrLn "unreached"
