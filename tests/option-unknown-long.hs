-- cupid has no long options besides its modes, --help and --version, so
-- --bogus is an error.  It is not taken apart into toggles, which would
-- turn off o, g, u and s, and the program does not run.
main :: IO ()
main = putStrLn "unreached"
