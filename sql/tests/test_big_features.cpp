// The big SQL features, written back whole in every database or refused with a GenerateError:
// Oracle CONNECT BY (rewritten as a recursive query where that is exact), JSON paths and operators,
// PIVOT and UNPIVOT, and ASOF JOIN. A last section runs the SQLite results against hand written queries.
#include <catch2/catch_test_macros.hpp>
#include <libglot/sql/parser.h>
#include <libglot/sql/generator.h>
#include <libglot/util/arena.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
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

void check_error(const std::string& sql, SQLDialect target, SQLDialect source = SQLDialect::PostgreSQL) {
    INFO("input: " << sql << " for dialect " << static_cast<int>(target));
    CHECK_THROWS_AS(gen(sql, target, source), GenerateError);
}

constexpr auto kMsSql = SQLDialect::SQLServer;
constexpr auto kPg = SQLDialect::PostgreSQL;

}  // namespace

// ---------------------------------------------------------------------------
// 1. CONNECT BY
// ---------------------------------------------------------------------------

TEST_CASE("CONNECT BY with LEVEL is kept for Oracle and written as a recursive query elsewhere") {
    const std::string sql = R"(SELECT employee_id, name, LEVEL FROM employees START WITH manager_id IS NULL CONNECT BY PRIOR employee_id = manager_id)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT "employee_id", "name", LEVEL FROM "employees" START WITH "manager_id" IS NULL CONNECT BY PRIOR "employee_id" = "manager_id")");
    CHECK(gen(sql, kPg, SQLDialect::Oracle) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "employees".*, 1 AS "LEVEL" FROM "employees" WHERE "manager_id" IS NULL UNION ALL SELECT "employees".*, "_hierarchy"."LEVEL" + 1 AS "LEVEL" FROM "employees" INNER JOIN "_hierarchy" ON "_hierarchy"."employee_id" = "employees"."manager_id") SELECT "employee_id", "name", "LEVEL" FROM "_hierarchy" AS "employees")");
    CHECK(gen(sql, SQLDialect::MySQL, SQLDialect::Oracle) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `employees`.*, 1 AS `LEVEL` FROM `employees` WHERE `manager_id` IS NULL UNION ALL SELECT `employees`.*, `_hierarchy`.`LEVEL` + 1 AS `LEVEL` FROM `employees` INNER JOIN `_hierarchy` ON `_hierarchy`.`employee_id` = `employees`.`manager_id`) SELECT `employee_id`, `name`, `LEVEL` FROM `_hierarchy` AS `employees`)");
    CHECK(gen(sql, kMsSql, SQLDialect::Oracle) == R"(WITH [_hierarchy] AS (SELECT [employees].*, 1 AS [LEVEL] FROM [employees] WHERE [manager_id] IS NULL UNION ALL SELECT [employees].*, [_hierarchy].[LEVEL] + 1 AS [LEVEL] FROM [employees] INNER JOIN [_hierarchy] ON [_hierarchy].[employee_id] = [employees].[manager_id]) SELECT [employee_id], [name], [LEVEL] FROM [_hierarchy] AS [employees])");
    CHECK(gen(sql, SQLDialect::SQLite, SQLDialect::Oracle) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "employees".*, 1 AS "LEVEL" FROM "employees" WHERE "manager_id" IS NULL UNION ALL SELECT "employees".*, "_hierarchy"."LEVEL" + 1 AS "LEVEL" FROM "employees" INNER JOIN "_hierarchy" ON "_hierarchy"."employee_id" = "employees"."manager_id") SELECT "employee_id", "name", "LEVEL" FROM "_hierarchy" AS "employees")");
    CHECK(gen(sql, SQLDialect::BigQuery, SQLDialect::Oracle) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `employees`.*, 1 AS `LEVEL` FROM `employees` WHERE `manager_id` IS NULL UNION ALL SELECT `employees`.*, `_hierarchy`.`LEVEL` + 1 AS `LEVEL` FROM `employees` INNER JOIN `_hierarchy` ON `_hierarchy`.`employee_id` = `employees`.`manager_id`) SELECT `employee_id`, `name`, `LEVEL` FROM `_hierarchy` AS `employees`)");
}

TEST_CASE("CONNECT BY with PRIOR on the right, WHERE, ORDER BY and a table alias") {
    const std::string sql = R"(SELECT e.name FROM employees e WHERE e.salary > 10 START WITH e.id = 1 CONNECT BY e.manager_id = PRIOR e.id ORDER BY e.name)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT "e"."name" FROM "employees" "e" WHERE "e"."salary" > 10 START WITH "e"."id" = 1 CONNECT BY "e"."manager_id" = PRIOR "e"."id" ORDER BY "e"."name")");
    CHECK(gen(sql, kPg, SQLDialect::Oracle) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "e".* FROM "employees" AS "e" WHERE "e"."id" = 1 UNION ALL SELECT "e".* FROM "employees" AS "e" INNER JOIN "_hierarchy" ON "_hierarchy"."id" = "e"."manager_id") SELECT "e"."name" FROM "_hierarchy" AS "e" WHERE "e"."salary" > 10 ORDER BY "e"."name")");
    CHECK(gen(sql, kMsSql, SQLDialect::Oracle) == R"(WITH [_hierarchy] AS (SELECT [e].* FROM [employees] AS [e] WHERE [e].[id] = 1 UNION ALL SELECT [e].* FROM [employees] AS [e] INNER JOIN [_hierarchy] ON [_hierarchy].[id] = [e].[manager_id]) SELECT [e].[name] FROM [_hierarchy] AS [e] WHERE [e].[salary] > 10 ORDER BY [e].[name])");
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::Oracle) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "e".* FROM "employees" AS "e" WHERE "e"."id" = 1 UNION ALL SELECT "e".* FROM "employees" AS "e" INNER JOIN "_hierarchy" ON "_hierarchy"."id" = "e"."manager_id") SELECT "e"."name" FROM "_hierarchy" AS "e" WHERE "e"."salary" > 10 ORDER BY "e"."name")");
}

