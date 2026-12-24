# Ford-Fulkerson

Let $G=(V,E)$ be finite, with $c:E\to\mathbb N$ and $s,t\in V$ distinct. A labeling $f:E\to\mathbb N$ is feasible when $f(e)\le c(e)$ and inflow equals outflow at every vertex outside $\{s,t\}$.

**Termination and correctness.** Mizar's GLIB_005, theorems 17 and 19, give termination and a maximum feasible labeling $f^*$. Its value is the net inflow at $t$.

$$\forall f\text{ feasible},\quad |f|\le |f^*|$$

**The cut bound.** For $A\subseteq V$ with $s\in A$ and $t\notin A$, theorem 12 applies to $f^*$ because theorem 19 includes feasibility.

$$|f^*|\le \sum_{e\in\delta^+(A)} c(e)$$

Here $\delta^+(A)$ consists of all edges from $A$ to $V\setminus A$. Theorem 12 allows real capacities while still requiring natural-valued labelings.
