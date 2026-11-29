// PostgreSQL query features read and written back whole, in every database.
#include <catch2/catch_test_macros.hpp>
#include <libglot/sql/parser.h>
#include <libglot/sql/generator.h>
#include <libglot/util/arena.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace libglot::sql;

namespace {

std::string gen(const std::string& sql, SQLDialect target = SQLDialect::PostgreSQL,
                SQLDialect source = SQLDialect::PostgreSQL) {
    libglot::Arena arena;
    SQLParser parser(arena, sql, source);
    auto* ast = parser.parse_top_level();
    SQLGenerator generator(target);
    return generator.generate(ast);
}

std::optional<std::string> try_gen(const std::string& sql, SQLDialect target,
                                   SQLDialect source = SQLDialect::PostgreSQL) {
    try {
        return gen(sql, target, source);
    } catch (...) {
        return std::nullopt;
    }
}

void check_error(const std::string& sql, SQLDialect target) {
    INFO("input: " << sql << " for dialect " << static_cast<int>(target));
    CHECK_THROWS_AS(gen(sql, target), GenerateError);
}

const std::vector<SQLDialect> kDialects = {
    SQLDialect::PostgreSQL, SQLDialect::MySQL, SQLDialect::SQLite, SQLDialect::SQLServer,
    SQLDialect::Oracle, SQLDialect::BigQuery, SQLDialect::Snowflake, SQLDialect::DuckDB,
    SQLDialect::Redshift, SQLDialect::ClickHouse, SQLDialect::MariaDB, SQLDialect::DB2,
    SQLDialect::Teradata, SQLDialect::SparkSQL, SQLDialect::Trino, SQLDialect::Hive,
};

}  // namespace

// ---------------------------------------------------------------------------
// 1. IS DISTINCT FROM
// ---------------------------------------------------------------------------

TEST_CASE("IS DISTINCT FROM and IS NOT DISTINCT FROM are kept in PostgreSQL") {
    CHECK(gen("SELECT a IS DISTINCT FROM b, c IS NOT DISTINCT FROM d FROM t WHERE a IS DISTINCT FROM 1 AND x = 2") ==
          R"(SELECT "a" IS DISTINCT FROM "b", "c" IS NOT DISTINCT FROM "d" FROM "t" WHERE "a" IS DISTINCT FROM 1 AND "x" = 2)");
    CHECK(gen("SELECT a + 1 IS DISTINCT FROM b * 2 FROM t") ==
          R"(SELECT "a" + 1 IS DISTINCT FROM "b" * 2 FROM "t")");
    CHECK(gen("SELECT a FROM t JOIN u ON t.x IS NOT DISTINCT FROM u.x WHERE CASE WHEN a IS DISTINCT FROM 1 THEN 1 ELSE 0 END = 1") ==
          R"(SELECT "a" FROM "t" INNER JOIN "u" ON "t"."x" IS NOT DISTINCT FROM "u"."x" WHERE CASE WHEN "a" IS DISTINCT FROM 1 THEN 1 ELSE 0 END = 1)");
}

TEST_CASE("IS DISTINCT FROM is written as <=> in MySQL and as IS in SQLite") {
    const std::string sql = "SELECT a IS DISTINCT FROM b, c IS NOT DISTINCT FROM d FROM t WHERE e IS DISTINCT FROM 1 AND x = 2";
    CHECK(gen(sql, SQLDialect::MySQL) ==
          "SELECT NOT (`a` <=> `b`), `c` <=> `d` FROM `t` WHERE NOT (`e` <=> 1) AND `x` = 2");
    CHECK(gen(sql, SQLDialect::MariaDB) ==
          "SELECT NOT (`a` <=> `b`), `c` <=> `d` FROM `t` WHERE NOT (`e` <=> 1) AND `x` = 2");
    CHECK(gen(sql, SQLDialect::SQLite) ==
          R"(SELECT "a" IS NOT "b", "c" IS "d" FROM "t" WHERE "e" IS NOT 1 AND "x" = 2)");
    CHECK(gen(sql, SQLDialect::DuckDB) ==
          R"(SELECT "a" IS DISTINCT FROM "b", "c" IS NOT DISTINCT FROM "d" FROM "t" WHERE "e" IS DISTINCT FROM 1 AND "x" = 2)");
    CHECK(gen("SELECT a FROM t WHERE NOT (a IS DISTINCT FROM b) = TRUE", SQLDialect::MySQL) ==
          "SELECT `a` FROM `t` WHERE NOT (NOT (`a` <=> `b`)) = 1");
}

TEST_CASE("IS DISTINCT FROM is an error where it cannot be written") {
    for (auto d : {SQLDialect::SQLServer, SQLDialect::Oracle, SQLDialect::ClickHouse, SQLDialect::Teradata}) {
        check_error("SELECT a IS DISTINCT FROM b FROM t", d);
        check_error("SELECT a IS NOT DISTINCT FROM b FROM t", d);
    }
}

TEST_CASE("MySQL <=> is read as IS NOT DISTINCT FROM and the rest of the query is kept") {
    CHECK(gen("SELECT a <=> b FROM t WHERE c <=> 1 AND d = 2", SQLDialect::PostgreSQL, SQLDialect::MySQL) ==
          R"(SELECT "a" IS NOT DISTINCT FROM "b" FROM "t" WHERE "c" IS NOT DISTINCT FROM 1 AND "d" = 2)");
    CHECK(gen("SELECT a <=> b FROM t WHERE c <=> 1 AND d = 2", SQLDialect::MySQL, SQLDialect::MySQL) ==
          "SELECT `a` <=> `b` FROM `t` WHERE `c` <=> 1 AND `d` = 2");
    CHECK(gen("SELECT a <=> b FROM t", SQLDialect::SQLite, SQLDialect::MySQL) == R"(SELECT "a" IS "b" FROM "t")");
}

