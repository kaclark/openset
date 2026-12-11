// Symbolic proof steps: A and B are arbitrary names, not finite data.
#step identity_a = $ A = A $ by refl
#step identity_b = $ B = B $ by refl
#step both = $ (A = A) and (B = B) $ by and_intro identity_a, identity_b
#theorem equality_is_reflexive = $ A = A $ by and_left both
#theorem both_equalities = $ (A = A) and (B = B) $ by exact both
