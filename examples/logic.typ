// Quantifiers evaluate predicates over explicit finite domains.
#let numbers = $ [1, 2, 3, 4, 5] $
$ exists(x, numbers, x % 2 = 0) $
$ forall(x, numbers, x > 0) $
$ {x | x in numbers, exists(y, numbers, x + y = 6)} $
#assert $ forall(x, numbers, exists(y, numbers, x + y = 6)) $
