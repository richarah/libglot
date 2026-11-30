#include <catch2/catch_test_macros.hpp>
#include <libglot/sql/parser.h>
#include <libglot/sql/generator.h>
#include <libglot/util/arena.h>
#include <string>

using namespace libglot::sql;

namespace {

SelectStmt* parse_select(libglot::Arena& arena, const std::string& sql, SQLDialect dialect = SQLDialect::PostgreSQL) {
    SQLParser parser(arena, sql, dialect);
    auto* node = parser.parse_top_level();
    REQUIRE(node != nullptr);
    REQUIRE(node->type == SQLNodeKind::SELECT_STMT);
    return static_cast<SelectStmt*>(node);
}

std::string gen(const std::string& sql, SQLDialect target = SQLDialect::PostgreSQL, SQLDialect source = SQLDialect::PostgreSQL) {
    libglot::Arena arena;
    SQLParser parser(arena, sql, source);
    auto* ast = parser.parse_top_level();
    SQLGenerator generator(target);
    return generator.generate(ast);
}

/// The one CUBE item of a GROUP BY clause
CubeClause* group_item(libglot::Arena& arena, const std::string& clause, SQLDialect dialect = SQLDialect::PostgreSQL) {
    auto* select = parse_select(arena, "SELECT 1 FROM t GROUP BY " + clause, dialect);
    REQUIRE(select->group_by.size() == 1);
    REQUIRE(select->group_by[0]->type == SQLNodeKind::CUBE_CLAUSE);
    return static_cast<CubeClause*>(select->group_by[0]);
}

}  // namespace

TEST_CASE("CUBE - Single column", "[sql][cube]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "CUBE (region)");
    REQUIRE(item->expressions.size() == 1);
}

TEST_CASE("CUBE - Two columns all combinations", "[sql][cube]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "CUBE (region, product)");
    REQUIRE(item->expressions.size() == 2);
}

TEST_CASE("CUBE - Three columns", "[sql][cube]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "CUBE (year, month, day)");
    REQUIRE(item->expressions.size() == 3);
}

TEST_CASE("CUBE - With function expressions", "[sql][cube]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "CUBE (YEAR(date), QUARTER(date))");
    REQUIRE(item->expressions.size() == 2);
}

TEST_CASE("CUBE - Four columns", "[sql][cube]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "CUBE (country, region, city, store)");
    REQUIRE(item->expressions.size() == 4);
}

TEST_CASE("CUBE - Generator output", "[sql][cube][generator]") {
    const std::string sql = "SELECT region, product, SUM(sales) FROM orders GROUP BY CUBE (region, product)";
    CHECK(gen(sql) == R"(SELECT "region", "product", SUM("sales") FROM "orders" GROUP BY CUBE("region", "product"))");
    CHECK(gen(sql, SQLDialect::Oracle) == R"(SELECT "region", "product", SUM("sales") FROM "orders" GROUP BY CUBE("region", "product"))");
    CHECK(gen(sql, SQLDialect::SQLServer) == R"(SELECT [region], [product], SUM([sales]) FROM [orders] GROUP BY CUBE([region], [product]))");
    // MySQL and SQLite have no CUBE: an error, not a plain GROUP BY
    CHECK_THROWS_AS(gen(sql, SQLDialect::MySQL), GenerateError);
    CHECK_THROWS_AS(gen(sql, SQLDialect::SQLite), GenerateError);
}

TEST_CASE("CUBE - In complete SELECT", "[sql][cube][complete]") {
    libglot::Arena arena;
    auto* select = parse_select(arena, R"(
        SELECT region, product, SUM(sales)
        FROM orders
        GROUP BY CUBE (region, product)
    )");
    REQUIRE(select->group_by.size() == 1);
    CHECK(select->group_by[0]->type == SQLNodeKind::CUBE_CLAUSE);
    CHECK(select->columns.size() == 3);
}

