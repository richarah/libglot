// Statement level features are written back whole in every database, and text that was not read is never dropped:
// the guard (unparsed text raises GenerateError), QUALIFY, GROUP BY extensions, MERGE, SELECT ... INTO,
// CROSS APPLY and OUTER APPLY, and the SQL Server OUTPUT clause.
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

void check_error(const std::string& sql, SQLDialect target, SQLDialect source = SQLDialect::PostgreSQL) {
    INFO("input: " << sql << " for dialect " << static_cast<int>(target));
    CHECK_THROWS_AS(gen(sql, target, source), GenerateError);
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

const std::vector<SQLDialect> kDialects = {
    SQLDialect::PostgreSQL, SQLDialect::MySQL, SQLDialect::SQLite, SQLDialect::SQLServer,
    SQLDialect::Oracle, SQLDialect::BigQuery, SQLDialect::Snowflake, SQLDialect::DuckDB,
    SQLDialect::Redshift, SQLDialect::ClickHouse, SQLDialect::MariaDB, SQLDialect::DB2,
    SQLDialect::Teradata, SQLDialect::SparkSQL, SQLDialect::Trino, SQLDialect::Hive,
};

constexpr auto kMsSql = SQLDialect::SQLServer;
constexpr auto kPg = SQLDialect::PostgreSQL;

}  // namespace

// ---------------------------------------------------------------------------
// 1. The guard: text that was not read is never dropped
// ---------------------------------------------------------------------------

TEST_CASE("a second statement or an unknown clause is never cut off silently") {
    const std::vector<std::string> inputs = {
        "SELECT * FROM users SELECT * FROM orders",
        "SELECT * FROM t EMIT CHANGES",
        "SELECT * FROM t DISTRIBUTE BY col",
        "SELECT * FROM t1 CACHE TABLE t1",
        "SELECT * FORM users",
        "GRANT SELECT ON users TO alice'; DROP TABLE users; --",
        "SELECT 1; END",
        "OPTIMIZE t ZORDER BY (c)",
        "CACHE TABLE t",
        "ALTER TABLE t SET SCHEMA s",
        "ALTER TABLE t ADD COLUMN c INT NOT NULL DEFAULT 0 DEFERRABLE",
        "CREATE PROJECTION p AS SELECT * FROM t SEGMENTED BY HASH(id)",
        "DELETE FROM t WHERE a = 1 ORDER BY b",
    };
    for (const auto& sql : inputs) {
        for (auto d : {kPg, SQLDialect::MySQL, SQLDialect::SQLite, kMsSql, SQLDialect::Oracle, SQLDialect::Snowflake}) {
            check_error(sql, d);
        }
    }
}

TEST_CASE("the error names the text that was not read, and parsing alone does not fail") {
    try {
        (void)gen("SELECT * FROM users SELECT * FROM orders");
        FAIL("no error");
    } catch (const GenerateError& e) {
        CHECK(contains(e.what(), "SELECT * FROM orders"));
    }
    try {
        (void)gen("SELECT * FROM t EMIT CHANGES");
        FAIL("no error");
    } catch (const GenerateError& e) {
        CHECK(contains(e.what(), "CHANGES"));
    }
    libglot::Arena arena;
    SQLParser parser(arena, "SELECT * FROM t1 EMIT CHANGES");
    SQLNode* node = nullptr;
    REQUIRE_NOTHROW(node = parser.parse_top_level());
    REQUIRE(node != nullptr);
    CHECK_FALSE(node->unparsed_tail.empty());
}

TEST_CASE("a statement that is read completely is written, with or without a semicolon") {
    CHECK(gen("SELECT a FROM t") == R"(SELECT "a" FROM "t")");
    CHECK(gen("SELECT a FROM t;") == R"(SELECT "a" FROM "t")");
    CHECK(gen("SELECT a FROM t ;;  ") == R"(SELECT "a" FROM "t")");
    CHECK(gen("INSERT INTO t (a) VALUES (1);") == R"(INSERT INTO "t" ("a") VALUES (1))");
    CHECK(gen("OPEN mycursor(100, 'active')") == "OPEN mycursor(100, 'active')");
}

TEST_CASE("statements after the first are not dropped: parse_script and generate_script") {
    libglot::Arena arena;
    SQLParser parser(arena, "SELECT a FROM t; INSERT INTO u (a) VALUES (1);; DELETE FROM u WHERE a = 2; SELECT 3");
    auto statements = parser.parse_script();
    REQUIRE(statements.size() == 4);
    SQLGenerator generator(kPg);
    CHECK(generator.generate_script(statements) ==
          R"(SELECT "a" FROM "t"; INSERT INTO "u" ("a") VALUES (1); DELETE FROM "u" WHERE "a" = 2; SELECT 3)");
    SQLGenerator mysql(SQLDialect::MySQL);
    CHECK(mysql.generate_script(statements) ==
          "SELECT `a` FROM `t`; INSERT INTO `u` (`a`) VALUES (1); DELETE FROM `u` WHERE `a` = 2; SELECT 3");

    libglot::Arena arena2;
    SQLParser empty(arena2, " ; ");
    CHECK(empty.parse_script().empty());
}