// ---------------------------------------------------------------------------
// 2. DISTINCT ON
// ---------------------------------------------------------------------------

TEST_CASE("DISTINCT ON is kept where it exists and an error elsewhere") {
    const std::string sql = "SELECT DISTINCT ON (a, b) a, b, c FROM t ORDER BY a, b, c";
    const std::string expected = R"(SELECT DISTINCT ON ("a", "b") "a", "b", "c" FROM "t" ORDER BY "a", "b", "c")";
    CHECK(gen(sql) == expected);
    CHECK(gen(sql, SQLDialect::DuckDB) == expected);
    CHECK(gen(sql, SQLDialect::CockroachDB) == expected);
    CHECK(gen("SELECT DISTINCT a FROM t") == R"(SELECT DISTINCT "a" FROM "t")");
    for (auto d : {SQLDialect::MySQL, SQLDialect::SQLite, SQLDialect::SQLServer, SQLDialect::Oracle,
                   SQLDialect::BigQuery, SQLDialect::Snowflake}) {
        check_error(sql, d);
    }
}

// ---------------------------------------------------------------------------
// 3. Named windows
// ---------------------------------------------------------------------------

TEST_CASE("named windows are kept where the database has a WINDOW clause") {
    CHECK(gen("SELECT SUM(a) OVER w FROM t WINDOW w AS (PARTITION BY c ORDER BY b)") ==
          R"(SELECT SUM("a") OVER "w" FROM "t" WINDOW "w" AS (PARTITION BY "c" ORDER BY "b"))");
    CHECK(gen("SELECT SUM(a) OVER w1, AVG(a) OVER w2 FROM t WINDOW w1 AS (PARTITION BY c), w2 AS (ORDER BY b)") ==
          R"(SELECT SUM("a") OVER "w1", AVG("a") OVER "w2" FROM "t" WINDOW "w1" AS (PARTITION BY "c"), "w2" AS (ORDER BY "b"))");
    CHECK(gen("SELECT SUM(a) OVER (w ORDER BY d) FROM t WINDOW w AS (PARTITION BY c)") ==
          R"(SELECT SUM("a") OVER ("w" ORDER BY "d") FROM "t" WINDOW "w" AS (PARTITION BY "c"))");
    CHECK(gen("SELECT SUM(a) OVER w2 FROM t WINDOW w AS (PARTITION BY c), w2 AS (w ORDER BY b)") ==
          R"(SELECT SUM("a") OVER "w2" FROM "t" WINDOW "w" AS (PARTITION BY "c"), "w2" AS ("w" ORDER BY "b"))");
    CHECK(gen("SELECT SUM(a) OVER w FROM t WHERE a > 1 WINDOW w AS (PARTITION BY c) ORDER BY 1 LIMIT 2") ==
          R"(SELECT SUM("a") OVER "w" FROM "t" WHERE "a" > 1 WINDOW "w" AS (PARTITION BY "c") ORDER BY 1 LIMIT 2)");
    CHECK(gen("SELECT SUM(a) OVER w FROM t WINDOW w AS (PARTITION BY c)", SQLDialect::MySQL) ==
          "SELECT SUM(`a`) OVER `w` FROM `t` WINDOW `w` AS (PARTITION BY `c`)");
    CHECK(gen("SELECT SUM(a) OVER w FROM t WINDOW w AS (PARTITION BY c)", SQLDialect::SQLite) ==
          R"(SELECT SUM("a") OVER "w" FROM "t" WINDOW "w" AS (PARTITION BY "c"))");
}

TEST_CASE("named windows are written inline where the database has no WINDOW clause") {
    CHECK(gen("SELECT SUM(a) OVER w FROM t WINDOW w AS (PARTITION BY c ORDER BY b)", SQLDialect::SQLServer) ==
          "SELECT SUM([a]) OVER (PARTITION BY [c] ORDER BY [b]) FROM [t]");
    CHECK(gen("SELECT SUM(a) OVER (w ORDER BY d) FROM t WINDOW w AS (PARTITION BY c)", SQLDialect::Oracle) ==
          R"(SELECT SUM("a") OVER (PARTITION BY "c" ORDER BY "d") FROM "t")");
    CHECK(gen("SELECT SUM(a) OVER w2, COUNT(*) OVER w FROM t WINDOW w AS (PARTITION BY c), w2 AS (w ORDER BY b)",
              SQLDialect::SQLServer) ==
          "SELECT SUM([a]) OVER (PARTITION BY [c] ORDER BY [b]), COUNT(*) OVER (PARTITION BY [c]) FROM [t]");
}

TEST_CASE("a named window that cannot be written inline is an error") {
    // w already has an ORDER BY, so OVER (w ORDER BY d) is not valid anywhere, and PARTITION BY cannot be added
    check_error("SELECT SUM(a) OVER (w ORDER BY d) FROM t WINDOW w AS (ORDER BY b)", SQLDialect::SQLServer);
    check_error("SELECT SUM(a) OVER (w PARTITION BY d) FROM t WINDOW w AS (ORDER BY b)", SQLDialect::Oracle);
    check_error("SELECT SUM(a) OVER w FROM t", SQLDialect::SQLServer);
}

// ---------------------------------------------------------------------------
// 4. VALUES as a table
// ---------------------------------------------------------------------------