TEST_CASE("CONNECT BY without START WITH makes every row a root") {
    const std::string sql = R"(SELECT id FROM t CONNECT BY PRIOR id = parent)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT "id" FROM "t" CONNECT BY PRIOR "id" = "parent")");
    CHECK(gen(sql, kPg, SQLDialect::Oracle) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "t".* FROM "t" UNION ALL SELECT "t".* FROM "t" INNER JOIN "_hierarchy" ON "_hierarchy"."id" = "t"."parent") SELECT "id" FROM "_hierarchy" AS "t")");
}

TEST_CASE("START WITH after CONNECT BY, and an existing WITH") {
    const std::string sql = R"(WITH x AS (SELECT 1 AS a FROM dual) SELECT name FROM e CONNECT BY PRIOR id = p START WITH p IS NULL)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(WITH "x" AS (SELECT 1 AS "a" FROM "dual") SELECT "name" FROM "e" START WITH "p" IS NULL CONNECT BY PRIOR "id" = "p")");
    CHECK(gen(sql, kPg, SQLDialect::Oracle) == R"(WITH RECURSIVE "x" AS (SELECT 1 AS "a" FROM "dual"), "_hierarchy" AS (SELECT "e".* FROM "e" WHERE "p" IS NULL UNION ALL SELECT "e".* FROM "e" INNER JOIN "_hierarchy" ON "_hierarchy"."id" = "e"."p") SELECT "name" FROM "_hierarchy" AS "e")");
    CHECK(gen(sql, kMsSql, SQLDialect::Oracle) == R"(WITH [x] AS (SELECT 1 AS [a] FROM [dual]), [_hierarchy] AS (SELECT [e].* FROM [e] WHERE [p] IS NULL UNION ALL SELECT [e].* FROM [e] INNER JOIN [_hierarchy] ON [_hierarchy].[id] = [e].[p]) SELECT [name] FROM [_hierarchy] AS [e])");
}

TEST_CASE("CONNECT BY NOCYCLE is Oracle only") {
    const std::string sql = R"(SELECT * FROM e START WITH id = 1 CONNECT BY NOCYCLE PRIOR id = parent_id)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT * FROM "e" START WITH "id" = 1 CONNECT BY NOCYCLE PRIOR "id" = "parent_id")");
    check_error(sql, kPg, SQLDialect::Oracle);
    check_error(sql, SQLDialect::MySQL, SQLDialect::Oracle);
}

TEST_CASE("hierarchical operators and ORDER SIBLINGS BY are Oracle only") {
    const std::string sql = R"(SELECT name, SYS_CONNECT_BY_PATH(name, '/') AS path FROM e START WITH p IS NULL CONNECT BY PRIOR id = p)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT "name", SYS_CONNECT_BY_PATH("name", '/') AS "path" FROM "e" START WITH "p" IS NULL CONNECT BY PRIOR "id" = "p")");
    check_error(sql, kPg, SQLDialect::Oracle);
    check_error(sql, kMsSql, SQLDialect::Oracle);
}

TEST_CASE("CONNECT_BY_ROOT is Oracle only") {
    const std::string sql = R"(SELECT CONNECT_BY_ROOT name AS root, name FROM e START WITH p IS NULL CONNECT BY PRIOR id = p)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT CONNECT_BY_ROOT "name" AS "root", "name" FROM "e" START WITH "p" IS NULL CONNECT BY PRIOR "id" = "p")");
    check_error(sql, kPg, SQLDialect::Oracle);
}

TEST_CASE("CONNECT_BY_ISLEAF is Oracle only") {
    const std::string sql = R"(SELECT name, CONNECT_BY_ISLEAF FROM e START WITH p IS NULL CONNECT BY PRIOR id = p)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT "name", CONNECT_BY_ISLEAF FROM "e" START WITH "p" IS NULL CONNECT BY PRIOR "id" = "p")");
    check_error(sql, kPg, SQLDialect::Oracle);
}

TEST_CASE("ORDER SIBLINGS BY is Oracle only") {
    const std::string sql = R"(SELECT name FROM e START WITH p IS NULL CONNECT BY PRIOR id = p ORDER SIBLINGS BY name)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT "name" FROM "e" START WITH "p" IS NULL CONNECT BY PRIOR "id" = "p" ORDER SIBLINGS BY "name")");
    check_error(sql, kPg, SQLDialect::Oracle);
}

TEST_CASE("a CONNECT BY condition that is not PRIOR column = column is Oracle only") {
    const std::string sql = R"(SELECT name FROM e START WITH p IS NULL CONNECT BY PRIOR id = p AND level < 3)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT "name" FROM "e" START WITH "p" IS NULL CONNECT BY PRIOR "id" = "p" AND LEVEL < 3)");
    check_error(sql, kPg, SQLDialect::Oracle);
}

TEST_CASE("CONNECT BY over a database without recursive queries") {
    const std::string sql = R"(SELECT name FROM e START WITH p IS NULL CONNECT BY PRIOR id = p)";
    check_error(sql, SQLDialect::SparkSQL, SQLDialect::Oracle);
}

// ---------------------------------------------------------------------------
// 2. JSON paths and operators
// ---------------------------------------------------------------------------

TEST_CASE("PostgreSQL -> chains with keys and indexes") {
    const std::string sql = R"(SELECT data -> 'a' -> 0 -> 'b' FROM t)";
    CHECK(gen(sql, kPg, kPg) == R"(SELECT "data" -> 'a' -> 0 -> 'b' FROM "t")");
    CHECK(gen(sql, SQLDialect::MySQL, kPg) == R"(SELECT `data` -> '$.a[0].b' FROM `t`)");
    CHECK(gen(sql, SQLDialect::SQLite, kPg) == R"(SELECT "data" -> '$.a[0].b' FROM "t")");
    CHECK(gen(sql, SQLDialect::DuckDB, kPg) == R"(SELECT "data" -> '$.a[0].b' FROM "t")");
    CHECK(gen(sql, SQLDialect::MariaDB, kPg) == R"(SELECT JSON_EXTRACT(`data`, '$.a[0].b') FROM `t`)");
    CHECK(gen(sql, SQLDialect::Snowflake, kPg) == R"(SELECT "data":a[0].b FROM "t")");
    CHECK(gen(sql, SQLDialect::BigQuery, kPg) == R"(SELECT JSON_QUERY(`data`, '$.a[0].b') FROM `t`)");
    check_error(sql, kMsSql, kPg);
    check_error(sql, SQLDialect::Oracle, kPg);
}

