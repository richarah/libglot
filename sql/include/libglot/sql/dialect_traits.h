#pragma once

#include "../../../../core/include/libglot/dialect/traits.h"
#include <string_view>

namespace libglot::sql {

/// ============================================================================
/// SQL Dialect Enumeration
/// ============================================================================

enum class SQLDialect : uint8_t {
    // Core SQL Standards & Major Databases
    ANSI,         // ANSI SQL standard
    PostgreSQL,   // PostgreSQL
    MySQL,        // MySQL
    SQLite,       // SQLite
    SQLServer,    // Microsoft SQL Server (T-SQL)
    Oracle,       // Oracle Database (PL/SQL)

    // Enterprise Databases
    DB2,          // IBM DB2
    Teradata,     // Teradata
    MariaDB,      // MariaDB
    Informix,     // IBM Informix
    Firebird,     // Firebird
    SAPHANA,      // SAP HANA

    // Cloud Data Warehouses
    Snowflake,    // Snowflake
    Redshift,     // Amazon Redshift
    BigQuery,     // Google BigQuery
    AzureSynapse, // Azure Synapse Analytics
    Athena,       // AWS Athena

    // Modern Analytics Databases
    DuckDB,       // DuckDB
    ClickHouse,   // ClickHouse
    Presto,       // Presto
    Trino,        // Trino (formerly PrestoSQL)
    Hive,         // Apache Hive
    Impala,       // Apache Impala
    Drill,        // Apache Drill
    SparkSQL,     // Apache Spark SQL
    Databricks,   // Databricks SQL
    Dremio,       // Dremio

    // MPP & Columnar Databases
    Vertica,      // Vertica
    Greenplum,    // Greenplum
    Netezza,      // IBM Netezza
    Exasol,       // Exasol
    MonetDB,      // MonetDB

    // Distributed SQL Databases
    CockroachDB,  // CockroachDB
    YugabyteDB,   // YugabyteDB
    TiDB,         // TiDB
    Spanner,      // Google Cloud Spanner
    Citus,        // Citus (PostgreSQL extension)

    // Time-Series & Real-Time Databases
    TimescaleDB,  // TimescaleDB (PostgreSQL extension)
    QuestDB,      // QuestDB
    SingleStore,  // SingleStore (formerly MemSQL)

    // Streaming & Materialized Views
    RisingWave,   // RisingWave
    Materialize,  // Materialize

    // Embedded & Lightweight
    H2,           // H2 Database
    HSQLDB,       // HSQLDB
    Derby,        // Apache Derby

    COUNT
};

/// ============================================================================
/// SQL Dialect Features
/// ============================================================================

struct SQLFeatures {
    /// Identifier quoting character (" for standard, ` for MySQL, [ for SQL Server)
    char identifier_quote = '"';

    /// String literal quote character (always ' in SQL)
    char string_quote = '\'';

    /// Supports LIMIT/OFFSET syntax
    bool supports_limit_offset = true;

    /// Supports ILIKE (case-insensitive LIKE)
    bool supports_ilike = false;

    /// TRUE/FALSE literal representation
    const char* true_literal = "TRUE";
    const char* false_literal = "FALSE";
};

/// ============================================================================
/// SQL Dialect Traits - Satisfies DialectTraits Concept
/// ============================================================================

struct SQLDialectTraits {
    using DialectId = SQLDialect;
    using Features = SQLFeatures;

    /// Get feature flags for a dialect (compile-time lookup table)
    static constexpr const Features& get_features(DialectId id) noexcept {
        // Compile-time lookup table (zero runtime overhead)
        static constexpr Features features[] = {
            // Core SQL Standards & Major Databases
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // ANSI
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // PostgreSQL
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "1", .false_literal = "0"},        // MySQL
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "1", .false_literal = "0"},        // SQLite
            {.identifier_quote = '[', .string_quote = '\'', .supports_limit_offset = false, .supports_ilike = false, .true_literal = "1", .false_literal = "0"},       // SQLServer
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = false, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"},// Oracle

            // Enterprise Databases
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = false, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"},// DB2
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Teradata
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "1", .false_literal = "0"},        // MariaDB
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = false, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"},// Informix
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Firebird
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // SAPHANA

            // Cloud Data Warehouses
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // Snowflake
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // Redshift
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // BigQuery
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = false, .supports_ilike = false, .true_literal = "1", .false_literal = "0"},       // AzureSynapse
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Athena

            // Modern Analytics Databases
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // DuckDB
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "1", .false_literal = "0"},         // ClickHouse
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Presto
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Trino
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Hive
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Impala
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Drill
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // SparkSQL
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Databricks
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Dremio

            // MPP & Columnar Databases
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // Vertica
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // Greenplum
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Netezza
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Exasol
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // MonetDB

            // Distributed SQL Databases
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // CockroachDB
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // YugabyteDB
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // TiDB
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // Spanner
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // Citus

            // Time-Series & Real-Time Databases
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // TimescaleDB
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // QuestDB
            {.identifier_quote = '`', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // SingleStore

            // Streaming & Materialized Views
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // RisingWave
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = true, .true_literal = "TRUE", .false_literal = "FALSE"},  // Materialize

            // Embedded & Lightweight
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // H2
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = true, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"}, // HSQLDB
            {.identifier_quote = '"', .string_quote = '\'', .supports_limit_offset = false, .supports_ilike = false, .true_literal = "TRUE", .false_literal = "FALSE"} // Derby
        };

        return features[static_cast<size_t>(id)];
    }

    /// Get human-readable dialect name
    static constexpr std::string_view name(DialectId id) noexcept {
        constexpr std::string_view names[] = {
            // Core SQL Standards & Major Databases
            "ANSI SQL", "PostgreSQL", "MySQL", "SQLite", "SQL Server", "Oracle",
            // Enterprise Databases
            "DB2", "Teradata", "MariaDB", "Informix", "Firebird", "SAP HANA",
            // Cloud Data Warehouses
            "Snowflake", "Redshift", "BigQuery", "Azure Synapse", "Athena",
            // Modern Analytics Databases
            "DuckDB", "ClickHouse", "Presto", "Trino", "Hive", "Impala", "Drill", "Spark SQL", "Databricks", "Dremio",
            // MPP & Columnar Databases
            "Vertica", "Greenplum", "Netezza", "Exasol", "MonetDB",
            // Distributed SQL Databases
            "CockroachDB", "YugabyteDB", "TiDB", "Spanner", "Citus",
            // Time-Series & Real-Time Databases
            "TimescaleDB", "QuestDB", "SingleStore",
            // Streaming & Materialized Views
            "RisingWave", "Materialize",
            // Embedded & Lightweight
            "H2", "HSQLDB", "Derby"
        };
        return names[static_cast<size_t>(id)];
    }
};