TEST_CASE("parse_top_level followed by more statements raises when the first is generated alone") {
    for (auto d : kDialects) check_error("SELECT 1; SELECT 2", d);
    check_error("INSERT INTO t (a) VALUES (1); DELETE FROM t", kPg);
    // One statement per call is still possible when the caller asks at_end() like a loop does
    libglot::Arena arena;
    SQLParser parser(arena, "SELECT a FROM t; INSERT INTO u (a) VALUES (1); SELECT 3");
    std::vector<std::string> out;
    while (!parser.at_end()) {
        auto* node = parser.parse_top_level();
        SQLGenerator generator(kPg);
        out.push_back(generator.generate(node));
    }
    REQUIRE(out.size() == 3);
    CHECK(out[2] == "SELECT 3");
}

TEST_CASE("CREATE TABLE writes its columns, and what is not read raises") {
    CHECK(gen("CREATE TABLE users (id INT, name VARCHAR(100))") == R"(CREATE TABLE "users" ("id" INT, "name" VARCHAR(100)))");
    CHECK(gen("CREATE TEMPORARY TABLE s (a INT)") == R"(CREATE TEMPORARY TABLE "s" ("a" INT))");
    for (auto d : kDialects) {
        check_error("CREATE TABLE users (id INT, name VARCHAR(100)) PARTITIONS 4", d);
        check_error("CREATE TABLE users (id INT SOMETHING_UNKNOWN, name VARCHAR(100))", d);
    }
    CHECK(gen("CREATE TABLE t2 AS SELECT a FROM t") == R"(CREATE TABLE "t2" AS SELECT "a" FROM "t")");
    CHECK(gen("CREATE TEMP TABLE t2 AS SELECT a FROM t") == R"(CREATE TEMPORARY TABLE "t2" AS SELECT "a" FROM "t")");
    CHECK(gen("CREATE OR REPLACE TABLE t2 AS SELECT a FROM t", SQLDialect::Snowflake) ==
          R"(CREATE OR REPLACE TABLE "t2" AS SELECT "a" FROM "t")");
    check_error("CREATE OR REPLACE TABLE t2 AS SELECT a FROM t", SQLDialect::MySQL);
    check_error("CREATE OR REPLACE TABLE t2 AS SELECT a FROM t", kMsSql);
    check_error("CREATE GLOBAL TEMPORARY TABLE t2 AS SELECT a FROM t", SQLDialect::MySQL);
}

TEST_CASE("CURRENT_TIMESTAMP is the current time and not a piece of text") {
    CHECK(gen("SELECT CURRENT_TIMESTAMP, CURRENT_DATE") == "SELECT CURRENT_TIMESTAMP, CURRENT_DATE");
    CHECK(gen("SELECT CURRENT_TIMESTAMP", SQLDialect::MySQL) == "SELECT CURRENT_TIMESTAMP");
    CHECK(gen("SELECT 'CURRENT_DATE'") == "SELECT 'CURRENT_DATE'");
    check_error("SELECT CURRENT_DATE", kMsSql);
}

// ---------------------------------------------------------------------------
// 2. QUALIFY
// ---------------------------------------------------------------------------

TEST_CASE("QUALIFY is written as QUALIFY where the database has it") {
    const std::string sql = "SELECT a, b FROM t WHERE c > 1 QUALIFY row_number() OVER (PARTITION BY a ORDER BY b) = 1 ORDER BY a";
    CHECK(gen(sql, SQLDialect::Snowflake) ==
          R"(SELECT "a", "b" FROM "t" WHERE "c" > 1 QUALIFY row_number() OVER (PARTITION BY "a" ORDER BY "b") = 1 ORDER BY "a")");
    CHECK(gen(sql, SQLDialect::BigQuery) ==
          "SELECT `a`, `b` FROM `t` WHERE `c` > 1 QUALIFY row_number() OVER (PARTITION BY `a` ORDER BY `b`) = 1 ORDER BY `a`");
    CHECK(gen(sql, SQLDialect::DuckDB) ==
          R"(SELECT "a", "b" FROM "t" WHERE "c" > 1 QUALIFY row_number() OVER (PARTITION BY "a" ORDER BY "b") = 1 ORDER BY "a")");
    for (auto d : {SQLDialect::Teradata, SQLDialect::Databricks, SQLDialect::Redshift}) {
        INFO("dialect " << static_cast<int>(d));
        CHECK(contains(gen(sql, d), " QUALIFY row_number() OVER ("));
    }
    CHECK(gen("SELECT * FROM t QUALIFY row_number() OVER (PARTITION BY a ORDER BY b) = 1", SQLDialect::Snowflake) ==
          R"(SELECT * FROM "t" QUALIFY row_number() OVER (PARTITION BY "a" ORDER BY "b") = 1)");
}

