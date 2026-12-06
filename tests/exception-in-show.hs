-- An exception raised while an uncaught exception is shown is reported
-- in its place, and the program exits with status 1.
module Main where

main :: IO ()
main = do
    putStrLn "before"
    error ("outer " ++ error "inner")
