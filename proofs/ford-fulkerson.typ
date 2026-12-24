#proof
#include network
#import MIZAR:GLIB_005:17 as terminates
#import MIZAR:GLIB_005:19 as correct
#import MIZAR:GLIB_005:12 as cutBound

// The result of Ford-Fulkerson is a maximum natural-valued flow.
#lemma algorithm(g:Edges,s:V,t:V) = $ imp(natWeights(g) and s != t, ffHalts(g,s,t) and ffMaximum(g,s,t,ff(g,s,t))) $
use stop = terminates(g,s,t)
use best = correct(g,s,t)
auto stop best
qed

// Combine the algorithm result with the bound for every separating cut.
#theorem ford_fulkerson(g:Edges,s:V,t:V) = $ imp(natWeights(g) and s != t, ffHalts(g,s,t) and ffMaximum(g,s,t,ff(g,s,t)) and all(A,Set,imp(cut(s,t,A),ffValue(g,t,ff(g,s,t)) <= cost(g,A)))) $
intro conditions
use result = algorithm(g,s,t)
split
auto conditions result
split
auto conditions result
intro A
use upper = cutBound(g,s,t,ff(g,s,t),A)
auto conditions result upper
qed