TEST_CASE("VALUES as a table is kept in PostgreSQL") {
    CHECK(gen("SELECT * FROM (VALUES (1, 'a'), (2, 'b')) AS v(x, y)") ==
          R"(SELECT * FROM (VALUES (1, 'a'), (2, 'b')) AS "v" ("x", "y"))");
    CHECK(gen("VALUES (1, 2), (3, 4)") == "VALUES (1, 2), (3, 4)");
    CHECK(gen("SELECT * FROM t JOIN (VALUES (1, 'q')) AS z(k, v) ON t.a = z.k") ==
          R"(SELECT * FROM "t" INNER JOIN (VALUES (1, 'q')) AS "z" ("k", "v") ON "t"."a" = "z"."k")");
    CHECK(gen("WITH c(x, y) AS (VALUES (1, 2)) SELECT x FROM c") ==
          R"(WITH "c" ("x", "y") AS (VALUES (1, 2)) SELECT "x" FROM "c")");
}

TEST_CASE("VALUES as a table uses ROW in MySQL and MariaDB") {
    CHECK(gen("SELECT * FROM (VALUES (1, 'a'), (2, 'b')) AS v(x, y)", SQLDialect::MySQL) ==
          "SELECT * FROM (VALUES ROW(1, 'a'), ROW(2, 'b')) AS `v` (`x`, `y`)");
    CHECK(gen("SELECT * FROM (VALUES (1, 'a'), (2, 'b')) AS v(x, y)", SQLDialect::MariaDB) ==
          "SELECT * FROM (VALUES ROW(1, 'a'), ROW(2, 'b')) AS `v` (`x`, `y`)");
    CHECK(gen("VALUES (1, 2), (3, 4)", SQLDialect::MySQL) == "VALUES ROW(1, 2), ROW(3, 4)");
    CHECK(gen("WITH c(x, y) AS (VALUES (1, 2)) SELECT x FROM c", SQLDialect::MySQL) ==
          "WITH `c` (`x`, `y`) AS (VALUES ROW(1, 2)) SELECT `x` FROM `c`");
    CHECK(gen("SELECT * FROM (VALUES ROW(1, 'a'), ROW(2, 'b')) AS v(x, y)", SQLDialect::PostgreSQL, SQLDialect::MySQL) ==
          R"(SELECT * FROM (VALUES (1, 'a'), (2, 'b')) AS "v" ("x", "y"))");
}

TEST_CASE("VALUES as a table in other databases") {
    CHECK(gen("SELECT * FROM (VALUES (1, 'a'), (2, 'b')) AS v(x, y)", SQLDialect::SQLServer) ==
          "SELECT * FROM (VALUES (1, 'a'), (2, 'b')) AS [v] ([x], [y])");
    CHECK(gen("SELECT * FROM (VALUES (1, 'a'), (2, 'b')) AS v", SQLDialect::SQLite) ==
          R"(SELECT * FROM (VALUES (1, 'a'), (2, 'b')) AS "v")");
    CHECK(gen("VALUES (1, 2)", SQLDialect::SQLite) == "VALUES (1, 2)");
    check_error("SELECT * FROM (VALUES (1, 'a')) AS v(x, y)", SQLDialect::SQLite);   // no column names after an alias
    check_error("SELECT * FROM (VALUES (1, 'a')) AS v(x, y)", SQLDialect::Oracle);
    check_error("SELECT * FROM (VALUES (1, 'a')) AS v(x, y)", SQLDialect::BigQuery);
    check_error("VALUES (1, 2)", SQLDialect::SQLServer);
    check_error("WITH c(x) AS (VALUES (1)) SELECT x FROM c", SQLDialect::SQLServer);
}

// ---------------------------------------------------------------------------
// 5. ORDER BY inside an aggregate
// ---------------------------------------------------------------------------

TEST_CASE("ORDER BY inside an aggregate is kept in PostgreSQL") {
    CHECK(gen("SELECT string_agg(a, ',' ORDER BY b DESC) FROM t") ==
          R"(SELECT string_agg("a", ',' ORDER BY "b" DESC) FROM "t")");
    CHECK(gen("SELECT array_agg(a ORDER BY b) FROM t") == R"(SELECT array_agg("a" ORDER BY "b") FROM "t")");
    CHECK(gen("SELECT array_agg(DISTINCT a ORDER BY a) FILTER (WHERE x > 1) FROM t") ==
          R"(SELECT array_agg(DISTINCT "a" ORDER BY "a") FILTER (WHERE "x" > 1) FROM "t")");
    CHECK(gen("SELECT array_agg(a ORDER BY b) OVER (PARTITION BY c) FROM t") ==
          R"(SELECT array_agg("a" ORDER BY "b") OVER (PARTITION BY "c") FROM "t")");
    CHECK(gen("SELECT string_agg(a, ',' ORDER BY b), c FROM t GROUP BY c") ==
          R"(SELECT string_agg("a", ',' ORDER BY "b"), "c" FROM "t" GROUP BY "c")");
}

