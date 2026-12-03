-- Each expression typed at the prompt gives its local functions Names,
-- which go back when the expression is done.  They used to stay in the
-- module's list of Names as well, so the next expression hashed them a
-- second time, and a hash chain could loop: an expression at the prompt
-- then never finished.  Builds with assertions check every Name hashed.
module Main where
