// Edge positions represent the edges of a Mizar WGraph. Each labeling has
// exactly one natural number per edge, including for real-weighted graphs.
#fold natWeights(g:Edges) = $ True | natural(c) and natWeights(tail) $
#fold natRates(f:Rates) = $ True | natural(rate) and natRates(tail) $
#def ffValid(g:Edges,s:V,t:V,f:Rates) = $ natRates(f) and fits(g,f) and all(x,V,imp(x != s and x != t, net(g,f,singleton(x)) == 0)) $
#def ffValue(g:Edges,t:V,f:Rates) = $ -net(g,f,singleton(t)) $
#def ffMaximum(g:Edges,s:V,t:V,f:Rates) = $ ffValid(g,s,t,f) and all(H,Rates,imp(ffValid(g,s,t,H), ffValue(g,t,H) <= ffValue(g,t,f))) $
// These symbols denote the Mizar computation, halting and path predicates.
#symbol ff(g:Edges,s:V,t:V) : Rates
#symbol ffHalts(g:Edges,s:V,t:V) : Bool
#symbol augmenting(g:Edges,s:V,t:V,f:Rates) : Bool
