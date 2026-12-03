-- In CUPIDFLAGS an unknown option gives a warning, and the file still
-- runs.  The whole word is reported: --bogus is not taken apart into
-- toggles.
main :: IO ()
main = putStrLn "ran"
