#include <catch2/catch_test_macros.hpp>
#include <libglot/sql/parser.h>
#include <libglot/sql/generator.h>
#include <libglot/util/arena.h>
#include <string>

using namespace libglot::sql;

namespace {

SelectStmt* parse_select(libglot::Arena& arena, const std::string& sql) {
    SQLParser parser(arena, sql, SQLDialect::Oracle);
    auto* node = parser.parse_top_level();
    REQUIRE(node != nullptr);
    REQUIRE(node->type == SQLNodeKind::SELECT_STMT);
    return static_cast<SelectStmt*>(node);
}

std::string gen(const std::string& sql, SQLDialect target = SQLDialect::Oracle, SQLDialect source = SQLDialect::Oracle) {
    libglot::Arena arena;
    SQLParser parser(arena, sql, source);
    auto* ast = parser.parse_top_level();
    SQLGenerator generator(target);
    return generator.generate(ast);
}

void check_error(const std::string& sql, SQLDialect target) {
    INFO("input: " << sql << " for dialect " << static_cast<int>(target));
    CHECK_THROWS_AS(gen(sql, target), GenerateError);
}

/// The CONNECT BY condition is PRIOR on one side and a column on the other
bool prior_on_left(SelectStmt* select) {
    REQUIRE(select->connect_by != nullptr);
    REQUIRE(select->connect_by->type == SQLNodeKind::BINARY_OP);
    auto* eq = static_cast<BinaryOp*>(select->connect_by);
    const bool left = eq->left->type == SQLNodeKind::UNARY_OP;
    const bool right = eq->right->type == SQLNodeKind::UNARY_OP;
    REQUIRE(left != right);
    return left;
}

constexpr auto kMsSql = SQLDialect::SQLServer;
constexpr auto kPg = SQLDialect::PostgreSQL;

}  // namespace


TEST_CASE("CONNECT BY - Basic hierarchical query", "[sql][connect_by][oracle]") {
    const std::string sql = R"(SELECT * FROM employees CONNECT BY PRIOR employee_id = manager_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK(prior_on_left(select));
    CHECK_FALSE(select->connect_nocycle);
    CHECK(select->start_with == nullptr);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT * FROM "employees" CONNECT BY PRIOR "employee_id" = "manager_id")");
    CHECK(gen(sql, kPg) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "employees".* FROM "employees" UNION ALL SELECT "employees".* FROM "employees" INNER JOIN "_hierarchy" ON "_hierarchy"."employee_id" = "employees"."manager_id") SELECT * FROM "_hierarchy" AS "employees")");
    CHECK(gen(sql, kMsSql) == R"(WITH [_hierarchy] AS (SELECT [employees].* FROM [employees] UNION ALL SELECT [employees].* FROM [employees] INNER JOIN [_hierarchy] ON [_hierarchy].[employee_id] = [employees].[manager_id]) SELECT * FROM [_hierarchy] AS [employees])");
    CHECK(gen(sql, SQLDialect::MySQL) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `employees`.* FROM `employees` UNION ALL SELECT `employees`.* FROM `employees` INNER JOIN `_hierarchy` ON `_hierarchy`.`employee_id` = `employees`.`manager_id`) SELECT * FROM `_hierarchy` AS `employees`)");
}

TEST_CASE("CONNECT BY - With NOCYCLE", "[sql][connect_by][oracle]") {
    const std::string sql = R"(SELECT * FROM e CONNECT BY NOCYCLE PRIOR emp_id = mgr_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK(select->connect_nocycle);
    CHECK(prior_on_left(select));
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT * FROM "e" CONNECT BY NOCYCLE PRIOR "emp_id" = "mgr_id")");
    check_error(sql, kPg);
    check_error(sql, kMsSql);
    check_error(sql, SQLDialect::MySQL);
}