TEST_CASE("PostgreSQL ->> gives the text of the last step") {
    const std::string sql = R"(SELECT data -> 'a' -> 0 ->> 'z' FROM t WHERE data ->> 'k' = 'v')";
    CHECK(gen(sql, kPg, kPg) == R"(SELECT "data" -> 'a' -> 0 ->> 'z' FROM "t" WHERE "data" ->> 'k' = 'v')");
    CHECK(gen(sql, SQLDialect::MySQL, kPg) == R"(SELECT `data` ->> '$.a[0].z' FROM `t` WHERE `data` ->> '$.k' = 'v')");
    CHECK(gen(sql, SQLDialect::SQLite, kPg) == R"(SELECT "data" ->> '$.a[0].z' FROM "t" WHERE "data" ->> '$.k' = 'v')");
    CHECK(gen(sql, SQLDialect::DuckDB, kPg) == R"(SELECT "data" ->> '$.a[0].z' FROM "t" WHERE "data" ->> '$.k' = 'v')");
    CHECK(gen(sql, SQLDialect::MariaDB, kPg) == R"(SELECT JSON_UNQUOTE(JSON_EXTRACT(`data`, '$.a[0].z')) FROM `t` WHERE JSON_UNQUOTE(JSON_EXTRACT(`data`, '$.k')) = 'v')");
    check_error(sql, SQLDialect::BigQuery, kPg);
    check_error(sql, SQLDialect::Snowflake, kPg);
    check_error(sql, kMsSql, kPg);
    check_error(sql, SQLDialect::Oracle, kPg);
}

TEST_CASE("PostgreSQL #> and #>> take a path of keys and indexes") {
    const std::string sql = R"(SELECT data #> '{x,y,0}', data #>> '{a,"b c"}' FROM t)";
    CHECK(gen(sql, kPg, kPg) == R"(SELECT "data" #> '{x,y,0}', "data" #>> '{a,"b c"}' FROM "t")");
    CHECK(gen(sql, SQLDialect::MySQL, kPg) == R"(SELECT `data` -> '$.x.y[0]', `data` ->> '$.a."b c"' FROM `t`)");
    CHECK(gen(sql, SQLDialect::SQLite, kPg) == R"(SELECT "data" -> '$.x.y[0]', "data" ->> '$.a."b c"' FROM "t")");
    CHECK(gen(sql, SQLDialect::MariaDB, kPg) == R"(SELECT JSON_EXTRACT(`data`, '$.x.y[0]'), JSON_UNQUOTE(JSON_EXTRACT(`data`, '$.a."b c"')) FROM `t`)");
    check_error(sql, SQLDialect::Snowflake, kPg);
    check_error(sql, SQLDialect::BigQuery, kPg);
}

TEST_CASE("a JSON value that is not a column in MySQL uses JSON_EXTRACT") {
    const std::string sql = R"(SELECT (a || b) -> 'x', lower(c) ->> 'y' FROM t)";
    CHECK(gen(sql, kPg, kPg) == R"(SELECT ("a" || "b") -> 'x', lower("c") ->> 'y' FROM "t")");
    CHECK(gen(sql, SQLDialect::MySQL, kPg) == R"(SELECT JSON_EXTRACT(`a` || `b`, '$.x'), JSON_UNQUOTE(JSON_EXTRACT(lower(`c`), '$.y')) FROM `t`)");
    CHECK(gen(sql, SQLDialect::SQLite, kPg) == R"(SELECT ("a" || "b") -> '$.x', lower("c") ->> '$.y' FROM "t")");
}

TEST_CASE("a key that is not known until the query runs stays in PostgreSQL") {
    const std::string sql = R"(SELECT data -> id, data ->> other FROM t)";
    CHECK(gen(sql, kPg, kPg) == R"(SELECT "data" -> "id", "data" ->> "other" FROM "t")");
    check_error(sql, SQLDialect::MySQL, kPg);
    check_error(sql, SQLDialect::SQLite, kPg);
    check_error(sql, SQLDialect::Snowflake, kPg);
}

TEST_CASE("MySQL JSON_EXTRACT, JSON_UNQUOTE, -> and ->>") {
    const std::string sql = R"(SELECT JSON_EXTRACT(c, '$.a.b[0]'), JSON_UNQUOTE(JSON_EXTRACT(c, '$.a')), c -> '$.x[1]', c ->> '$.y' FROM t)";
    CHECK(gen(sql, SQLDialect::MySQL, SQLDialect::MySQL) == R"(SELECT JSON_EXTRACT(`c`, '$.a.b[0]'), JSON_UNQUOTE(JSON_EXTRACT(`c`, '$.a')), `c` -> '$.x[1]', `c` ->> '$.y' FROM `t`)");
    CHECK(gen(sql, SQLDialect::MariaDB, SQLDialect::MySQL) == R"(SELECT JSON_EXTRACT(`c`, '$.a.b[0]'), JSON_UNQUOTE(JSON_EXTRACT(`c`, '$.a')), JSON_EXTRACT(`c`, '$.x[1]'), JSON_UNQUOTE(JSON_EXTRACT(`c`, '$.y')) FROM `t`)");
    CHECK(gen(sql, kPg, SQLDialect::MySQL) == R"(SELECT "c" -> 'a' -> 'b' -> 0, "c" ->> 'a', "c" -> 'x' -> 1, "c" ->> 'y' FROM "t")");
    CHECK(gen(sql, SQLDialect::SQLite, SQLDialect::MySQL) == R"(SELECT "c" -> '$.a.b[0]', "c" ->> '$.a', "c" -> '$.x[1]', "c" ->> '$.y' FROM "t")");
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::MySQL) == R"(SELECT JSON_EXTRACT("c", '$.a.b[0]'), "c" ->> '$.a', "c" -> '$.x[1]', "c" ->> '$.y' FROM "t")");
    check_error(sql, SQLDialect::Snowflake, SQLDialect::MySQL);
    check_error(sql, SQLDialect::BigQuery, SQLDialect::MySQL);
    check_error(sql, kMsSql, SQLDialect::MySQL);
}

