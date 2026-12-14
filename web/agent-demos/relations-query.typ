// Querier: calculus and algebra consume the same finite relations.
#let say = $ "The calculus and algebra queries are ready." $
#let reason = $ "Both forms select the Cartography department by matching IDs." $
#let cartographers = $ { [name] | name in values, rank in values, id in values, holds(crew, rank, name, id), exists(d, domain(departments), holds(departments, "Cartography", d) and d = id) } $
#let joined = $ join_eq(crew, 2, departments, 1) $
#let algebra = $ project(select_eq(joined, 3, "Cartography"), 1) $
#eval $ say $
#eval $ reason $
#eval $ cartographers $
#eval $ algebra $