TEST_CASE("QUALIFY is a subquery in a database that has none, when the select list is plain") {
    CHECK(gen("SELECT a, b FROM t WHERE c > 1 QUALIFY row_number() OVER (PARTITION BY a ORDER BY b) = 1 ORDER BY a LIMIT 3") ==
          R"(SELECT "a", "b" FROM (SELECT "a", "b", row_number() OVER (PARTITION BY "a" ORDER BY "b") AS "_qualify" FROM "t" WHERE "c" > 1) AS "_q" WHERE "_qualify" = 1 ORDER BY "a" LIMIT 3)");
    CHECK(gen("SELECT a, b FROM t QUALIFY row_number() OVER (PARTITION BY a ORDER BY b) = 1", SQLDialect::MySQL) ==
          "SELECT `a`, `b` FROM (SELECT `a`, `b`, row_number() OVER (PARTITION BY `a` ORDER BY `b`) AS `_qualify` FROM `t`) AS `_q` WHERE `_qualify` = 1");
    CHECK(gen("SELECT a, b FROM t QUALIFY row_number() OVER (PARTITION BY a ORDER BY b) = 1 ORDER BY a LIMIT 5", kMsSql) ==
          "SELECT TOP 5 [a], [b] FROM (SELECT [a], [b], row_number() OVER (PARTITION BY [a] ORDER BY [b]) AS [_qualify] FROM [t]) AS [_q] WHERE [_qualify] = 1 ORDER BY [a]");
    CHECK(gen("SELECT a, b FROM t QUALIFY row_number() OVER (PARTITION BY a ORDER BY b) = 1", SQLDialect::Oracle) ==
          R"(SELECT "a", "b" FROM (SELECT "a", "b", row_number() OVER (PARTITION BY "a" ORDER BY "b") AS "_qualify" FROM "t") "_q" WHERE "_qualify" = 1)");
    // Two window functions, a column of another table, and a window function that is selected under a name
    CHECK(gen("SELECT t.a, b FROM t QUALIFY rank() OVER (ORDER BY b) < 3 AND row_number() OVER (ORDER BY b) > 1") ==
          R"(SELECT "a", "b" FROM (SELECT "t"."a", "b", rank() OVER (ORDER BY "b") AS "_qualify", row_number() OVER (ORDER BY "b") AS "_qualify2" FROM "t") AS "_q" WHERE "_qualify" < 3 AND "_qualify2" > 1)");
    CHECK(gen("SELECT name, row_number() OVER (ORDER BY score DESC) AS rnk FROM s QUALIFY rnk <= 10") ==
          R"(SELECT "name", "rnk" FROM (SELECT "name", row_number() OVER (ORDER BY "score" DESC) AS "rnk" FROM "s") AS "_q" WHERE "rnk" <= 10)");
}

TEST_CASE("QUALIFY raises an error where it cannot be written safely") {
    const std::string window = "row_number() OVER (PARTITION BY a ORDER BY b) = 1";
    // Spark SQL and ClickHouse have none, and a rewrite is not offered
    check_error("SELECT a, b FROM t QUALIFY " + window, SQLDialect::SparkSQL);
    check_error("SELECT a, b FROM t QUALIFY " + window, SQLDialect::ClickHouse);
    for (auto d : {kPg, SQLDialect::MySQL, SQLDialect::SQLite, kMsSql, SQLDialect::Oracle, SQLDialect::DB2, SQLDialect::Trino}) {
        // SELECT * would show the extra column, DISTINCT and GROUP BY change what the window sees
        check_error("SELECT * FROM t QUALIFY " + window, d);
        check_error("SELECT DISTINCT a, b FROM t QUALIFY " + window, d);
        check_error("SELECT a FROM t GROUP BY a QUALIFY " + window, d);
        check_error("SELECT a + 1 FROM t QUALIFY " + window, d);
        check_error("SELECT a, b FROM t QUALIFY " + window + " ORDER BY c", d);
        check_error("SELECT a FROM t QUALIFY c = 1", d);
    }
}

// ---------------------------------------------------------------------------
// 3. GROUP BY ROLLUP, CUBE, GROUPING SETS, GROUPING(), WITH ROLLUP
// ---------------------------------------------------------------------------

TEST_CASE("ROLLUP, CUBE and GROUPING SETS are kept in PostgreSQL") {
    CHECK(gen("SELECT a, b, SUM(c) FROM t GROUP BY ROLLUP (a, b)") == R"(SELECT "a", "b", SUM("c") FROM "t" GROUP BY ROLLUP("a", "b"))");
    CHECK(gen("SELECT a, b, SUM(c) FROM t GROUP BY CUBE (a, b)") == R"(SELECT "a", "b", SUM("c") FROM "t" GROUP BY CUBE("a", "b"))");
    CHECK(gen("SELECT a, SUM(c) FROM t GROUP BY GROUPING SETS ((a), (a, b), ())") ==
          R"(SELECT "a", SUM("c") FROM "t" GROUP BY GROUPING SETS (("a"), ("a", "b"), ()))");
    CHECK(gen("SELECT a, b, c, SUM(d) FROM t GROUP BY a, ROLLUP (b, c)") ==
          R"(SELECT "a", "b", "c", SUM("d") FROM "t" GROUP BY "a", ROLLUP("b", "c"))");
    CHECK(gen("SELECT a, GROUPING(a), SUM(c) FROM t GROUP BY ROLLUP (a)") ==
          R"(SELECT "a", GROUPING("a"), SUM("c") FROM "t" GROUP BY ROLLUP("a"))");
}

TEST_CASE("WITH ROLLUP and WITH CUBE mean ROLLUP and CUBE") {
    CHECK(gen("SELECT a, b, SUM(c) FROM t GROUP BY a, b WITH ROLLUP") == R"(SELECT "a", "b", SUM("c") FROM "t" GROUP BY ROLLUP("a", "b"))");
    CHECK(gen("SELECT a, b, SUM(c) FROM t GROUP BY a, b WITH CUBE") == R"(SELECT "a", "b", SUM("c") FROM "t" GROUP BY CUBE("a", "b"))");
    CHECK(gen("SELECT a, b, SUM(c) FROM t GROUP BY a, b WITH CUBE", kMsSql) == "SELECT [a], [b], SUM([c]) FROM [t] GROUP BY CUBE([a], [b])");
    CHECK(gen("SELECT a, b, SUM(c) FROM t GROUP BY ROLLUP (a, b)", SQLDialect::MySQL) ==
          "SELECT `a`, `b`, SUM(`c`) FROM `t` GROUP BY `a`, `b` WITH ROLLUP");
    CHECK(gen("SELECT a, b, SUM(c) FROM t GROUP BY ROLLUP (a, b)", SQLDialect::MariaDB) ==
          "SELECT `a`, `b`, SUM(`c`) FROM `t` GROUP BY `a`, `b` WITH ROLLUP");
    CHECK(gen("SELECT a, GROUPING(a), SUM(c) FROM t GROUP BY a WITH ROLLUP", SQLDialect::MySQL) ==
          "SELECT `a`, GROUPING(`a`), SUM(`c`) FROM `t` GROUP BY `a` WITH ROLLUP");
}

