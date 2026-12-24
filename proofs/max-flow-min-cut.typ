#proof
#include network

// Every feasible rate vector respects every cut bound.
#lemma weak(g:Edges,f:Rates,A:Set) = $ imp(fits(g,f),net(g,f,A)<=cost(g,A)) $
induct g u v c h
auto
use w = ih(rest(f),A)
auto w
qed

#lemma nonneg(g:Edges,A:Set) = $ imp(valid(g),0<=cost(g,A)) $
induct g u v c h
auto
use w = ih(A)
auto w
qed

#lemma emptyCost(g:Edges) = $ cost(g,empty)==0 $
induct g u v c h
auto
use w = ih()
auto w
qed

#lemma emptyDemand(d:Edges) = $ demand(d,empty)==0 $
induct d u v c h
auto
use w = ih()
auto w
qed

#lemma reverse(d:Edges,A:Set) = $ demand(d,complement(A)) == -demand(d,A) $
induct d u v c h
auto
use w = ih(A)
auto w
qed

#lemma modular(d:Edges,A:Set,B:Set) = $ demand(d,union(A,B))+demand(d,intersection(A,B)) == demand(d,A)+demand(d,B) $
induct d u v c h
auto
use w = ih(A,B)
auto w
qed

#lemma submod(g:Edges,A:Set,B:Set) = $ imp(valid(g),cost(g,union(A,B))+cost(g,intersection(A,B)) <= cost(g,A)+cost(g,B)) $
induct g u v c h
auto
use w = ih(A,B)
auto w
qed

// Any demand respecting every cut bound is realizable.
// Remove the first edge, send the largest deficit on it, then use induction.
#lemma realize(g:Edges,d:Edges) = $ imp(valid(g),imp(bounded(g,d),possible(g,d))) $
induct g u v c h
intro ok
intro bounds
witness nilRates
split
auto
intro A
inst hi = bounds(A)
inst lo = bounds(complement(A))
use rev = reverse(d,A)
auto hi lo rev

intro ok
intro bounds
maximize W m = over(A,True,demand(d,A) - cost(h,A),empty)
auto
let z = demand(d,W) - cost(h,W)
inst we = m_bound(empty)
use ec = emptyCost(h)
use ed = emptyDemand(d)
inst bw = bounds(W)
have good = 0 <= z and z <= c
auto ok we ec ed bw
let D = addEdges(v,u,z,d)
// A cut crossing the removed edge backwards is the subtle case.
// Its union and intersection with a positive-deficit cut omit that edge.
have rem = bounded(h,D)
intro A
inst ba = bounds(A)
inst ma = m_bound(A)
inst bu = bounds(union(W,A))
inst bi = bounds(intersection(W,A))
use mod = modular(d,W,A)
use sub = submod(h,W,A)
auto ok ba ma bu bi mod sub bw
use child = ih(D)
have sol = possible(h,D)
auto child ok rem
obtain f hf sol
witness addRates(z,f)
split
auto good hf
have restnet = all(B,Set,net(h,f,B)==demand(D,B))
auto hf
intro X
inst matchx = restnet(X)
auto matchx
qed

// Choose a minimum cut, realize its value, and bound every other flow.
#theorem max_flow_min_cut(g:Edges,s:V,t:V) = $ optimal(g,s,t) $
intro ok
intro distinct
minimize S picked = over(A,cut(s,t,A),cost(g,A),singleton(s))
auto distinct
let z = cost(g,S)
let D = addEdges(s,t,z,nilEdges)
have bd = bounded(g,D)
intro A
inst low = picked_bound(A)
use pos = nonneg(g,A)
use ps = nonneg(g,S)
auto ok low pos ps
use feasible = realize(g,D)
have sol = possible(g,D)
auto ok bd feasible
obtain f hf sol
witness S
witness f
split
auto picked
split
split
auto hf
have netf = all(B,Set,net(g,f,B)==demand(D,B))
auto hf
intro A
inst eqf = netf(A)
auto eqf
split
auto picked_bound
intro H
intro w
intro validH
have hnet = all(B,Set,net(g,H,B)==flux(s,t,w,B))
auto validH
inst hs = hnet(S)
use ub = weak(g,H,S)
auto picked hs ub validH
qed
