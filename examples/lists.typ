// Lists keep order; dictionaries map keys to projected values.
#let numbers = $ [1, 2, 3, 4, 5] $
$ [x * x | x in numbers] $
$ [x | x in numbers, x % 2 = 1] $
$ {x: x * x | x in numbers} $
#assert $ len([x * x | x in numbers]) = 5 $
