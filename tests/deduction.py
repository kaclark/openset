"""Positive and negative checks through the CLI, including stdin."""
from pathlib import Path
import subprocess


def run(source, ok=True, expected=""):
    p = subprocess.run(["./settyp", "--prove", "-"], input=source, text=True, capture_output=True)
    text = p.stdout + p.stderr
    assert (p.returncode == 0) == ok and expected in text, (source[-300:], text[-500:])
    if not ok:
        assert "VERDICT PROVED" not in text and "Traceback" not in text, text
    return text


def reject(source):
    run("#proof\n" + source, False, "VERDICT FAILED")


real = Path("proofs/max-flow-min-cut.typ").read_text()
report = run(real)
assert report.count("VERDICT PROVED") == 9 and "INHERITED" not in report
for before, after in [
        ("auto ok ba ma bu bi mod sub bw", "auto ok ba ma bu bi mod bw"),
        ("witness addRates(z,f)", "witness addRates(0,f)"),
        ("cost(h,W)", "cost(h,W) + 1"),
        ("$ optimal(g,s,t) $", "$ True $"),
        ("use child = ih(D)", "use child = realize(h,D)"),
        ("induct d u v c h", "induct d u v h")]:
    assert before in real
    run(real.replace(before, after), False, "VERDICT FAILED")
bridge = Path("proofs/ford-fulkerson.typ").read_text()
out = run(bridge)
assert out.count("VERDICT INHERITED") == 2
assert all(f"GLIB_005:{n}" in out.split("THEOREM ")[1] for n in (12, 17, 19))
for before, after in [("natWeights(g)", "valid(g)"), ("s != t", "True"),
                      ("GLIB_005:19", "GLIB_005:16"), ("as correct", "as correct = True"),
                      ("cut(s,t,A)", "True"), ("#include network", "#def ff() = $ True $\n#include network")]:
    run(bridge.replace(before, after), False, "VERDICT FAILED")
run("""#proof
#import MIZAR:XBOOLE_1:1 as trans
#theorem subsetChain(A:Set,B:Set,C:Set) = $ imp(subset(A,B) and subset(B,C),subset(A,C)) $
use step = trans(A,B,C)
auto step
qed
#theorem identity(A:Set) = $ A == A $
auto
qed""", expected="VERDICT INHERITED\n\nTHEOREM identity")
run(Path("proofs/sets.typ").read_text(), expected="THEOREM transfer")
run("""#proof
#theorem pair(A:Set,x:V) = $ imp(x in A, x in union(A,empty)) $
auto
qed
#theorem arithmetic(x:Real,y:Real) = $ imp(2*x < 3*y and y <= 0, x < 0) $
auto
qed
#theorem sym(x:V,y:V) = $ imp(x == y, y == x) $
intro h
rewrite h
auto
qed
#theorem splitProof(p:Bool) = $ p or not p $
cases h = p
left
auto h
right
auto h
qed""")
for bad in [
        "#theorem fake() = $ False $\nauto\nqed",
        "#theorem fake() = $ False $\nhave h = False\nauto h\nqed",
        "#theorem fake() = $ False $\nqed",
        "#theorem fake() = $ True $\nauto",
        "#theorem fake() = $ True $\nadmit\nqed",
        "#theorem fake(x:Real) = $ imp(x<=0,x<0) $\nauto\nqed",
        "#theorem fake(x:Real) = $ 2*x == x $\nauto\nqed",
        "#theorem fake(x:Real) = $ some(y,Real,y>x) $\nwitness x\nauto\nqed",
        "#theorem fake() = $ all(x,Real,some(y,Real,x<y)) $\nintro x\nwitness empty\nauto\nqed",
        "#theorem fake() = $ False $\nminimize x h = over(y,False,0,empty)\nauto h\nauto h\nqed",
        "#theorem fake() = $ False $\nmaximize x h = over(y,True,y,0)\nauto\nauto h\nqed",
        "#theorem fake() = $ False $\ncases c = True\nauto c\nqed",
        "#theorem fake(x:Bool) = $ x $\nauto\nqed",
        "#theorem fake() = $ __import__('os') $\nauto\nqed",
        "#theorem fake(x:Set) = $ x in x $\nauto\nqed",
        "#symbol var(x:V) : Bool\n#theorem fake() = $ True $\nauto\nqed",
        "#list L(a:V)\n#fold evil(x:L) = $ True | evil(addL(a,tail)) $",
        "#cite MIZAR:GLIB_005:19\n#theorem fake() = $ True $\nauto\nqed",
        "#include ../../secrets", "#import MIZAR:GLIB_005:19 as fake"]:
    reject(bad)
print("symbolic and Mizar bridge tests passed")
