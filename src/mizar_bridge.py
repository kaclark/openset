"""Reviewed interpretations of selected MML theorems.

The file and statement digests pin the exact Mizar inputs. The translation
is a trust boundary. It is never supplied or changed by an uploaded proof.
"""
import hashlib
from pathlib import Path
import sqlite3

MML = Path(__file__).resolve().parents[1] / "third_party/mizar"
ARTICLES = {
    "GLIB_005": "6edac19c700729612ddf0806e451d6b6209f0c0dbdfc9960a2a46c0db264cc57",
    "XBOOLE_1": "6561c5eb6f3b401ff4520cb68d934981d1cc53ff97fb17930c56d2be08378fc6",
}
# Each formula is a specialization. All vertices here belong to V, all
# graphs are finite, and every flow in GLIB_005 is a NAT-valued labeling.
CUT = "g:Edges,s:V,t:V,f:Rates,A:Set"
FF = "g:Edges,s:V,t:V"
BRIDGES = {
    "XBOOLE_1:1": (
        "935159df1b9b305e24b0f9be57bdac5273bb99b35f5215a392f97e1fde78033d",
        "X:Set,Y:Set,Z:Set", "imp(subset(X,Y) and subset(Y,Z),subset(X,Z))"),
    "GLIB_005:11": (
        "588fbf692c296cddd3010719269489454f4416df51e07119f0a7f6b8af8cae12",
        CUT, "imp(ffValid(g,s,t,f) and cut(s,t,A),ffValue(g,t,f) == net(g,f,A))"),
    "GLIB_005:12": (
        "dcf682a881a402bfb8ff02bf78c2678df913a5122bcc3803df3196300077fe4f",
        CUT, "imp(ffValid(g,s,t,f) and cut(s,t,A),ffValue(g,t,f) <= cost(g,A))"),
    "GLIB_005:17": (
        "9f181fda596d51c089dd1bbcb1f6fdf63a86d59b9a44897d27266250d04669cc",
        FF, "imp(natWeights(g) and s != t, ffHalts(g,s,t))"),
    "GLIB_005:18": (
        "3d6e9c9601541b8fdf54ffbadaa71ab8862f6e7c7fd50286ac02dee884a7663e",
        FF + ",f:Rates", "imp(natWeights(g) and ffValid(g,s,t,f) and not augmenting(g,s,t,f),ffMaximum(g,s,t,f))"),
    "GLIB_005:19": (
        "a722b6c81e7d8f1d3621499d32166d3b17314855f228831df437f2138662d76c",
        FF, "imp(natWeights(g) and s != t, ffMaximum(g,s,t,ff(g,s,t)))"),
}


def resolve(identifier):
    if identifier not in BRIDGES:
        raise ValueError("no typed bridge for this Mizar ID")
    article, _ = identifier.split(":")
    expected, params, formula = BRIDGES[identifier]
    try:
        path = MML / "mml" / (article.lower() + ".miz")
        if hashlib.sha256(path.read_bytes()).hexdigest() != ARTICLES[article]:
            raise ValueError("Mizar article differs from pinned source")
        db = sqlite3.connect((MML / "mml.sqlite").as_uri() + "?mode=ro", uri=True)
        try:
            row = db.execute("SELECT statement FROM theorems WHERE id=?", (identifier,)).fetchone()
        finally:
            db.close()
    except (sqlite3.Error, OSError):
        raise ValueError("Mizar library unavailable, run make mml-index") from None
    if not row or hashlib.sha256(row[0].encode()).hexdigest() != expected:
        raise ValueError("Mizar statement differs from pinned source")
    return params, formula
