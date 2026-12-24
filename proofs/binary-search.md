# Binary search

**Search the positions.** A set of values alone has no middle. Give the positions their usual order, starting at zero. A sorted array is a function $a:I\to X$ whose graph is a set of pairs $(i,a(i))$. Sorted means

$$i\le j \implies a(i)\le a(j).$$

For a target $x$, let $T$ be the set of all positions that match. We want any element of $T$, or a proof that $T$ is empty.

$$I=\{0,\ldots,n-1\},\  T=\{i\in I\mid a(i)=x\}.$$

**Keep a bigger set.** Start with $C=I$. We do not need to compute $T$. We only need to preserve one promise, $T\subseteq C$. Every possible match is still a candidate.

For nonempty $C$ choose the middle position $m$. If there are two middle positions, take the upper one. If $a(m)=x$, return $m$.

**If the middle value is too small**, every position at or before it is also too small. Keep only

$$C'=\{i\in C\mid i>m\}.$$

**If the middle value is too large**, every position at or after it is too large. Keep only

$$C'=\{i\in C\mid i<m\}.$$

In either case $T\subseteq C'$ and $|C'|\le\lfloor |C|/2\rfloor$. Repeat with $C'$. If the candidates run out, $T\subseteq\varnothing$ forces $T=\varnothing$.

**Find 18** in the sequence $(2,4,7,10,13,18,21,29)$.

1. At position $4$ we read $13$. Keep $\{5,6,7\}$.
2. At position $6$ we read $21$. Keep $\{5\}$.
3. At position $5$ we read $18$. Return index $5$.

**Try 17 instead.** The first two comparisons are identical. Now $18>17$, so the only remaining position is eliminated. No match exists.

An implementation stores the two ends of the candidate interval. With constant-time indexing, halving gives at most $\lfloor\log_2 n\rfloor+1$ probes for $n\ge 1$. Empty input needs none.