TEST_CASE("MySQL paths with a wildcard or a range stay in MySQL") {
    const std::string sql = R"(SELECT JSON_EXTRACT(c, '$.a[*].b') FROM t)";
    CHECK(gen(sql, SQLDialect::MySQL, SQLDialect::MySQL) == R"(SELECT JSON_EXTRACT(`c`, '$.a[*].b') FROM `t`)");
    CHECK(gen(sql, SQLDialect::MariaDB, SQLDialect::MySQL) == R"(SELECT JSON_EXTRACT(`c`, '$.a[*].b') FROM `t`)");
    check_error(sql, kPg, SQLDialect::MySQL);
    check_error(sql, SQLDialect::SQLite, SQLDialect::MySQL);
    check_error(sql, SQLDialect::Snowflake, SQLDialect::MySQL);
}

TEST_CASE("MySQL -> with a wildcard path stays in MySQL") {
    const std::string sql = R"(SELECT c -> '$**.b' FROM t)";
    CHECK(gen(sql, SQLDialect::MySQL, SQLDialect::MySQL) == R"(SELECT `c` -> '$**.b' FROM `t`)");
    check_error(sql, kPg, SQLDialect::MySQL);
    check_error(sql, SQLDialect::SQLite, SQLDialect::MySQL);
}

TEST_CASE("SQLite json_extract, -> and ->>") {
    const std::string sql = R"(SELECT json_extract(c, '$.a'), c -> '$.b.c[1]', c ->> 'name' FROM t)";
    CHECK(gen(sql, SQLDialect::SQLite, SQLDialect::SQLite) == R"(SELECT json_extract("c", '$.a'), "c" -> '$.b.c[1]', "c" ->> '$.name' FROM "t")");
    CHECK(gen(sql, kPg, SQLDialect::SQLite) == R"(SELECT "c" ->> 'a', "c" -> 'b' -> 'c' -> 1, "c" ->> 'name' FROM "t")");
    CHECK(gen(sql, SQLDialect::MySQL, SQLDialect::SQLite) == R"(SELECT `c` ->> '$.a', `c` -> '$.b.c[1]', `c` ->> '$.name' FROM `t`)");
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::SQLite) == R"(SELECT "c" ->> '$.a', "c" -> '$.b.c[1]', "c" ->> '$.name' FROM "t")");
    check_error(sql, kMsSql, SQLDialect::SQLite);
}

TEST_CASE("SQL Server JSON_VALUE and JSON_QUERY") {
    const std::string sql = R"(SELECT JSON_VALUE(c, '$.a.b[0]'), JSON_QUERY(c, '$.items') FROM t)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_VALUE([c], '$.a.b[0]'), JSON_QUERY([c], '$.items') FROM [t])");
    CHECK(gen(sql, SQLDialect::Oracle, kMsSql) == R"(SELECT JSON_VALUE("c", '$.a.b[0]'), JSON_QUERY("c", '$.items') FROM "t")");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::BigQuery, kMsSql);
}

TEST_CASE("SQL Server JSON paths with lax or strict stay in SQL Server") {
    const std::string sql = R"(SELECT JSON_VALUE(c, 'strict $.a') FROM t)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_VALUE([c], 'strict $.a') FROM [t])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, kPg, kMsSql);
}

TEST_CASE("Oracle JSON_VALUE and JSON_QUERY") {
    const std::string sql = R"(SELECT JSON_VALUE(c, '$.a') AS a, JSON_QUERY(c, '$.b[1]') AS b FROM t)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT JSON_VALUE("c", '$.a') AS "a", JSON_QUERY("c", '$.b[1]') AS "b" FROM "t")");
    CHECK(gen(sql, kMsSql, SQLDialect::Oracle) == R"(SELECT JSON_VALUE([c], '$.a') AS [a], JSON_QUERY([c], '$.b[1]') AS [b] FROM [t])");
    check_error(sql, kPg, SQLDialect::Oracle);
    check_error(sql, SQLDialect::MySQL, SQLDialect::Oracle);
}

TEST_CASE("BigQuery JSON_VALUE, JSON_QUERY and JSON_EXTRACT_SCALAR") {
    const std::string sql = R"(SELECT JSON_VALUE(c, '$.a'), JSON_QUERY(c, '$.b'), JSON_EXTRACT_SCALAR(c, '$.z') FROM t)";
    CHECK(gen(sql, SQLDialect::BigQuery, SQLDialect::BigQuery) == R"(SELECT JSON_VALUE(`c`, '$.a'), JSON_QUERY(`c`, '$.b'), JSON_EXTRACT_SCALAR(`c`, '$.z') FROM `t`)");
    check_error(sql, kMsSql, SQLDialect::BigQuery);
    check_error(sql, SQLDialect::Oracle, SQLDialect::BigQuery);
    check_error(sql, kPg, SQLDialect::BigQuery);
    check_error(sql, SQLDialect::MySQL, SQLDialect::BigQuery);
}

TEST_CASE("BigQuery JSON_QUERY returns any JSON, so it can be written as -> elsewhere") {
    const std::string sql = R"(SELECT JSON_QUERY(c, '$.a.b[2]') FROM t)";
    CHECK(gen(sql, SQLDialect::BigQuery, SQLDialect::BigQuery) == R"(SELECT JSON_QUERY(`c`, '$.a.b[2]') FROM `t`)");
    CHECK(gen(sql, kPg, SQLDialect::BigQuery) == R"(SELECT "c" -> 'a' -> 'b' -> 2 FROM "t")");
    CHECK(gen(sql, SQLDialect::MySQL, SQLDialect::BigQuery) == R"(SELECT `c` -> '$.a.b[2]' FROM `t`)");
    CHECK(gen(sql, SQLDialect::SQLite, SQLDialect::BigQuery) == R"(SELECT "c" -> '$.a.b[2]' FROM "t")");
    CHECK(gen(sql, SQLDialect::Snowflake, SQLDialect::BigQuery) == R"(SELECT "c":a.b[2] FROM "t")");
    check_error(sql, kMsSql, SQLDialect::BigQuery);
}