TEST_CASE("CONNECT BY - Without PRIOR on left", "[sql][connect_by][oracle]") {
    const std::string sql = R"(SELECT * FROM t CONNECT BY parent_id = PRIOR child_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK_FALSE(prior_on_left(select));
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT * FROM "t" CONNECT BY "parent_id" = PRIOR "child_id")");
    CHECK(gen(sql, kPg) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "t".* FROM "t" UNION ALL SELECT "t".* FROM "t" INNER JOIN "_hierarchy" ON "_hierarchy"."child_id" = "t"."parent_id") SELECT * FROM "_hierarchy" AS "t")");
    CHECK(gen(sql, kMsSql) == R"(WITH [_hierarchy] AS (SELECT [t].* FROM [t] UNION ALL SELECT [t].* FROM [t] INNER JOIN [_hierarchy] ON [_hierarchy].[child_id] = [t].[parent_id]) SELECT * FROM [_hierarchy] AS [t])");
    CHECK(gen(sql, SQLDialect::MySQL) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `t`.* FROM `t` UNION ALL SELECT `t`.* FROM `t` INNER JOIN `_hierarchy` ON `_hierarchy`.`child_id` = `t`.`parent_id`) SELECT * FROM `_hierarchy` AS `t`)");
}

TEST_CASE("CONNECT BY - START WITH clause", "[sql][start_with][oracle]") {
    const std::string sql = R"(SELECT * FROM e START WITH manager_id IS NULL CONNECT BY PRIOR id = manager_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK(select->start_with != nullptr);
    CHECK(select->connect_by != nullptr);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT * FROM "e" START WITH "manager_id" IS NULL CONNECT BY PRIOR "id" = "manager_id")");
    CHECK(gen(sql, kPg) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "e".* FROM "e" WHERE "manager_id" IS NULL UNION ALL SELECT "e".* FROM "e" INNER JOIN "_hierarchy" ON "_hierarchy"."id" = "e"."manager_id") SELECT * FROM "_hierarchy" AS "e")");
    CHECK(gen(sql, kMsSql) == R"(WITH [_hierarchy] AS (SELECT [e].* FROM [e] WHERE [manager_id] IS NULL UNION ALL SELECT [e].* FROM [e] INNER JOIN [_hierarchy] ON [_hierarchy].[id] = [e].[manager_id]) SELECT * FROM [_hierarchy] AS [e])");
    CHECK(gen(sql, SQLDialect::MySQL) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `e`.* FROM `e` WHERE `manager_id` IS NULL UNION ALL SELECT `e`.* FROM `e` INNER JOIN `_hierarchy` ON `_hierarchy`.`id` = `e`.`manager_id`) SELECT * FROM `_hierarchy` AS `e`)");
}

TEST_CASE("CONNECT BY - Complete hierarchical query", "[sql][connect_by][complete]") {
    const std::string sql = R"(SELECT employee_id, manager_id, level FROM employees START WITH manager_id IS NULL CONNECT BY PRIOR employee_id = manager_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK(select->columns.size() == 3);
    CHECK(select->start_with != nullptr);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT "employee_id", "manager_id", LEVEL FROM "employees" START WITH "manager_id" IS NULL CONNECT BY PRIOR "employee_id" = "manager_id")");
    CHECK(gen(sql, kPg) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "employees".*, 1 AS "level" FROM "employees" WHERE "manager_id" IS NULL UNION ALL SELECT "employees".*, "_hierarchy"."level" + 1 AS "level" FROM "employees" INNER JOIN "_hierarchy" ON "_hierarchy"."employee_id" = "employees"."manager_id") SELECT "employee_id", "manager_id", "level" FROM "_hierarchy" AS "employees")");
    CHECK(gen(sql, kMsSql) == R"(WITH [_hierarchy] AS (SELECT [employees].*, 1 AS [level] FROM [employees] WHERE [manager_id] IS NULL UNION ALL SELECT [employees].*, [_hierarchy].[level] + 1 AS [level] FROM [employees] INNER JOIN [_hierarchy] ON [_hierarchy].[employee_id] = [employees].[manager_id]) SELECT [employee_id], [manager_id], [level] FROM [_hierarchy] AS [employees])");
    CHECK(gen(sql, SQLDialect::MySQL) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `employees`.*, 1 AS `level` FROM `employees` WHERE `manager_id` IS NULL UNION ALL SELECT `employees`.*, `_hierarchy`.`level` + 1 AS `level` FROM `employees` INNER JOIN `_hierarchy` ON `_hierarchy`.`employee_id` = `employees`.`manager_id`) SELECT `employee_id`, `manager_id`, `level` FROM `_hierarchy` AS `employees`)");
}