/// ============================================================================
/// Row limits
/// ============================================================================

/// The overall form a dialect uses to limit rows.
enum class RowLimitStyle : uint8_t {
    LimitOffset,   ///< [LIMIT n] [OFFSET m]
    Top,           ///< TOP n [PERCENT] [WITH TIES]; with an offset, OFFSET m ROWS [FETCH NEXT n ROWS ONLY]
    OffsetFetch,   ///< [OFFSET m ROWS] [FETCH FIRST|NEXT n ROWS ONLY]
    FirstSkip      ///< SELECT FIRST n SKIP m ...
};

/// What an OFFSET with no limit is written as in LimitOffset style.
enum class OffsetOnly : uint8_t {
    Plain,         ///< OFFSET m
    MaxLimit,      ///< LIMIT 18446744073709551615 OFFSET m (MySQL has no OFFSET without LIMIT)
    NegativeLimit  ///< LIMIT -1 OFFSET m (SQLite has no OFFSET without LIMIT)
};

struct RowLimitSyntax {
    RowLimitStyle style = RowLimitStyle::LimitOffset;
    bool percent = false;              ///< Can write a PERCENT row limit
    bool with_ties = false;            ///< Can write WITH TIES (FETCH ... WITH TIES in LimitOffset style)
    bool ties_needs_order_by = false;  ///< WITH TIES is rejected without ORDER BY
    OffsetOnly offset_only = OffsetOnly::Plain;
};

/// How a dialect writes a row limit. Dialects not listed use LIMIT and OFFSET with no PERCENT and no WITH TIES.
[[nodiscard]] constexpr RowLimitSyntax row_limit_syntax(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::SQLServer:
            return {RowLimitStyle::Top, true, true, true, OffsetOnly::Plain};
        case SQLDialect::Oracle:
            return {RowLimitStyle::OffsetFetch, true, true, false, OffsetOnly::Plain};
        case SQLDialect::DB2:
            return {RowLimitStyle::OffsetFetch, false, false, false, OffsetOnly::Plain};
        case SQLDialect::Firebird:
        case SQLDialect::Informix:
            return {RowLimitStyle::FirstSkip, false, false, false, OffsetOnly::Plain};
        case SQLDialect::PostgreSQL:
            return {RowLimitStyle::LimitOffset, false, true, true, OffsetOnly::Plain};
        case SQLDialect::MariaDB:
            return {RowLimitStyle::LimitOffset, false, true, true, OffsetOnly::MaxLimit};
        case SQLDialect::MySQL:
        case SQLDialect::TiDB:
            return {RowLimitStyle::LimitOffset, false, false, false, OffsetOnly::MaxLimit};
        case SQLDialect::SQLite:
            return {RowLimitStyle::LimitOffset, false, false, false, OffsetOnly::NegativeLimit};
        default:
            return {};
    }
}

/// ============================================================================
/// GROUP BY extensions
/// ============================================================================

struct GroupingSyntax {
    bool rollup = true;                     ///< ROLLUP (...)
    bool cube = true;                       ///< CUBE (...)
    bool grouping_sets = true;              ///< GROUPING SETS (...)
    bool grouping_function = true;          ///< GROUPING (...)
    bool rollup_as_with_rollup = false;     ///< ROLLUP is only written as a trailing GROUP BY ... WITH ROLLUP
    bool grouping_id_for_many_args = false; ///< GROUPING (a, b) is written GROUPING_ID (a, b)
};

/// Which GROUP BY extensions a dialect has. Dialects not listed have all of them.
[[nodiscard]] constexpr GroupingSyntax grouping_syntax(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::SQLite:
            return {false, false, false, false, false, false};
        case SQLDialect::MySQL:
        case SQLDialect::MariaDB:
        case SQLDialect::TiDB:
            return {true, false, false, true, true, false};
        case SQLDialect::SQLServer:
        case SQLDialect::Oracle:
            return {true, true, true, true, false, true};
        default:
            return {};
    }
}

/// ============================================================================
/// Constructs that only some dialects can write
///
/// The generator raises an error for a construct the dialect cannot say, so that nothing the query
/// says is left out. Dialects not listed can write the construct.
/// ============================================================================

/// PostgreSQL and the databases that read its syntax.
[[nodiscard]] constexpr bool is_postgres_family(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::PostgreSQL: case SQLDialect::Greenplum: case SQLDialect::CockroachDB:
        case SQLDialect::YugabyteDB: case SQLDialect::Citus: case SQLDialect::TimescaleDB:
        case SQLDialect::RisingWave: case SQLDialect::Materialize:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] constexpr bool is_mysql_family(SQLDialect d) noexcept {
    return d == SQLDialect::MySQL || d == SQLDialect::MariaDB || d == SQLDialect::TiDB ||
           d == SQLDialect::SingleStore;
}

/// expr COLLATE name
[[nodiscard]] constexpr bool supports_collate_expr(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::Redshift: case SQLDialect::BigQuery: case SQLDialect::ClickHouse:
        case SQLDialect::Hive: case SQLDialect::Impala: case SQLDialect::Drill: case SQLDialect::SparkSQL:
        case SQLDialect::Databricks: case SQLDialect::Presto: case SQLDialect::Trino:
        case SQLDialect::Athena: case SQLDialect::Teradata:
            return false;
        default:
            return true;
    }
}

