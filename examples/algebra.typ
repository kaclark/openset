// The same finite set can be built in different ways.
#let left = $ {1, 2, 3, 4} $
#let right = $ {3, 4, 5, 6} $
$ union(left, right) $
$ intersection(left, right) $
$ difference(left, right) $
#assert $ union(left, right) = {1, 2, 3, 4, 5, 6} $