TEST_CASE("CUBE - With HAVING clause", "[sql][cube]") {
    const std::string sql = "SELECT region, SUM(sales) FROM orders GROUP BY CUBE (region) HAVING SUM(sales) > 1000";
    CHECK(gen(sql) == R"(SELECT "region", SUM("sales") FROM "orders" GROUP BY CUBE("region") HAVING SUM("sales") > 1000)");
}

TEST_CASE("CUBE - With ORDER BY", "[sql][cube]") {
    const std::string sql = "SELECT year, month, SUM(revenue) FROM sales GROUP BY CUBE (year, month) ORDER BY year, month";
    CHECK(gen(sql) == R"(SELECT "year", "month", SUM("revenue") FROM "sales" GROUP BY CUBE("year", "month") ORDER BY "year", "month")");
}

TEST_CASE("CUBE - Five dimensions", "[sql][cube]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "CUBE (a, b, c, d, e)");
    REQUIRE(item->expressions.size() == 5);
}

TEST_CASE("CUBE - PostgreSQL dialect", "[sql][cube][dialect]") {
    const std::string sql = "SELECT category, subcategory, COUNT(*) FROM products GROUP BY CUBE (category, subcategory)";
    CHECK(gen(sql, SQLDialect::PostgreSQL, SQLDialect::PostgreSQL) ==
          R"(SELECT "category", "subcategory", COUNT(*) FROM "products" GROUP BY CUBE("category", "subcategory"))");
}

TEST_CASE("CUBE - Oracle dialect", "[sql][cube][dialect]") {
    const std::string sql = "SELECT department_id, job_id, SUM(salary) FROM employees GROUP BY CUBE (department_id, job_id)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) ==
          R"(SELECT "department_id", "job_id", SUM("salary") FROM "employees" GROUP BY CUBE("department_id", "job_id"))");
}

TEST_CASE("CUBE - SQL Server dialect", "[sql][cube][dialect]") {
    const std::string sql = "SELECT Year, Quarter, SUM(SalesAmount) FROM Sales GROUP BY CUBE (Year, Quarter)";
    CHECK(gen(sql, SQLDialect::SQLServer, SQLDialect::SQLServer) ==
          R"(SELECT [Year], [Quarter], SUM([SalesAmount]) FROM [Sales] GROUP BY CUBE([Year], [Quarter]))");
}

TEST_CASE("CUBE - With aggregate functions", "[sql][cube]") {
    const std::string sql = "SELECT region, product, SUM(quantity) AS total_qty, AVG(price) AS avg_price, COUNT(*) AS count FROM orders GROUP BY CUBE (region, product)";
    CHECK(gen(sql) == R"(SELECT "region", "product", SUM("quantity") AS "total_qty", AVG("price") AS "avg_price", COUNT(*) AS "count" FROM "orders" GROUP BY CUBE("region", "product"))");
}

TEST_CASE("CUBE - With CASE expression", "[sql][cube]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "CUBE (CASE WHEN status = 'active' THEN 1 ELSE 0 END, category)");
    REQUIRE(item->expressions.size() == 2);
    CHECK(item->expressions[0]->type == SQLNodeKind::CASE_EXPR);
}

TEST_CASE("CUBE - Nested with ROLLUP compatibility", "[sql][cube]") {
    // CUBE can sit beside plain columns in one GROUP BY
    libglot::Arena arena;
    auto* select = parse_select(arena, "SELECT year, quarter, month, SUM(sales) FROM revenue GROUP BY year, CUBE (quarter, month)");
    REQUIRE(select->group_by.size() == 2);
    CHECK(select->group_by[0]->type == SQLNodeKind::COLUMN);
    CHECK(select->group_by[1]->type == SQLNodeKind::CUBE_CLAUSE);
    CHECK(gen("SELECT year, quarter, month, SUM(sales) FROM revenue GROUP BY year, CUBE (quarter, month)") ==
          R"(SELECT "year", "quarter", "month", SUM("sales") FROM "revenue" GROUP BY "year", CUBE("quarter", "month"))");
}