/// expr SIMILAR TO pattern
[[nodiscard]] constexpr bool supports_similar_to(SQLDialect d) noexcept {
    return d == SQLDialect::ANSI || is_postgres_family(d) || d == SQLDialect::Redshift ||
           d == SQLDialect::DuckDB || d == SQLDialect::Firebird;
}

/// aggregate(...) FILTER (WHERE ...)
[[nodiscard]] constexpr bool supports_filter_clause(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::ANSI: case SQLDialect::SQLite: case SQLDialect::DuckDB: case SQLDialect::Presto:
        case SQLDialect::Trino: case SQLDialect::Athena: case SQLDialect::SparkSQL:
        case SQLDialect::Databricks: case SQLDialect::H2: case SQLDialect::HSQLDB: case SQLDialect::Firebird:
            return true;
        default:
            return is_postgres_family(d);
    }
}

/// aggregate(...) WITHIN GROUP (ORDER BY ...)
[[nodiscard]] constexpr bool supports_within_group(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::SQLite: case SQLDialect::BigQuery: case SQLDialect::ClickHouse:
        case SQLDialect::Hive: case SQLDialect::Impala: case SQLDialect::Presto: case SQLDialect::Trino:
        case SQLDialect::Athena: case SQLDialect::Drill: case SQLDialect::Spanner:
            return false;
        default:
            return !is_mysql_family(d);
    }
}

/// Window frames in GROUPS units
[[nodiscard]] constexpr bool supports_groups_frame(SQLDialect d) noexcept {
    return d == SQLDialect::ANSI || is_postgres_family(d) || d == SQLDialect::SQLite || d == SQLDialect::DuckDB;
}

/// Column names after a table alias: FROM (SELECT ...) AS x(a, b), FROM f(...) AS g(x)
[[nodiscard]] constexpr bool supports_alias_columns(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::SQLite: case SQLDialect::Oracle: case SQLDialect::BigQuery: case SQLDialect::ClickHouse:
        case SQLDialect::Hive: case SQLDialect::Impala: case SQLDialect::Spanner:
            return false;
        default:
            return !is_mysql_family(d);
    }
}

/// JOIN ... USING (a, b)
[[nodiscard]] constexpr bool supports_join_using(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::SQLServer: case SQLDialect::AzureSynapse: case SQLDialect::DB2:
        case SQLDialect::Teradata: case SQLDialect::Hive:
            return false;
        default:
            return true;
    }
}

/// NATURAL [LEFT | RIGHT | FULL] JOIN
[[nodiscard]] constexpr bool supports_natural_join(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::SQLServer: case SQLDialect::AzureSynapse: case SQLDialect::DB2:
        case SQLDialect::Teradata: case SQLDialect::BigQuery: case SQLDialect::ClickHouse:
        case SQLDialect::Presto: case SQLDialect::Trino: case SQLDialect::Athena: case SQLDialect::Spanner:
        case SQLDialect::Hive: case SQLDialect::Impala:
            return false;
        default:
            return true;
    }
}

/// FROM t TABLESAMPLE BERNOULLI (10)
[[nodiscard]] constexpr bool supports_tablesample(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::ANSI: case SQLDialect::DuckDB: case SQLDialect::Snowflake: case SQLDialect::Presto:
        case SQLDialect::Trino: case SQLDialect::Athena: case SQLDialect::DB2:
            return true;
        default:
            return is_postgres_family(d);
    }
}

/// LIKE pattern ESCAPE char
[[nodiscard]] constexpr bool supports_like_escape(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::BigQuery: case SQLDialect::ClickHouse: case SQLDialect::Hive:
        case SQLDialect::Impala: case SQLDialect::Spanner:
            return false;
        default:
            return true;
    }
}

/// Dialects without NULLS FIRST and NULLS LAST write them as an extra ORDER BY key.
enum class NullsOrdering : uint8_t {
    Native,         ///< ORDER BY a NULLS FIRST
    IsNullKey,      ///< ORDER BY a IS NULL DESC, a
    CaseKey         ///< ORDER BY CASE WHEN a IS NULL THEN 0 ELSE 1 END, a
};

[[nodiscard]] constexpr NullsOrdering nulls_ordering(SQLDialect d) noexcept {
    if (is_mysql_family(d)) return NullsOrdering::IsNullKey;
    if (d == SQLDialect::SQLServer || d == SQLDialect::AzureSynapse) return NullsOrdering::CaseKey;
    return NullsOrdering::Native;
}

/// Row locking at the end of a SELECT
struct LockSyntax {
    bool update = false;        ///< FOR UPDATE
    bool share = false;         ///< FOR SHARE
    bool key_variants = false;  ///< FOR NO KEY UPDATE, FOR KEY SHARE
    bool of = false;            ///< OF table
    bool nowait = false;        ///< NOWAIT
    bool skip_locked = false;   ///< SKIP LOCKED
};

/// Which locking clauses a dialect has. Dialects not listed have none.
[[nodiscard]] constexpr LockSyntax lock_syntax(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::MySQL: case SQLDialect::TiDB:
            return {true, true, false, true, true, true};
        case SQLDialect::MariaDB: case SQLDialect::Oracle:
            return {true, false, false, false, true, true};
        case SQLDialect::DB2: case SQLDialect::H2: case SQLDialect::HSQLDB: case SQLDialect::Firebird:
        case SQLDialect::Derby:
            return {true, false, false, false, false, false};
        default:
            if (d == SQLDialect::ANSI || is_postgres_family(d)) return {true, true, true, true, true, true};
            return {};
    }
}

/// RETURNING after INSERT, UPDATE and DELETE
struct ReturningSyntax {
    bool insert = false;
    bool update = false;
    bool deletes = false;
};

/// Which statements can end in RETURNING. Dialects not listed have none.
[[nodiscard]] constexpr ReturningSyntax returning_syntax(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::SQLite: case SQLDialect::DuckDB: case SQLDialect::Firebird:
            return {true, true, true};
        case SQLDialect::MariaDB:
            return {true, false, true};
        default:
            if (d == SQLDialect::ANSI || is_postgres_family(d)) return {true, true, true};
            return {};
    }
}