TEST_CASE("Snowflake colon paths and GET_PATH") {
    const std::string sql = R"(SELECT c:a.b[0], c:"x y", GET_PATH(c, 'a.b[1]') FROM t)";
    CHECK(gen(sql, SQLDialect::Snowflake, SQLDialect::Snowflake) == R"(SELECT "c":a.b[0], "c":"x y", GET_PATH("c", 'a.b[1]') FROM "t")");
    CHECK(gen(sql, kPg, SQLDialect::Snowflake) == R"(SELECT "c" -> 'a' -> 'b' -> 0, "c" -> 'x y', "c" -> 'a' -> 'b' -> 1 FROM "t")");
    CHECK(gen(sql, SQLDialect::MySQL, SQLDialect::Snowflake) == R"(SELECT `c` -> '$.a.b[0]', `c` -> '$."x y"', `c` -> '$.a.b[1]' FROM `t`)");
    CHECK(gen(sql, SQLDialect::SQLite, SQLDialect::Snowflake) == R"(SELECT "c" -> '$.a.b[0]', "c" -> '$."x y"', "c" -> '$.a.b[1]' FROM "t")");
    CHECK(gen(sql, SQLDialect::BigQuery, SQLDialect::Snowflake) == R"(SELECT JSON_QUERY(`c`, '$.a.b[0]'), JSON_QUERY(`c`, '$."x y"'), JSON_QUERY(`c`, '$.a.b[1]') FROM `t`)");
    check_error(sql, kMsSql, SQLDialect::Snowflake);
}

TEST_CASE("JSON keys that are not plain names") {
    const std::string sql = R"(SELECT c -> 'a b' -> 'x-y' FROM t)";
    CHECK(gen(sql, kPg, kPg) == R"(SELECT "c" -> 'a b' -> 'x-y' FROM "t")");
    CHECK(gen(sql, SQLDialect::MySQL, kPg) == R"(SELECT `c` -> '$."a b"."x-y"' FROM `t`)");
    CHECK(gen(sql, SQLDialect::SQLite, kPg) == R"(SELECT "c" -> '$."a b"."x-y"' FROM "t")");
    CHECK(gen(sql, SQLDialect::Snowflake, kPg) == R"(SELECT "c":"a b"."x-y" FROM "t")");
    CHECK(gen(sql, SQLDialect::BigQuery, kPg) == R"(SELECT JSON_QUERY(`c`, '$."a b"."x-y"') FROM `t`)");
}

TEST_CASE("a JSON key with a quote cannot be put in a path") {
    const std::string sql = R"(SELECT c -> 'it''s' FROM t)";
    CHECK(gen(sql, kPg, kPg) == R"(SELECT "c" -> 'it''s' FROM "t")");
    check_error(sql, SQLDialect::MySQL, kPg);
    check_error(sql, SQLDialect::SQLite, kPg);
    CHECK(gen(sql, SQLDialect::Snowflake, kPg) == R"(SELECT "c":"it's" FROM "t")");
}

// ---------------------------------------------------------------------------
// 3. PIVOT and UNPIVOT
// ---------------------------------------------------------------------------

TEST_CASE("PIVOT with one aggregate and a value list") {
    const std::string sql = R"(SELECT * FROM sales PIVOT (SUM(amount) FOR quarter IN ('Q1', 'Q2')) AS p)";
    CHECK(gen(sql, SQLDialect::Oracle, kPg) == R"(SELECT * FROM "sales" PIVOT (SUM("amount") FOR "quarter" IN ('Q1', 'Q2')) "p")");
    CHECK(gen(sql, SQLDialect::Snowflake, kPg) == R"(SELECT * FROM "sales" PIVOT (SUM("amount") FOR "quarter" IN ('Q1', 'Q2')) AS "p")");
    CHECK(gen(sql, SQLDialect::SparkSQL, kPg) == R"(SELECT * FROM `sales` PIVOT (SUM(`amount`) FOR `quarter` IN ('Q1', 'Q2')) AS `p`)");
    CHECK(gen(sql, SQLDialect::Databricks, kPg) == R"(SELECT * FROM `sales` PIVOT (SUM(`amount`) FOR `quarter` IN ('Q1', 'Q2')) AS `p`)");
    CHECK(gen(sql, SQLDialect::BigQuery, kPg) == R"(SELECT * FROM `sales` PIVOT (SUM(`amount`) FOR `quarter` IN ('Q1', 'Q2')) AS `p`)");
    check_error(sql, kMsSql, kPg);
    check_error(sql, kPg, kPg);
    check_error(sql, SQLDialect::MySQL, kPg);
    check_error(sql, SQLDialect::SQLite, kPg);
}

TEST_CASE("PIVOT with aggregate aliases, several aggregates and aliases on the IN values") {
    const std::string sql = R"(SELECT * FROM sales s PIVOT (SUM(amount) AS total, MAX(amount) AS biggest FOR quarter IN ('Q1' AS q1, 'Q2' AS q2)) AS p WHERE x = 1)";
    CHECK(gen(sql, SQLDialect::SparkSQL, SQLDialect::SparkSQL) == R"(SELECT * FROM `sales` AS `s` PIVOT (SUM(`amount`) AS `total`, MAX(`amount`) AS `biggest` FOR `quarter` IN ('Q1' AS `q1`, 'Q2' AS `q2`)) AS `p` WHERE `x` = 1)");
    CHECK(gen(sql, SQLDialect::Databricks, SQLDialect::SparkSQL) == R"(SELECT * FROM `sales` AS `s` PIVOT (SUM(`amount`) AS `total`, MAX(`amount`) AS `biggest` FOR `quarter` IN ('Q1' AS `q1`, 'Q2' AS `q2`)) AS `p` WHERE `x` = 1)");
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::SparkSQL) == R"(SELECT * FROM "sales" "s" PIVOT (SUM("amount") AS "total", MAX("amount") AS "biggest" FOR "quarter" IN ('Q1' AS "q1", 'Q2' AS "q2")) "p" WHERE "x" = 1)");
    CHECK(gen(sql, SQLDialect::BigQuery, SQLDialect::SparkSQL) == R"(SELECT * FROM `sales` AS `s` PIVOT (SUM(`amount`) AS `total`, MAX(`amount`) AS `biggest` FOR `quarter` IN ('Q1' AS `q1`, 'Q2' AS `q2`)) AS `p` WHERE `x` = 1)");
    check_error(sql, SQLDialect::Snowflake, SQLDialect::SparkSQL);
    check_error(sql, kMsSql, SQLDialect::SparkSQL);
    check_error(sql, kPg, SQLDialect::SparkSQL);
}

