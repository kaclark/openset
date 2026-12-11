#let numbers = $ range(1, 11) $
#let even = $ {x | x in numbers, x % 2 = 0} $
$ even $
$ [x * x | x in numbers, x < 5] $
$ {x: x * x | x in numbers, x < 5} $
$ {x + y | x in [1, 2], y in [10, 20]} $
$ {x | x in [1, 1, 2]} $
$ [x | x in [1, 1, 2]] $
$ {x | x in numbers, (x in even), x < 7} $
$ union({1, 2}, {2, 3}) $
$ intersection({1, 2}, {2, 3}) $
$ difference({1, 2}, {2, 3}) $
$ {x: x + 1 | x in [1, 1, 2]} $
$ range(5, 0, -2) $
$ [x + y | x in [1, 2], y in range(0, x)] $
#assert $ [1, 2] != [2, 1] $
#assert $ {1, 2} = {2, 1} $
#assert $ len(even) = 5 $