TEST_CASE("string_agg with ORDER BY in other databases") {
    const std::string sql = "SELECT string_agg(a, ',' ORDER BY b DESC) FROM t";
    CHECK(gen(sql, SQLDialect::MySQL) == "SELECT GROUP_CONCAT(`a` ORDER BY `b` DESC SEPARATOR ',') FROM `t`");
    CHECK(gen(sql, SQLDialect::MariaDB) == "SELECT GROUP_CONCAT(`a` ORDER BY `b` DESC SEPARATOR ',') FROM `t`");
    CHECK(gen(sql, SQLDialect::SQLServer) == "SELECT STRING_AGG([a], ',') WITHIN GROUP (ORDER BY [b] DESC) FROM [t]");
    CHECK(gen(sql, SQLDialect::Oracle) == R"(SELECT LISTAGG("a", ',') WITHIN GROUP (ORDER BY "b" DESC) FROM "t")");
    CHECK(gen(sql, SQLDialect::SQLite) == R"(SELECT group_concat("a", ',' ORDER BY "b" DESC) FROM "t")");
    CHECK(gen(sql, SQLDialect::DuckDB) == R"(SELECT string_agg("a", ',' ORDER BY "b" DESC) FROM "t")");
    CHECK(gen("SELECT GROUP_CONCAT(DISTINCT a ORDER BY b SEPARATOR ';') FROM t", SQLDialect::PostgreSQL, SQLDialect::MySQL) ==
          R"(SELECT STRING_AGG(DISTINCT "a", ';' ORDER BY "b") FROM "t")");
    CHECK(gen("SELECT GROUP_CONCAT(DISTINCT a ORDER BY b SEPARATOR ';') FROM t", SQLDialect::MySQL, SQLDialect::MySQL) ==
          "SELECT GROUP_CONCAT(DISTINCT `a` ORDER BY `b` SEPARATOR ';') FROM `t`");
}

TEST_CASE("an aggregate with ORDER BY inside and no known form is an error") {
    check_error("SELECT array_agg(a ORDER BY b) FROM t", SQLDialect::MySQL);
    check_error("SELECT array_agg(a ORDER BY b) FROM t", SQLDialect::SQLServer);
    check_error("SELECT array_agg(a ORDER BY b) FROM t", SQLDialect::SQLite);
    check_error("SELECT string_agg(a, ',' ORDER BY b) FROM t", SQLDialect::ClickHouse);
    check_error("SELECT string_agg(DISTINCT a, ',' ORDER BY a) FROM t", SQLDialect::SQLServer);
    check_error("SELECT string_agg(a, ',' ORDER BY b) OVER (PARTITION BY c) FROM t", SQLDialect::MySQL);
}

// ---------------------------------------------------------------------------
// 6. BETWEEN SYMMETRIC
// ---------------------------------------------------------------------------

TEST_CASE("BETWEEN SYMMETRIC and ASYMMETRIC are kept in PostgreSQL") {
    CHECK(gen("SELECT x BETWEEN SYMMETRIC 1 AND 5, y NOT BETWEEN SYMMETRIC l AND h, z BETWEEN ASYMMETRIC 1 AND 2 FROM t") ==
          R"(SELECT "x" BETWEEN SYMMETRIC 1 AND 5, "y" NOT BETWEEN SYMMETRIC "l" AND "h", "z" BETWEEN ASYMMETRIC 1 AND 2 FROM "t")");
    CHECK(gen("SELECT a FROM t WHERE x BETWEEN SYMMETRIC 5 AND 1 AND y = 2") ==
          R"(SELECT "a" FROM "t" WHERE "x" BETWEEN SYMMETRIC 5 AND 1 AND "y" = 2)");
}

TEST_CASE("BETWEEN SYMMETRIC is written with two BETWEEN where the database has no SYMMETRIC") {
    CHECK(gen("SELECT a FROM t WHERE x BETWEEN SYMMETRIC l AND h", SQLDialect::MySQL) ==
          "SELECT `a` FROM `t` WHERE (`x` BETWEEN `l` AND `h` OR `x` BETWEEN `h` AND `l`)");
    CHECK(gen("SELECT a FROM t WHERE x NOT BETWEEN SYMMETRIC l AND h", SQLDialect::SQLServer) ==
          "SELECT [a] FROM [t] WHERE ([x] NOT BETWEEN [l] AND [h] AND [x] NOT BETWEEN [h] AND [l])");
    CHECK(gen("SELECT a FROM t WHERE x BETWEEN SYMMETRIC 5 AND 1 AND y = 2", SQLDialect::SQLite) ==
          R"(SELECT "a" FROM "t" WHERE ("x" BETWEEN 5 AND 1 OR "x" BETWEEN 1 AND 5) AND "y" = 2)");
    CHECK(gen("SELECT a FROM t WHERE x BETWEEN ASYMMETRIC 1 AND 5", SQLDialect::MySQL) ==
          "SELECT `a` FROM `t` WHERE `x` BETWEEN 1 AND 5");
}

// ---------------------------------------------------------------------------
// 7. FETCH FIRST ... WITH TIES and PERCENT
// ---------------------------------------------------------------------------

