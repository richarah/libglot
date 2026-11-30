#!/usr/bin/env python3
"""Run a DDL script and the script libglot wrote for it in SQLite and compare what they do.

Input file: one case per line, two tab separated fields: the original script and the generated script.
Statements of a script are separated by the character 0x1f. A statement that starts with ! is run as it is
(PRAGMA and the like) on both sides.
Every statement gives a result: the rows it returns, or "error". The two lists of results must be the same,
so a table that was written with a different meaning shows up as a different row, a missing error or a
different column list. Exit code 0 when every case matches.
"""
import sqlite3
import sys


def run(script):
    db = sqlite3.connect(":memory:")
    results = []
    for stmt in script.split("\x1f"):
        stmt = stmt.strip()
        if not stmt:
            continue
        if stmt.startswith("!"):
            stmt = stmt[1:]
        try:
            rows = db.execute(stmt).fetchall()
            results.append(("ok", rows))
        except sqlite3.Error:
            results.append(("error", None))
    # what the tables look like afterwards: column names, types, nullability, defaults, primary key positions
    shape = []
    for (name,) in db.execute("SELECT name FROM sqlite_master WHERE type IN ('table','view') ORDER BY name").fetchall():
        columns = []
        for r in db.execute('PRAGMA table_xinfo("%s")' % name.replace('"', '""')).fetchall():
            # the type and the default as text, without spaces: DECIMAL(10, 2) is DECIMAL(10,2)
            columns.append((r[1], str(r[2]).replace(" ", ""), r[3], str(r[4]).replace(" ", ""), r[5], r[6]))
        shape.append((name, columns))
    return results, shape


def main(path):
    bad = 0
    total = 0
    for line in open(path, encoding="utf-8"):
        line = line.rstrip("\n")
        if not line:
            continue
        original, generated = line.split("\t")
        total += 1
        r1, s1 = run(original)
        r2, s2 = run(generated)
        if r1 != r2 or s1 != s2:
            bad += 1
            print("FAIL\n  original : %s\n  generated: %s\n  results  : %s\n             %s\n  shapes   : %s\n             %s"
                  % (original.replace("\x1f", " ; "), generated.replace("\x1f", " ; "), r1, r2, s1, s2))
    print("%d of %d scripts do the same" % (total - bad, total))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