TEST_CASE("CONNECT BY - With NOCYCLE and START WITH", "[sql][connect_by][complete]") {
    const std::string sql = R"(SELECT id, parent_id, name FROM categories START WITH parent_id IS NULL CONNECT BY NOCYCLE PRIOR id = parent_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK(select->connect_nocycle);
    CHECK(select->start_with != nullptr);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT "id", "parent_id", "name" FROM "categories" START WITH "parent_id" IS NULL CONNECT BY NOCYCLE PRIOR "id" = "parent_id")");
    check_error(sql, kPg);
    check_error(sql, kMsSql);
    check_error(sql, SQLDialect::MySQL);
}

TEST_CASE("CONNECT BY - Generator output", "[sql][connect_by][generator]") {
    const std::string sql = R"(SELECT * FROM e CONNECT BY NOCYCLE PRIOR emp_id = mgr_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT * FROM "e" CONNECT BY NOCYCLE PRIOR "emp_id" = "mgr_id")");
    check_error(sql, kPg);
    check_error(sql, kMsSql);
    check_error(sql, SQLDialect::MySQL);
}

TEST_CASE("CONNECT BY - START WITH generator", "[sql][start_with][generator]") {
    const std::string sql = R"(SELECT * FROM e START WITH department_id = 10 CONNECT BY PRIOR id = parent_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT * FROM "e" START WITH "department_id" = 10 CONNECT BY PRIOR "id" = "parent_id")");
    CHECK(gen(sql, kPg) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "e".* FROM "e" WHERE "department_id" = 10 UNION ALL SELECT "e".* FROM "e" INNER JOIN "_hierarchy" ON "_hierarchy"."id" = "e"."parent_id") SELECT * FROM "_hierarchy" AS "e")");
    CHECK(gen(sql, kMsSql) == R"(WITH [_hierarchy] AS (SELECT [e].* FROM [e] WHERE [department_id] = 10 UNION ALL SELECT [e].* FROM [e] INNER JOIN [_hierarchy] ON [_hierarchy].[id] = [e].[parent_id]) SELECT * FROM [_hierarchy] AS [e])");
    CHECK(gen(sql, SQLDialect::MySQL) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `e`.* FROM `e` WHERE `department_id` = 10 UNION ALL SELECT `e`.* FROM `e` INNER JOIN `_hierarchy` ON `_hierarchy`.`id` = `e`.`parent_id`) SELECT * FROM `_hierarchy` AS `e`)");
}

TEST_CASE("CONNECT BY - Multiple conditions", "[sql][connect_by][oracle]") {
    const std::string sql = R"(SELECT * FROM employees START WITH job_id = 'CEO' CONNECT BY PRIOR employee_id = manager_id AND department_id = 10)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK(select->connect_by->type == SQLNodeKind::BINARY_OP);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT * FROM "employees" START WITH "job_id" = 'CEO' CONNECT BY PRIOR "employee_id" = "manager_id" AND "department_id" = 10)");
    check_error(sql, kPg);
    check_error(sql, kMsSql);
    check_error(sql, SQLDialect::MySQL);
}

TEST_CASE("CONNECT BY - Using LEVEL pseudocolumn", "[sql][connect_by][oracle]") {
    const std::string sql = R"(SELECT LPAD(' ', 2 * (LEVEL - 1)) || name AS hierarchy FROM categories START WITH parent_id IS NULL CONNECT BY PRIOR id = parent_id ORDER SIBLINGS BY name)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK(select->order_siblings);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT LPAD(' ', 2 * (LEVEL - 1)) || "name" AS "hierarchy" FROM "categories" START WITH "parent_id" IS NULL CONNECT BY PRIOR "id" = "parent_id" ORDER SIBLINGS BY "name")");
    check_error(sql, kPg);
    check_error(sql, kMsSql);
    check_error(sql, SQLDialect::MySQL);
}