/// INSERT ... ON CONFLICT
[[nodiscard]] constexpr bool supports_on_conflict(SQLDialect d) noexcept {
    return d == SQLDialect::ANSI || is_postgres_family(d) || d == SQLDialect::SQLite || d == SQLDialect::DuckDB;
}

/// How a dialect writes ARRAY[1, 2]
enum class ArrayLiteralStyle : uint8_t {
    Keyword,    ///< ARRAY[1, 2]
    Brackets,   ///< [1, 2]
    Function,   ///< array(1, 2)
    None        ///< no array literal
};

[[nodiscard]] constexpr ArrayLiteralStyle array_literal_style(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::ANSI: case SQLDialect::DuckDB: case SQLDialect::BigQuery: case SQLDialect::Presto:
        case SQLDialect::Trino: case SQLDialect::Athena: case SQLDialect::H2: case SQLDialect::HSQLDB:
            return ArrayLiteralStyle::Keyword;
        case SQLDialect::ClickHouse: case SQLDialect::Snowflake:
            return ArrayLiteralStyle::Brackets;
        case SQLDialect::SparkSQL: case SQLDialect::Databricks: case SQLDialect::Hive: case SQLDialect::Impala:
            return ArrayLiteralStyle::Function;
        default:
            return is_postgres_family(d) ? ArrayLiteralStyle::Keyword : ArrayLiteralStyle::None;
    }
}


/// ============================================================================
/// Query features that only some dialects have
/// ============================================================================

/// a IS [NOT] DISTINCT FROM b: the comparison that treats two NULLs as equal
enum class DistinctFromStyle : uint8_t {
    Native,      ///< a IS DISTINCT FROM b
    NullSafeEq,  ///< NOT (a <=> b)
    IsOperator,  ///< a IS NOT b
    None
};

[[nodiscard]] constexpr DistinctFromStyle distinct_from_style(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::ANSI: case SQLDialect::DuckDB: case SQLDialect::Snowflake: case SQLDialect::BigQuery:
        case SQLDialect::Presto: case SQLDialect::Trino: case SQLDialect::Athena: case SQLDialect::H2:
        case SQLDialect::HSQLDB: case SQLDialect::Firebird:
            return DistinctFromStyle::Native;
        case SQLDialect::SparkSQL: case SQLDialect::Databricks: case SQLDialect::Hive:
            return DistinctFromStyle::NullSafeEq;
        case SQLDialect::SQLite:
            return DistinctFromStyle::IsOperator;
        default:
            if (is_postgres_family(d)) return DistinctFromStyle::Native;
            if (is_mysql_family(d)) return DistinctFromStyle::NullSafeEq;
            return DistinctFromStyle::None;
    }
}

/// SELECT DISTINCT ON (a, b) ...
[[nodiscard]] constexpr bool supports_distinct_on(SQLDialect d) noexcept {
    return is_postgres_family(d) || d == SQLDialect::DuckDB;
}

/// WINDOW w AS (...) after HAVING. Dialects not listed write the window inline where OVER w is used.
[[nodiscard]] constexpr bool supports_window_clause(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::ANSI: case SQLDialect::SQLite: case SQLDialect::DuckDB: case SQLDialect::BigQuery:
        case SQLDialect::Snowflake: case SQLDialect::Redshift: case SQLDialect::ClickHouse:
        case SQLDialect::SparkSQL: case SQLDialect::Databricks: case SQLDialect::Hive: case SQLDialect::Vertica:
        case SQLDialect::H2: case SQLDialect::MariaDB: case SQLDialect::MySQL: case SQLDialect::TiDB:
            return true;
        default:
            return is_postgres_family(d);
    }
}

/// SELECT ... QUALIFY condition on window functions. Other dialects get a subquery that filters the
/// window function (when the query is simple enough) or an error.
[[nodiscard]] constexpr bool supports_qualify(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::Snowflake: case SQLDialect::BigQuery: case SQLDialect::DuckDB:
        case SQLDialect::Teradata: case SQLDialect::Databricks: case SQLDialect::Redshift:
            return true;
        default:
            return false;
    }
}

/// Dialects that have no QUALIFY get the subquery, except these, which raise an error instead
[[nodiscard]] constexpr bool qualify_rewrite_allowed(SQLDialect d) noexcept {
    return d != SQLDialect::ClickHouse && d != SQLDialect::SparkSQL && d != SQLDialect::Hive;
}

/// QUALIFY comes before the WINDOW clause (BigQuery) and not after it
[[nodiscard]] constexpr bool qualify_before_window(SQLDialect d) noexcept {
    return d == SQLDialect::BigQuery;
}

/// How a dialect joins to a subquery or function that uses columns of the tables on its left
enum class LateralStyle : uint8_t {
    Lateral,        ///< CROSS JOIN LATERAL, LEFT JOIN LATERAL ... ON TRUE
    Apply,          ///< CROSS APPLY, OUTER APPLY
    ApplyOrLateral, ///< APPLY when there is no ON condition, LATERAL with ON otherwise (Oracle 12c)
    None
};

[[nodiscard]] constexpr LateralStyle lateral_style(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::SQLServer: case SQLDialect::AzureSynapse:
            return LateralStyle::Apply;
        case SQLDialect::Oracle:
            return LateralStyle::ApplyOrLateral;
        case SQLDialect::SQLite: case SQLDialect::MariaDB: case SQLDialect::ClickHouse: case SQLDialect::BigQuery:
        case SQLDialect::Redshift: case SQLDialect::Teradata: case SQLDialect::Hive:
            return LateralStyle::None;
        default:
            return LateralStyle::Lateral;
    }
}

/// CREATE OR REPLACE TABLE
[[nodiscard]] constexpr bool supports_create_or_replace_table(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::ANSI: case SQLDialect::PostgreSQL: case SQLDialect::Snowflake: case SQLDialect::BigQuery:
        case SQLDialect::DuckDB: case SQLDialect::Databricks: case SQLDialect::SparkSQL:
            return true;
        default:
            return false;
    }
}

