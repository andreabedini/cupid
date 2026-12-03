-- -- before the file ends the options and is not passed to the program.
import System.Environment

main :: IO ()
main = getArgs >>= print