TEST_CASE("CONNECT BY - Self-join alternative pattern", "[sql][connect_by][oracle]") {
    const std::string sql = R"(SELECT node_id, parent_node_id FROM tree_table START WITH parent_node_id IS NULL CONNECT BY PRIOR node_id = parent_node_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT "node_id", "parent_node_id" FROM "tree_table" START WITH "parent_node_id" IS NULL CONNECT BY PRIOR "node_id" = "parent_node_id")");
    CHECK(gen(sql, kPg) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "tree_table".* FROM "tree_table" WHERE "parent_node_id" IS NULL UNION ALL SELECT "tree_table".* FROM "tree_table" INNER JOIN "_hierarchy" ON "_hierarchy"."node_id" = "tree_table"."parent_node_id") SELECT "node_id", "parent_node_id" FROM "_hierarchy" AS "tree_table")");
    CHECK(gen(sql, kMsSql) == R"(WITH [_hierarchy] AS (SELECT [tree_table].* FROM [tree_table] WHERE [parent_node_id] IS NULL UNION ALL SELECT [tree_table].* FROM [tree_table] INNER JOIN [_hierarchy] ON [_hierarchy].[node_id] = [tree_table].[parent_node_id]) SELECT [node_id], [parent_node_id] FROM [_hierarchy] AS [tree_table])");
    CHECK(gen(sql, SQLDialect::MySQL) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `tree_table`.* FROM `tree_table` WHERE `parent_node_id` IS NULL UNION ALL SELECT `tree_table`.* FROM `tree_table` INNER JOIN `_hierarchy` ON `_hierarchy`.`node_id` = `tree_table`.`parent_node_id`) SELECT `node_id`, `parent_node_id` FROM `_hierarchy` AS `tree_table`)");
}

TEST_CASE("CONNECT BY - With WHERE clause", "[sql][connect_by][oracle]") {
    const std::string sql = R"(SELECT employee_id, manager_id, salary FROM employees WHERE salary > 50000 START WITH manager_id IS NULL CONNECT BY PRIOR employee_id = manager_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK(select->where != nullptr);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT "employee_id", "manager_id", "salary" FROM "employees" WHERE "salary" > 50000 START WITH "manager_id" IS NULL CONNECT BY PRIOR "employee_id" = "manager_id")");
    CHECK(gen(sql, kPg) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "employees".* FROM "employees" WHERE "manager_id" IS NULL UNION ALL SELECT "employees".* FROM "employees" INNER JOIN "_hierarchy" ON "_hierarchy"."employee_id" = "employees"."manager_id") SELECT "employee_id", "manager_id", "salary" FROM "_hierarchy" AS "employees" WHERE "salary" > 50000)");
    CHECK(gen(sql, kMsSql) == R"(WITH [_hierarchy] AS (SELECT [employees].* FROM [employees] WHERE [manager_id] IS NULL UNION ALL SELECT [employees].* FROM [employees] INNER JOIN [_hierarchy] ON [_hierarchy].[employee_id] = [employees].[manager_id]) SELECT [employee_id], [manager_id], [salary] FROM [_hierarchy] AS [employees] WHERE [salary] > 50000)");
    CHECK(gen(sql, SQLDialect::MySQL) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `employees`.* FROM `employees` WHERE `manager_id` IS NULL UNION ALL SELECT `employees`.* FROM `employees` INNER JOIN `_hierarchy` ON `_hierarchy`.`employee_id` = `employees`.`manager_id`) SELECT `employee_id`, `manager_id`, `salary` FROM `_hierarchy` AS `employees` WHERE `salary` > 50000)");
}

