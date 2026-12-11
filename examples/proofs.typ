// Named claims are checked over explicit finite values.
#let values = $ [1, 2, 3, 4, 5] $
#let evens = $ {x | x in values, x % 2 = 0} $
#theorem only_even = $ forall(x, evens, x % 2 = 0) $
#theorem contains_four = $ exists(x, evens, x = 4) $
#theorem two_even = $ len(evens) = 2 $
$ evens $