TEST_CASE("FETCH FIRST WITH TIES and PERCENT") {
    CHECK(gen("SELECT a FROM t ORDER BY a FETCH FIRST 5 ROWS WITH TIES") ==
          R"(SELECT "a" FROM "t" ORDER BY "a" FETCH FIRST 5 ROWS WITH TIES)");
    CHECK(gen("SELECT a FROM t ORDER BY a FETCH FIRST 5 ROWS WITH TIES", SQLDialect::Oracle) ==
          R"(SELECT "a" FROM "t" ORDER BY "a" FETCH FIRST 5 ROWS WITH TIES)");
    CHECK(gen("SELECT a FROM t ORDER BY a FETCH FIRST 5 ROWS WITH TIES", SQLDialect::SQLServer) ==
          "SELECT TOP 5 WITH TIES [a] FROM [t] ORDER BY [a]");
    CHECK(gen("SELECT a FROM t ORDER BY a FETCH FIRST 10 PERCENT ROWS ONLY", SQLDialect::Oracle) ==
          R"(SELECT "a" FROM "t" ORDER BY "a" FETCH FIRST 10 PERCENT ROWS ONLY)");
    CHECK(gen("SELECT a FROM t ORDER BY a FETCH FIRST 10 PERCENT ROWS ONLY", SQLDialect::SQLServer) ==
          "SELECT TOP 10 PERCENT [a] FROM [t] ORDER BY [a]");
    check_error("SELECT a FROM t FETCH FIRST 5 ROWS WITH TIES", SQLDialect::PostgreSQL);   // PostgreSQL needs ORDER BY
    check_error("SELECT a FROM t ORDER BY a FETCH FIRST 5 ROWS WITH TIES", SQLDialect::MySQL);
    check_error("SELECT a FROM t ORDER BY a FETCH FIRST 5 ROWS WITH TIES", SQLDialect::SQLite);
    check_error("SELECT a FROM t ORDER BY a FETCH FIRST 10 PERCENT ROWS ONLY", SQLDialect::MySQL);
    check_error("SELECT a FROM t ORDER BY a FETCH FIRST 10 PERCENT ROWS ONLY", SQLDialect::PostgreSQL);
}

// ---------------------------------------------------------------------------
// 8. INTERVAL
// ---------------------------------------------------------------------------

TEST_CASE("INTERVAL is kept in the standard form") {
    CHECK(gen("SELECT INTERVAL '1 day' FROM t") == R"(SELECT INTERVAL '1 day' FROM "t")");
    CHECK(gen("SELECT INTERVAL '2' HOUR FROM t") == R"(SELECT INTERVAL '2' HOUR FROM "t")");
    CHECK(gen("SELECT INTERVAL '1 2:03:04' DAY TO SECOND FROM t") == R"(SELECT INTERVAL '1 2:03:04' DAY TO SECOND FROM "t")");
    CHECK(gen("SELECT INTERVAL '1 day' FROM t", SQLDialect::DuckDB) == R"(SELECT INTERVAL '1 day' FROM "t")");
    CHECK(gen("SELECT INTERVAL '1 day' FROM t", SQLDialect::Snowflake) == R"(SELECT INTERVAL '1 day' FROM "t")");
    CHECK(gen("SELECT INTERVAL '1 day' FROM t", SQLDialect::Redshift) == R"(SELECT INTERVAL '1 day' FROM "t")");
    CHECK(gen("SELECT INTERVAL '1 day' FROM t", SQLDialect::Trino) == R"(SELECT INTERVAL '1 day' FROM "t")");
    CHECK(gen("SELECT INTERVAL '1 day' FROM t", SQLDialect::ANSI) == R"(SELECT INTERVAL '1 day' FROM "t")");
}

TEST_CASE("INTERVAL keeps what follows it") {
    CHECK(gen("SELECT d - INTERVAL '2 hours' FROM t") == R"(SELECT "d" - INTERVAL '2 hours' FROM "t")");
    CHECK(gen("SELECT a FROM t WHERE d > NOW() - INTERVAL '1 day' AND x = 1") ==
          R"(SELECT "a" FROM "t" WHERE "d" > NOW() - INTERVAL '1 day' AND "x" = 1)");
    CHECK(gen("SELECT a FROM t WHERE d > NOW() - INTERVAL '1 day' AND x = 1", SQLDialect::MySQL) ==
          "SELECT `a` FROM `t` WHERE `d` > NOW() - INTERVAL 1 DAY AND `x` = 1");
}

TEST_CASE("INTERVAL in MySQL, BigQuery and Oracle") {
    CHECK(gen("SELECT INTERVAL '1 day' FROM t", SQLDialect::MySQL) == "SELECT INTERVAL 1 DAY FROM `t`");
    CHECK(gen("SELECT INTERVAL '1 day' FROM t", SQLDialect::MariaDB) == "SELECT INTERVAL 1 DAY FROM `t`");
    CHECK(gen("SELECT INTERVAL '3 days' FROM t", SQLDialect::BigQuery) == "SELECT INTERVAL 3 DAY FROM `t`");
    CHECK(gen("SELECT INTERVAL '1 day' FROM t", SQLDialect::Oracle) == R"(SELECT INTERVAL '1' DAY FROM "t")");
    CHECK(gen("SELECT INTERVAL '2' HOUR FROM t", SQLDialect::MySQL) == "SELECT INTERVAL 2 HOUR FROM `t`");
    CHECK(gen("SELECT INTERVAL 7 DAY FROM t", SQLDialect::PostgreSQL, SQLDialect::MySQL) == R"(SELECT INTERVAL '7 DAY' FROM "t")");
    CHECK(gen("SELECT INTERVAL 7 DAY FROM t", SQLDialect::Oracle, SQLDialect::MySQL) == R"(SELECT INTERVAL '7' DAY FROM "t")");
    CHECK(gen("SELECT INTERVAL n DAY FROM t", SQLDialect::MySQL) == "SELECT INTERVAL `n` DAY FROM `t`");
}

TEST_CASE("INTERVAL that a database cannot say is an error") {
    check_error("SELECT INTERVAL '1 day' FROM t", SQLDialect::SQLServer);
    check_error("SELECT INTERVAL '1 day' FROM t", SQLDialect::SQLite);
    check_error("SELECT INTERVAL '1 day 2 hours' FROM t", SQLDialect::MySQL);
    check_error("SELECT INTERVAL '1 2:03:04' DAY TO SECOND FROM t", SQLDialect::MySQL);
    check_error("SELECT INTERVAL n DAY FROM t", SQLDialect::Oracle);
}