TEST_CASE("PIVOT in SQL Server takes column names and needs a name for the result") {
    const std::string sql = R"(SELECT * FROM sales PIVOT (SUM(amount) FOR quarter IN ([Q1], [Q2])) AS p)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT * FROM [sales] PIVOT (SUM([amount]) FOR [quarter] IN ([Q1], [Q2])) AS [p])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, SQLDialect::Snowflake, kMsSql);
    check_error(sql, kPg, kMsSql);
}

TEST_CASE("PIVOT without a name for the result cannot be written for SQL Server") {
    const std::string sql = R"(SELECT * FROM sales PIVOT (SUM(amount) FOR quarter IN ('Q1')))";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT * FROM "sales" PIVOT (SUM("amount") FOR "quarter" IN ('Q1')))");
    check_error(sql, kMsSql, SQLDialect::Oracle);
    CHECK(gen(sql, SQLDialect::Snowflake, SQLDialect::Oracle) == R"(SELECT * FROM "sales" PIVOT (SUM("amount") FOR "quarter" IN ('Q1')))");
}

TEST_CASE("UNPIVOT with a value column, a name column and a column list") {
    const std::string sql = R"(SELECT * FROM t UNPIVOT (v FOR k IN (a, b, c)) AS u)";
    CHECK(gen(sql, kMsSql, kPg) == R"(SELECT * FROM [t] UNPIVOT ([v] FOR [k] IN ([a], [b], [c])) AS [u])");
    CHECK(gen(sql, SQLDialect::Oracle, kPg) == R"(SELECT * FROM "t" UNPIVOT ("v" FOR "k" IN ("a", "b", "c")) "u")");
    CHECK(gen(sql, SQLDialect::Snowflake, kPg) == R"(SELECT * FROM "t" UNPIVOT ("v" FOR "k" IN ("a", "b", "c")) AS "u")");
    CHECK(gen(sql, SQLDialect::SparkSQL, kPg) == R"(SELECT * FROM `t` UNPIVOT (`v` FOR `k` IN (`a`, `b`, `c`)) AS `u`)");
    CHECK(gen(sql, SQLDialect::BigQuery, kPg) == R"(SELECT * FROM `t` UNPIVOT (`v` FOR `k` IN (`a`, `b`, `c`)) AS `u`)");
    CHECK(gen(sql, SQLDialect::Databricks, kPg) == R"(SELECT * FROM `t` UNPIVOT (`v` FOR `k` IN (`a`, `b`, `c`)) AS `u`)");
    check_error(sql, kPg, kPg);
    check_error(sql, SQLDialect::MySQL, kPg);
}

TEST_CASE("UNPIVOT INCLUDE NULLS and aliases on the columns") {
    const std::string sql = R"(SELECT * FROM t UNPIVOT INCLUDE NULLS (v FOR k IN (a AS 'A', b AS 'B')) AS u)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT * FROM "t" UNPIVOT INCLUDE NULLS ("v" FOR "k" IN ("a" AS 'A', "b" AS 'B')) "u")");
    CHECK(gen(sql, SQLDialect::SparkSQL, SQLDialect::Oracle) == R"(SELECT * FROM `t` UNPIVOT INCLUDE NULLS (`v` FOR `k` IN (`a` AS `A`, `b` AS `B`)) AS `u`)");
    CHECK(gen(sql, SQLDialect::BigQuery, SQLDialect::Oracle) == R"(SELECT * FROM `t` UNPIVOT INCLUDE NULLS (`v` FOR `k` IN (`a` AS 'A', `b` AS 'B')) AS `u`)");
    CHECK(gen(sql, SQLDialect::Databricks, SQLDialect::Oracle) == R"(SELECT * FROM `t` UNPIVOT INCLUDE NULLS (`v` FOR `k` IN (`a` AS `A`, `b` AS `B`)) AS `u`)");
    check_error(sql, SQLDialect::Snowflake, SQLDialect::Oracle);
    check_error(sql, kMsSql, SQLDialect::Oracle);
    check_error(sql, kPg, SQLDialect::Oracle);
}

TEST_CASE("UNPIVOT EXCLUDE NULLS is what UNPIVOT does without it") {
    const std::string sql = R"(SELECT * FROM t UNPIVOT EXCLUDE NULLS (v FOR k IN (a, b)))";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) == R"(SELECT * FROM "t" UNPIVOT EXCLUDE NULLS ("v" FOR "k" IN ("a", "b")))");
    CHECK(gen(sql, SQLDialect::Snowflake, SQLDialect::Oracle) == R"(SELECT * FROM "t" UNPIVOT EXCLUDE NULLS ("v" FOR "k" IN ("a", "b")))");
    CHECK(gen(sql, SQLDialect::SparkSQL, SQLDialect::Oracle) == R"(SELECT * FROM `t` UNPIVOT EXCLUDE NULLS (`v` FOR `k` IN (`a`, `b`)))");
    check_error(sql, kMsSql, SQLDialect::Oracle);
}

TEST_CASE("PIVOT followed by a join") {
    const std::string sql = R"(SELECT * FROM sales PIVOT (SUM(amount) FOR quarter IN ('Q1')) AS p JOIN other o ON o.id = p.id)";
    CHECK(gen(sql, SQLDialect::Oracle, kPg) == R"(SELECT * FROM "sales" PIVOT (SUM("amount") FOR "quarter" IN ('Q1')) "p" INNER JOIN "other" "o" ON "o"."id" = "p"."id")");
    CHECK(gen(sql, SQLDialect::Snowflake, kPg) == R"(SELECT * FROM "sales" PIVOT (SUM("amount") FOR "quarter" IN ('Q1')) AS "p" INNER JOIN "other" AS "o" ON "o"."id" = "p"."id")");
}

