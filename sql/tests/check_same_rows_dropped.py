#!/usr/bin/env python3
"""Run each original query and the query libglot wrote for it in SQLite and compare the results.

Input file: one case per line, three tab separated fields: mode, original SQL, generated SQL.
  q  select, rows compared as a sorted list
  o  select with ORDER BY, rows compared in order
  u  insert, update or delete, the rows it returns and every table are compared afterwards
Exit code 0 when every case matches.
"""
import random
import sqlite3
import sys


def make_db():
    db = sqlite3.connect(":memory:")
    db.execute("CREATE TABLE t (a INT, b INT, c INT, d INT, x INT, y INT, z INT, s TEXT)")
    db.execute("CREATE TABLE u (a INT, b INT)")
    db.execute("CREATE TABLE k (a INT PRIMARY KEY, b INT)")
    rng = random.Random(20240611)
    words = ["a%b", "a!b", "abc", "A%B", "x_y", "xay", None]
    for _ in range(120):
        row = [rng.choice([0, 1, 2, 3, 4, None]) for _ in range(7)] + [rng.choice(words)]
        db.execute("INSERT INTO t VALUES (?,?,?,?,?,?,?,?)", row)
    for _ in range(20):
        db.execute("INSERT INTO u VALUES (?,?)", [rng.randint(0, 4) for _ in range(2)])
    for i in range(5):
        db.execute("INSERT INTO k VALUES (?,?)", [i, i * 10])
    # a small tree and some JSON documents, for CONNECT BY and JSON path statements
    db.execute("CREATE TABLE h (id INT, parent INT, name TEXT)")
    for row in [(1, None, "n1"), (2, 1, "n2"), (3, 1, "n3"), (4, 2, "n4"), (5, 2, "n5"), (6, 3, "n6"),
                (7, None, "n7"), (8, 7, "n8"), (9, 8, "n9"), (10, 9, "n10")]:
        db.execute("INSERT INTO h VALUES (?,?,?)", row)
    db.execute("CREATE TABLE j (id INT, doc TEXT)")
    for i, doc in enumerate(['{"a":"x","b":{"c":[1,2,{"d":"deep"}]},"n":5,"arr":[10,20,30]}',
                             '{"a":"y","b":{"c":[7]},"n":6,"arr":[]}',
                             '{"a":null,"b":{},"n":null}',
                             '{"x y":{"z":1},"arr":[[1,2],[3,4]]}']):
        db.execute("INSERT INTO j VALUES (?,?)", (i + 1, doc))
    return db


def tables(db):
    return [db.execute("SELECT * FROM %s ORDER BY rowid" % n).fetchall() for n in ("t", "u", "k")]


def main(path):
    bad = 0
    total = 0
    for line in open(path, encoding="utf-8"):
        line = line.rstrip("\n")
        if not line:
            continue
        mode, original, generated = line.split("\t")
        total += 1
        try:
            if mode == "u":
                d1, d2 = make_db(), make_db()
                r1 = [d1.execute(original).fetchall()] + tables(d1)
                r2 = [d2.execute(generated).fetchall()] + tables(d2)
            else:
                db = make_db()
                r1 = db.execute(original).fetchall()
                r2 = db.execute(generated).fetchall()
                if mode == "q":
                    r1 = sorted(r1, key=repr)
                    r2 = sorted(r2, key=repr)
        except sqlite3.Error as e:
            print("FAIL (SQLite error: %s)\n  original : %s\n  generated: %s" % (e, original, generated))
            bad += 1
            continue
        if r1 != r2:
            print("FAIL (different rows)\n  original : %s\n  generated: %s" % (original, generated))
            bad += 1
    print("%d of %d queries mean the same" % (total - bad, total))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
