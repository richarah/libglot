#include <catch2/catch_test_macros.hpp>
#include <libglot/sql/parser.h>
#include <libglot/sql/generator.h>
#include <libglot/util/arena.h>
#include <string>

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

/// The first selected item, which must be a JSON access
JsonExpr* first_json(libglot::Arena& arena, const std::string& sql, SQLDialect source) {
    SQLParser parser(arena, sql, source);
    auto* node = parser.parse_top_level();
    REQUIRE(node != nullptr);
    REQUIRE(node->type == SQLNodeKind::SELECT_STMT);
    auto* select = static_cast<SelectStmt*>(node);
    REQUIRE_FALSE(select->columns.empty());
    SQLNode* item = select->columns[0];
    if (item->type == SQLNodeKind::ALIAS) item = static_cast<Alias*>(item)->expr;
    REQUIRE(item->type == SQLNodeKind::JSON_EXPR);
    return static_cast<JsonExpr*>(item);
}

constexpr auto kMsSql = SQLDialect::SQLServer;
constexpr auto kPg = SQLDialect::PostgreSQL;

}  // namespace

// JSON path expressions: a path of keys and indexes is written in each database's own form,
// anything else (wildcard, filter, slice, lax or strict) stays in the database that wrote it.


TEST_CASE("JSON_PATH - Basic path expression", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$.name') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK_FALSE(json->verbatim());
    REQUIRE(json->steps.size() == 1);
    CHECK(json->steps[0].key == "name");
    CHECK(json->result == JsonExpr::Result::JsonComposite);
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$.name') FROM [t])");
    CHECK(gen(sql, SQLDialect::Oracle, kMsSql) == R"(SELECT JSON_QUERY("data", '$.name') FROM "t")");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - Array index access", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$.items[0]') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    REQUIRE(json->steps.size() == 2);
    CHECK(json->steps[1].kind == JsonStep::Kind::Index);
    CHECK(json->steps[1].index == 0);
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$.items[0]') FROM [t])");
    CHECK(gen(sql, SQLDialect::Oracle, kMsSql) == R"(SELECT JSON_QUERY("data", '$.items[0]') FROM "t")");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - Nested property access", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$.store.book[0].title') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    REQUIRE(json->steps.size() == 4);
    CHECK(json->steps[0].key == "store");
    CHECK(json->steps[3].key == "title");
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$.store.book[0].title') FROM [t])");
    CHECK(gen(sql, SQLDialect::Oracle, kMsSql) == R"(SELECT JSON_QUERY("data", '$.store.book[0].title') FROM "t")");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - STRICT mode", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, 'strict $.price') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK(json->verbatim());
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], 'strict $.price') FROM [t])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - LAX mode explicit", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, 'lax $.total') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK(json->verbatim());
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], 'lax $.total') FROM [t])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - Generator output", "[sql][json_path][generator]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, 'strict $.name') FROM t)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], 'strict $.name') FROM [t])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, kPg, kMsSql);
}

