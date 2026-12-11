// A finite domain relational calculus query and its algebraic equivalent.
#let crew = $ { ["Captain", "Kirk", 1], ["Science", "Spock", 2], ["Captain", "Picard", 3] } $
#let values = $ domain(crew) $
#let captains = $ { [name] | name in values, rank in values, id in values, holds(crew, rank, name, id), rank = "Captain" } $
#let algebra = $ project(select_eq(crew, 0, "Captain"), 1) $
$ captains $
$ algebra $
#assert $ captains = algebra $
$ exists(name, values, holds(crew, "Captain", name, 1)) $
$ forall(id, [1, 2, 3], id > 0) $
#let departments = $ { ["Command", 1], ["Cartography", 2], ["Command", 3] } $
#let cartographers = $ { [name] | name in values, rank in values, id in values, holds(crew, rank, name, id), exists(d, domain(departments), holds(departments, "Cartography", d) and d = id) } $
#let joined = $ join_eq(crew, 2, departments, 1) $
$ cartographers $
$ project(select_eq(joined, 3, "Cartography"), 1) $
#assert $ cartographers = project(select_eq(joined, 3, "Cartography"), 1) $
