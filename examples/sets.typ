// One source: openset renders the notation and evaluates it.
#let numbers = $ [1, 2, 3, 4, 5, 6, 7, 8, 9, 10] $
#let squares = $ {x * x | x in numbers, x % 2 = 0} $
#theorem five_squares = $ len(squares) = 5 $
$ squares $
$ [x * x | x in numbers, x <= 5] $
$ {x: x * x | x in numbers, x <= 5} $
$ {x + y | x in [1, 2], y in [10, 20]} $
