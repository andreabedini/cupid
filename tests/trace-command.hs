-- :trace needs an expression, reports errors in it as evaluating one does,
-- and an expression evaluated after a failed :trace is not traced.  :t is
-- still :type.

main :: IO ()
main = return ()
