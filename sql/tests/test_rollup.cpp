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

/// The one ROLLUP item of a GROUP BY clause
RollupClause* group_item(libglot::Arena& arena, const std::string& clause, SQLDialect dialect = SQLDialect::PostgreSQL) {
    auto* select = parse_select(arena, "SELECT 1 FROM t GROUP BY " + clause, dialect);
    REQUIRE(select->group_by.size() == 1);
    REQUIRE(select->group_by[0]->type == SQLNodeKind::ROLLUP_CLAUSE);
    return static_cast<RollupClause*>(select->group_by[0]);
}

}  // namespace

TEST_CASE("ROLLUP - Single column", "[sql][rollup]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "ROLLUP (region)");
    REQUIRE(item->expressions.size() == 1);
}

TEST_CASE("ROLLUP - Two columns", "[sql][rollup]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "ROLLUP (region, product)");
    REQUIRE(item->expressions.size() == 2);
}

TEST_CASE("ROLLUP - Three columns hierarchical", "[sql][rollup]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "ROLLUP (year, month, day)");
    REQUIRE(item->expressions.size() == 3);
}

TEST_CASE("ROLLUP - With function expressions", "[sql][rollup]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "ROLLUP (YEAR(date), MONTH(date))");
    REQUIRE(item->expressions.size() == 2);
}

TEST_CASE("ROLLUP - Four level hierarchy", "[sql][rollup]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "ROLLUP (country, region, city, store)");
    REQUIRE(item->expressions.size() == 4);
}

TEST_CASE("ROLLUP - Generator output", "[sql][rollup][generator]") {
    const std::string sql = "SELECT region, product, SUM(sales) FROM orders GROUP BY ROLLUP (region, product)";
    CHECK(gen(sql) == R"(SELECT "region", "product", SUM("sales") FROM "orders" GROUP BY ROLLUP("region", "product"))");
    CHECK(gen(sql, SQLDialect::Oracle) == R"(SELECT "region", "product", SUM("sales") FROM "orders" GROUP BY ROLLUP("region", "product"))");
    CHECK(gen(sql, SQLDialect::SQLServer) == R"(SELECT [region], [product], SUM([sales]) FROM [orders] GROUP BY ROLLUP([region], [product]))");
    // MySQL writes ROLLUP as WITH ROLLUP, and SQLite has none
    CHECK(gen(sql, SQLDialect::MySQL) == R"(SELECT `region`, `product`, SUM(`sales`) FROM `orders` GROUP BY `region`, `product` WITH ROLLUP)");
    CHECK_THROWS_AS(gen(sql, SQLDialect::SQLite), GenerateError);
}

TEST_CASE("ROLLUP - In complete SELECT", "[sql][rollup][complete]") {
    libglot::Arena arena;
    auto* select = parse_select(arena, R"(
        SELECT region, product, SUM(sales)
        FROM orders
        GROUP BY ROLLUP (region, product)
    )");
    REQUIRE(select->group_by.size() == 1);
    CHECK(select->group_by[0]->type == SQLNodeKind::ROLLUP_CLAUSE);
    CHECK(select->columns.size() == 3);
}

TEST_CASE("ROLLUP - With HAVING clause", "[sql][rollup]") {
    const std::string sql = "SELECT region, SUM(sales) FROM orders GROUP BY ROLLUP (region) HAVING SUM(sales) > 1000";
    CHECK(gen(sql) == R"(SELECT "region", SUM("sales") FROM "orders" GROUP BY ROLLUP("region") HAVING SUM("sales") > 1000)");
}

TEST_CASE("ROLLUP - With ORDER BY", "[sql][rollup]") {
    const std::string sql = "SELECT year, month, SUM(revenue) FROM sales GROUP BY ROLLUP (year, month) ORDER BY year, month";
    CHECK(gen(sql) == R"(SELECT "year", "month", SUM("revenue") FROM "sales" GROUP BY ROLLUP("year", "month") ORDER BY "year", "month")");
}

TEST_CASE("ROLLUP - Five columns deep", "[sql][rollup]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "ROLLUP (a, b, c, d, e)");
    REQUIRE(item->expressions.size() == 5);
}

TEST_CASE("ROLLUP - PostgreSQL dialect", "[sql][rollup][dialect]") {
    const std::string sql = "SELECT category, subcategory, COUNT(*) FROM products GROUP BY ROLLUP (category, subcategory)";
    CHECK(gen(sql, SQLDialect::PostgreSQL, SQLDialect::PostgreSQL) ==
          R"(SELECT "category", "subcategory", COUNT(*) FROM "products" GROUP BY ROLLUP("category", "subcategory"))");
}

TEST_CASE("ROLLUP - Oracle dialect", "[sql][rollup][dialect]") {
    const std::string sql = "SELECT department_id, job_id, SUM(salary) FROM employees GROUP BY ROLLUP (department_id, job_id)";
    CHECK(gen(sql, SQLDialect::Oracle, SQLDialect::Oracle) ==
          R"(SELECT "department_id", "job_id", SUM("salary") FROM "employees" GROUP BY ROLLUP("department_id", "job_id"))");
}

TEST_CASE("ROLLUP - SQL Server dialect", "[sql][rollup][dialect]") {
    const std::string sql = "SELECT Year, Quarter, SUM(SalesAmount) FROM Sales GROUP BY ROLLUP (Year, Quarter)";
    CHECK(gen(sql, SQLDialect::SQLServer, SQLDialect::SQLServer) ==
          R"(SELECT [Year], [Quarter], SUM([SalesAmount]) FROM [Sales] GROUP BY ROLLUP([Year], [Quarter]))");
}

TEST_CASE("ROLLUP - With CASE expression", "[sql][rollup]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "ROLLUP (CASE WHEN amount > 100 THEN 'High' ELSE 'Low' END, region)");
    REQUIRE(item->expressions.size() == 2);
    CHECK(item->expressions[0]->type == SQLNodeKind::CASE_EXPR);
}

TEST_CASE("ROLLUP - With EXTRACT function", "[sql][rollup]") {
    libglot::Arena arena;
    auto* item = group_item(arena, "ROLLUP (EXTRACT(YEAR FROM order_date), EXTRACT(MONTH FROM order_date))");
    REQUIRE(item->expressions.size() == 2);
}