/// What a dialect does with SELECT a INTO new_table FROM t
enum class SelectIntoStyle : uint8_t {
    Keep,           ///< PostgreSQL, SQL Server: written as it is
    CreateTableAs,  ///< CREATE TABLE new_table AS SELECT a FROM t
    None            ///< no statement that does the same
};

[[nodiscard]] constexpr SelectIntoStyle select_into_style(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::PostgreSQL: case SQLDialect::SQLServer: case SQLDialect::AzureSynapse:
        case SQLDialect::Greenplum: case SQLDialect::Citus: case SQLDialect::TimescaleDB:
            return SelectIntoStyle::Keep;
        case SQLDialect::DB2: case SQLDialect::Teradata: case SQLDialect::ClickHouse:
        case SQLDialect::Informix: case SQLDialect::Firebird: case SQLDialect::SAPHANA:
            return SelectIntoStyle::None;
        default:
            return SelectIntoStyle::CreateTableAs;
    }
}

/// MERGE INTO target USING source ON ... WHEN MATCHED / NOT MATCHED ...
struct MergeSyntax {
    bool merge = false;
    bool by_source = false;         ///< WHEN NOT MATCHED BY SOURCE
    bool by_target_keyword = false; ///< WHEN NOT MATCHED BY TARGET is accepted (it is the default)
    bool oracle_form = false;       ///< one UPDATE and one INSERT clause, conditions are written as WHERE
};

[[nodiscard]] constexpr MergeSyntax merge_syntax(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::ANSI: case SQLDialect::Snowflake: case SQLDialect::DB2: case SQLDialect::DuckDB:
        case SQLDialect::Trino:
            return {true, false, false, false};
        case SQLDialect::PostgreSQL:
            return {true, true, true, false};  // BY SOURCE needs PostgreSQL 17
        case SQLDialect::SQLServer: case SQLDialect::BigQuery: case SQLDialect::Databricks:
            return {true, true, true, false};
        case SQLDialect::Oracle:
            return {true, false, false, true};
        default:
            return {};
    }
}

/// How a dialect can have a VALUES list as a table
enum class ValuesStyle : uint8_t {
    Standard,  ///< (VALUES (1, 'a'), (2, 'b')) AS v(x, y)
    MySqlRow,  ///< (VALUES ROW(1, 'a'), ROW(2, 'b')) AS v(x, y)
    None
};

[[nodiscard]] constexpr ValuesStyle values_style(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::Oracle: case SQLDialect::BigQuery: case SQLDialect::ClickHouse: case SQLDialect::Teradata:
        case SQLDialect::Spanner: case SQLDialect::Hive: case SQLDialect::Impala:
            return ValuesStyle::None;
        default:
            return is_mysql_family(d) ? ValuesStyle::MySqlRow : ValuesStyle::Standard;
    }
}

/// VALUES (1, 2) as a statement of its own
[[nodiscard]] constexpr bool supports_values_statement(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::ANSI: case SQLDialect::SQLite: case SQLDialect::DuckDB: case SQLDialect::DB2:
        case SQLDialect::H2: case SQLDialect::HSQLDB: case SQLDialect::Presto: case SQLDialect::Trino:
        case SQLDialect::Athena: case SQLDialect::SparkSQL: case SQLDialect::Databricks:
            return true;
        default:
            return is_postgres_family(d) || is_mysql_family(d);
    }
}

/// How a dialect writes an aggregate that sorts its input: string_agg(a, ',' ORDER BY b)
enum class AggOrderStyle : uint8_t {
    Inside,       ///< string_agg(a, ',' ORDER BY b)
    GroupConcat,  ///< GROUP_CONCAT(a ORDER BY b SEPARATOR ',')
    WithinGroup,  ///< STRING_AGG(a, ',') WITHIN GROUP (ORDER BY b)
    ListAgg,      ///< LISTAGG(a, ',') WITHIN GROUP (ORDER BY b)
    SqliteGroupConcat,  ///< group_concat(a, ',' ORDER BY b)
    None
};

[[nodiscard]] constexpr AggOrderStyle agg_order_style(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::ANSI: case SQLDialect::DuckDB: case SQLDialect::BigQuery: case SQLDialect::H2:
        case SQLDialect::HSQLDB:
            return AggOrderStyle::Inside;
        case SQLDialect::SQLServer: case SQLDialect::AzureSynapse:
            return AggOrderStyle::WithinGroup;
        case SQLDialect::Oracle: case SQLDialect::DB2: case SQLDialect::Snowflake: case SQLDialect::Redshift:
            return AggOrderStyle::ListAgg;
        case SQLDialect::SQLite:
            return AggOrderStyle::SqliteGroupConcat;
        default:
            if (is_postgres_family(d)) return AggOrderStyle::Inside;
            if (is_mysql_family(d)) return AggOrderStyle::GroupConcat;
            return AggOrderStyle::None;
    }
}

/// BETWEEN SYMMETRIC l AND h
[[nodiscard]] constexpr bool supports_between_symmetric(SQLDialect d) noexcept {
    return d == SQLDialect::ANSI || is_postgres_family(d);
}

/// How a dialect writes an interval literal
enum class IntervalStyle : uint8_t {
    StringLiteral,  ///< INTERVAL '1 day'
    NumberUnit,     ///< INTERVAL 1 DAY
    QuotedUnit,     ///< INTERVAL '1' DAY
    None
};

[[nodiscard]] constexpr IntervalStyle interval_style(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::ANSI: case SQLDialect::DuckDB: case SQLDialect::Snowflake: case SQLDialect::Redshift:
        case SQLDialect::Trino: case SQLDialect::Presto: case SQLDialect::Athena: case SQLDialect::SparkSQL:
        case SQLDialect::Databricks: case SQLDialect::Vertica: case SQLDialect::H2: case SQLDialect::HSQLDB:
            return IntervalStyle::StringLiteral;
        case SQLDialect::BigQuery: case SQLDialect::ClickHouse:
            return IntervalStyle::NumberUnit;
        case SQLDialect::Oracle: case SQLDialect::Teradata:
            return IntervalStyle::QuotedUnit;
        default:
            if (is_postgres_family(d)) return IntervalStyle::StringLiteral;
            if (is_mysql_family(d)) return IntervalStyle::NumberUnit;
            return IntervalStyle::None;
    }
}