TEST_CASE("databases with the standard forms write them, the others raise an error") {
    for (auto d : {kMsSql, SQLDialect::Oracle, SQLDialect::DB2, SQLDialect::Snowflake, SQLDialect::BigQuery,
                   SQLDialect::Redshift, SQLDialect::Trino, SQLDialect::SparkSQL, SQLDialect::DuckDB}) {
        INFO("dialect " << static_cast<int>(d));
        const auto out = try_gen("SELECT a, SUM(c) FROM t GROUP BY GROUPING SETS ((a), (a, b), ())", d);
        REQUIRE(out.has_value());
        CHECK(contains(*out, "GROUPING SETS ("));
        CHECK(contains(*out, "()"));
        const auto mixed = try_gen("SELECT a, b, SUM(d) FROM t GROUP BY a, ROLLUP (b, c)", d);
        REQUIRE(mixed.has_value());
        CHECK(contains(*mixed, ", ROLLUP("));
    }
    for (auto d : {SQLDialect::SQLite}) {
        check_error("SELECT a, SUM(c) FROM t GROUP BY ROLLUP (a, b)", d);
        check_error("SELECT a, SUM(c) FROM t GROUP BY CUBE (a, b)", d);
        check_error("SELECT a, SUM(c) FROM t GROUP BY GROUPING SETS ((a), ())", d);
        check_error("SELECT a, SUM(c) FROM t GROUP BY a WITH ROLLUP", d);
        check_error("SELECT a, GROUPING(a) FROM t GROUP BY a", d);
    }
    for (auto d : {SQLDialect::MySQL, SQLDialect::MariaDB}) {
        check_error("SELECT a, SUM(c) FROM t GROUP BY a, ROLLUP (b, c)", d);
        check_error("SELECT a, SUM(c) FROM t GROUP BY CUBE (a, b)", d);
        check_error("SELECT a, SUM(c) FROM t GROUP BY a WITH CUBE", d);
        check_error("SELECT a, SUM(c) FROM t GROUP BY GROUPING SETS ((a), ())", d);
    }
}

// ---------------------------------------------------------------------------
// 4. MERGE
// ---------------------------------------------------------------------------

TEST_CASE("MERGE keeps its aliases and every WHEN clause in PostgreSQL") {
    CHECK(gen("MERGE INTO target_table t USING source_table s ON t.id = s.id "
              "WHEN MATCHED THEN UPDATE SET t.value = s.value "
              "WHEN NOT MATCHED THEN INSERT (id, value) VALUES (s.id, s.value)") ==
          R"(MERGE INTO "target_table" AS "t" USING "source_table" AS "s" ON "t"."id" = "s"."id" WHEN MATCHED THEN UPDATE SET "value" = "s"."value" WHEN NOT MATCHED THEN INSERT ("id", "value") VALUES ("s"."id", "s"."value"))");
    CHECK(gen("MERGE INTO t AS a USING (SELECT id, v FROM s) AS b ON a.id = b.id "
              "WHEN MATCHED AND b.v IS NULL THEN DELETE "
              "WHEN MATCHED THEN UPDATE SET v = b.v, w = 1 "
              "WHEN NOT MATCHED BY TARGET AND b.v > 0 THEN INSERT VALUES (b.id, b.v) "
              "WHEN NOT MATCHED BY SOURCE AND a.w = 0 THEN UPDATE SET w = 2 "
              "WHEN NOT MATCHED BY SOURCE THEN DELETE") ==
          R"(MERGE INTO "t" AS "a" USING (SELECT "id", "v" FROM "s") AS "b" ON "a"."id" = "b"."id" WHEN MATCHED AND "b"."v" IS NULL THEN DELETE WHEN MATCHED THEN UPDATE SET "v" = "b"."v", "w" = 1 WHEN NOT MATCHED BY TARGET AND "b"."v" > 0 THEN INSERT VALUES ("b"."id", "b"."v") WHEN NOT MATCHED BY SOURCE AND "a"."w" = 0 THEN UPDATE SET "w" = 2 WHEN NOT MATCHED BY SOURCE THEN DELETE)");
}

