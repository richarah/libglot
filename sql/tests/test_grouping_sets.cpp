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

/// The one GROUPING SETS item of GROUP BY clause
GroupingSets* grouping_sets(libglot::Arena& arena, const std::string& clause, SQLDialect dialect = SQLDialect::PostgreSQL) {
    auto* select = parse_select(arena, "SELECT 1 FROM t GROUP BY " + clause, dialect);
    REQUIRE(select->group_by.size() == 1);
    REQUIRE(select->group_by[0]->type == SQLNodeKind::GROUPING_SETS);
    return static_cast<GroupingSets*>(select->group_by[0]);
}

}  // namespace

TEST_CASE("GROUPING SETS - Basic single grouping set", "[sql][grouping_sets]") {
    libglot::Arena arena;
    auto* sets = grouping_sets(arena, "GROUPING SETS ((region), (product))");
    REQUIRE(sets->sets.size() == 2);
    REQUIRE(sets->sets[0].size() == 1);
    REQUIRE(sets->sets[1].size() == 1);
}

TEST_CASE("GROUPING SETS - Multiple columns in set", "[sql][grouping_sets]") {
    libglot::Arena arena;
    auto* sets = grouping_sets(arena, "GROUPING SETS ((region, product), (region), ())");
    REQUIRE(sets->sets.size() == 3);
    REQUIRE(sets->sets[0].size() == 2);
    REQUIRE(sets->sets[1].size() == 1);
    REQUIRE(sets->sets[2].size() == 0);
    // the empty set is the grand total
}

TEST_CASE("GROUPING SETS - Empty set for grand total", "[sql][grouping_sets]") {
    libglot::Arena arena;
    auto* sets = grouping_sets(arena, "GROUPING SETS ((year, month), ())");
    REQUIRE(sets->sets.size() == 2);
    REQUIRE(sets->sets[0].size() == 2);
    REQUIRE(sets->sets[1].size() == 0);
}

TEST_CASE("GROUPING SETS - Complex with expressions", "[sql][grouping_sets]") {
    libglot::Arena arena;
    auto* sets = grouping_sets(arena, "GROUPING SETS ((YEAR(date), MONTH(date)), (region))");
    REQUIRE(sets->sets.size() == 2);
    REQUIRE(sets->sets[0].size() == 2);
    REQUIRE(sets->sets[1].size() == 1);
    REQUIRE(sets->sets[0][0]->type == SQLNodeKind::FUNCTION_CALL);
    REQUIRE(sets->sets[0][1]->type == SQLNodeKind::FUNCTION_CALL);
}

TEST_CASE("GROUPING SETS - Single set", "[sql][grouping_sets]") {
    libglot::Arena arena;
    auto* sets = grouping_sets(arena, "GROUPING SETS ((a, b, c))");
    REQUIRE(sets->sets.size() == 1);
    REQUIRE(sets->sets[0].size() == 3);
}

TEST_CASE("GROUPING SETS - Generator output", "[sql][grouping_sets][generator]") {
    const std::string sql = "SELECT region, product, SUM(sales) FROM orders GROUP BY GROUPING SETS ((region, product), (region), ())";
    const std::string expected = R"(SELECT "region", "product", SUM("sales") FROM "orders" GROUP BY GROUPING SETS (("region", "product"), ("region"), ()))";
    CHECK(gen(sql) == expected);
    CHECK(gen(sql, SQLDialect::SQLServer, SQLDialect::SQLServer) ==
          R"(SELECT [region], [product], SUM([sales]) FROM [orders] GROUP BY GROUPING SETS (([region], [product]), ([region]), ()))");
    CHECK(gen(sql, SQLDialect::Oracle) == R"(SELECT "region", "product", SUM("sales") FROM "orders" GROUP BY GROUPING SETS (("region", "product"), ("region"), ()))");
    // MySQL and SQLite have no GROUPING SETS: an error, not a query without it
    CHECK_THROWS_AS(gen(sql, SQLDialect::MySQL), GenerateError);
    CHECK_THROWS_AS(gen(sql, SQLDialect::SQLite), GenerateError);
}

TEST_CASE("GROUPING SETS - All single column sets", "[sql][grouping_sets]") {
    libglot::Arena arena;
    auto* sets = grouping_sets(arena, "GROUPING SETS ((a), (b), (c))");
    REQUIRE(sets->sets.size() == 3);
    REQUIRE(sets->sets[0].size() == 1);
    REQUIRE(sets->sets[1].size() == 1);
    REQUIRE(sets->sets[2].size() == 1);
}

TEST_CASE("GROUPING SETS - Nested in complete query", "[sql][grouping_sets][complete]") {
    libglot::Arena arena;
    auto* select = parse_select(arena, R"(
        SELECT region, product, SUM(sales) AS total
        FROM orders
        WHERE year = 2024
        GROUP BY GROUPING SETS ((region, product), (region), ())
        HAVING SUM(sales) > 100
        ORDER BY region
    )");
    REQUIRE(select->group_by.size() == 1);
    REQUIRE(select->group_by[0]->type == SQLNodeKind::GROUPING_SETS);
    CHECK(select->where != nullptr);
    CHECK(select->having != nullptr);
    CHECK(select->order_by.size() == 1);
    CHECK(gen(R"(SELECT region, SUM(sales) FROM orders WHERE year = 2024 GROUP BY GROUPING SETS ((region), ()) HAVING SUM(sales) > 100 ORDER BY region)") ==
          R"(SELECT "region", SUM("sales") FROM "orders" WHERE "year" = 2024 GROUP BY GROUPING SETS (("region"), ()) HAVING SUM("sales") > 100 ORDER BY "region")");
}

TEST_CASE("GROUPING SETS - Four sets with mixed sizes", "[sql][grouping_sets]") {
    libglot::Arena arena;
    auto* sets = grouping_sets(arena, "GROUPING SETS ((a, b, c), (a, b), (a), ())");
    REQUIRE(sets->sets.size() == 4);
    REQUIRE(sets->sets[0].size() == 3);
    REQUIRE(sets->sets[1].size() == 2);
    REQUIRE(sets->sets[2].size() == 1);
    REQUIRE(sets->sets[3].size() == 0);
}

TEST_CASE("GROUPING SETS - With CASE expressions", "[sql][grouping_sets]") {
    libglot::Arena arena;
    auto* sets = grouping_sets(arena, "GROUPING SETS ((CASE WHEN x > 10 THEN 1 ELSE 0 END), (y))");
    REQUIRE(sets->sets.size() == 2);
    REQUIRE(sets->sets[0].size() == 1);
    REQUIRE(sets->sets[1].size() == 1);
    REQUIRE(sets->sets[0][0]->type == SQLNodeKind::CASE_EXPR);
}