/// ARRAY(SELECT ...)
[[nodiscard]] constexpr bool supports_array_subquery(SQLDialect d) noexcept {
    return d == SQLDialect::BigQuery || is_postgres_family(d);
}

/// a[1:2]
[[nodiscard]] constexpr bool supports_array_slice(SQLDialect d) noexcept {
    return d == SQLDialect::DuckDB || is_postgres_family(d);
}

/// What a database says about PIVOT and UNPIVOT
struct PivotSyntax {
    bool has = false;               // PIVOT and UNPIVOT exist
    bool aggregate_alias = false;   // PIVOT (SUM(x) AS total FOR ...)
    bool several_aggregates = false;
    bool value_alias = false;       // IN ('Q1' AS q1)
    bool values_are_names = false;  // SQL Server: IN ([Q1], [Q2])
    bool include_nulls = false;     // UNPIVOT INCLUDE NULLS
    bool unpivot_alias = false;     // UNPIVOT (v FOR k IN (a AS 'x'))
    bool unpivot_alias_literal = false;  // ... the alias is a string, not a name
    bool needs_alias = false;       // the pivoted table must be named
};

[[nodiscard]] constexpr PivotSyntax pivot_syntax(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::SQLServer: return {true, false, false, false, true, false, false, false, true};
        case SQLDialect::Oracle: return {true, true, true, true, false, true, true, true, false};
        case SQLDialect::Snowflake: return {true, false, false, false, false, true, false, false, false};
        case SQLDialect::SparkSQL:
        case SQLDialect::Databricks: return {true, true, true, true, false, true, true, false, false};
        case SQLDialect::BigQuery: return {true, true, true, true, false, true, true, true, false};
        default: return {};
    }
}

/// WITH [RECURSIVE] name AS (... UNION ALL ... references name ...)
[[nodiscard]] constexpr bool supports_recursive_cte(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::PostgreSQL: case SQLDialect::CockroachDB: case SQLDialect::Greenplum:
        case SQLDialect::Redshift: case SQLDialect::MySQL: case SQLDialect::MariaDB: case SQLDialect::TiDB:
        case SQLDialect::SQLite: case SQLDialect::SQLServer: case SQLDialect::DuckDB: case SQLDialect::BigQuery:
        case SQLDialect::Snowflake: case SQLDialect::Trino: case SQLDialect::Oracle: case SQLDialect::DB2:
            return true;
        default:
            return false;
    }
}

/// Written WITH RECURSIVE; SQL Server, Oracle and DB2 write plain WITH
[[nodiscard]] constexpr bool recursive_keyword(SQLDialect d) noexcept {
    return d != SQLDialect::SQLServer && d != SQLDialect::Oracle && d != SQLDialect::DB2;
}

/// Databases whose JSON operators and paths are the same language
[[nodiscard]] constexpr int json_family(SQLDialect d) noexcept {
    if (is_postgres_family(d)) return 1;
    if (d == SQLDialect::MySQL || d == SQLDialect::MariaDB || d == SQLDialect::TiDB) return 2;
    return 10 + static_cast<int>(d);
}

/// SQLite, DuckDB and MySQL read a -> '$.a.b[0]'; for SQLite and DuckDB a -> 'a' is a key and a -> 0 an index
[[nodiscard]] constexpr bool json_arrow_takes_path(SQLDialect d) noexcept {
    return d == SQLDialect::MySQL || d == SQLDialect::MariaDB || d == SQLDialect::TiDB || d == SQLDialect::SQLite ||
           d == SQLDialect::DuckDB;
}

/// t1 ASOF JOIN t2 ...
[[nodiscard]] constexpr bool supports_asof_join(SQLDialect d) noexcept {
    return d == SQLDialect::DuckDB || d == SQLDialect::ClickHouse || d == SQLDialect::Snowflake;
}

/// ASOF JOIN ... MATCH_CONDITION (a >= b) ON equalities, instead of one ON condition
[[nodiscard]] constexpr bool asof_uses_match_condition(SQLDialect d) noexcept {
    return d == SQLDialect::Snowflake;
}

/// UPSERT INTO
[[nodiscard]] constexpr bool supports_upsert_statement(SQLDialect d) noexcept {
    return d == SQLDialect::CockroachDB;
}

// ============================================================================
/// DDL: CREATE, ALTER and DROP
///
/// Facts about what each database can say. Dialects not listed in a function can write the
/// construct, except where the function says it lists the dialects that can.
// ============================================================================

/// The family a database belongs to for type names, collations and options that mean the same
/// inside the family. Generic: no type translation is made, names pass through unchanged.
enum class TypeGroup : uint8_t { Generic, Postgres, MySQL, SQLServer, Oracle, SQLite, BigQuery };

[[nodiscard]] constexpr TypeGroup type_group(SQLDialect d) noexcept {
    if (is_postgres_family(d)) return TypeGroup::Postgres;
    if (is_mysql_family(d)) return TypeGroup::MySQL;
    switch (d) {
        case SQLDialect::MariaDB: return TypeGroup::MySQL;
        case SQLDialect::SQLServer: case SQLDialect::AzureSynapse: return TypeGroup::SQLServer;
        case SQLDialect::Oracle: return TypeGroup::Oracle;
        case SQLDialect::SQLite: return TypeGroup::SQLite;
        case SQLDialect::BigQuery: return TypeGroup::BigQuery;
        default: return TypeGroup::Generic;
    }
}

/// True when the statement read in `source` uses names and options that mean the same in `target`
[[nodiscard]] constexpr bool same_ddl_family(SQLDialect source, SQLDialect target) noexcept {
    return source == target || (type_group(source) == type_group(target) && type_group(target) != TypeGroup::Generic);
}

/// DROP ... IF EXISTS
[[nodiscard]] constexpr bool supports_drop_if_exists(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::Oracle: case SQLDialect::Teradata: case SQLDialect::DB2: case SQLDialect::Informix:
        case SQLDialect::Firebird: case SQLDialect::Derby: case SQLDialect::SAPHANA:
            return false;
        default:
            return true;
    }
}

