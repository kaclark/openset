// Cataloger: a finite relation is a set of equally sized tuples.
#let say = $ "I recorded the crew and department relations." $
#let reason = $ "Finite tuples make both query forms executable." $
#let crew = $ { ["Captain", "Kirk", 1], ["Science", "Spock", 2], ["Captain", "Picard", 3] } $
#let departments = $ { ["Command", 1], ["Cartography", 2], ["Command", 3] } $
#let values = $ domain(crew) $
#eval $ say $
#eval $ reason $
#eval $ crew $
