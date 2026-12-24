# Max-flow min-cut

Take a finite directed network on $V$ with capacities $c_e \geq 0$ and distinct terminals $s,t$. For any $A\subseteq V$, let $C(A)$ sum the capacities of edges that leave $A$. A cut contains $s$ and excludes $t$.

$$\max_{f\text{ feasible}} |f| = \min_{s\in A,\ t\notin A} C(A)$$

**The upper bound.** Add the flow balances inside a cut. Internal edges cancel. Incoming edges contribute at most zero, so $|f| \le C(A)$.

**A stronger claim.** Write $d(A)$ for the required net outflow of $A$. If $d(A)\le C(A)$ for every subset, we can realize the demand. With no edges, the bounds on $A$ and its complement force $d(A)=0$.

**Remove one edge** $e=(u,v)$ and call the remaining network $H$. Choose $W$ attaining the largest deficit and send this much on $e$.

$$z = \max_{B\subseteq V}\bigl(d(B)-C_H(B)\bigr)$$

The empty set gives $z\ge0$. The original cut bound gives $z\le c_e$. Every subset that $e$ leaves now has enough capacity. For a subset $A$ that $e$ enters, we need $d(A)+z\le C_H(A)$.

If $z>0$, the edge leaves $W$. It leaves neither $A\cup W$ nor $A\cap W$. Add their cut bounds and use the fact that cut capacity is submodular.

$$d(A)+d(W)\le C_H(A\cup W)+C_H(A\cap W)$$
$$\le C_H(A)+C_H(W)$$

Subtract $C_H(W)$ to get the required bound. Induction realizes the remaining demand on $H$.

**Attainment.** Choose a minimum cut $S$. Sending $C(S)$ from $s$ to $t$ respects every subset bound. The construction gives a feasible flow of that value, so both extrema are attained.