TEST_CASE("MERGE in other databases") {
    const std::string sql = "MERGE INTO tgt t USING src s ON t.id = s.id "
                            "WHEN MATCHED AND s.x > 1 THEN UPDATE SET v = s.v "
                            "WHEN MATCHED THEN DELETE "
                            "WHEN NOT MATCHED THEN INSERT (id, v) VALUES (s.id, s.v)";
    CHECK(gen(sql, kMsSql) ==
          "MERGE INTO [tgt] AS [t] USING [src] AS [s] ON [t].[id] = [s].[id] WHEN MATCHED AND [s].[x] > 1 THEN UPDATE SET [v] = [s].[v] WHEN MATCHED THEN DELETE WHEN NOT MATCHED THEN INSERT ([id], [v]) VALUES ([s].[id], [s].[v])");
    CHECK(gen(sql, SQLDialect::Snowflake) ==
          R"(MERGE INTO "tgt" AS "t" USING "src" AS "s" ON "t"."id" = "s"."id" WHEN MATCHED AND "s"."x" > 1 THEN UPDATE SET "v" = "s"."v" WHEN MATCHED THEN DELETE WHEN NOT MATCHED THEN INSERT ("id", "v") VALUES ("s"."id", "s"."v"))");
    for (auto d : {SQLDialect::BigQuery, SQLDialect::Databricks, SQLDialect::DB2, SQLDialect::DuckDB, SQLDialect::Trino}) {
        INFO("dialect " << static_cast<int>(d));
        const auto out = try_gen(sql, d);
        REQUIRE(out.has_value());
        CHECK(contains(*out, "MERGE INTO "));
        CHECK(contains(*out, " WHEN MATCHED AND "));
        CHECK(contains(*out, " WHEN MATCHED THEN DELETE WHEN NOT MATCHED THEN INSERT ("));
    }
    // Oracle: no AS before the alias, parentheses around ON, a condition is a WHERE, one UPDATE and one INSERT only
    CHECK(gen("MERGE INTO tgt t USING src s ON t.id = s.id WHEN MATCHED AND s.x > 1 THEN UPDATE SET v = s.v "
              "WHEN NOT MATCHED THEN INSERT (id, v) VALUES (s.id, s.v)", SQLDialect::Oracle) ==
          R"(MERGE INTO "tgt" "t" USING "src" "s" ON ("t"."id" = "s"."id") WHEN MATCHED THEN UPDATE SET "v" = "s"."v" WHERE "s"."x" > 1 WHEN NOT MATCHED THEN INSERT ("id", "v") VALUES ("s"."id", "s"."v"))");
    check_error(sql, SQLDialect::Oracle);
    // BY TARGET is what NOT MATCHED means, so it is left out where it is not accepted
    CHECK(contains(gen("MERGE INTO t USING s ON t.id = s.id WHEN NOT MATCHED BY TARGET THEN INSERT (id) VALUES (s.id)",
                       SQLDialect::Snowflake),
                   "WHEN NOT MATCHED THEN INSERT"));
    CHECK(contains(gen("MERGE INTO t USING s ON t.id = s.id WHEN NOT MATCHED BY TARGET THEN INSERT (id) VALUES (s.id)", kMsSql),
                   "WHEN NOT MATCHED BY TARGET THEN INSERT"));
}

TEST_CASE("MERGE raises an error where the database has none or cannot say a clause") {
    const std::string sql = "MERGE INTO t USING s ON t.id = s.id WHEN MATCHED THEN DELETE";
    for (auto d : {SQLDialect::MySQL, SQLDialect::MariaDB, SQLDialect::SQLite, SQLDialect::ClickHouse, SQLDialect::Hive}) {
        check_error(sql, d);
    }
    const std::string by_source = "MERGE INTO t USING s ON t.id = s.id WHEN NOT MATCHED BY SOURCE THEN DELETE";
    for (auto d : {SQLDialect::Snowflake, SQLDialect::Oracle, SQLDialect::DB2, SQLDialect::Trino, SQLDialect::DuckDB,
                   SQLDialect::MySQL, SQLDialect::SQLite}) {
        check_error(by_source, d);
    }
    for (auto d : {kPg, kMsSql, SQLDialect::BigQuery, SQLDialect::Databricks}) {
        CHECK(contains(gen(by_source, d), "WHEN NOT MATCHED BY SOURCE THEN DELETE"));
    }
    check_error("MERGE INTO t USING s ON t.id = s.id WHEN MATCHED THEN UPDATE SET a = 1 WHEN MATCHED THEN UPDATE SET a = 2",
                SQLDialect::Oracle);
}

// ---------------------------------------------------------------------------
// 5. SELECT ... INTO
// ---------------------------------------------------------------------------

TEST_CASE("SELECT INTO is kept where it exists and is CREATE TABLE AS elsewhere") {
    CHECK(gen("SELECT a, b INTO newtable FROM t WHERE c = 1") == R"(SELECT "a", "b" INTO "newtable" FROM "t" WHERE "c" = 1)");
    CHECK(gen("SELECT a, b INTO newtable FROM t WHERE c = 1", kMsSql) == "SELECT [a], [b] INTO [newtable] FROM [t] WHERE [c] = 1");
    CHECK(gen("SELECT a, b INTO newtable FROM t", SQLDialect::MySQL) == "CREATE TABLE `newtable` AS SELECT `a`, `b` FROM `t`");
    CHECK(gen("SELECT a, b INTO newtable FROM t", SQLDialect::SQLite) == R"(CREATE TABLE "newtable" AS SELECT "a", "b" FROM "t")");
    CHECK(gen("SELECT a, b INTO newtable FROM t", SQLDialect::Oracle) == R"(CREATE TABLE "newtable" AS SELECT "a", "b" FROM "t")");
    CHECK(gen("SELECT a, b INTO newtable FROM t", SQLDialect::Snowflake) == R"(CREATE TABLE "newtable" AS SELECT "a", "b" FROM "t")");
    CHECK(gen("SELECT a INTO s.newtable FROM t ORDER BY a LIMIT 3", SQLDialect::DuckDB) ==
          R"(CREATE TABLE "s"."newtable" AS SELECT "a" FROM "t" ORDER BY "a" LIMIT 3)");
    CHECK(gen("SELECT a INTO s.newtable FROM t UNION SELECT a FROM u") ==
          R"(SELECT "a" INTO "s"."newtable" FROM "t" UNION SELECT "a" FROM "u")");
}

