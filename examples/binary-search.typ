// A three-probe trace for 18 or 17. The function is a set of index-value pairs.
#let A = $ {[0,2],[1,4],[2,7],[3,10],[4,13],[5,18],[6,21],[7,29]} $
#let x = $ 18 $
#let I = $ {i | i in range(8)} $
#let values = $ domain(A) $
#let target = $ {i | i in I, holds(A,i,x)} $
#let C0 = $ I $
$ C0 $

// Each median has exactly floor(len(C)/2) candidates to its left.
#let M0 = $ {m | m in C0, len({i | i in C0, i < m}) = len(C0) / 2} $
$ {[m,v] | m in M0, v in values, holds(A,m,v)} $
#let C1 = $ {i | i in C0, exists(m,M0,exists(v,values,holds(A,m,v) and ((v < x and m < i) or (v > x and i < m) or (v = x and i = m))))} $
$ C1 $
#let M1 = $ {m | m in C1, len({i | i in C1, i < m}) = len(C1) / 2} $
$ {[m,v] | m in M1, v in values, holds(A,m,v)} $
#let C2 = $ {i | i in C1, exists(m,M1,exists(v,values,holds(A,m,v) and ((v < x and m < i) or (v > x and i < m) or (v = x and i = m))))} $
$ C2 $
#let M2 = $ {m | m in C2, len({i | i in C2, i < m}) = len(C2) / 2} $
$ {[m,v] | m in M2, v in values, holds(A,m,v)} $
#let result = $ {i | i in M2, holds(A,i,x)} $
$ result $
#theorem exact = $ result = target $
