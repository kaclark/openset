// Verifier: the claims become executable checks.
#let say = $ "The finite result passed its checks." $
#let reason = $ "The evaluator counted the values and checked membership." $
#theorem five_squares = $ len(squares) = 5 $
#theorem two_even_squares = $ len(even_squares) = 2 $
#assert $ 4 in even_squares $
#eval $ say $
#eval $ reason $
#eval $ even_squares $
