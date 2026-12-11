// Join two relations on their numeric ID column.
#let crew = $ { ["Kirk", 1], ["Spock", 2], ["Picard", 3] } $
#let ships = $ { [1, "Enterprise"], [2, "Enterprise"], [3, "Stargazer"] } $
#let joined = $ join_eq(crew, 1, ships, 0) $
$ joined $
$ project(select_eq(joined, 3, "Enterprise"), 0) $
#assert $ len(joined) = 3 $