TEST_CASE("JSON_PATH - In SELECT statement", "[sql][json_path][complete]") {
    const std::string sql = R"(SELECT id, JSON_QUERY(metadata, '$.author') AS author, JSON_QUERY(metadata, '$.tags[0]') AS first_tag FROM documents)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT [id], JSON_QUERY([metadata], '$.author') AS [author], JSON_QUERY([metadata], '$.tags[0]') AS [first_tag] FROM [documents])");
    CHECK(gen(sql, SQLDialect::Oracle, kMsSql) == R"(SELECT "id", JSON_QUERY("metadata", '$.author') AS "author", JSON_QUERY("metadata", '$.tags[0]') AS "first_tag" FROM "documents")");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - JSON_VALUE function", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_VALUE(data, '$.price') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK(json->result == JsonExpr::Result::TextScalar);
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_VALUE([data], '$.price') FROM [t])");
    CHECK(gen(sql, SQLDialect::Oracle, kMsSql) == R"(SELECT JSON_VALUE("data", '$.price') FROM "t")");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - Wildcard in path", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$.items[*].name') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK(json->verbatim());
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$.items[*].name') FROM [t])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - Recursive descent", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$..price') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK(json->verbatim());
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$..price') FROM [t])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - Filter expression", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$.books[?(@.price < 10)]') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK(json->verbatim());
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$.books[?(@.price < 10)]') FROM [t])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - Multiple array indices", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$.matrix[0][1]') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    REQUIRE(json->steps.size() == 3);
    CHECK(json->steps[2].index == 1);
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$.matrix[0][1]') FROM [t])");
    CHECK(gen(sql, SQLDialect::Oracle, kMsSql) == R"(SELECT JSON_QUERY("data", '$.matrix[0][1]') FROM "t")");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - Property with special characters", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$."property-name"') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    REQUIRE(json->steps.size() == 1);
    CHECK(json->steps[0].key == "property-name");
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$."property-name"') FROM [t])");
    CHECK(gen(sql, SQLDialect::Oracle, kMsSql) == R"(SELECT JSON_QUERY("data", '$."property-name"') FROM "t")");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - In WHERE clause", "[sql][json_path][complete]") {
    const std::string sql = R"(SELECT * FROM products WHERE JSON_VALUE(attributes, '$.color') = 'red')";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT * FROM [products] WHERE JSON_VALUE([attributes], '$.color') = 'red')");
    CHECK(gen(sql, SQLDialect::Oracle, kMsSql) == R"(SELECT * FROM "products" WHERE JSON_VALUE("attributes", '$.color') = 'red')");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - PostgreSQL dialect", "[sql][json_path][dialect]") {
    const std::string sql = R"(SELECT data->'store'->'book'->0->'title' AS title FROM documents)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kPg);
    REQUIRE(json->steps.size() == 4);
    CHECK(json->steps[2].index == 0);
    CHECK(gen(sql, kPg, kPg) == R"(SELECT "data" -> 'store' -> 'book' -> 0 -> 'title' AS "title" FROM "documents")");
    CHECK(gen(sql, SQLDialect::MySQL, kPg) == R"(SELECT `data` -> '$.store.book[0].title' AS `title` FROM `documents`)");
    CHECK(gen(sql, SQLDialect::SQLite, kPg) == R"(SELECT "data" -> '$.store.book[0].title' AS "title" FROM "documents")");
    CHECK(gen(sql, SQLDialect::Snowflake, kPg) == R"(SELECT "data":store.book[0].title AS "title" FROM "documents")");
    check_error(sql, kMsSql, kPg);
}

TEST_CASE("JSON_PATH - SQL Server dialect", "[sql][json_path][dialect]") {
    const std::string sql = R"(SELECT JSON_VALUE(Info, '$.Customer.Name') AS CustomerName, JSON_QUERY(Info, '$.Customer.Address') AS CustomerAddress FROM Orders)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK(json->steps.size() == 2);
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_VALUE([Info], '$.Customer.Name') AS [CustomerName], JSON_QUERY([Info], '$.Customer.Address') AS [CustomerAddress] FROM [Orders])");
    CHECK(gen(sql, SQLDialect::Oracle, kMsSql) == R"(SELECT JSON_VALUE("Info", '$.Customer.Name') AS "CustomerName", JSON_QUERY("Info", '$.Customer.Address') AS "CustomerAddress" FROM "Orders")");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - MySQL dialect", "[sql][json_path][dialect]") {
    const std::string sql = R"(SELECT id, JSON_EXTRACT(data, '$.name') AS name, JSON_UNQUOTE(JSON_EXTRACT(data, '$.email')) AS email FROM users)";
    CHECK(gen(sql, SQLDialect::MySQL, SQLDialect::MySQL) == R"(SELECT `id`, JSON_EXTRACT(`data`, '$.name') AS `name`, JSON_UNQUOTE(JSON_EXTRACT(`data`, '$.email')) AS `email` FROM `users`)");
    CHECK(gen(sql, SQLDialect::MariaDB, SQLDialect::MySQL) == R"(SELECT `id`, JSON_EXTRACT(`data`, '$.name') AS `name`, JSON_UNQUOTE(JSON_EXTRACT(`data`, '$.email')) AS `email` FROM `users`)");
    CHECK(gen(sql, kPg, SQLDialect::MySQL) == R"(SELECT "id", "data" -> 'name' AS "name", "data" ->> 'email' AS "email" FROM "users")");
    CHECK(gen(sql, SQLDialect::SQLite, SQLDialect::MySQL) == R"(SELECT "id", "data" -> '$.name' AS "name", "data" ->> '$.email' AS "email" FROM "users")");
    check_error(sql, kMsSql, SQLDialect::MySQL);
}

TEST_CASE("JSON_PATH - Array slice", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$.items[0:3]') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK(json->verbatim());
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$.items[0:3]') FROM [t])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - Root element", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK(json->verbatim());
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$') FROM [t])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

TEST_CASE("JSON_PATH - Last array element", "[sql][json_path]") {
    const std::string sql = R"(SELECT JSON_QUERY(data, '$.items[-1]') FROM t)";
    libglot::Arena arena;
    auto* json = first_json(arena, sql, kMsSql);
    CHECK(json->verbatim());
    CHECK(gen(sql, kMsSql, kMsSql) == R"(SELECT JSON_QUERY([data], '$.items[-1]') FROM [t])");
    check_error(sql, SQLDialect::Oracle, kMsSql);
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
}

