"""OpenSet's symbolic proof kernel. Parse expressions as data, never execute them.

A term is (sort, operator, *children). Variables have unique identities, so
instantiation never captures a name. A proof starts with no local facts.
Only closed proofs enter the reusable theorem table.
"""
import ast
from collections import Counter
from dataclasses import dataclass, field
from itertools import count
from pathlib import Path
import re
import sys


if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))
from mizar_bridge import resolve


class Invalid(ValueError):
    pass


def require(test, message):
    if not test:
        raise Invalid(message)


serial = count()


def fresh(sort):
    return (sort, "var", next(serial))


def boolean(op, *args):
    return ("Bool", op, *args)


def check(term, sort):
    require(term[0] == sort, f"expected {sort}, found {term[0]}")
    return term


def alpha(t, bound=()):
    """Canonical names for bound variables only."""
    kind, op, *args = t
    if op == "var":
        return (kind, "bound", bound[::-1].index(t)) if t in bound else t
    if op in ("all", "some"):
        return (kind, op, args[0][0], alpha(args[1], bound + (args[0],)))
    if op == "num":
        return t
    if op == "eq":
        return (kind, op, frozenset(alpha(a, bound) for a in args))
    return (kind, op, *(alpha(a, bound) for a in args))


# A linear form is a Counter of integer coefficients. None is the constant.
# Each constraint means form >= 0 (or > 0 when strict). Eliminate a variable
# by pairing every lower bound with every upper bound using positive factors.
def combine(a, b, x=1, y=1):
    c = Counter()
    for form, factor in ((a, x), (b, y)):
        for key, n in form.items():
            c[key] += factor * n
            if not c[key]:
                del c[key]
    return c


def inconsistent(rows):
    while rows:
        require(len(rows) <= 2048, "arithmetic limit exceeded, use fewer premises")
        variables = set()
        for form, strict in rows:
            variables.update(form)
            if len(form) == int(None in form) and form[None] <= (0 if strict else -1):
                return True
        variables.discard(None)
        if not variables:
            break
        def cost(v):
            return sum(f[v] > 0 for f, _ in rows) * sum(f[v] < 0 for f, _ in rows)
        v = min(variables, key=cost)
        lower, upper, keep = [], [], []
        for f, strict in rows:
            (lower if f[v] > 0 else upper if f[v] < 0 else keep).append((f, strict))
        require(len(lower) * len(upper) <= 2048, "too many bounds")
        rows = keep + [(combine(f, g, -g[v], f[v]), s or t)
                       for f, s in lower for g, t in upper]
    return False


class Branch(Exception):
    pass


def decide(t, known):
    if t in known:
        return known[t]
    if t == TRUE:
        return True
    if t[1] == "not":
        return not decide(t[2], known)
    if t[1] == "and":
        return decide(t[2], known) and decide(t[3], known)
    if t[1] == "or":
        return decide(t[2], known) or decide(t[3], known)
    raise Branch(t)


def linear(t, known):
    op, *args = t[1:]
    if op == "num":
        return Counter({None: args[0]})
    if op in ("+", "-"):
        return combine(linear(args[0], known), linear(args[1], known), 1, 1 if op == "+" else -1)
    if op == "*":
        return combine(Counter(), linear(args[1], known), 0, args[0][2])
    if op == "ite":
        cond, a, b = args
        return linear(a if decide(cond, known) else b, known)
    return Counter({t: 1})


def refute(pending, known, rows, budget):
    """Close every branch of the assumptions plus the negated goal."""
    def both(a, b):
        budget[0] -= 1
        require(budget[0] >= 0, "case limit exceeded, split the proof")
        return all(refute(pending + branch, known.copy(), rows.copy(), budget)
                   for branch in (a, b))

    while pending:
        term, truth = pending.pop()
        if term in known:
            if known[term] != truth:
                return True
            continue
        op, *args = term[1:]
        if op == "<=":
            try:
                a, b = (linear(x, known) for x in args)
            except Branch as split:
                pending.append((term, truth))
                cond = split.args[0]
                return both([(cond, True)], [(cond, False)])
            rows.append((combine(b, a, 1, -1) if truth else combine(a, b, 1, -1), not truth))
        elif op == "true":
            if not truth:
                return True
        elif op == "not":
            pending.append((args[0], not truth))
        elif op in ("and", "or"):
            pair = [(arg, truth) for arg in args]
            if truth == (op == "and"):
                pending.extend(pair)
            else:
                known[term] = truth
                return both(pair[:1], pair[1:])
        known[term] = truth
    return inconsistent(rows)