TEST_CASE("SELECT INTO a #temporary table stays for SQL Server and is an error elsewhere") {
    CHECK(gen("SELECT * INTO #temp_users FROM users WHERE active = 1", kMsSql, kMsSql) ==
          "SELECT * INTO #temp_users FROM [users] WHERE [active] = 1");
    for (auto d : {kPg, SQLDialect::MySQL, SQLDialect::SQLite, SQLDialect::Oracle, SQLDialect::DuckDB, SQLDialect::Snowflake}) {
        check_error("SELECT * INTO #temp_users FROM users WHERE active = 1", d, kMsSql);
    }
}

TEST_CASE("SELECT INTO a variable, or inside another query, is an error") {
    for (auto d : {kPg, SQLDialect::MySQL, SQLDialect::SQLite, kMsSql, SQLDialect::Oracle}) {
        check_error("SELECT a INTO @x FROM t", d, kMsSql);
    }
    for (auto d : {SQLDialect::MySQL, SQLDialect::SQLite, SQLDialect::Oracle}) {
        check_error("SELECT a INTO newtable FROM t UNION SELECT a FROM u", d);
        check_error("SELECT * FROM (SELECT a INTO newtable FROM t) AS x", d);
    }
    for (auto d : {SQLDialect::DB2, SQLDialect::Teradata, SQLDialect::ClickHouse}) {
        check_error("SELECT a INTO newtable FROM t", d);
    }
}

// ---------------------------------------------------------------------------
// 6. CROSS APPLY and OUTER APPLY
// ---------------------------------------------------------------------------

TEST_CASE("CROSS APPLY and OUTER APPLY of a subquery") {
    const std::string cross = "SELECT u.name, r.cnt FROM users u CROSS APPLY (SELECT COUNT(*) AS cnt FROM orders o WHERE o.uid = u.id) AS r";
    const std::string outer = "SELECT u.name, r.cnt FROM users u OUTER APPLY (SELECT COUNT(*) AS cnt FROM orders o WHERE o.uid = u.id) AS r";
    CHECK(gen(cross, kPg, kMsSql) ==
          R"(SELECT "u"."name", "r"."cnt" FROM "users" AS "u" CROSS JOIN LATERAL (SELECT COUNT(*) AS "cnt" FROM "orders" AS "o" WHERE "o"."uid" = "u"."id") AS "r")");
    CHECK(gen(outer, kPg, kMsSql) ==
          R"(SELECT "u"."name", "r"."cnt" FROM "users" AS "u" LEFT JOIN LATERAL (SELECT COUNT(*) AS "cnt" FROM "orders" AS "o" WHERE "o"."uid" = "u"."id") AS "r" ON TRUE)");
    CHECK(gen(cross, kMsSql, kMsSql) ==
          "SELECT [u].[name], [r].[cnt] FROM [users] AS [u] CROSS APPLY (SELECT COUNT(*) AS [cnt] FROM [orders] AS [o] WHERE [o].[uid] = [u].[id]) AS [r]");
    CHECK(gen(outer, kMsSql, kMsSql) ==
          "SELECT [u].[name], [r].[cnt] FROM [users] AS [u] OUTER APPLY (SELECT COUNT(*) AS [cnt] FROM [orders] AS [o] WHERE [o].[uid] = [u].[id]) AS [r]");
    CHECK(gen(cross, SQLDialect::Oracle, kMsSql) ==
          R"(SELECT "u"."name", "r"."cnt" FROM "users" "u" CROSS APPLY (SELECT COUNT(*) AS "cnt" FROM "orders" "o" WHERE "o"."uid" = "u"."id") "r")");
    CHECK(gen(outer, SQLDialect::Oracle, kMsSql) ==
          R"(SELECT "u"."name", "r"."cnt" FROM "users" "u" OUTER APPLY (SELECT COUNT(*) AS "cnt" FROM "orders" "o" WHERE "o"."uid" = "u"."id") "r")");
    CHECK(contains(gen(cross, SQLDialect::MySQL, kMsSql), " CROSS JOIN LATERAL (SELECT COUNT(*) AS `cnt`"));
    CHECK(contains(gen(outer, SQLDialect::MySQL, kMsSql), " LEFT JOIN LATERAL (SELECT COUNT(*) AS `cnt`"));
    CHECK(contains(gen(outer, SQLDialect::MySQL, kMsSql), " AS `r` ON "));
    CHECK(contains(gen(outer, SQLDialect::Snowflake, kMsSql), "LEFT JOIN LATERAL ("));
    CHECK(contains(gen(outer, SQLDialect::Snowflake, kMsSql), " ON TRUE"));
    for (auto d : {SQLDialect::SQLite, SQLDialect::MariaDB, SQLDialect::ClickHouse, SQLDialect::BigQuery}) {
        check_error(cross, d, kMsSql);
        check_error(outer, d, kMsSql);
    }
}

