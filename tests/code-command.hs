-- :code lists the code compiled for a function, with labels for its jump
-- targets, and says why a name in scope has none.

data Colour = Red | Green | Blue

name :: Colour -> String
name Red = "red"
name Green = "green"
name Blue = "blue"

swap :: (a, b) -> (b, a)
swap (a, b) = (b, a)

twice :: (a -> a) -> a -> a
twice f x = f (f x)

main :: IO ()
main = putStrLn (name Red)
