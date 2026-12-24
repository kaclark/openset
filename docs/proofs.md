# Deductive proofs in OpenSet

Run from the repository root on Linux with Python 3 and the native engine.

```sh
make all mml-index
./settyp --prove proofs/sets.typ
./settyp --prove proofs/ford-fulkerson.typ
./settyp --prove proofs/max-flow-min-cut.typ
```

Start the file with `#proof`. Give one command per line. Use `//` for comments.
Here is a complete proof about arbitrary subsets.

```typst
#proof
#theorem restrict(A:Set,B:Set) = $ subset(intersection(A,B),A) $
intro x
auto
qed
```

`subset` expands to a universal implication. The first command fixes an
arbitrary element. The second reduces membership in an intersection to
conjunction and checks the implication. Each theorem parameter is universally
quantified. A theorem is available for reuse only after all goals close.

## Language and rules

The checker in [deduction.py](../src/deduction.py) parses expressions as data.
It implements a typed classical logic with these domains.

| Sort | Meaning |
| --- | --- |
| `V` | The elements of any nonempty finite universe, with no fixed size |
| `Set` | All subsets of that same universe |
| `Bool` | Propositions |
| `Real` | Mathematical real values, with exact linear reasoning |
| `#list L(a:V,z:Real)` | All finite lists of records with those fields |

Write `True`, `False`, `and`, `or`, `not`, `imp(P,Q)`, `all(x,V,P)`,
`some(x,V,P)`, `==` and `!=`. Set terms include `empty`, `singleton`, `union`,
`intersection` and `complement`. Use `x in A`, `member(x,A)` or `subset(A,B)`.
Real expressions support integers, addition, subtraction, multiplication by
a literal such as `3*x`, order comparisons and `ite(P,x,y)`. The predicate
`natural(x)` restricts a real to the nonnegative integers. Automation
recognizes nonnegative integer literals and treats other naturalness claims
as predicates requiring evidence.

Declare arbitrary total functions and predicates with
`#symbol P(x:V) : Bool`. Define abbreviations using
`#def disjoint(A:Set,B:Set) = $ intersection(A,B) == empty $`.
The constructors for `L` are `nilL` and `addL(x,y,tail)`. A field selector
on an empty list has an unspecified value. The rest of an empty list is
empty. A structural fold has a base expression and a step expression.
For instance, `#fold total(xs:L) = $ 0 | z + total(tail) $` adds the
second fields. Recursive calls must use the tail as their first argument.

| Command | Effect |
| --- | --- |
| `intro h` | Introduce an implication premise or a fresh universal variable. |
| `have h = P` | Prove P as the next goal before using h in the parent goal. |
| `let y = term` | Give a local name to a term. |
| `use h = theoremName(args)` | Instantiate a closed theorem or imported rule. |
| `inst h = premise(x,y)` | Specialize one or more universal quantifiers. |
| `witness t`, `obtain x h premise` | Supply an existential witness or open an existential premise with a fresh local variable. |
| `split`, `left`, `right` | Prove both conjuncts or select a disjunct. |
| `cases h = P` | Prove the goal first with P, then with its negation. |
| `ext x`, `rewrite h` | Reduce set equality to membership equivalence, or substitute a structural equality left to right. |
| `induct xs x y tail` | As the first step, prove the empty case and then the constructor case. Use `ih(...)` on the remaining parameters in the step. |
| `minimize S m = over(A,P,cost,seed)` | Prove that seed satisfies P. Obtain a minimizer S, a fact m and a universal comparison m_bound. `maximize` reverses the order. |
| `auto h k` | Check the goal from only the named facts. With no names it uses no local facts. |
| `qed` | Seal the proof if no goals remain. |

The trusted implementation includes scoped substitution, set extensionality,
structural induction and finite extrema on inhabited subsets of `V`, `Set`
and `Bool`. The arithmetic procedure refutes the negated goal by propositional
case analysis and Fourier–Motzkin elimination with integer coefficients.
It distinguishes strict inequalities. Uninstantiated quantifiers and
uninterpreted predicates remain opaque to this procedure. Case and bound
limits can cause rejection of valid proofs. A failed step does not establish
that the theorem is false. This experimental checker has no independent
formal verification of its own implementation.

## Inheriting a Mizar result

An ordinary `#cite` in the finite evaluator displays an external record.
Inside a symbolic proof, import a pinned, typed rule and instantiate it.

```typst
#proof
#import MIZAR:XBOOLE_1:1 as transitive
#theorem nested(A:Set,B:Set,C:Set) = $ imp(subset(A,B) and subset(B,C),subset(A,C)) $
use rule = transitive(A,B,C)
auto rule
qed
```

The [bridge registry](../src/mizar_bridge.py) checks the article and indexed
statement digests against the pinned release. Each mapping is a hand-written
interpretation and part of the trust boundary. OpenSet checks the application
and all remaining deductions. It does not replay the Mizar proof or certify
the translation itself. An unregistered ID cannot introduce a premise.
A theorem that uses an imported rule, even through a lemma, reports
`INHERITED` and its dependencies. An independent proof reports `PROVED`.

| Import | Interpretation |
| --- | --- |
| `XBOOLE_1:1` | Subset transitivity |
| `GLIB_005:11` | Flow value is net outflow across a separating cut |
| `GLIB_005:12` | Upper bound by the capacity of that cut |
| `GLIB_005:17` | Ford–Fulkerson terminates |
| `GLIB_005:18` | A feasible flow with no augmenting path is maximum |
| `GLIB_005:19` | Ford–Fulkerson returns a maximum flow for distinct terminals |

For the graph rules, put `#include network` before imports. The first graph
import also loads [ford.typ](../proofs/ford.typ). The graph uses all of V,
and each edge position has its own identity. The definitions use net inflow
at the sink and conservation at each other nonterminal vertex. The symbols
`ff`, `ffHalts` and `augmenting` refer to the Mizar algorithm and predicates.
They make no claim about a separate implementation written by an agent.

The [Mizar article](../third_party/mizar/mml/glib_005.miz) defines
`FF:ELabeling` over natural numbers. Rules 11 and 12 allow real capacities
but still require natural flow values on each edge. Rules 17–19 require
natural capacities too. See [the inherited proof](../proofs/ford-fulkerson.typ).

## Real-capacity max-flow min-cut

[The general proof](../proofs/max-flow-min-cut.typ) uses eight lemmas and
no imported facts. Its [statement](../proofs/network.typ) quantifies over
arbitrary finite directed networks, nonnegative real capacities and distinct
terminals. Loops, parallel edges and zero capacities are permitted. The result
supplies a feasible flow and a separating cut with matching values, bounds
every other feasible flow and compares the cut to every separating cut.

The key lemma proves that all subset inequalities suffice to realize a net
demand. Remove an edge and assign it the largest remaining deficit. Cut
submodularity and demand additivity restore all subset inequalities on the
smaller network. Induction then supplies the remaining flow. Applying this
to the minimum cut value proves attainment without a termination claim for
arbitrary real-capacity augmenting paths. Read the [worked explanation](../proofs/max-flow-min-cut.md).