TEST_CASE("CROSS APPLY and OUTER APPLY of a table function") {
    CHECK(gen("SELECT * FROM t CROSS APPLY fn(t.id) AS f", kPg, kMsSql) == R"(SELECT * FROM "t" CROSS JOIN LATERAL fn("t"."id") AS "f")");
    CHECK(gen("SELECT * FROM t OUTER APPLY fn(t.id) AS f", kPg, kMsSql) == R"(SELECT * FROM "t" LEFT JOIN LATERAL fn("t"."id") AS "f" ON TRUE)");
    CHECK(gen("SELECT * FROM t CROSS APPLY fn(t.id) AS f", kMsSql, kMsSql) == "SELECT * FROM [t] CROSS APPLY fn([t].[id]) AS [f]");
    CHECK(gen("SELECT * FROM t OUTER APPLY fn(t.id) AS f", kMsSql, kMsSql) == "SELECT * FROM [t] OUTER APPLY fn([t].[id]) AS [f]");
    CHECK(gen("SELECT * FROM t OUTER APPLY fn(t.id) AS f", SQLDialect::Oracle, kMsSql) == R"(SELECT * FROM "t" OUTER APPLY fn("t"."id") "f")");
    check_error("SELECT * FROM t OUTER APPLY fn(t.id) AS f", SQLDialect::SQLite, kMsSql);
}

TEST_CASE("a lateral join with a condition is not turned into APPLY, which has none") {
    CHECK(gen("SELECT * FROM t LEFT JOIN LATERAL (SELECT 2 AS a) AS y ON y.a = t.a") ==
          R"(SELECT * FROM "t" LEFT JOIN LATERAL (SELECT 2 AS "a") AS "y" ON "y"."a" = "t"."a")");
    check_error("SELECT * FROM t LEFT JOIN LATERAL (SELECT 2 AS a) AS y ON y.a = t.a", kMsSql);
    CHECK(gen("SELECT * FROM t LEFT JOIN LATERAL (SELECT 2 AS a) AS y ON y.a = t.a", SQLDialect::Oracle) ==
          R"(SELECT * FROM "t" LEFT JOIN LATERAL (SELECT 2 AS "a") "y" ON "y"."a" = "t"."a")");
    CHECK(gen("SELECT * FROM t LEFT JOIN LATERAL (SELECT 2 AS a) AS y ON TRUE", kMsSql) ==
          "SELECT * FROM [t] OUTER APPLY (SELECT 2 AS [a]) AS [y]");
}

// ---------------------------------------------------------------------------
// 7. OUTPUT on INSERT, UPDATE, DELETE and MERGE
// ---------------------------------------------------------------------------

TEST_CASE("OUTPUT is written back for SQL Server") {
    CHECK(gen("DELETE FROM t OUTPUT DELETED.id, DELETED.name WHERE a < 5", kMsSql, kMsSql) ==
          "DELETE FROM [t] OUTPUT DELETED.[id], DELETED.[name] WHERE [a] < 5");
    CHECK(gen("UPDATE t SET s = s * 2 OUTPUT INSERTED.id, DELETED.s AS old_s WHERE a < 5", kMsSql, kMsSql) ==
          "UPDATE [t] SET [s] = [s] * 2 OUTPUT INSERTED.[id], DELETED.[s] AS [old_s] WHERE [a] < 5");
    CHECK(gen("INSERT INTO t (a) OUTPUT INSERTED.* VALUES (1)", kMsSql, kMsSql) == "INSERT INTO [t] ([a]) OUTPUT INSERTED.* VALUES (1)");
    CHECK(gen("INSERT INTO t (a) OUTPUT INSERTED.id INTO @ids VALUES (1)", kMsSql, kMsSql) ==
          "INSERT INTO [t] ([a]) OUTPUT INSERTED.[id] INTO @ids VALUES (1)");
    CHECK(gen("UPDATE inventory SET q = q - 10 OUTPUT INSERTED.pid, DELETED.q INTO audit (pid, old_q) WHERE id = 123", kMsSql, kMsSql) ==
          "UPDATE [inventory] SET [q] = [q] - 10 OUTPUT INSERTED.[pid], DELETED.[q] INTO [audit] ([pid], [old_q]) WHERE [id] = 123");
    CHECK(gen("DELETE FROM t OUTPUT DELETED.* INTO @log WHERE a = 1", kMsSql, kMsSql) == "DELETE FROM [t] OUTPUT DELETED.* INTO @log WHERE [a] = 1");
    CHECK(gen("MERGE INTO t USING s ON t.id = s.id WHEN MATCHED THEN DELETE OUTPUT DELETED.id", kMsSql, kMsSql) ==
          "MERGE INTO [t] USING [s] ON [t].[id] = [s].[id] WHEN MATCHED THEN DELETE OUTPUT DELETED.[id]");
}

TEST_CASE("OUTPUT becomes RETURNING where every column comes from the table that RETURNING means") {
    const std::string del = "DELETE FROM t OUTPUT DELETED.id, DELETED.name WHERE a < 5";
    const std::string upd = "UPDATE t SET s = s * 2 OUTPUT INSERTED.id, INSERTED.s AS new_s WHERE a < 5";
    const std::string ins = "INSERT INTO t (a) OUTPUT INSERTED.* VALUES (1)";
    CHECK(gen(del, kPg, kMsSql) == R"(DELETE FROM "t" WHERE "a" < 5 RETURNING "id", "name")");
    CHECK(gen(upd, kPg, kMsSql) == R"(UPDATE "t" SET "s" = "s" * 2 WHERE "a" < 5 RETURNING "id", "s" AS "new_s")");
    CHECK(gen(ins, kPg, kMsSql) == R"(INSERT INTO "t" ("a") VALUES (1) RETURNING *)");
    CHECK(gen(del, SQLDialect::SQLite, kMsSql) == R"(DELETE FROM "t" WHERE "a" < 5 RETURNING "id", "name")");
    CHECK(gen(ins, SQLDialect::DuckDB, kMsSql) == R"(INSERT INTO "t" ("a") VALUES (1) RETURNING *)");
    CHECK(gen(del, SQLDialect::MariaDB, kMsSql) == "DELETE FROM `t` WHERE `a` < 5 RETURNING `id`, `name`");
    CHECK(gen(ins, SQLDialect::MariaDB, kMsSql) == "INSERT INTO `t` (`a`) VALUES (1) RETURNING *");
    check_error(upd, SQLDialect::MariaDB, kMsSql);  // MariaDB has no UPDATE ... RETURNING
}

