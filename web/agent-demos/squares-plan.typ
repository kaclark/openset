// Planner: state a public plan as executable data.
#let say = $ "I will work over five finite inputs." $
#let reason = $ "An explicit domain lets the evaluator check every case." $
#let domain = $ [1, 2, 3, 4, 5] $
#eval $ say $
#eval $ reason $
#eval $ domain $