TEST_CASE("CONNECT BY - Complex START WITH condition", "[sql][start_with][oracle]") {
    const std::string sql = R"(SELECT * FROM e START WITH (status = 'active' AND created_date > '2020-01-01') CONNECT BY PRIOR id = parent_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK(select->start_with != nullptr);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT * FROM "e" START WITH "status" = 'active' AND "created_date" > '2020-01-01' CONNECT BY PRIOR "id" = "parent_id")");
    CHECK(gen(sql, kPg) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "e".* FROM "e" WHERE "status" = 'active' AND "created_date" > '2020-01-01' UNION ALL SELECT "e".* FROM "e" INNER JOIN "_hierarchy" ON "_hierarchy"."id" = "e"."parent_id") SELECT * FROM "_hierarchy" AS "e")");
    CHECK(gen(sql, kMsSql) == R"(WITH [_hierarchy] AS (SELECT [e].* FROM [e] WHERE [status] = 'active' AND [created_date] > '2020-01-01' UNION ALL SELECT [e].* FROM [e] INNER JOIN [_hierarchy] ON [_hierarchy].[id] = [e].[parent_id]) SELECT * FROM [_hierarchy] AS [e])");
    CHECK(gen(sql, SQLDialect::MySQL) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `e`.* FROM `e` WHERE `status` = 'active' AND `created_date` > '2020-01-01' UNION ALL SELECT `e`.* FROM `e` INNER JOIN `_hierarchy` ON `_hierarchy`.`id` = `e`.`parent_id`) SELECT * FROM `_hierarchy` AS `e`)");
}

TEST_CASE("CONNECT BY - Reverse hierarchy", "[sql][connect_by][oracle]") {
    const std::string sql = R"(SELECT employee_id, manager_id FROM employees START WITH employee_id = 100 CONNECT BY employee_id = PRIOR manager_id)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK_FALSE(prior_on_left(select));
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT "employee_id", "manager_id" FROM "employees" START WITH "employee_id" = 100 CONNECT BY "employee_id" = PRIOR "manager_id")");
    CHECK(gen(sql, kPg) == R"(WITH RECURSIVE "_hierarchy" AS (SELECT "employees".* FROM "employees" WHERE "employee_id" = 100 UNION ALL SELECT "employees".* FROM "employees" INNER JOIN "_hierarchy" ON "_hierarchy"."manager_id" = "employees"."employee_id") SELECT "employee_id", "manager_id" FROM "_hierarchy" AS "employees")");
    CHECK(gen(sql, kMsSql) == R"(WITH [_hierarchy] AS (SELECT [employees].* FROM [employees] WHERE [employee_id] = 100 UNION ALL SELECT [employees].* FROM [employees] INNER JOIN [_hierarchy] ON [_hierarchy].[manager_id] = [employees].[employee_id]) SELECT [employee_id], [manager_id] FROM [_hierarchy] AS [employees])");
    CHECK(gen(sql, SQLDialect::MySQL) == R"(WITH RECURSIVE `_hierarchy` AS (SELECT `employees`.* FROM `employees` WHERE `employee_id` = 100 UNION ALL SELECT `employees`.* FROM `employees` INNER JOIN `_hierarchy` ON `_hierarchy`.`manager_id` = `employees`.`employee_id`) SELECT `employee_id`, `manager_id` FROM `_hierarchy` AS `employees`)");
}

TEST_CASE("CONNECT BY - File system hierarchy example", "[sql][connect_by][oracle]") {
    const std::string sql = R"(SELECT file_id, parent_file_id, file_name FROM file_system START WITH parent_file_id IS NULL CONNECT BY NOCYCLE PRIOR file_id = parent_file_id ORDER BY file_name)";
    libglot::Arena arena;
    auto* select = parse_select(arena, sql);
    CHECK(select->connect_nocycle);
    CHECK(select->order_by.size() == 1);
    // Oracle keeps it as written
    CHECK(gen(sql) == R"(SELECT "file_id", "parent_file_id", "file_name" FROM "file_system" START WITH "parent_file_id" IS NULL CONNECT BY NOCYCLE PRIOR "file_id" = "parent_file_id" ORDER BY "file_name")");
    check_error(sql, kPg);
    check_error(sql, kMsSql);
    check_error(sql, SQLDialect::MySQL);
}

