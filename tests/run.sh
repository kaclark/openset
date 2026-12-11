#!/bin/sh
set -eu
./settyp tests/program.typ > /tmp/settyp-test-$$.out
trap 'rm -f /tmp/settyp-test-$$.out /tmp/settyp-test-$$.err /tmp/settyp-test-$$.png /tmp/settyp-test-$$.sqlite /tmp/settyp-test-$$.typ' EXIT
diff -u tests/expected.txt /tmp/settyp-test-$$.out
./settyp examples/relational.typ > /tmp/settyp-test-$$.out
diff -u tests/relational-expected.txt /tmp/settyp-test-$$.out
python3 - /tmp/settyp-test-$$.sqlite <<'PY'
import sqlite3
import sys
db = sqlite3.connect(sys.argv[1])
db.execute('CREATE TABLE crew (rank TEXT, name TEXT, id INTEGER)')
db.executemany('INSERT INTO crew VALUES (?, ?, ?)', [
    ('Captain', 'Kirk', 1), ('Science', 'Spock', 2), ('Captain', 'Picard', 3)])
db.commit()
db.close()
PY
printf '#let crew = $ sqlite("%s", "SELECT rank, name, id FROM crew") $\n$ project(select_eq(crew, 0, "Captain"), 1) $\n' /tmp/settyp-test-$$.sqlite > /tmp/settyp-test-$$.typ
./settyp /tmp/settyp-test-$$.typ > /tmp/settyp-test-$$.out
test "$(cat /tmp/settyp-test-$$.out)" = '{["Kirk"], ["Picard"]}'
printf '$ len(sqlite("%s", "SELECT rank, name, id FROM crew UNION ALL SELECT rank, name, id FROM crew")) $\n' /tmp/settyp-test-$$.sqlite > /tmp/settyp-test-$$.typ
test "$(./settyp /tmp/settyp-test-$$.typ)" = '3'
printf '$ sqlite("%s", "DELETE FROM crew") $\n' /tmp/settyp-test-$$.sqlite > /tmp/settyp-test-$$.typ
if ./settyp /tmp/settyp-test-$$.typ >/tmp/settyp-test-$$.out 2>/tmp/settyp-test-$$.err; then
  echo 'write statement should fail' >&2
  exit 1
fi
grep -q 'SELECT or WITH queries only' /tmp/settyp-test-$$.err
if printf '%s\n' '$ {x | x in range(1, 4), x / 0} $' | ./settyp - >/tmp/settyp-test-$$.out 2>/tmp/settyp-test-$$.err; then
  echo 'division by zero should fail' >&2
  exit 1
fi
grep -q 'division by zero' /tmp/settyp-test-$$.err
./settyp --png examples/sets.typ /tmp/settyp-test-$$.png
test "$(od -An -tx1 -N8 /tmp/settyp-test-$$.png | tr -d ' \n')" = '89504e470d0a1a0a'
./settyp --png examples/relational.typ /tmp/settyp-test-$$.png
test "$(od -An -tx1 -N8 /tmp/settyp-test-$$.png | tr -d ' \n')" = '89504e470d0a1a0a'
test "$(./settyp examples/proofs.typ)" = '{2, 4}'
./settyp --prove examples/proofs.typ > /tmp/settyp-test-$$.out
grep -q 'THEOREM only_even' /tmp/settyp-test-$$.out
grep -q 'witness: x = 4' /tmp/settyp-test-$$.out
grep -q 'VERDICT VERIFIED' /tmp/settyp-test-$$.out
if printf '%s\n' '#theorem failing = $ forall(x, [1, 2, 3], x < 3) $' | ./settyp --prove - > /tmp/settyp-test-$$.out; then
  echo 'false theorem should fail' >&2
  exit 1
fi
grep -q 'counterexample: x = 3' /tmp/settyp-test-$$.out
grep -q 'VERDICT FAILED' /tmp/settyp-test-$$.out
./settyp --prove examples/deduction.typ > /tmp/settyp-test-$$.out
grep -q 'STEP both' /tmp/settyp-test-$$.out
grep -q 'rule: and_intro; from identity_a, identity_b' /tmp/settyp-test-$$.out
grep -q 'THEOREM equality_is_reflexive' /tmp/settyp-test-$$.out
grep -q 'VERDICT PROVED' /tmp/settyp-test-$$.out
./settyp --export-typst examples/deduction.typ /tmp/settyp-test-$$.typ
grep -q '^= OpenSet deductive proof' /tmp/settyp-test-$$.typ
grep -q '^== Theorem `equality_is_reflexive`' /tmp/settyp-test-$$.typ
./settyp --png examples/deduction.typ /tmp/settyp-test-$$.png
test "$(od -An -tx1 -N8 /tmp/settyp-test-$$.png | tr -d ' \n')" = '89504e470d0a1a0a'
for bad in \
  '#theorem wrong = $ A = B $ by refl' \
  '#step wrong = $ A = A $ by exact later' \
  '#theorem wrong = $ 1 / 0 = 1 / 0 $ by refl'; do
  if printf '%s\n' "$bad" | ./settyp --prove - >/tmp/settyp-test-$$.out 2>/tmp/settyp-test-$$.err; then
    echo 'invalid deductive step should fail' >&2
    exit 1
  fi
done
printf 'keep\n' > /tmp/settyp-test-$$.typ
printf '#theorem wrong = $ A = B $ by refl\n' > /tmp/settyp-test-$$.out
if ./settyp --export-typst /tmp/settyp-test-$$.out /tmp/settyp-test-$$.typ >/dev/null 2>/tmp/settyp-test-$$.err; then
  echo 'invalid proof export should fail' >&2
  exit 1
fi
test "$(cat /tmp/settyp-test-$$.typ)" = keep
echo 'tests passed'