def automatic(facts, goal):
    pending = [(alpha(t), True) for t in facts] + [(alpha(goal), False)]
    require(refute(pending, {}, [], [4096]), "goal does not follow from the supplied facts")


TRUE = boolean("true")
ZERO = ("Real", "num", 0)
EMPTY = ("Set", "empty")
IDENT = r"[A-Za-z][A-Za-z0-9_]*"
BUILTINS = {"and", "or", "not", "var", "bound", "eq", "cons", "nil", "num", "true", "imp", "subset", "natural", "all", "some", "member", "singleton", "union", "intersection",
            "complement", "empty", "ite", "rest", "True", "False", "ih"}


def implies(a, b):
    return boolean("or", boolean("not", a), b)


def equal(a, b):
    require(a[0] == b[0], "equality requires matching sorts")
    if a == b:
        return TRUE
    if {a[1], b[1]} == {"nil", "cons"}:
        return boolean("not", TRUE)
    if a[0] == "Real":
        return boolean("and", boolean("<=", a, b), boolean("<=", b, a))
    if a[0] == "Bool":
        return boolean("and", implies(a, b), implies(b, a))
    return boolean("eq", a, b)


def member(x, s):
    op, *args = s[1:]
    if s == EMPTY:
        return boolean("not", TRUE)
    if op == "singleton":
        return equal(x, args[0])
    if op == "complement":
        return boolean("not", member(x, args[0]))
    if op in ("union", "intersection"):
        return boolean("or" if op == "union" else "and", *(member(x, a) for a in args))
    return boolean("member", x, s)


@dataclass
class Goal:
    target: tuple
    env: dict
    facts: dict = field(default_factory=dict)
    ih: tuple = None

    def bind(self, name, value, fact=False):
        require(re.fullmatch(IDENT, name) and name not in self.env and name not in self.facts
                and not name.startswith("nil") and name not in BUILTINS, f"invalid or repeated local name {name}")
        (self.facts if fact else self.env)[name] = value

    def branch(self, target):
        return Goal(target, self.env.copy(), self.facts.copy(), self.ih)


