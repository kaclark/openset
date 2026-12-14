// Builder: use the domain left by the planner.
#let say = $ "The squares and even squares are computed." $
#let reason = $ "A comprehension maps each input and filters the even ones." $
#let squares = $ [x * x | x in domain] $
#let even_squares = $ {x * x | x in domain, x % 2 = 0} $
#eval $ say $
#eval $ reason $
#eval $ squares $
#eval $ even_squares $
