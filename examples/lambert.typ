// Enclose W_0(z) in millionths using only integer arithmetic.
// Set Z = z * S for 0 <= z <= 2. D is the grid denominator.
#let S = $ 1000000000 $
#let D = $ 1000000 $
#let Z = $ 1000000000 $
#assert $ 0 <= Z and Z <= 2*S $

// E(k) approximates S * exp(k/D) from below with a nested Taylor polynomial.
// Count grid points with (k/D) * exp(k/D) <= z, then refine that interval.
#let coarse = $ 1000*(len([k | k in range(0,D+1,1000), k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*S/(12*D))/(11*D))/(10*D))/(9*D))/(8*D))/(7*D))/(6*D))/(5*D))/(4*D))/(3*D))/(2*D))/(1*D)) <= D*Z])-1) $
#let lo = $ coarse+len([k | k in range(coarse,coarse+1001), k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*S/(12*D))/(11*D))/(10*D))/(9*D))/(8*D))/(7*D))/(6*D))/(5*D))/(4*D))/(3*D))/(2*D))/(1*D)) <= D*Z])-1 $
#let hi = $ lo+1 $

// For 0 <= k <= D the total error in E(k) is below 4 scaled units.
// Check both ends. W_0(z) is in [lo/D, hi/D) when the checks pass.
#let endpoints = $ {[k,e] | k in [lo,hi], e in [(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*(S+k*S/(12*D))/(11*D))/(10*D))/(9*D))/(8*D))/(7*D))/(6*D))/(5*D))/(4*D))/(3*D))/(2*D))/(1*D))]} $
#assert $ 0 <= lo and hi <= D $
#assert $ exists(e,domain(endpoints),holds(endpoints,lo,e) and lo*(e+4) <= D*Z) $
#assert $ exists(e,domain(endpoints),holds(endpoints,hi,e) and hi*e > D*Z) $
$ [lo,hi,D] $