class Kernel:
    def __init__(self):
        self.sorts = {"Real", "Bool", "V", "Set"}
        self.lists, self.selectors, self.defs, self.lemmas = {}, {}, {}, {}
        self.goals, self.results = [], []
        self.current = None
        self.symbols = set(BUILTINS)
        self.defining = None
        self.network = False
        self.ford = False
        self.dependencies = {}
        self.used = set()
        self.steps = 0

    def reserve(self, name):
        require(re.fullmatch(IDENT, name) and name not in self.symbols and name not in self.sorts,
                f"invalid or repeated declaration {name}")
        self.symbols.add(name)

    def params(self, text):
        env = {}
        for spec in text.split(",") if text.strip() else []:
            name, sort = map(str.strip, spec.split(":"))
            require(sort in self.sorts and re.fullmatch(IDENT, name) and name not in env
                    and not name.startswith("nil") and name not in BUILTINS, f"invalid parameter {spec}")
            env[name] = fresh(sort)
        return env

    def subst(self, t, mapping):
        if t in mapping:
            return mapping[t]
        kind, op, *args = t
        if op in ("var", "num"):
            return t
        if op in ("all", "some"):
            v = fresh(args[0][0])
            return boolean(op, v, self.subst(args[1], {**mapping, args[0]: v}))
        args = tuple(self.subst(a, mapping) for a in args)
        if op == "member":
            return member(*args)
        if op == "eq":
            return equal(*args)
        if op in self.defs or op in self.selectors or op in ("rest", "natural"):
            return self.call(op, args)
        return (kind, op, *args)

    def instantiate(self, params, args, body):
        require(len(params) == len(args), "wrong argument count")
        return self.subst(body, {v: check(a, v[0]) for v, a in zip(params, args)})

    def call(self, op, args):
        if self.defining and op == self.defining[0]:
            _, tail, params, kind = self.defining
            require(len(args) == len(params) and args[0] == tail, "fold must recurse on tail")
            return (kind, op, *(check(a, v[0]) for a, v in zip(args, params)))
        if op in self.defs:
            params, body, step = self.defs[op]
            if step:
                require(len(params) == len(args), "wrong fold arity")
                head = check(args[0], params[0][0])
                for a, p in zip(args, params):
                    check(a, p[0])
                if head[1] == "cons":
                    fields, expr = step
                    return self.instantiate((*fields, *params[1:]), (*head[2:], *args[1:]), expr)
                if head[1] != "nil":
                    return (body[0], op, *args)
            return self.instantiate(params, args, body)
        if op == "rest" or op in self.selectors:
            require(len(args) == 1 and args[0][0] in self.lists, "expected one list")
            a = args[0]
            if op == "rest":
                return a[-1] if a[1] == "cons" else a if a[1] == "nil" else (a[0], op, a)
            sort, index, field_sort = self.selectors[op]
            check(a, sort)
            return a[2 + index] if a[1] == "cons" else (field_sort, op, a)
        if op.startswith("add") and op[3:] in self.lists:
            kind = op[3:]
            types = (*self.lists[kind].values(), kind)
            require(len(args) == len(types), "wrong constructor arity")
            return (kind, "cons", *(check(a, k) for a, k in zip(args, types)))
        if op == "ite":
            c, a, b = args
            check(c, "Bool")
            check(b, a[0])
            return (a[0], "ite", c, a, b)
        if op == "natural":
            x, = args
            check(x, "Real")
            return TRUE if x[1] == "num" else boolean("natural", x)
        if op == "subset":
            a, b = args
            x = fresh("V")
            return boolean("all", x, implies(member(x, check(a, "Set")), member(x, check(b, "Set"))))
        if op == "imp":
            a, b = args
            return implies(check(a, "Bool"), check(b, "Bool"))
        if op == "member":
            a, b = args
            return member(check(a, "V"), check(b, "Set"))
        if op in ("union", "intersection", "complement", "singleton"):
            require(len(args) == (2 if op in ("union", "intersection") else 1), "wrong set arity")
            return ("Set", op, *(check(a, "V" if op == "singleton" else "Set") for a in args))
        raise Invalid(f"undefined function {op}")

    def expr(self, node, env):
        if isinstance(node, str):
            node = ast.parse(node.strip(), mode="eval").body
        rec = lambda x: self.expr(x, env)
        if isinstance(node, ast.Name):
            if node.id == "empty":
                return EMPTY
            if node.id.startswith("nil") and node.id[3:] in self.lists:
                return (node.id[3:], "nil")
            require(node.id in env, f"unbound variable {node.id}")
            return env[node.id]
        if isinstance(node, ast.Constant):
            if type(node.value) is bool:
                return TRUE if node.value else boolean("not", TRUE)
            if type(node.value) is int:
                return ("Real", "num", node.value)
        if isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and not node.keywords:
            op = node.func.id
            if op in ("all", "some"):
                var, kind, body = node.args
                require(isinstance(var, ast.Name) and isinstance(kind, ast.Name)
                        and kind.id in self.sorts and var.id not in env
                        and not var.id.startswith("nil") and var.id not in BUILTINS, "invalid binder")
                v = fresh(kind.id)
                return boolean(op, v, check(self.expr(body, {**env, var.id: v}), "Bool"))
            return self.call(op, tuple(map(rec, node.args)))
        if isinstance(node, ast.UnaryOp):
            if isinstance(node.op, ast.Not):
                return boolean("not", check(rec(node.operand), "Bool"))
            if isinstance(node.op, ast.USub):
                return ("Real", "-", ZERO, check(rec(node.operand), "Real"))
        if isinstance(node, ast.BoolOp):
            op = "and" if isinstance(node.op, ast.And) else "or"
            terms = [check(rec(a), "Bool") for a in node.values]
            result = terms.pop()
            while terms:
                result = boolean(op, terms.pop(), result)
            return result
        if isinstance(node, ast.Compare) and len(node.ops) == 1:
            a, b = rec(node.left), rec(node.comparators[0])
            op = node.ops[0]
            if isinstance(op, (ast.In, ast.NotIn)):
                test = member(check(a, "V"), check(b, "Set"))
                return boolean("not", test) if isinstance(op, ast.NotIn) else test
            if isinstance(op, (ast.Eq, ast.NotEq)):
                eq = equal(a, b)
                return eq if isinstance(op, ast.Eq) else boolean("not", eq)
            if isinstance(op, (ast.Lt, ast.LtE, ast.Gt, ast.GtE)):
                check(a, "Real")
                check(b, "Real")
                if isinstance(op, (ast.Lt, ast.GtE)):
                    a, b = b, a
                le = boolean("<=", a, b)
                return le if isinstance(op, (ast.LtE, ast.GtE)) else boolean("not", le)
        if isinstance(node, ast.BinOp):
            a, b = check(rec(node.left), "Real"), check(rec(node.right), "Real")
            if isinstance(node.op, (ast.Add, ast.Sub)):
                return ("Real", "+" if isinstance(node.op, ast.Add) else "-", a, b)
            if isinstance(node.op, ast.Mult) and a[1] == "num":
                return ("Real", "*", a, b)
        raise Invalid("unsupported expression")

    def library(self, module):
        path = Path(__file__).resolve().parents[1] / "proofs" / (module + ".typ")
        for item in path.read_text().splitlines():
            if item.startswith("#"):
                self.declare(item)

    def declare(self, line):
        if line.startswith("#import "):
            match = re.fullmatch(r"#import MIZAR:([A-Z0-9_]+:[0-9]+) as (" + IDENT + ")", line)
            require(match, "expected #import MIZAR:ARTICLE:number as name")
            ident, name = match.groups()
            spec, text = resolve(ident)
            if ident.startswith("GLIB_005:") and not self.ford:
                require(self.network, "include network before importing GLIB_005")
                self.library("ford")
                self.ford = True
            self.reserve(name)
            env = self.params(spec)
            self.lemmas[name] = (tuple(env.values()), check(self.expr(text, env), "Bool"))
            self.dependencies[name] = {ident}
            return
        if line.startswith("#list "):
            kind, spec = re.fullmatch(r"#list (\w+)\((.*)\)", line).groups()
            fields = self.params(spec)
            for name in (kind, "nil" + kind, "add" + kind, *fields):
                self.reserve(name)
            self.sorts.add(kind)
            self.lists[kind] = {n: v[0] for n, v in fields.items()}
            for i, (name, v) in enumerate(fields.items()):
                self.selectors[name] = (kind, i, v[0])
            return
        if line.startswith("#symbol "):
            name, spec, kind = re.fullmatch(r"#symbol (\w+)\((.*)\) : (\w+)", line).groups()
            self.reserve(name)
            require(kind in self.sorts, "unknown sort")
            params = tuple(self.params(spec).values())
            self.defs[name] = (params, (kind, "@" + name, *params), None)
            return
        match = re.fullmatch(r"#(def|fold|lemma|theorem) (\w+)\(([^)]*)\)\s*=\s*\$(.*)\$", line)
        require(match, "expected a declaration")
        cmd, name, spec, text = match.groups()
        self.reserve(name)
        env = self.params(spec)
        params = tuple(env.values())
        if cmd == "fold":
            base, step = text.split("|")
            sort = params[0][0]
            require(sort in self.lists, "fold needs a list first")
            others = dict(list(env.items())[1:])
            names = self.lists[sort]
            require(not (set(names) | {"tail"}) & others.keys() and "tail" not in names,
                    "fold parameters mask constructor fields")
            body = self.expr(base, others)
            fields = {n: fresh(k) for n, k in names.items()}
            fields["tail"] = fresh(sort)
            self.defining = (name, fields["tail"], params, body[0])
            expr = check(self.expr(step, {**others, **fields}), body[0])
            self.defining = None
            self.defs[name] = (params, body, (tuple(fields.values()), expr))
            return
        body = self.expr(text, env)
        if cmd == "def":
            self.defs[name] = (params, body, None)
            return
        check(body, "Bool")
        if name == "max_flow_min_cut":
            require(self.network and [p[0] for p in params] == ["Edges", "V", "V"] and
                    alpha(body) == alpha(self.call("optimal", params)), "wrong max-flow min-cut statement")
        self.used = set()
        self.current = (cmd, name, env, body, line)
        self.goals = [Goal(body, env.copy())]
        self.steps = 0

    def tactic(self, line):
        cmd, _, rest = line.partition(" ")
        self.steps += 1
        if cmd == "qed":
            require(not rest and not self.goals, f"{len(self.goals)} unproved goal(s)")
            kind, name, params, body, declaration = self.current
            self.lemmas[name] = (tuple(params.values()), body)
            self.dependencies[name] = self.used.copy()
            self.results.append(dict(kind=kind, name=name, declaration=declaration, steps=self.steps - 1,
                                     imports=sorted(self.used), verdict="INHERITED" if self.used else "PROVED"))
            self.current = None
            return
        require(self.goals, "no goal remaining, expected qed")
        g = self.goals[-1]
        target = g.target
        op = target[1]
        parse = lambda s: self.expr(s, g.env)
        fact = lambda n: g.facts[n]
        if cmd == "auto":
            automatic([fact(n) for n in rest.split()], target)
            self.goals.pop()
        elif cmd == "induct":
            require(self.steps == 1, "induction must start a proof")
            var, *fields = rest.split()
            v = g.env[var]
            kind = v[0]
            require(kind in self.lists and len(fields) == len(self.lists[kind]) + 1,
                    "name the list, its head fields and the tail")
            base = g.branch(self.subst(target, {v: (kind, "nil")}))
            del base.env[var]
            del g.env[var]
            params = tuple(g.env.values())
            values = [fresh(k) for k in (*self.lists[kind].values(), kind)]
            for name, value in zip(fields, values):
                g.bind(name, value)
            g.ih = (params, self.subst(target, {v: values[-1]}))
            g.target = self.subst(target, {v: (kind, "cons", *values)})
            self.goals.append(base)
        elif cmd == "intro":
            if op == "all":
                v = fresh(target[2][0])
                g.bind(rest, v)
                g.target = self.subst(target[3], {target[2]: v})
            else:
                require(op == "or" and target[2][1] == "not", "expected implication or all")
                g.bind(rest, target[2][2], True)
                g.target = target[3]
        elif cmd == "witness":
            require(op == "some", "expected existential goal")
            g.target = self.subst(target[3], {target[2]: check(parse(rest), target[2][0])})
        elif cmd == "obtain":
            var, name, src = rest.split()
            t = fact(src)
            require(t[1] == "some", "expected existential premise")
            v = fresh(t[2][0])
            g.bind(var, v)
            g.bind(name, self.subst(t[3], {t[2]: v}), True)
        elif cmd in ("have", "let", "use", "inst"):
            name, text = rest.split(" = ", 1)
            if cmd == "let":
                g.bind(name, parse(text))
            elif cmd == "have":
                assertion = check(parse(text), "Bool")
                self.goals.append(g.branch(assertion))
                g.bind(name, assertion, True)
            else:
                application = ast.parse(text, mode="eval").body
                require(isinstance(application, ast.Call) and isinstance(application.func, ast.Name)
                        and not application.keywords, "expected an application")
                src = application.func.id
                args = [parse(a) for a in application.args]
                if cmd == "inst":
                    t = fact(src)
                    for arg in args:
                        require(t[1] == "all", "expected universal premise")
                        t = self.subst(t[3], {t[2]: check(arg, t[2][0])})
                else:
                    lemma = g.ih if src == "ih" else self.lemmas[src]
                    require(lemma, "no induction hypothesis")
                    if src != "ih":
                        self.used.update(self.dependencies[src])
                    t = self.instantiate(lemma[0], args, lemma[1])
                g.bind(name, t, True)
        elif cmd == "split" and not rest:
            require(op == "and", "expected conjunction")
            g.target = target[3]
            self.goals.append(g.branch(target[2]))
        elif cmd in ("left", "right") and not rest:
            require(op == "or", "expected disjunction")
            g.target = target[2 if cmd == "left" else 3]
        elif cmd == "cases":
            name, text = rest.split(" = ", 1)
            test = check(parse(text), "Bool")
            branch = g.branch(target)
            branch.bind(name, test, True)
            g.bind(name, boolean("not", test), True)
            self.goals.append(branch)
        elif cmd == "rewrite":
            eq = fact(rest)
            require(eq[1] == "eq", "expected a structural equality")
            g.target = self.subst(target, {eq[2]: eq[3]})
        elif cmd == "ext":
            require(op == "eq" and target[2][0] == "Set", "expected set equality")
            v = fresh("V")
            g.bind(rest, v)
            g.target = equal(member(v, target[2]), member(v, target[3]))
        elif cmd in ("minimize", "maximize"):
            # A real-valued function on a nonempty finite domain attains
            # both extrema. The next subgoal checks nonemptiness.
            names, text = rest.split(" = ", 1)
            var, label = names.split()
            app = ast.parse(text, mode="eval").body
            require(isinstance(app, ast.Call) and isinstance(app.func, ast.Name)
                    and app.func.id == "over" and not app.keywords, "expected over(...)")
            x, pred, value, seed = app.args
            require(isinstance(x, ast.Name) and x.id not in g.env and x.id not in BUILTINS
                    and not x.id.startswith("nil"), "invalid extremum binder")
            start = parse(seed)
            sort = start[0]
            require(sort in ("Set", "V", "Bool"), "extrema require a finite domain")
            a, b = fresh(sort), fresh(sort)
            env = {**g.env, x.id: a}
            p = check(self.expr(pred, env), "Bool")
            val = check(self.expr(value, env), "Real")
            best = self.subst(val, {a: b})
            relation = boolean("<=", best, val) if cmd == "minimize" else boolean("<=", val, best)
            self.goals.append(g.branch(self.subst(p, {a: start})))
            g.bind(var, b)
            g.bind(label, self.subst(p, {a: b}), True)
            g.bind(label + "_bound", boolean("all", a, implies(p, relation)), True)
        else:
            raise Invalid(f"unknown tactic {cmd}")

    def run(self, source):
        require(len(source.encode()) <= 32768, "proof exceeds 32768 bytes")
        lines = source.splitlines()
        require(lines and lines[0].strip() == "#proof", "start with #proof")
        for i, row in enumerate(lines[1:], 2):
            line = row.split("//", 1)[0].strip()
            if not line:
                continue
            try:
                require(line.isascii(), "use ASCII syntax")
                if self.current:
                    self.tactic(line)
                elif line == "#include network":
                    require(self.symbols == BUILTINS, "include network before declarations")
                    self.library("network")
                    self.network = True
                else:
                    self.declare(line)
            except (ValueError, KeyError, SyntaxError, IndexError, TypeError, AttributeError, RecursionError) as e:
                raise Invalid(f"line {i}: {e}") from None
        require(not self.current, "unfinished proof, expected qed")
        require(any(r["kind"] == "theorem" for r in self.results), "no closed theorem")
        return self.results