/// CREATE TABLE | SCHEMA | SEQUENCE IF NOT EXISTS
[[nodiscard]] constexpr bool supports_create_if_not_exists(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::Oracle: case SQLDialect::SQLServer: case SQLDialect::AzureSynapse: case SQLDialect::Teradata:
        case SQLDialect::DB2: case SQLDialect::Informix: case SQLDialect::Firebird: case SQLDialect::Derby:
        case SQLDialect::SAPHANA:
            return false;
        default:
            return true;
    }
}

/// DROP TABLE | VIEW | INDEX | SCHEMA ... CASCADE (and RESTRICT). Schemas can be dropped with CASCADE more widely.
[[nodiscard]] constexpr bool supports_drop_cascade(SQLDialect d, bool schema) noexcept {
    if (is_postgres_family(d)) return true;
    switch (d) {
        case SQLDialect::Redshift: case SQLDialect::Snowflake: case SQLDialect::DuckDB: case SQLDialect::Vertica:
            return true;
        case SQLDialect::BigQuery: case SQLDialect::Trino: case SQLDialect::Presto: case SQLDialect::Athena:
        case SQLDialect::SparkSQL: case SQLDialect::Databricks: case SQLDialect::Hive: case SQLDialect::Impala:
        case SQLDialect::H2:
            return schema;
        default:
            return false;
    }
}

/// DROP TABLE a, b
[[nodiscard]] constexpr bool supports_drop_multiple(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::Oracle: case SQLDialect::SQLite: case SQLDialect::BigQuery: case SQLDialect::Snowflake:
        case SQLDialect::DB2: case SQLDialect::Teradata: case SQLDialect::Trino: case SQLDialect::Presto:
        case SQLDialect::Athena: case SQLDialect::SparkSQL: case SQLDialect::Databricks: case SQLDialect::Impala:
            return false;
        default:
            return true;
    }
}

/// TRUNCATE (SQLite has none)
[[nodiscard]] constexpr bool supports_truncate(SQLDialect d) noexcept {
    return d != SQLDialect::SQLite;
}

/// CREATE INDEX (these databases have no plain indexes)
[[nodiscard]] constexpr bool supports_create_index(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::BigQuery: case SQLDialect::Snowflake: case SQLDialect::Redshift: case SQLDialect::Trino:
        case SQLDialect::Presto: case SQLDialect::Athena: case SQLDialect::Hive: case SQLDialect::Impala:
        case SQLDialect::Drill: case SQLDialect::SparkSQL: case SQLDialect::Databricks: case SQLDialect::ClickHouse:
        case SQLDialect::Dremio: case SQLDialect::Vertica: case SQLDialect::Exasol:
            return false;
        default:
            return true;
    }
}

/// CREATE INDEX IF NOT EXISTS
[[nodiscard]] constexpr bool supports_index_if_not_exists(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::MySQL: case SQLDialect::TiDB: case SQLDialect::SingleStore: case SQLDialect::Oracle:
        case SQLDialect::SQLServer: case SQLDialect::AzureSynapse: case SQLDialect::DB2: case SQLDialect::Teradata:
            return false;
        default:
            return true;
    }
}

/// CREATE SEQUENCE
[[nodiscard]] constexpr bool supports_sequence(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::MySQL: case SQLDialect::SingleStore: case SQLDialect::SQLite: case SQLDialect::BigQuery:
        case SQLDialect::ClickHouse: case SQLDialect::Redshift: case SQLDialect::Trino: case SQLDialect::Presto:
        case SQLDialect::Athena: case SQLDialect::Hive: case SQLDialect::Impala: case SQLDialect::Drill:
        case SQLDialect::SparkSQL: case SQLDialect::Databricks: case SQLDialect::Dremio: case SQLDialect::Spanner:
            return false;
        default:
            return true;
    }
}

/// COMMENT ON ... IS 'text' (these databases have it)
[[nodiscard]] constexpr bool supports_comment_on(SQLDialect d) noexcept {
    if (is_postgres_family(d)) return true;
    switch (d) {
        case SQLDialect::Redshift: case SQLDialect::Oracle: case SQLDialect::DB2: case SQLDialect::Snowflake:
        case SQLDialect::H2: case SQLDialect::Teradata: case SQLDialect::Trino: case SQLDialect::Databricks:
        case SQLDialect::SparkSQL: case SQLDialect::Vertica: case SQLDialect::SAPHANA: case SQLDialect::Exasol:
        case SQLDialect::DuckDB: case SQLDialect::HSQLDB: case SQLDialect::Netezza:
            return true;
        default:
            return false;
    }
}

/// CREATE MATERIALIZED VIEW (these databases have it)
[[nodiscard]] constexpr bool supports_materialized_view(SQLDialect d) noexcept {
    if (is_postgres_family(d)) return true;
    switch (d) {
        case SQLDialect::Redshift: case SQLDialect::Snowflake: case SQLDialect::BigQuery: case SQLDialect::Oracle:
        case SQLDialect::Databricks: case SQLDialect::Trino: case SQLDialect::ClickHouse: case SQLDialect::Teradata:
        case SQLDialect::DB2: case SQLDialect::Vertica:
            return true;
        default:
            return false;
    }
}

/// CREATE TEMPORARY VIEW (these databases have it)
[[nodiscard]] constexpr bool supports_temporary_view(SQLDialect d) noexcept {
    if (is_postgres_family(d)) return true;
    switch (d) {
        case SQLDialect::SQLite: case SQLDialect::Snowflake: case SQLDialect::DuckDB: case SQLDialect::Redshift:
        case SQLDialect::SparkSQL: case SQLDialect::Databricks: case SQLDialect::Hive: case SQLDialect::H2:
            return true;
        default:
            return false;
    }
}