TEST_CASE("OUTPUT raises an error where it cannot be written") {
    for (auto d : {kPg, SQLDialect::SQLite, SQLDialect::DuckDB, SQLDialect::MariaDB}) {
        check_error("UPDATE t SET s = 1 OUTPUT INSERTED.id, DELETED.s WHERE a < 5", d, kMsSql);
        check_error("UPDATE t SET s = 1 OUTPUT DELETED.s WHERE a < 5", d, kMsSql);
        check_error("DELETE FROM t OUTPUT INSERTED.id WHERE a < 5", d, kMsSql);
        check_error("DELETE FROM t OUTPUT DELETED.id INTO @log WHERE a < 5", d, kMsSql);
        check_error("INSERT INTO t (a) OUTPUT INSERTED.id INTO audit VALUES (1)", d, kMsSql);
        check_error("MERGE INTO t USING s ON t.id = s.id WHEN MATCHED THEN DELETE OUTPUT DELETED.id", d, kMsSql);
    }
    for (auto d : {SQLDialect::MySQL, SQLDialect::Oracle, SQLDialect::Snowflake, SQLDialect::BigQuery, SQLDialect::DB2}) {
        check_error("DELETE FROM t OUTPUT DELETED.id WHERE a < 5", d, kMsSql);
        check_error("INSERT INTO t (a) OUTPUT INSERTED.id VALUES (1)", d, kMsSql);
        check_error("UPDATE t SET s = 1 OUTPUT INSERTED.id WHERE a < 5", d, kMsSql);
    }
}

// ---------------------------------------------------------------------------
// SQLite runs the statement and the statement libglot wrote for it
// ---------------------------------------------------------------------------

TEST_CASE("QUALIFY and OUTPUT give the same rows in SQLite") {
    struct Row {
        char mode;
        std::string input;      // read as source dialect
        SQLDialect source;
        std::string reference;  // runs in SQLite as it is
    };
    const std::string all = "a, b, c, d, x, y, z, s";
    const std::vector<Row> cases = {
        {'q', "SELECT a, b, c FROM t QUALIFY row_number() OVER (PARTITION BY c ORDER BY " + all + ") = 1", kPg,
              "SELECT a, b, c FROM (SELECT a, b, c, row_number() OVER (PARTITION BY c ORDER BY " + all + ") AS rn FROM t) WHERE rn = 1"},
        {'o', "SELECT a, b, c FROM t WHERE a IS NOT NULL QUALIFY rank() OVER (PARTITION BY c ORDER BY a) <= 2 ORDER BY a, b, c LIMIT 7", kPg,
              "SELECT a, b, c FROM (SELECT a, b, c, rank() OVER (PARTITION BY c ORDER BY a) AS rn FROM t WHERE a IS NOT NULL) WHERE rn <= 2 ORDER BY a, b, c LIMIT 7"},
        {'q', "SELECT c, row_number() OVER (PARTITION BY c ORDER BY " + all + ") AS rnk FROM t QUALIFY rnk <= 2", kPg,
              "SELECT c, rnk FROM (SELECT c, row_number() OVER (PARTITION BY c ORDER BY " + all + ") AS rnk FROM t) WHERE rnk <= 2"},
        {'u', "DELETE FROM t OUTPUT DELETED.a, DELETED.b WHERE a = 1", kMsSql, "DELETE FROM t WHERE a = 1 RETURNING a, b"},
        {'u', "DELETE FROM u OUTPUT DELETED.* WHERE a = 2", kMsSql, "DELETE FROM u WHERE a = 2 RETURNING *"},
        {'u', "UPDATE t SET b = 9 OUTPUT INSERTED.a, INSERTED.b WHERE a = 3", kMsSql, "UPDATE t SET b = 9 WHERE a = 3 RETURNING a, b"},
        {'u', "INSERT INTO k (a, b) OUTPUT INSERTED.a, INSERTED.b VALUES (50, 60)", kMsSql, "INSERT INTO k (a, b) VALUES (50, 60) RETURNING a, b"},
    };
    const char* path = "/tmp/statement_completeness_cases.tsv";
    {
        std::ofstream out(path);
        for (const auto& c : cases) {
            std::string generated;
            try {
                generated = gen(c.input, SQLDialect::SQLite, c.source);
            } catch (const std::exception& e) {
                generated = std::string("ERROR ") + e.what();
            }
            out << c.mode << '\t' << c.reference << '\t' << generated << '\n';
        }
    }
    const char* script = std::getenv("STATEMENT_COMPLETENESS_CHECK");
    std::string command = std::string("python3 ") + (script ? script : STATEMENT_COMPLETENESS_CHECK_DEFAULT) + " " + path + " 2>&1";
    FILE* pipe = popen(command.c_str(), "r");
    REQUIRE(pipe != nullptr);
    std::string output;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) output += buffer;
    const int status = pclose(pipe);
    INFO(output);
    CHECK(status == 0);
}
