# libglot

Generic parser and transpiler framework using CRTP, with SQL parser implementation. Work in progress.

## What it does

Parses SQL across 45 dialects (PostgreSQL, MySQL, SQL Server, BigQuery, Snowflake, Oracle, DuckDB, SQLite, Redshift, Athena, Presto, Trino, ClickHouse, Databricks, Hive, Spark, and 29 others) into a common AST. Generates SQL back out in any supported dialect. Built on a generic parser framework that can be extended to other languages.

SQL parser supports SELECT, INSERT, UPDATE, DELETE, CREATE, DROP, ALTER, MERGE, and procedural SQL (IF/WHILE/FOR/procedures/functions/cursors/exceptions). 112 AST node kinds. JSON paths and operators (PostgreSQL ->, ->>, #>, #>>; MySQL and SQLite ->, JSON_EXTRACT; SQL Server and Oracle JSON_VALUE and JSON_QUERY; BigQuery; Snowflake colon paths) are read as keys and indexes and written in the target database's form, or raise a GenerateError. Oracle CONNECT BY is kept for Oracle and rewritten as a recursive query where that means the same; PIVOT, UNPIVOT and ASOF JOIN are written for the databases that have them. A statement is written with every part it says, or a GenerateError is raised. DDL is read and written in the target database's own syntax: CREATE TABLE (columns, types, constraints, identity and generated columns, table options), ALTER TABLE, DROP, TRUNCATE, CREATE INDEX, VIEW, SCHEMA and SEQUENCE, COMMENT ON, and savepoints. The common column types (INT, BIGINT, SMALLINT, TEXT, VARCHAR(n), BOOLEAN, DATE, TIMESTAMP, DOUBLE PRECISION, DECIMAL(p, s)) are translated between PostgreSQL, MySQL, SQL Server, Oracle, SQLite and BigQuery; every other type name passes through unchanged, and what exists in one database only (AUTO_INCREMENT, DISTKEY, ENGINE=) raises elsewhere. Procedural code (IF, loops, procedures) is written only when all of it was read; it is not translated between procedural languages. Dialect-specific transformations (LIMIT→TOP for SQL Server, ILIKE→LOWER+LIKE for MySQL).

65 SQL test suites covering core SQL, procedural SQL, DDL, dialect transpilation, JSON operations and paths, GROUPING SETS, ROLLUP, CUBE, CONNECT BY, OUTPUT, PIVOT, ASOF JOIN, GRANT/REVOKE, CTEs, window functions, and joins.

## Building

```
git clone --recurse-submodules https://github.com/richarah/libglot
cd libglot
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

Requires a compiler with C++26 support (`-std=c++2c`, GCC 14 or later).

## Usage

```cpp
#include <libglot/sql/parser.h>
#include <libglot/sql/generator.h>
#include <libglot/util/arena.h>

libglot::Arena arena;
libglot::sql::SQLParser parser(arena, "SELECT * FROM users LIMIT 10");
auto ast = parser.parse_top_level();

libglot::sql::SQLGenerator gen(libglot::sql::SQLDialect::SQLServer);
std::string output = gen.generate(ast);  // SELECT TOP 10 * FROM [users]
```

## Project structure

```
core/           Generic parser framework (CRTP-based ParserBase, GeneratorBase)
sql/            SQL parser and generator implementation
libsqlglot/     Tokenizer (git submodule: github.com/richarah/libsqlglot)
```

## Current status

SQL parser handles standard SQL, DDL and procedural SQL. Dialect-specific transformations work for common cases (LIMIT/TOP, boolean literals, ILIKE polyfill). Text the parser does not read is kept, and generating the statement raises a GenerateError instead of leaving it out. Optimizer not implemented. MIME parser defined but not complete.

## License

MIT