// ---------------------------------------------------------------------------
// 9. Arrays
// ---------------------------------------------------------------------------

TEST_CASE("ARRAY subquery, slices and subscripts") {
    CHECK(gen("SELECT ARRAY(SELECT a FROM t) FROM u") == R"(SELECT ARRAY(SELECT "a" FROM "t") FROM "u")");
    CHECK(gen("SELECT ARRAY(SELECT a FROM t) FROM u", SQLDialect::BigQuery) == "SELECT ARRAY(SELECT `a` FROM `t`) FROM `u`");
    CHECK(gen("SELECT a[1:2], a[:2], a[1:] FROM t") == R"(SELECT "a"[1:2], "a"[:2], "a"[1:] FROM "t")");
    CHECK(gen("SELECT (ARRAY[1, 2])[1] FROM t") == R"(SELECT (ARRAY[1, 2])[1] FROM "t")");
    CHECK(gen("SELECT a[1] = 2 FROM t") == R"(SELECT "a"[1] = 2 FROM "t")");
    CHECK(gen("SELECT a FROM t WHERE b[1] = 2 AND c = 3") == R"(SELECT "a" FROM "t" WHERE "b"[1] = 2 AND "c" = 3)");
    CHECK(gen("SELECT a[1][2] + 1 FROM t") == R"(SELECT "a"[1][2] + 1 FROM "t")");
    CHECK(gen("SELECT a[1:2] FROM t", SQLDialect::DuckDB) == R"(SELECT "a"[1:2] FROM "t")");
    check_error("SELECT ARRAY(SELECT a FROM t) FROM u", SQLDialect::MySQL);
    check_error("SELECT ARRAY(SELECT a FROM t) FROM u", SQLDialect::SQLServer);
    check_error("SELECT a[1:2] FROM t", SQLDialect::BigQuery);
    check_error("SELECT a[1:2] FROM t", SQLDialect::MySQL);
}

// ---------------------------------------------------------------------------
// 10. Identifiers
// ---------------------------------------------------------------------------

TEST_CASE("quoted names come out quoted for the target database") {
    CHECK(gen("SELECT `a` FROM `t`", SQLDialect::PostgreSQL, SQLDialect::MySQL) == R"(SELECT "a" FROM "t")");
    CHECK(gen("SELECT `a` FROM `t`", SQLDialect::SQLServer, SQLDialect::MySQL) == "SELECT [a] FROM [t]");
    CHECK(gen("SELECT [a], t.[b] FROM [t]", SQLDialect::PostgreSQL, SQLDialect::SQLServer) == R"(SELECT "a", "t"."b" FROM "t")");
    CHECK(gen("SELECT [a] FROM [t]", SQLDialect::MySQL, SQLDialect::SQLServer) == "SELECT `a` FROM `t`");
    CHECK(gen("SELECT `a` FROM `t`", SQLDialect::MySQL, SQLDialect::MySQL) == "SELECT `a` FROM `t`");
}

TEST_CASE("a double quoted name comes out as it went in") {
    CHECK(gen(R"(SELECT "My Col" FROM "T")") == R"(SELECT "My Col" FROM "T")");
    CHECK(gen(R"(SELECT "a""b" FROM "T""x")") == R"(SELECT "a""b" FROM "T""x")");
    CHECK(gen(R"(SELECT "My Col" FROM "T")", SQLDialect::MySQL) == "SELECT `My Col` FROM `T`");
    CHECK(gen(R"(SELECT "a""b" FROM t)", SQLDialect::MySQL) == "SELECT `a\"b` FROM `t`");
    CHECK(gen("SELECT `a``b` FROM t", SQLDialect::MySQL, SQLDialect::MySQL) == "SELECT `a``b` FROM `t`");
    CHECK(gen(R"(SELECT "a" AS "x y" FROM t)") == R"(SELECT "a" AS "x y" FROM "t")");
}

TEST_CASE("dotted names are written one name at a time") {
    CHECK(gen("SELECT a.b.c FROM t") == R"(SELECT "a"."b"."c" FROM "t")");
    CHECK(gen("SELECT * FROM db.schema.tbl") == R"(SELECT * FROM "db"."schema"."tbl")");
    CHECK(gen("SELECT * FROM db.schema.tbl AS x JOIN a.b.c ON x.id = a.b.c.id") ==
          R"(SELECT * FROM "db"."schema"."tbl" AS "x" INNER JOIN "a"."b"."c" ON "x"."id" = "a"."b"."c"."id")");
    CHECK(gen("INSERT INTO db.s.t (a) VALUES (1)") == R"(INSERT INTO "db"."s"."t" ("a") VALUES (1))");
    CHECK(gen("UPDATE db.s.t SET a = 1 WHERE db.s.t.b = 2") == R"(UPDATE "db"."s"."t" SET "a" = 1 WHERE "db"."s"."t"."b" = 2)");
    CHECK(gen("DELETE FROM db.s.t WHERE a = 1") == R"(DELETE FROM "db"."s"."t" WHERE "a" = 1)");
    CHECK(gen("SELECT s.t.* FROM s.t") == R"(SELECT "s"."t".* FROM "s"."t")");
    CHECK(gen("SELECT * FROM db.schema.tbl", SQLDialect::SQLServer) == "SELECT * FROM [db].[schema].[tbl]");
    CHECK(gen("SELECT a.b.c FROM t", SQLDialect::MySQL) == "SELECT `a`.`b`.`c` FROM `t`");
    CHECK(gen(R"(SELECT "a.b"."c" FROM t)") == R"(SELECT "a.b"."c" FROM "t")");
}

