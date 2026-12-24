// V ranges over all finite nonempty vertex types. A list gives each edge its
// own position, even when endpoints coincide. Rates use those same positions.
#list Edges(u:V,v:V,c:Real)
#list Rates(rate:Real)
#def cut(s:V,t:V,A:Set) = $ member(s,A) and not member(t,A) $
#def charge(x:V,y:V,z:Real,A:Set) = $ ite(cut(x,y,A),z,0) $
#def flux(x:V,y:V,z:Real,A:Set) = $ charge(x,y,z,A) - charge(y,x,z,A) $
#fold valid(g:Edges) = $ True | 0 <= c and valid(tail) $
#fold cost(g:Edges,A:Set) = $ 0 | charge(u,v,c,A) + cost(tail,A) $
#fold demand(g:Edges,A:Set) = $ 0 | flux(u,v,c,A) + demand(tail,A) $
#fold fits(g:Edges,f:Rates) = $ f == nilRates | f != nilRates and 0 <= rate(f) and rate(f) <= c and fits(tail,rest(f)) $
#fold net(g:Edges,f:Rates,A:Set) = $ 0 | flux(u,v,rate(f),A) + net(tail,rest(f),A) $
// Conservation on every subset includes each singleton and the two terminals.
#def possible(g:Edges,d:Edges) = $ some(f,Rates, fits(g,f) and all(A,Set,net(g,f,A) == demand(d,A))) $
#def bounded(g:Edges,d:Edges) = $ all(A,Set,demand(d,A) <= cost(g,A)) $
#def flow(g:Edges,s:V,t:V,f:Rates,z:Real) = $ fits(g,f) and all(A,Set,net(g,f,A) == flux(s,t,z,A)) $
#def optimal(g:Edges,s:V,t:V) = $ imp(valid(g),imp(s != t,some(S,Set,some(F,Rates,cut(s,t,S) and flow(g,s,t,F,cost(g,S)) and all(T,Set,imp(cut(s,t,T),cost(g,S)<=cost(g,T))) and all(H,Rates,all(w,Real,imp(flow(g,s,t,H,w),w<=cost(g,S)))))))) $
