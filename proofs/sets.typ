#proof
// Extensionality reduces subset identities to a statement about one element.
#theorem de_morgan(A:Set,B:Set) = $ complement(union(A,B)) == intersection(complement(A),complement(B)) $
ext x
auto
qed

// An arbitrary predicate can be transported through a universal implication.
#symbol P(x:V) : Bool
#symbol Q(x:V) : Bool
#theorem transfer() = $ imp(all(x,V,imp(P(x),Q(x))), imp(some(y,V,P(y)),some(z,V,Q(z)))) $
intro rule
intro existsP
obtain a pa existsP
inst atA = rule(a)
witness a
auto pa atA
qed
