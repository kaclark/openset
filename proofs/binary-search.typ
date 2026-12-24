#proof
// V is a finite set of positions. Rank orders them and a gives their values.
#symbol rank(i:V) : Real
#symbol a(i:V) : Real
#def ordered() = $ all(i,V,all(j,V,imp(rank(i) <= rank(j),a(i) <= a(j)))) $
#def covers(C:Set,x:Real) = $ all(i,V,imp(a(i) == x, i in C)) $
#def step(C:Set,D:Set,m:V,x:Real) = $ all(i,V,(i in D) == (i in C and ((a(m) < x and rank(m) < rank(i)) or (x < a(m) and rank(i) < rank(m))))) $

// Every unsuccessful comparison removes the pivot, adds no positions,
// and preserves all occurrences of the target. This works for any pivot.
#theorem prune(C:Set,D:Set,m:V,x:Real) = $ imp(ordered(),imp(m in C and a(m) != x,imp(step(C,D,m,x),m not in D and subset(D,C) and imp(covers(C,x),covers(D,x))))) $
intro sorted
intro pivot
intro update
split
inst discard = update(m)
auto discard
split
intro j
inst rule = update(j)
auto rule
intro before
intro k
inst old = before(k)
inst keep = update(k)
inst leftOrder = sorted(k,m)
inst rightOrder = sorted(m,k)
auto pivot old keep leftOrder rightOrder
qed

#theorem exhausted(x:Real) = $ imp(covers(empty,x),all(i,V,a(i) != x)) $
intro covered
intro j
inst test = covered(j)
auto test
qed