// ---------------------------------------------------------------------------
// 11. Keywords as column names
// ---------------------------------------------------------------------------

TEST_CASE("keyword words are column names in INSERT and CTE column lists") {
    CHECK(gen("INSERT INTO t (a, key, value) VALUES (1, 2, 3)") == R"(INSERT INTO "t" ("a", "key", "value") VALUES (1, 2, 3))");
    CHECK(gen("WITH c(a, key) AS (SELECT 1, 2) SELECT a FROM c") ==
          R"(WITH "c" ("a", "key") AS (SELECT 1, 2) SELECT "a" FROM "c")");
    CHECK(gen("INSERT INTO t (a, key, value) VALUES (1, 2, 3)", SQLDialect::MySQL) == "INSERT INTO `t` (`a`, `key`, `value`) VALUES (1, 2, 3)");
    CHECK(gen("WITH c(a, key) AS (SELECT 1, 2) SELECT a FROM c", SQLDialect::SQLServer) ==
          "WITH [c] ([a], [key]) AS (SELECT 1, 2) SELECT [a] FROM [c]");
}

// ---------------------------------------------------------------------------
// 12. DISTINCT in a window function
// ---------------------------------------------------------------------------

TEST_CASE("DISTINCT stays in an aggregate used as a window function") {
    CHECK(gen("SELECT count(DISTINCT a) OVER (PARTITION BY c) FROM t") ==
          R"(SELECT count(DISTINCT "a") OVER (PARTITION BY "c") FROM "t")");
    CHECK(gen("SELECT count(DISTINCT a) OVER (PARTITION BY c) FROM t", SQLDialect::MySQL) ==
          "SELECT count(DISTINCT `a`) OVER (PARTITION BY `c`) FROM `t`");
}

// ---------------------------------------------------------------------------
// 13. UPSERT
// ---------------------------------------------------------------------------

TEST_CASE("UPSERT INTO is kept where it exists and an error elsewhere") {
    CHECK(gen("UPSERT INTO t (a, b) VALUES (1, 2)", SQLDialect::CockroachDB, SQLDialect::CockroachDB) ==
          R"(UPSERT INTO "t" ("a", "b") VALUES (1, 2))");
    for (auto d : {SQLDialect::PostgreSQL, SQLDialect::MySQL, SQLDialect::SQLite, SQLDialect::SQLServer, SQLDialect::Oracle}) {
        check_error("UPSERT INTO t (a, b) VALUES (1, 2)", d);
    }
    CHECK(gen("INSERT INTO t (a, b) VALUES (1, 2)", SQLDialect::PostgreSQL) == R"(INSERT INTO "t" ("a", "b") VALUES (1, 2))");
}

// ---------------------------------------------------------------------------
// 14. Several statements
// ---------------------------------------------------------------------------

TEST_CASE("trailing semicolons are consumed and several statements can be read in turn") {
    libglot::Arena arena;
    SQLParser parser(arena, "SELECT a FROM t; ;; INSERT INTO u (a) VALUES (1);\nSELECT 3");
    std::vector<std::string> out;
    while (!parser.at_end()) {
        auto* node = parser.parse_top_level();
        SQLGenerator generator(SQLDialect::PostgreSQL);
        out.push_back(generator.generate(node));
    }
    REQUIRE(out.size() == 3);
    CHECK(out[0] == R"(SELECT "a" FROM "t")");
    CHECK(out[1] == R"(INSERT INTO "u" ("a") VALUES (1))");
    CHECK(out[2] == "SELECT 3");

    libglot::Arena arena2;
    SQLParser single(arena2, "SELECT 1;");
    CHECK_FALSE(single.at_end());
    (void)single.parse_top_level();
    CHECK(single.at_end());
}

// ---------------------------------------------------------------------------
// Every database: output differs from the shorter query, or an error is raised
// ---------------------------------------------------------------------------

TEST_CASE("no database gets a query with a part left out") {
    const std::vector<std::pair<std::string, std::string>> pairs = {
        {"SELECT a IS DISTINCT FROM b FROM t", "SELECT a IS NOT DISTINCT FROM b FROM t"},
        {"SELECT DISTINCT ON (a) a, b FROM t", "SELECT DISTINCT a, b FROM t"},
        {"SELECT SUM(a) OVER w FROM t WINDOW w AS (PARTITION BY c)", "SELECT SUM(a) OVER w FROM t WINDOW w AS (PARTITION BY d)"},
        {"SELECT SUM(a) OVER w FROM t WINDOW w AS (PARTITION BY c)", "SELECT SUM(a) OVER w FROM t WINDOW w AS (ORDER BY c)"},
        {"SELECT * FROM (VALUES (1, 2)) AS v", "SELECT * FROM (VALUES (1, 3)) AS v"},
        {"SELECT string_agg(a, ',' ORDER BY b) FROM t", "SELECT string_agg(a, ',' ORDER BY c) FROM t"},
        {"SELECT string_agg(a, ',' ORDER BY b) FROM t", "SELECT string_agg(a, ',') FROM t"},
        {"SELECT x BETWEEN SYMMETRIC 1 AND 2 FROM t", "SELECT x BETWEEN 1 AND 2 FROM t"},
        {"SELECT INTERVAL '1 day' FROM t", "SELECT INTERVAL '2 day' FROM t"},
        {"SELECT a[1:2] FROM t", "SELECT a[1:3] FROM t"},
        {"SELECT count(DISTINCT a) OVER (PARTITION BY c) FROM t", "SELECT count(a) OVER (PARTITION BY c) FROM t"},
        {"SELECT a FROM t WHERE x IS DISTINCT FROM 1 AND y = 2", "SELECT a FROM t WHERE x IS DISTINCT FROM 1"},
    };
    for (const auto& [first, second] : pairs) {
        for (auto dialect : kDialects) {
            INFO("dialect " << static_cast<int>(dialect) << ": " << first << " | " << second);
            const auto one = try_gen(first, dialect);
            const auto two = try_gen(second, dialect);
            INFO("outputs: " << one.value_or("ERROR") << " | " << two.value_or("ERROR"));
            CHECK((!one || !two || *one != *two));
        }
    }
}