// ---------------------------------------------------------------------------
// 4. ASOF JOIN
// ---------------------------------------------------------------------------

TEST_CASE("ASOF JOIN with equalities and one inequality") {
    const std::string sql = R"(SELECT * FROM t1 ASOF JOIN t2 ON t1.k = t2.k AND t1.ts >= t2.ts)";
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::DuckDB) == R"(SELECT * FROM "t1" ASOF JOIN "t2" ON "t1"."k" = "t2"."k" AND "t1"."ts" >= "t2"."ts")");
    CHECK(gen(sql, SQLDialect::ClickHouse, SQLDialect::DuckDB) == R"(SELECT * FROM `t1` ASOF JOIN `t2` ON `t1`.`k` = `t2`.`k` AND `t1`.`ts` >= `t2`.`ts`)");
    CHECK(gen(sql, SQLDialect::Snowflake, SQLDialect::DuckDB) == R"(SELECT * FROM "t1" ASOF JOIN "t2" MATCH_CONDITION ("t1"."ts" >= "t2"."ts") ON "t1"."k" = "t2"."k")");
    check_error(sql, kPg, SQLDialect::DuckDB);
    check_error(sql, SQLDialect::MySQL, SQLDialect::DuckDB);
    check_error(sql, kMsSql, SQLDialect::DuckDB);
}

TEST_CASE("ASOF LEFT JOIN") {
    const std::string sql = R"(SELECT * FROM t1 ASOF LEFT JOIN t2 ON t1.k = t2.k AND t1.ts >= t2.ts)";
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::DuckDB) == R"(SELECT * FROM "t1" ASOF LEFT JOIN "t2" ON "t1"."k" = "t2"."k" AND "t1"."ts" >= "t2"."ts")");
    CHECK(gen(sql, SQLDialect::ClickHouse, SQLDialect::DuckDB) == R"(SELECT * FROM `t1` ASOF LEFT JOIN `t2` ON `t1`.`k` = `t2`.`k` AND `t1`.`ts` >= `t2`.`ts`)");
    check_error(sql, SQLDialect::Snowflake, SQLDialect::DuckDB);
    check_error(sql, kPg, SQLDialect::DuckDB);
}

TEST_CASE("ASOF JOIN USING") {
    const std::string sql = R"(SELECT * FROM t1 ASOF JOIN t2 USING (k, ts))";
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::DuckDB) == R"(SELECT * FROM "t1" ASOF JOIN "t2" USING ("k", "ts"))");
    CHECK(gen(sql, SQLDialect::ClickHouse, SQLDialect::DuckDB) == R"(SELECT * FROM `t1` ASOF JOIN `t2` USING (`k`, `ts`))");
    check_error(sql, SQLDialect::Snowflake, SQLDialect::DuckDB);
    check_error(sql, SQLDialect::Oracle, SQLDialect::DuckDB);
}

TEST_CASE("Snowflake ASOF JOIN with MATCH_CONDITION") {
    const std::string sql = R"(SELECT * FROM t1 ASOF JOIN t2 MATCH_CONDITION (t1.ts >= t2.ts) ON t1.k = t2.k)";
    CHECK(gen(sql, SQLDialect::Snowflake, SQLDialect::Snowflake) == R"(SELECT * FROM "t1" ASOF JOIN "t2" MATCH_CONDITION ("t1"."ts" >= "t2"."ts") ON "t1"."k" = "t2"."k")");
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::Snowflake) == R"(SELECT * FROM "t1" ASOF JOIN "t2" ON "t1"."k" = "t2"."k" AND "t1"."ts" >= "t2"."ts")");
    CHECK(gen(sql, SQLDialect::ClickHouse, SQLDialect::Snowflake) == R"(SELECT * FROM `t1` ASOF JOIN `t2` ON `t1`.`k` = `t2`.`k` AND `t1`.`ts` >= `t2`.`ts`)");
    check_error(sql, kPg, SQLDialect::Snowflake);
    check_error(sql, kMsSql, SQLDialect::Snowflake);
}

TEST_CASE("ASOF JOIN with MATCH_CONDITION and no ON") {
    const std::string sql = R"(SELECT * FROM t1 ASOF JOIN t2 MATCH_CONDITION (t1.ts > t2.ts))";
    CHECK(gen(sql, SQLDialect::Snowflake, SQLDialect::Snowflake) == R"(SELECT * FROM "t1" ASOF JOIN "t2" MATCH_CONDITION ("t1"."ts" > "t2"."ts"))");
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::Snowflake) == R"(SELECT * FROM "t1" ASOF JOIN "t2" ON "t1"."ts" > "t2"."ts")");
    check_error(sql, kPg, SQLDialect::Snowflake);
}

TEST_CASE("ASOF JOIN with more than one inequality or another condition stays out of Snowflake") {
    const std::string sql = R"(SELECT * FROM t1 ASOF JOIN t2 ON t1.ts >= t2.ts AND t1.ts < t2.end_ts)";
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::DuckDB) == R"(SELECT * FROM "t1" ASOF JOIN "t2" ON "t1"."ts" >= "t2"."ts" AND "t1"."ts" < "t2"."end_ts")");
    CHECK(gen(sql, SQLDialect::ClickHouse, SQLDialect::DuckDB) == R"(SELECT * FROM `t1` ASOF JOIN `t2` ON `t1`.`ts` >= `t2`.`ts` AND `t1`.`ts` < `t2`.`end_ts`)");
    check_error(sql, SQLDialect::Snowflake, SQLDialect::DuckDB);
}

TEST_CASE("ASOF JOIN whose condition has an OR is not turned into MATCH_CONDITION") {
    const std::string sql = R"(SELECT * FROM t1 ASOF JOIN t2 ON t1.k = t2.k OR t1.ts >= t2.ts)";
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::DuckDB) == R"(SELECT * FROM "t1" ASOF JOIN "t2" ON "t1"."k" = "t2"."k" OR "t1"."ts" >= "t2"."ts")");
    check_error(sql, SQLDialect::Snowflake, SQLDialect::DuckDB);
}

