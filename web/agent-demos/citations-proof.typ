// Prover: this separate symbolic equality uses OpenSet's own rules.
#let say = $ "I can prove a symbolic equality locally." $
#let reason = $ "Reflexivity yields the step, and exact cites that step." $
#step identity = $ A = A $ by refl
#theorem identity_is_proved = $ A = A $ by exact identity
#eval $ say $
#eval $ reason $
