-- In CUPIDFLAGS an unclosed quote gives a warning about the rest of
-- the string, the options before it still apply, and the file still runs.
main :: IO ()
main = putStrLn "ran"
