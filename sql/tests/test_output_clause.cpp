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

constexpr auto kMsSql = SQLDialect::SQLServer;
constexpr auto kPg = SQLDialect::PostgreSQL;

}  // namespace

// SQL Server's OUTPUT clause: kept for SQL Server, RETURNING where the database has it, an error elsewhere.


TEST_CASE("OUTPUT - Basic INSERTED columns", "[sql][output][tsql]") {
    const std::string sql = R"(INSERT INTO t (a) OUTPUT INSERTED.id, INSERTED.name VALUES (1))";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(INSERT INTO [t] ([a]) OUTPUT INSERTED.[id], INSERTED.[name] VALUES (1))");
    CHECK(gen(sql, kPg, kMsSql) == R"(INSERT INTO "t" ("a") VALUES (1) RETURNING "id", "name")");
    CHECK(gen(sql, SQLDialect::SQLite, kMsSql) == R"(INSERT INTO "t" ("a") VALUES (1) RETURNING "id", "name")");
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - DELETED columns", "[sql][output][tsql]") {
    const std::string sql = R"(DELETE FROM t OUTPUT DELETED.id, DELETED.old_value WHERE id = 1)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(DELETE FROM [t] OUTPUT DELETED.[id], DELETED.[old_value] WHERE [id] = 1)");
    CHECK(gen(sql, kPg, kMsSql) == R"(DELETE FROM "t" WHERE "id" = 1 RETURNING "id", "old_value")");
    CHECK(gen(sql, SQLDialect::SQLite, kMsSql) == R"(DELETE FROM "t" WHERE "id" = 1 RETURNING "id", "old_value")");
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - Mixed INSERTED and DELETED", "[sql][output][tsql]") {
    const std::string sql = R"(UPDATE t SET a = 1 OUTPUT INSERTED.new_val, DELETED.old_val WHERE id = 1)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(UPDATE [t] SET [a] = 1 OUTPUT INSERTED.[new_val], DELETED.[old_val] WHERE [id] = 1)");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::SQLite, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - With INTO table", "[sql][output][tsql]") {
    const std::string sql = R"(INSERT INTO t (a) OUTPUT INSERTED.id, INSERTED.name INTO @AuditTable VALUES (1))";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(INSERT INTO [t] ([a]) OUTPUT INSERTED.[id], INSERTED.[name] INTO @AuditTable VALUES (1))");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::SQLite, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - In INSERT statement", "[sql][output][tsql][complete]") {
    const std::string sql = R"(INSERT INTO employees (name, salary) OUTPUT INSERTED.id, INSERTED.name, INSERTED.salary VALUES ('John Doe', 50000))";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(INSERT INTO [employees] ([name], [salary]) OUTPUT INSERTED.[id], INSERTED.[name], INSERTED.[salary] VALUES ('John Doe', 50000))");
    CHECK(gen(sql, kPg, kMsSql) == R"(INSERT INTO "employees" ("name", "salary") VALUES ('John Doe', 50000) RETURNING "id", "name", "salary")");
    CHECK(gen(sql, SQLDialect::SQLite, kMsSql) == R"(INSERT INTO "employees" ("name", "salary") VALUES ('John Doe', 50000) RETURNING "id", "name", "salary")");
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - In UPDATE statement", "[sql][output][tsql][complete]") {
    const std::string sql = R"(UPDATE employees SET salary = salary * 1.1 OUTPUT INSERTED.id, INSERTED.salary, DELETED.salary WHERE department = 'Sales')";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(UPDATE [employees] SET [salary] = [salary] * 1.1 OUTPUT INSERTED.[id], INSERTED.[salary], DELETED.[salary] WHERE [department] = 'Sales')");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::SQLite, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - In DELETE statement", "[sql][output][tsql][complete]") {
    const std::string sql = R"(DELETE FROM employees OUTPUT DELETED.id, DELETED.name, DELETED.salary WHERE termination_date < '2020-01-01')";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(DELETE FROM [employees] OUTPUT DELETED.[id], DELETED.[name], DELETED.[salary] WHERE [termination_date] < '2020-01-01')");
    CHECK(gen(sql, kPg, kMsSql) == R"(DELETE FROM "employees" WHERE "termination_date" < '2020-01-01' RETURNING "id", "name", "salary")");
    CHECK(gen(sql, SQLDialect::SQLite, kMsSql) == R"(DELETE FROM "employees" WHERE "termination_date" < '2020-01-01' RETURNING "id", "name", "salary")");
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - Generator output", "[sql][output][generator]") {
    const std::string sql = R"(UPDATE t SET a = 1 OUTPUT INSERTED.id, DELETED.old_value INTO @log WHERE id = 2)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(UPDATE [t] SET [a] = 1 OUTPUT INSERTED.[id], DELETED.[old_value] INTO @log WHERE [id] = 2)");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::SQLite, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - Single column", "[sql][output][tsql]") {
    const std::string sql = R"(INSERT INTO t (a) OUTPUT INSERTED.created_at VALUES (1))";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(INSERT INTO [t] ([a]) OUTPUT INSERTED.[created_at] VALUES (1))");
    CHECK(gen(sql, kPg, kMsSql) == R"(INSERT INTO "t" ("a") VALUES (1) RETURNING "created_at")");
    CHECK(gen(sql, SQLDialect::SQLite, kMsSql) == R"(INSERT INTO "t" ("a") VALUES (1) RETURNING "created_at")");
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - Many columns", "[sql][output][tsql]") {
    const std::string sql = R"(INSERT INTO t (a) OUTPUT INSERTED.id, INSERTED.name, INSERTED.email, INSERTED.phone, INSERTED.address VALUES (1))";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(INSERT INTO [t] ([a]) OUTPUT INSERTED.[id], INSERTED.[name], INSERTED.[email], INSERTED.[phone], INSERTED.[address] VALUES (1))");
    CHECK(gen(sql, kPg, kMsSql) == R"(INSERT INTO "t" ("a") VALUES (1) RETURNING "id", "name", "email", "phone", "address")");
    CHECK(gen(sql, SQLDialect::SQLite, kMsSql) == R"(INSERT INTO "t" ("a") VALUES (1) RETURNING "id", "name", "email", "phone", "address")");
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - With table variable", "[sql][output][tsql]") {
    const std::string sql = R"(INSERT INTO employees (name, department) OUTPUT INSERTED.id, INSERTED.name INTO @MyTableVar VALUES ('Jane Smith', 'IT'))";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(INSERT INTO [employees] ([name], [department]) OUTPUT INSERTED.[id], INSERTED.[name] INTO @MyTableVar VALUES ('Jane Smith', 'IT'))");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::SQLite, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - In MERGE statement", "[sql][output][tsql][complete]") {
    const std::string sql = R"(MERGE INTO target AS t USING source AS s ON t.id = s.id WHEN MATCHED THEN UPDATE SET t.value = s.value WHEN NOT MATCHED THEN INSERT (id, value) VALUES (s.id, s.value) OUTPUT INSERTED.id, INSERTED.value, DELETED.value)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(MERGE INTO [target] AS [t] USING [source] AS [s] ON [t].[id] = [s].[id] WHEN MATCHED THEN UPDATE SET [value] = [s].[value] WHEN NOT MATCHED THEN INSERT ([id], [value]) VALUES ([s].[id], [s].[value]) OUTPUT INSERTED.[id], INSERTED.[value], DELETED.[value])");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::SQLite, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - Audit trail pattern", "[sql][output][tsql]") {
    const std::string sql = R"(UPDATE inventory SET quantity = quantity - 10 OUTPUT INSERTED.product_id, DELETED.quantity AS old_qty, INSERTED.quantity AS new_qty, GETDATE() AS change_date INTO inventory_audit WHERE product_id = 123)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(UPDATE [inventory] SET [quantity] = [quantity] - 10 OUTPUT INSERTED.[product_id], DELETED.[quantity] AS [old_qty], INSERTED.[quantity] AS [new_qty], GETDATE() AS [change_date] INTO [inventory_audit] WHERE [product_id] = 123)");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::SQLite, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - Without INTO clause", "[sql][output][tsql]") {
    const std::string sql = R"(DELETE FROM old_records OUTPUT DELETED.* WHERE created_date < '2015-01-01')";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(DELETE FROM [old_records] OUTPUT DELETED.* WHERE [created_date] < '2015-01-01')");
    CHECK(gen(sql, kPg, kMsSql) == R"(DELETE FROM "old_records" WHERE "created_date" < '2015-01-01' RETURNING *)");
    CHECK(gen(sql, SQLDialect::SQLite, kMsSql) == R"(DELETE FROM "old_records" WHERE "created_date" < '2015-01-01' RETURNING *)");
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

TEST_CASE("OUTPUT - Temp table destination", "[sql][output][tsql]") {
    const std::string sql = R"(INSERT INTO employees (name) OUTPUT INSERTED.id, INSERTED.name INTO #temp_employees SELECT name FROM staging_employees)";
    CHECK(gen(sql, kMsSql, kMsSql) == R"(INSERT INTO [employees] ([name]) OUTPUT INSERTED.[id], INSERTED.[name] INTO #temp_employees SELECT [name] FROM [staging_employees])");
    check_error(sql, kPg, kMsSql);
    check_error(sql, SQLDialect::SQLite, kMsSql);
    check_error(sql, SQLDialect::MySQL, kMsSql);
    check_error(sql, SQLDialect::Oracle, kMsSql);
}