def verify(source):
    results = Kernel().run(source)
    blocks = []
    for r in results:
        lines = [f'{r["kind"].upper()} {r["name"]}', f'CLAIM {r["declaration"]}', f'  {r["steps"]} steps']
        lines.extend(f"  via MIZAR:{identifier}" for identifier in r["imports"])
        lines.append("VERDICT " + r["verdict"])
        blocks.append("\n".join(lines))
    return "\n\n".join(blocks)


if __name__ == "__main__":
    if sys.argv[1] == "--json":
        import hashlib
        import json

        source = sys.stdin.buffer.read(32769)
        try:
            results = Kernel().run(source.decode())
            theorems = [r for r in results if r["kind"] == "theorem"]
            imports = sorted({i for r in theorems for i in r["imports"]})
            print(json.dumps(dict(id=hashlib.sha256(source).hexdigest(), imports=imports,
                                  verdict="INHERITED" if imports else "PROVED",
                                  theorems=[r["name"] for r in theorems], results=results)))
        except ValueError as error:
            print(json.dumps(dict(verdict="FAILED", error=str(error))))
        sys.exit(0)
    try:
        if sys.argv[1] == "--body":
            source = "#proof\n" + sys.stdin.read(32769)
        else:
            source = Path(sys.argv[1]).read_text() if sys.argv[1] != "-" else sys.stdin.read()
        print(verify(source))
    except Invalid as error:
        sys.exit(f"VERDICT FAILED\n{error}")