/// CREATE OR REPLACE VIEW (SQL Server writes CREATE OR ALTER VIEW, handled apart)
[[nodiscard]] constexpr bool supports_create_or_replace_view(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::SQLite: case SQLDialect::SQLServer: case SQLDialect::AzureSynapse: case SQLDialect::DB2:
        case SQLDialect::Teradata: case SQLDialect::Informix: case SQLDialect::Firebird: case SQLDialect::Derby:
            return false;
        default:
            return true;
    }
}

/// CREATE VIEW IF NOT EXISTS (these databases have it; PostgreSQL only for materialized views)
[[nodiscard]] constexpr bool supports_view_if_not_exists(SQLDialect d, bool materialized) noexcept {
    if (is_postgres_family(d)) return materialized;
    switch (d) {
        case SQLDialect::SQLite: case SQLDialect::BigQuery: case SQLDialect::Snowflake: case SQLDialect::DuckDB:
        case SQLDialect::MariaDB: case SQLDialect::ClickHouse: case SQLDialect::Trino: case SQLDialect::SparkSQL:
        case SQLDialect::Databricks: case SQLDialect::Hive: case SQLDialect::H2:
            return true;
        default:
            return false;
    }
}

/// SAVEPOINT, ROLLBACK TO and RELEASE
[[nodiscard]] constexpr bool supports_savepoint(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::BigQuery: case SQLDialect::Snowflake: case SQLDialect::ClickHouse: case SQLDialect::Redshift:
        case SQLDialect::Athena: case SQLDialect::Presto: case SQLDialect::Trino: case SQLDialect::Hive:
        case SQLDialect::SparkSQL: case SQLDialect::Databricks: case SQLDialect::Impala: case SQLDialect::Drill:
            return false;
        default:
            return true;
    }
}

/// GENERATED { ALWAYS | BY DEFAULT } AS IDENTITY (these databases have it)
[[nodiscard]] constexpr bool supports_generated_identity(SQLDialect d) noexcept {
    return is_postgres_family(d) || d == SQLDialect::Oracle || d == SQLDialect::DB2 || d == SQLDialect::Teradata;
}

/// Generated columns: GENERATED ALWAYS AS (expr) [STORED | VIRTUAL]
struct GeneratedColumnSyntax {
    bool supported;
    bool stored;     ///< STORED can be written
    bool virtual_;   ///< VIRTUAL can be written
};

[[nodiscard]] constexpr GeneratedColumnSyntax generated_column_syntax(SQLDialect d) noexcept {
    switch (type_group(d)) {
        case TypeGroup::Postgres: case TypeGroup::MySQL: case TypeGroup::SQLite: return {true, true, true};
        case TypeGroup::Oracle: return {true, false, true};
        default: break;
    }
    if (d == SQLDialect::DuckDB) return {true, false, true};
    return {false, false, false};
}

/// COMMENT 'text' on a column in CREATE TABLE (these databases have it)
[[nodiscard]] constexpr bool supports_column_comment(SQLDialect d) noexcept {
    switch (d) {
        case SQLDialect::Snowflake: case SQLDialect::ClickHouse: case SQLDialect::SparkSQL: case SQLDialect::Databricks:
        case SQLDialect::Hive: case SQLDialect::Impala:
            return true;
        default:
            return type_group(d) == TypeGroup::MySQL;
    }
}

/// CREATE DATABASE
[[nodiscard]] constexpr bool supports_create_database(SQLDialect d) noexcept {
    return d != SQLDialect::SQLite && d != SQLDialect::BigQuery && d != SQLDialect::Oracle && d != SQLDialect::DuckDB;
}

/// CREATE SCHEMA
[[nodiscard]] constexpr bool supports_create_schema(SQLDialect d) noexcept {
    return d != SQLDialect::SQLite && d != SQLDialect::Oracle && d != SQLDialect::ClickHouse;
}

/// Several actions in one ALTER TABLE, separated by commas
[[nodiscard]] constexpr bool supports_alter_multiple(SQLDialect d) noexcept {
    return type_group(d) == TypeGroup::Postgres || type_group(d) == TypeGroup::MySQL || d == SQLDialect::BigQuery;
}

/// ALTER TABLE ... ADD COLUMN IF NOT EXISTS (these databases have it)
[[nodiscard]] constexpr bool supports_add_column_if_not_exists(SQLDialect d) noexcept {
    return is_postgres_family(d) || d == SQLDialect::BigQuery || d == SQLDialect::Snowflake || d == SQLDialect::DuckDB ||
           d == SQLDialect::MariaDB || d == SQLDialect::Databricks;
}

/// ALTER TABLE ... DROP COLUMN | CONSTRAINT IF EXISTS (these databases have it)
[[nodiscard]] constexpr bool supports_alter_drop_if_exists(SQLDialect d) noexcept {
    return is_postgres_family(d) || d == SQLDialect::BigQuery || d == SQLDialect::SQLServer || d == SQLDialect::AzureSynapse ||
           d == SQLDialect::MariaDB || d == SQLDialect::DuckDB || d == SQLDialect::Snowflake || d == SQLDialect::Databricks;
}

/// ALTER TABLE IF EXISTS
[[nodiscard]] constexpr bool supports_alter_if_exists(SQLDialect d) noexcept {
    return is_postgres_family(d) || d == SQLDialect::BigQuery || d == SQLDialect::Snowflake || d == SQLDialect::DuckDB ||
           d == SQLDialect::Databricks;
}

/// Arrays written after the type: INT[]
[[nodiscard]] constexpr bool supports_array_suffix(SQLDialect d) noexcept {
    return is_postgres_family(d) || d == SQLDialect::DuckDB;
}

/// Types written with angle brackets: ARRAY<INT64>
[[nodiscard]] constexpr bool supports_angle_types(SQLDialect d) noexcept {
    return d == SQLDialect::BigQuery || d == SQLDialect::SparkSQL || d == SQLDialect::Databricks || d == SQLDialect::Hive ||
           d == SQLDialect::Impala;
}

// ============================================================================
/// Verify Concept Satisfaction
/// ============================================================================

static_assert(libglot::DialectTraits<SQLDialectTraits>,
    "SQLDialectTraits must satisfy libglot::DialectTraits concept");

} // namespace libglot::sql