TEST_CASE("ASOF JOIN without an inequality has no MATCH_CONDITION to become") {
    const std::string sql = R"(SELECT * FROM t1 ASOF JOIN t2 ON t1.k = t2.k)";
    CHECK(gen(sql, SQLDialect::DuckDB, SQLDialect::DuckDB) == R"(SELECT * FROM "t1" ASOF JOIN "t2" ON "t1"."k" = "t2"."k")");
    CHECK(gen(sql, SQLDialect::ClickHouse, SQLDialect::DuckDB) == R"(SELECT * FROM `t1` ASOF JOIN `t2` ON `t1`.`k` = `t2`.`k`)");
    check_error(sql, SQLDialect::Snowflake, SQLDialect::DuckDB);
}


// ---------------------------------------------------------------------------
// 5. SQLite runs the statement libglot wrote and a hand written query
// ---------------------------------------------------------------------------

TEST_CASE("CONNECT BY and JSON paths give the same rows in SQLite") {
    struct Row {
        char mode;              // q: rows compared sorted, o: in order
        std::string input;
        SQLDialect source;
        std::string reference;  // runs in SQLite as it is
    };
    const std::string tree =
        "WITH RECURSIVE r(id, parent, name, lvl) AS (SELECT id, parent, name, 1 FROM h WHERE %s "
        "UNION ALL SELECT h.id, h.parent, h.name, r.lvl + 1 FROM h JOIN r ON h.parent = r.id) ";
    auto tree_from = [&](const std::string& start) {
        std::string s = tree;
        s.replace(s.find("%s"), 2, start);
        return s;
    };
    const auto kOra = SQLDialect::Oracle;
    const std::vector<Row> cases = {
        {'q', "SELECT id, name, LEVEL FROM h START WITH parent IS NULL CONNECT BY PRIOR id = parent", kOra,
              tree_from("parent IS NULL") + "SELECT id, name, lvl FROM r"},
        {'o', "SELECT id, LEVEL FROM h WHERE id > 2 START WITH id = 1 CONNECT BY parent = PRIOR id ORDER BY id", kOra,
              tree_from("id = 1") + "SELECT id, lvl FROM r WHERE id > 2 ORDER BY id"},
        {'q', "SELECT * FROM h CONNECT BY PRIOR id = parent", kOra,
              "WITH RECURSIVE r(id, parent, name) AS (SELECT id, parent, name FROM h UNION ALL "
              "SELECT h.id, h.parent, h.name FROM h JOIN r ON h.parent = r.id) SELECT * FROM r"},
        {'q', "SELECT e.name FROM h e START WITH e.parent IS NULL CONNECT BY PRIOR e.id = e.parent", kOra,
              tree_from("parent IS NULL") + "SELECT name FROM r"},
        {'q', "SELECT name, COUNT(*) FROM h START WITH parent IS NULL CONNECT BY PRIOR id = parent GROUP BY name", kOra,
              tree_from("parent IS NULL") + "SELECT name, COUNT(*) FROM r GROUP BY name"},
        // JSON: PostgreSQL forms
        {'q', "SELECT id, doc -> 'a' FROM j", kPg, "SELECT id, doc -> '$.a' FROM j"},
        {'q', "SELECT id, doc -> 'b' -> 'c' -> 2 -> 'd' FROM j", kPg, "SELECT id, doc -> '$.b.c[2].d' FROM j"},
        {'q', "SELECT id, doc ->> 'n' FROM j WHERE doc ->> 'a' = 'x'", kPg,
              "SELECT id, json_extract(doc, '$.n') FROM j WHERE json_extract(doc, '$.a') = 'x'"},
        {'q', "SELECT id, doc #>> '{arr,1}' FROM j", kPg, "SELECT id, json_extract(doc, '$.arr[1]') FROM j"},
        {'q', "SELECT id, doc #> '{arr,1}', doc #> '{b,c,2,d}' FROM j", kPg,
              "SELECT id, doc -> '$.arr[1]', doc -> '$.b.c[2].d' FROM j"},
        {'q', "SELECT id, doc -> 'x y' -> 'z' FROM j", kPg, "SELECT id, doc -> '$.\"x y\".z' FROM j"},
        {'q', "SELECT id, doc -> 'arr' -> 1 ->> 0 FROM j", kPg, "SELECT id, doc -> '$.arr[1]' ->> '$[0]' FROM j"},
        // MySQL forms
        {'q', "SELECT id, JSON_UNQUOTE(JSON_EXTRACT(doc, '$.b.c[0]')) FROM j", SQLDialect::MySQL,
              "SELECT id, json_extract(doc, '$.b.c[0]') FROM j"},
        {'q', "SELECT id, JSON_EXTRACT(doc, '$.arr[2]'), doc -> '$.b', doc ->> '$.a' FROM j", SQLDialect::MySQL,
              "SELECT id, doc -> '$.arr[2]', doc -> '$.b', doc ->> '$.a' FROM j"},
        // other databases that read the same JSON
        {'q', "SELECT id, JSON_QUERY(doc, '$.b.c') FROM j", SQLDialect::BigQuery, "SELECT id, doc -> '$.b.c' FROM j"},
        {'q', "SELECT id, doc:b.c[0], doc:a FROM j", SQLDialect::Snowflake, "SELECT id, doc -> '$.b.c[0]', doc -> '$.a' FROM j"},
        {'q', "SELECT id, json_extract(doc, '$.b.c[1]'), doc ->> 'a' FROM j", SQLDialect::SQLite,
              "SELECT id, json_extract(doc, '$.b.c[1]'), doc ->> '$.a' FROM j"},
    };
    const char* path = "/tmp/big_features_cases.tsv";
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
    const char* script = std::getenv("BIG_FEATURES_CHECK");
    std::string command = std::string("python3 ") + (script ? script : BIG_FEATURES_CHECK_DEFAULT) + " " + path + " 2>&1";
    FILE* pipe = popen(command.c_str(), "r");
    REQUIRE(pipe != nullptr);
    std::string output;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) output += buffer;
    const int status = pclose(pipe);
    INFO(output);
    CHECK(status == 0);
}