// ---------------------------------------------------------------------------
// SQLite: the query that comes out returns the same rows as a reference query written for SQLite
// ---------------------------------------------------------------------------

TEST_CASE("the SQLite query that comes out returns the same rows") {
    struct RowCase {
        char mode;
        std::string reference;  // written by hand for SQLite
        std::string input;      // PostgreSQL, run through libglot for SQLite
    };
    const std::vector<RowCase> cases = {
        {'q', "SELECT a, b, CASE WHEN a = b OR (a IS NULL AND b IS NULL) THEN 0 ELSE 1 END FROM t",
              "SELECT a, b, CASE WHEN a IS NOT DISTINCT FROM b THEN 0 ELSE 1 END FROM t"},
        {'q', "SELECT a, b FROM t WHERE CASE WHEN a = b OR (a IS NULL AND b IS NULL) THEN 0 ELSE 1 END = 1",
              "SELECT a, b FROM t WHERE a IS DISTINCT FROM b"},
        {'q', "SELECT t.a, u.b FROM t JOIN u ON t.a = u.a OR (t.a IS NULL AND u.a IS NULL)",
              "SELECT t.a, u.b FROM t JOIN u ON t.a IS NOT DISTINCT FROM u.a"},
        {'o', "SELECT a, SUM(b) OVER (PARTITION BY c ORDER BY a, b, d, x, y, z, s) FROM t ORDER BY a, b, c, d, x, y, z, s",
              "SELECT a, SUM(b) OVER w FROM t WINDOW w AS (PARTITION BY c ORDER BY a, b, d, x, y, z, s) ORDER BY a, b, c, d, x, y, z, s"},
        {'o', "SELECT a, COUNT(*) OVER (PARTITION BY c ORDER BY a, b, d, x, y, z, s), SUM(b) OVER (PARTITION BY c) FROM t ORDER BY a, b, c, d, x, y, z, s",
              "SELECT a, COUNT(*) OVER (w ORDER BY a, b, d, x, y, z, s), SUM(b) OVER w FROM t WINDOW w AS (PARTITION BY c) ORDER BY a, b, c, d, x, y, z, s"},
        {'q', "SELECT * FROM (VALUES (1, 'a'), (2, 'b'))", "SELECT * FROM (VALUES (1, 'a'), (2, 'b')) AS v"},
        {'q', "SELECT t.a, z.column1 FROM t JOIN (VALUES (1, 'q'), (2, 'r')) AS z ON t.a = z.column1",
              "SELECT t.a, z.column1 FROM t JOIN (VALUES (1, 'q'), (2, 'r')) AS z ON t.a = z.column1"},
        {'q', "VALUES (1, 2), (3, 4)", "VALUES (1, 2), (3, 4)"},
        {'q', "SELECT c, group_concat(a, ',' ORDER BY a DESC) FROM t WHERE a IS NOT NULL GROUP BY c",
              "SELECT c, string_agg(a::text, ',' ORDER BY a DESC) FROM t WHERE a IS NOT NULL GROUP BY c"},
        {'q', "SELECT x BETWEEN 1 AND 3 OR x BETWEEN 3 AND 1, x FROM t",
              "SELECT x BETWEEN SYMMETRIC 3 AND 1, x FROM t"},
        {'q', "SELECT a FROM t WHERE NOT (a BETWEEN 1 AND 3 OR a BETWEEN 3 AND 1)",
              "SELECT a FROM t WHERE a NOT BETWEEN SYMMETRIC 3 AND 1"},
        {'q', "SELECT a, b FROM t WHERE a BETWEEN 1 AND 3 AND b = 2", "SELECT a, b FROM t WHERE a BETWEEN ASYMMETRIC 1 AND 3 AND b = 2"},
        {'q', "SELECT \"a\" FROM \"t\" WHERE \"b\" = 1", "SELECT `a` FROM `t` WHERE `b` = 1"},
    };
    const char* path = "/tmp/query_completeness_own_cases.tsv";
    {
        std::ofstream out(path);
        for (const auto& c : cases) {
            std::string generated;
            try {
                generated = gen(c.input, SQLDialect::SQLite, c.input.find('`') != std::string::npos ? SQLDialect::MySQL : SQLDialect::PostgreSQL);
            } catch (const std::exception& e) {
                generated = std::string("ERROR ") + e.what();
            }
            // The check script runs the first SQL as it is and the second one: the reference and the output
            out << c.mode << '\t' << c.reference << '\t' << generated << '\n';
        }
    }
    const char* script = std::getenv("QUERY_COMPLETENESS_CHECK");
    std::string command = std::string("python3 ") + (script ? script : QUERY_COMPLETENESS_CHECK_DEFAULT) + " " + path + " 2>&1";
    FILE* pipe = popen(command.c_str(), "r");
    REQUIRE(pipe != nullptr);
    std::string output;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) output += buffer;
    const int status = pclose(pipe);
    INFO(output);
    CHECK(status == 0);
}
