#pragma once

#include "../../../../core/include/libglot/ast/node.h"
#include "../../../../core/include/libglot/util/arena.h"
#include "../../../../libsqlglot/include/libsqlglot/tokens.h"  // For TokenType (Phase A shim)
#include "tokens.h"
#include "dialect_traits.h"
#include <string>
#include <vector>
#include <string_view>
#include <utility>

namespace libglot::sql {

/// ============================================================================
/// SQL AST Node Types - Complete SQL92-SQL:2023 Coverage
/// ============================================================================
/// Comprehensive AST supporting:
/// - DML: SELECT, INSERT, UPDATE, DELETE, MERGE
/// - DDL: CREATE/DROP/ALTER TABLE, VIEW, INDEX, SCHEMA, DATABASE
/// - DQL: CTEs, window functions, set operations, subqueries
/// - Procedural: stored procedures, functions, triggers, cursors
/// - Advanced: PIVOT/UNPIVOT, TABLESAMPLE, QUALIFY, LATERAL joins
/// - Dialect-specific: BigQuery ML, T-SQL features, PL/SQL constructs
/// ============================================================================

/// ============================================================================
/// Node Kind Enumeration
/// ============================================================================

enum class SQLNodeKind : uint16_t {
    // ========================================================================
    // Literals & Basic Expressions
    // ========================================================================
    LITERAL,          // Literal value (number, string, NULL, TRUE, FALSE)
    COLUMN,           // Column reference (table.column)
    STAR,             // SELECT * or table.*
    PARAMETER,        // Placeholder (?, $1, :name, @name)

    // ========================================================================
    // Operators
    // ========================================================================
    BINARY_OP,        // Binary operator (=, <, +, AND, OR, etc.)
    UNARY_OP,         // Unary operator (NOT, IS NULL, etc.)

    // ========================================================================
    // Expressions
    // ========================================================================
    FUNCTION_CALL,    // Function call: func(args)
    CASE_EXPR,        // CASE WHEN ... THEN ... ELSE ... END
    CAST_EXPR,        // CAST(expr AS type)
    COALESCE_EXPR,    // COALESCE(expr1, expr2, ...)
    NULLIF_EXPR,      // NULLIF(expr1, expr2)
    BETWEEN_EXPR,     // expr BETWEEN low AND high
    IN_EXPR,          // expr IN (values)
    EXISTS_EXPR,      // EXISTS (subquery)
    ANY_EXPR,         // ANY(subquery)
    ALL_EXPR,         // ALL(subquery)
    SUBQUERY_EXPR,    // (SELECT ...)
    ARRAY_LITERAL,    // [1, 2, 3]
    ARRAY_INDEX,      // array[index]
    INTERVAL_EXPR,    // INTERVAL '1 day'
    JSON_EXPR,        // JSON operations (->, ->>, #>, #>>)
    REGEX_MATCH,      // REGEXP, RLIKE, SIMILAR TO
    ALIAS,            // expr AS alias
    COLLATE_EXPR,     // expr COLLATE name

    // ========================================================================
    // Window Functions
    // ========================================================================
    WINDOW_FUNCTION,  // Window function with OVER clause
    WINDOW_SPEC,      // OVER (PARTITION BY ... ORDER BY ... ROWS/RANGE ...)
    PARTITION_BY,     // PARTITION BY clause
    FRAME_CLAUSE,     // ROWS/RANGE frame specification

    // ========================================================================
    // Table References & Joins
    // ========================================================================
    TABLE_REF,        // Table reference (database.schema.table AS alias)
    JOIN_CLAUSE,      // JOIN operation
    LATERAL_JOIN,     // LATERAL subquery
    VALUES_CLAUSE,    // VALUES (row1), (row2), ...
    TABLESAMPLE,      // TABLESAMPLE (percent)

    // ========================================================================
    // SELECT Components
    // ========================================================================
    SELECT_STMT,      // SELECT statement
    CTE,              // Common Table Expression
    WITH_CLAUSE,      // WITH clause (contains CTEs)
    ORDER_BY_ITEM,    // ORDER BY item (expr ASC/DESC)
    LIMIT_CLAUSE,     // LIMIT/OFFSET clause
    QUALIFY_CLAUSE,   // QUALIFY (window function filter)
    GROUPING_SET,     // A composite column (a, b) inside ROLLUP or CUBE

    // ========================================================================
    // Set Operations
    // ========================================================================
    UNION_STMT,       // UNION / UNION ALL
    INTERSECT_STMT,   // INTERSECT
    EXCEPT_STMT,      // EXCEPT / MINUS

    // ========================================================================
    // DML Statements
    // ========================================================================
    INSERT_STMT,      // INSERT INTO table VALUES / SELECT
    UPDATE_STMT,      // UPDATE table SET ... WHERE
    DELETE_STMT,      // DELETE FROM table WHERE
    MERGE_STMT,       // MERGE (UPSERT)
    TRUNCATE_STMT,    // TRUNCATE TABLE

    // ========================================================================
    // DDL Statements - Tables & Indexes
    // ========================================================================
    CREATE_TABLE_STMT,    // CREATE TABLE
    DROP_TABLE_STMT,      // DROP TABLE
    ALTER_TABLE_STMT,     // ALTER TABLE
    COLUMN_DEF,           // Column definition (for CREATE TABLE)
    TABLE_CONSTRAINT,     // Table constraint (PRIMARY KEY, FOREIGN KEY, etc.)
    CREATE_INDEX_STMT,    // CREATE INDEX
    DROP_INDEX_STMT,      // DROP INDEX

    // ========================================================================
    // DDL Statements - Views & Schemas
    // ========================================================================
    CREATE_VIEW_STMT,     // CREATE VIEW
    DROP_VIEW_STMT,       // DROP VIEW
    CREATE_SCHEMA_STMT,   // CREATE SCHEMA / DATABASE
    DROP_SCHEMA_STMT,     // DROP SCHEMA / DATABASE
    CREATE_DATABASE_STMT, // CREATE DATABASE (alias for schema)
    DROP_DATABASE_STMT,   // DROP DATABASE (alias for schema)
    CREATE_SEQUENCE_STMT, // CREATE SEQUENCE
    DROP_SEQUENCE_STMT,   // DROP SEQUENCE
    COMMENT_STMT,         // COMMENT ON ... IS

    // ========================================================================
    // DDL Statements - Advanced
    // ========================================================================
    CREATE_TABLESPACE_STMT,  // CREATE TABLESPACE
    PARTITION_SPEC,          // Table partitioning specification
    CREATE_INDEX_ADV,        // Advanced CREATE INDEX (partial, concurrent)

    // ========================================================================
    // Transaction Statements
    // ========================================================================
    BEGIN_STMT,           // BEGIN / START TRANSACTION
    COMMIT_STMT,          // COMMIT
    ROLLBACK_STMT,        // ROLLBACK
    SAVEPOINT_STMT,       // SAVEPOINT

    // ========================================================================
    // Utility Statements
    // ========================================================================
    SET_STMT,             // SET variable = value
    SHOW_STMT,            // SHOW TABLES / DATABASES / etc.
    DESCRIBE_STMT,        // DESCRIBE table
    EXPLAIN_STMT,         // EXPLAIN query
    ANALYZE_STMT,         // ANALYZE table
    VACUUM_STMT,          // VACUUM table
    GRANT_STMT,           // GRANT privileges
    REVOKE_STMT,          // REVOKE privileges

    // ========================================================================
    // Stored Procedures & Functions
    // ========================================================================
    CREATE_PROCEDURE_STMT,   // CREATE PROCEDURE / FUNCTION
    DROP_PROCEDURE_STMT,     // DROP PROCEDURE / FUNCTION
    CALL_PROCEDURE_STMT,     // CALL procedure_name
    DECLARE_VAR_STMT,        // DECLARE variable
    DECLARE_CURSOR_STMT,     // DECLARE CURSOR
    ASSIGNMENT_STMT,         // Variable assignment (SET var = val, var := val)
    RETURN_STMT,             // RETURN expression
    IF_STMT,                 // IF condition THEN ... END IF
    WHILE_LOOP,              // WHILE condition DO ... END WHILE
    FOR_LOOP,                // FOR var IN ... LOOP ... END LOOP
    LOOP_STMT,               // LOOP ... END LOOP (infinite loop)
    BREAK_STMT,              // BREAK / EXIT
    CONTINUE_STMT,           // CONTINUE
    BEGIN_END_BLOCK,         // BEGIN ... END block
    DO_BLOCK,                // DO $$ ... $$ (PostgreSQL anonymous block)
    EXCEPTION_BLOCK,         // EXCEPTION handler block
    RAISE_STMT,              // RAISE / SIGNAL error
    OPEN_CURSOR_STMT,        // OPEN cursor
    FETCH_CURSOR_STMT,       // FETCH cursor
    CLOSE_CURSOR_STMT,       // CLOSE cursor
    DELIMITER_STMT,          // DELIMITER command (MySQL)

    // ========================================================================
    // Triggers
    // ========================================================================
    CREATE_TRIGGER_STMT,     // CREATE TRIGGER
    DROP_TRIGGER_STMT,       // DROP TRIGGER

    // ========================================================================
    // Advanced Features
    // ========================================================================
    PIVOT_CLAUSE,            // PIVOT
    UNPIVOT_CLAUSE,          // UNPIVOT
    GROUPING_SETS,           // GROUPING SETS
    ROLLUP_CLAUSE,           // ROLLUP
    CUBE_CLAUSE,             // CUBE

    // ========================================================================
    // BigQuery ML
    // ========================================================================
    CREATE_MODEL_STMT,       // CREATE MODEL (BigQuery ML)
    DROP_MODEL_STMT,         // DROP MODEL
    ML_PREDICT_EXPR,         // ML.PREDICT()
    ML_EVALUATE_EXPR,        // ML.EVALUATE()
    ML_TRAINING_INFO_EXPR,   // ML.TRAINING_INFO()

    // ========================================================================
    // Sentinel
    // ========================================================================
    NODE_KIND_COUNT
};

/// ============================================================================
/// Forward Declarations
/// ============================================================================

struct SQLNode;

// Literals & Basic Expressions
struct Literal;
struct Column;
struct Star;
struct Parameter;

// Operators
struct BinaryOp;
struct UnaryOp;

// Expressions
struct FunctionCall;
struct CaseExpr;
struct CastExpr;
struct CoalesceExpr;
struct NullifExpr;
struct BetweenExpr;
struct InExpr;
struct ExistsExpr;
struct AnyExpr;
struct AllExpr;
struct SubqueryExpr;
struct ArrayLiteral;
struct ArrayIndex;
struct JsonExpr;
struct RegexMatch;
struct Alias;
struct CollateExpr;

// Window Functions
struct WindowFunction;
struct WindowSpec;
struct PartitionBy;
struct FrameClause;

// Table References & Joins
struct TableRef;
struct JoinClause;
struct LateralJoin;
struct ValuesClause;
struct Tablesample;

// SELECT Components
struct SelectStmt;
struct CTE;
struct WithClause;
struct OrderByItem;
struct LimitClause;
struct QualifyClause;

// Set Operations
struct UnionStmt;
struct IntersectStmt;
struct ExceptStmt;

// DML Statements
struct InsertStmt;
struct UpdateStmt;
struct DeleteStmt;
struct MergeStmt;
struct TruncateStmt;

// DDL Statements
struct CreateTableStmt;
struct DropTableStmt;
struct AlterTableStmt;
struct ColumnDef;
struct TableConstraint;
struct CreateIndexStmt;
struct DropIndexStmt;
struct CreateViewStmt;
struct DropViewStmt;
struct CreateSchemaStmt;
struct DropSchemaStmt;
struct CreateTablespaceStmt;
struct PartitionSpec;
struct CreateIndexAdv;
struct CreateSequenceStmt;
struct DropSequenceStmt;
struct CommentStmt;

// Transaction Statements
struct BeginStmt;
struct CommitStmt;
struct RollbackStmt;
struct SavepointStmt;

// Utility Statements
struct SetStmt;
struct ShowStmt;
struct DescribeStmt;
struct ExplainStmt;
struct AnalyzeStmt;
struct VacuumStmt;
struct GrantStmt;
struct RevokeStmt;

// Stored Procedures & Functions
struct CreateProcedureStmt;
struct DropProcedureStmt;
struct CallProcedureStmt;
struct DeclareVarStmt;
struct DeclareCursorStmt;
struct AssignmentStmt;
struct ReturnStmt;
struct IfStmt;
struct WhileLoop;
struct ForLoop;
struct LoopStmt;
struct BreakStmt;
struct ContinueStmt;
struct BeginEndBlock;
struct DoBlock;
struct ExceptionBlock;
struct RaiseStmt;
struct OpenCursorStmt;
struct FetchCursorStmt;
struct CloseCursorStmt;
struct DelimiterStmt;

// Triggers
struct CreateTriggerStmt;
struct DropTriggerStmt;

// Advanced Features
struct PivotClause;
struct UnpivotClause;

// BigQuery ML
struct CreateModelStmt;
struct DropModelStmt;
struct MLPredictExpr;
struct MLEvaluateExpr;
struct MLTrainingInfoExpr;

/// ============================================================================
/// Base SQL Node (CRTP)
/// ============================================================================

struct SQLNode : libglot::AstNodeBase<SQLNode, SQLNodeKind> {
    using Base = libglot::AstNodeBase<SQLNode, SQLNodeKind>;
    using Base::Base;

    /// Source location (optional, for error reporting)
    libglot::SourceLocation loc{};

    /// Text of the statement that the parser did not read (set on the statement node by
    /// parse_top_level). Generating a node that has some raises GenerateError.
    std::string_view unparsed_tail{};
    /// True when unparsed_tail is further statements and not a part of this statement.
    bool tail_is_statements = false;
};

// Verify concept satisfaction
static_assert(libglot::AstNode<SQLNode>, "SQLNode must satisfy AstNode concept");

/// ============================================================================
/// Literals & Basic Expressions
/// ============================================================================

struct Literal : SQLNode {
    std::string_view value;

    explicit Literal(std::string_view val)
        : SQLNode(SQLNodeKind::LITERAL), value(val) {}
};

struct Column : SQLNode {
    std::string_view table;   // Optional table qualifier
    std::string_view column;

    explicit Column(std::string_view col)
        : SQLNode(SQLNodeKind::COLUMN), column(col) {}

    Column(std::string_view tbl, std::string_view col)
        : SQLNode(SQLNodeKind::COLUMN), table(tbl), column(col) {}
};

struct Star : SQLNode {
    std::string_view table;  // Optional table qualifier (for table.*)

    Star() : SQLNode(SQLNodeKind::STAR) {}
    explicit Star(std::string_view tbl)
        : SQLNode(SQLNodeKind::STAR), table(tbl) {}
};

struct Parameter : SQLNode {
    std::string_view name;  // ?, $1, :name, @name

    explicit Parameter(std::string_view n)
        : SQLNode(SQLNodeKind::PARAMETER), name(n) {}
};

/// ============================================================================
/// Operators
/// ============================================================================

struct BinaryOp : SQLNode {
    libsqlglot::TokenType op;  // Using libsqlglot for Phase A (shim)
    SQLNode* left;
    SQLNode* right;
    SQLNode* escape = nullptr;  // LIKE / ILIKE ... ESCAPE char
    bool negated = false;       // with op NULL_SAFE_EQ (IS NOT DISTINCT FROM, <=>): written IS DISTINCT FROM

    BinaryOp(libsqlglot::TokenType operation, SQLNode* l, SQLNode* r)
        : SQLNode(SQLNodeKind::BINARY_OP), op(operation), left(l), right(r) {}
};

struct UnaryOp : SQLNode {
    libsqlglot::TokenType op;  // Using libsqlglot for Phase A (shim)
    SQLNode* operand;

    UnaryOp(libsqlglot::TokenType operation, SQLNode* expr)
        : SQLNode(SQLNodeKind::UNARY_OP), op(operation), operand(expr) {}
};

/// ============================================================================
/// Expressions
/// ============================================================================

struct FunctionCall : SQLNode {
    std::string_view name;
    std::vector<SQLNode*> args;
    bool distinct;
    SQLNode* filter = nullptr;                // FILTER (WHERE ...)
    std::vector<SQLNode*> within_group;       // WITHIN GROUP (ORDER BY ...), OrderByItem nodes
    std::vector<SQLNode*> order_by;           // ORDER BY inside the call: string_agg(a, ',' ORDER BY b), OrderByItem nodes
    SQLNode* separator = nullptr;             // GROUP_CONCAT(a SEPARATOR ',')

    FunctionCall(std::string_view n, std::vector<SQLNode*> a, bool d = false)
        : SQLNode(SQLNodeKind::FUNCTION_CALL), name(n), args(std::move(a)), distinct(d) {}
};

struct CaseExpr : SQLNode {
    SQLNode* case_value;  // Optional (for simple CASE expr WHEN ...)
    std::vector<std::pair<SQLNode*, SQLNode*>> when_clauses;  // (condition, result)
    SQLNode* else_expr;

    CaseExpr()
        : SQLNode(SQLNodeKind::CASE_EXPR), case_value(nullptr), else_expr(nullptr) {}
};

struct CastExpr : SQLNode {
    SQLNode* expr;
    std::string_view target_type;
    bool safe = false;  // SAFE_CAST: NULL instead of an error when the value does not convert

    CastExpr(SQLNode* e, std::string_view type, bool is_safe = false)
        : SQLNode(SQLNodeKind::CAST_EXPR), expr(e), target_type(type), safe(is_safe) {}
};

struct CoalesceExpr : SQLNode {
    std::vector<SQLNode*> args;

    explicit CoalesceExpr(std::vector<SQLNode*> a)
        : SQLNode(SQLNodeKind::COALESCE_EXPR), args(std::move(a)) {}
};

struct NullifExpr : SQLNode {
    SQLNode* expr1;
    SQLNode* expr2;

    NullifExpr(SQLNode* e1, SQLNode* e2)
        : SQLNode(SQLNodeKind::NULLIF_EXPR), expr1(e1), expr2(e2) {}
};

struct BetweenExpr : SQLNode {
    SQLNode* expr;
    SQLNode* lower;
    SQLNode* upper;
    bool not_between;
    enum class Symmetry : uint8_t { None, Symmetric, Asymmetric };
    Symmetry symmetry = Symmetry::None;  // BETWEEN SYMMETRIC / BETWEEN ASYMMETRIC

    BetweenExpr(SQLNode* e, SQLNode* l, SQLNode* u, bool neg = false)
        : SQLNode(SQLNodeKind::BETWEEN_EXPR), expr(e), lower(l), upper(u), not_between(neg) {}
};

struct InExpr : SQLNode {
    SQLNode* expr;
    std::vector<SQLNode*> values;  // Or subquery
    bool not_in;

    InExpr(SQLNode* e, std::vector<SQLNode*> vals, bool neg = false)
        : SQLNode(SQLNodeKind::IN_EXPR), expr(e), values(std::move(vals)), not_in(neg) {}
};

struct ExistsExpr : SQLNode {
    SQLNode* subquery;  // SelectStmt
    bool not_exists;

    ExistsExpr(SQLNode* sq, bool neg = false)
        : SQLNode(SQLNodeKind::EXISTS_EXPR), subquery(sq), not_exists(neg) {}
};

struct AnyExpr : SQLNode {
    SQLNode* left;
    libsqlglot::TokenType comparison_op;  // Using libsqlglot for Phase A (shim)
    SQLNode* subquery;

    AnyExpr(SQLNode* l, libsqlglot::TokenType op, SQLNode* sq)
        : SQLNode(SQLNodeKind::ANY_EXPR), left(l), comparison_op(op), subquery(sq) {}
};

struct AllExpr : SQLNode {
    SQLNode* left;
    libsqlglot::TokenType comparison_op;  // Using libsqlglot for Phase A (shim)
    SQLNode* subquery;

    AllExpr(SQLNode* l, libsqlglot::TokenType op, SQLNode* sq)
        : SQLNode(SQLNodeKind::ALL_EXPR), left(l), comparison_op(op), subquery(sq) {}
};

struct SubqueryExpr : SQLNode {
    SQLNode* query;  // SelectStmt
    std::string_view alias;  // Optional alias (for subqueries in FROM clause)
    std::vector<std::string_view> alias_columns;  // Optional column names: AS x(a, b)
    bool array = false;      // ARRAY(SELECT ...)

    explicit SubqueryExpr(SQLNode* q, std::string_view a = "")
        : SQLNode(SQLNodeKind::SUBQUERY_EXPR), query(q), alias(a) {}
};

struct ArrayLiteral : SQLNode {
    std::vector<SQLNode*> elements;
    bool keyword = false;  // written ARRAY[...] and not [...]

    explicit ArrayLiteral(std::vector<SQLNode*> elems = {})
        : SQLNode(SQLNodeKind::ARRAY_LITERAL), elements(std::move(elems)) {}
};

struct ArrayIndex : SQLNode {
    SQLNode* array;
    SQLNode* index;                // a[index], or the lower bound of a slice (nullptr when left out)
    bool slice = false;            // a[lower:upper]
    SQLNode* upper = nullptr;      // upper bound of a slice (nullptr when left out)

    ArrayIndex(SQLNode* arr, SQLNode* idx)
        : SQLNode(SQLNodeKind::ARRAY_INDEX), array(arr), index(idx) {}
};

/// One step of a JSON path: a key, an array index, or an expression that is only known when the query runs
struct JsonStep {
    enum class Kind : uint8_t { Key, Index, Dynamic };
    Kind kind = Kind::Key;
    std::string key;           // Key: the name, without quotes
    long long index = 0;       // Index
    SQLNode* expr = nullptr;   // Dynamic: written as it is, so only a database that has the operator can say it
};

/// Reading a value out of JSON: PostgreSQL a -> 'k' -> 0 ->> 'z' and a #>> '{k,0}', MySQL a->'$.k[0]' and
/// JSON_EXTRACT, SQLite json_extract and ->, SQL Server and Oracle JSON_VALUE and JSON_QUERY, BigQuery,
/// Snowflake a:k[0] and GET_PATH. The path is a list of steps, so each database writes its own form.
struct JsonExpr : SQLNode {
    /// What comes out
    enum class Result : uint8_t {
        Json,           // the JSON value (strings keep their quotes): ->, #>, MySQL JSON_EXTRACT, BigQuery JSON_QUERY, Snowflake a:k
        Text,           // a string for a string, the JSON text for an object or array: ->>, #>>, MySQL ->>, SQLite json_extract
        TextScalar,     // a string for a string or number, NULL for an object or array: JSON_VALUE
        JsonComposite,  // an object or array, NULL for a string or number: SQL Server and Oracle JSON_QUERY
    };
    /// How it was written
    enum class Form : uint8_t {
        PgArrow,         // a -> 'k' -> 0
        PgHashArrow,     // a #> '{k,0}'
        PathArrow,       // a -> '$.k[0]'
        FnExtract,       // JSON_EXTRACT(a, '$.k[0]')
        FnUnquote,       // JSON_UNQUOTE(JSON_EXTRACT(a, '$.k[0]'))
        FnValue,         // JSON_VALUE(a, '$.k')
        FnExtractScalar, // JSON_EXTRACT_SCALAR(a, '$.k') (BigQuery)
        FnQuery,         // JSON_QUERY(a, '$.k')
        SnowColon,       // a:k[0]
        SnowGetPath,     // GET_PATH(a, 'k[0]')
    };

    SQLNode* json_expr;              // what the path is applied to
    std::vector<JsonStep> steps;
    Result result = Result::Json;
    Form form = Form::PgArrow;
    SQLDialect origin = SQLDialect::PostgreSQL;  // the dialect the text was read as
    // A path this node cannot split into steps (wildcard, filter, slice, ...) is kept as it was written:
    SQLNode* verbatim_rhs = nullptr;     // operator form: the right operand
    libsqlglot::TokenType verbatim_op{};  // operator form: ->, ->>, #> or #>>
    FunctionCall* verbatim_call = nullptr;  // function form: the whole call

    JsonExpr(SQLNode* expr, Form f, Result r, SQLDialect o)
        : SQLNode(SQLNodeKind::JSON_EXPR), json_expr(expr), result(r), form(f), origin(o) {}

    [[nodiscard]] bool verbatim() const noexcept { return verbatim_rhs != nullptr || verbatim_call != nullptr; }
};

struct RegexMatch : SQLNode {
    SQLNode* expr;
    SQLNode* pattern;
    bool similar_to;  // SIMILAR TO vs REGEXP/RLIKE
    SQLNode* escape = nullptr;  // SIMILAR TO ... ESCAPE char

    RegexMatch(SQLNode* e, SQLNode* pat, bool sim = false)
        : SQLNode(SQLNodeKind::REGEX_MATCH), expr(e), pattern(pat), similar_to(sim) {}
};

struct Alias : SQLNode {
    SQLNode* expr;
    std::string_view alias;

    std::vector<std::string_view> columns;  // Optional column names: AS g(x)
    bool table_alias = false;               // alias of a table function in FROM, written like a table alias

    Alias(SQLNode* e, std::string_view a)
        : SQLNode(SQLNodeKind::ALIAS), expr(e), alias(a) {}
};

struct CollateExpr : SQLNode {
    SQLNode* expr;
    std::string_view collation;

    CollateExpr(SQLNode* e, std::string_view c)
        : SQLNode(SQLNodeKind::COLLATE_EXPR), expr(e), collation(c) {}
};

struct IntervalExpr : SQLNode {
    SQLNode* value;               // '1 day', '1', 1 or an expression
    std::string_view unit;        // DAY ... (empty when the text holds it)
    std::string_view unit_to;     // DAY TO SECOND: SECOND

    explicit IntervalExpr(SQLNode* v) : SQLNode(SQLNodeKind::INTERVAL_EXPR), value(v) {}
};

/// ============================================================================
/// Window Functions
/// ============================================================================

enum class FrameType { ROWS, RANGE, GROUPS };
enum class FrameBound { UNBOUNDED_PRECEDING, UNBOUNDED_FOLLOWING, CURRENT_ROW, PRECEDING, FOLLOWING };

struct FrameClause : SQLNode {
    FrameType frame_type;
    FrameBound start_bound;
    SQLNode* start_offset;  // nullptr for UNBOUNDED/CURRENT
    FrameBound end_bound;
    SQLNode* end_offset;
    bool between = false;  // written BETWEEN start AND end, and not just the start

    FrameClause(FrameType ft, FrameBound sb)
        : SQLNode(SQLNodeKind::FRAME_CLAUSE), frame_type(ft), start_bound(sb),
          start_offset(nullptr), end_bound(FrameBound::CURRENT_ROW), end_offset(nullptr) {}
};

struct WindowSpec : SQLNode {
    std::vector<SQLNode*> partition_by;
    std::vector<SQLNode*> order_by;
    FrameClause* frame;
    std::string_view base;  // OVER (w ORDER BY d): the named window this one extends; OVER w has only this

    WindowSpec()
        : SQLNode(SQLNodeKind::WINDOW_SPEC), frame(nullptr) {}
};

struct WindowFunction : SQLNode {
    std::string_view function_name;  // ROW_NUMBER, RANK, LEAD, LAG, etc.
    std::vector<SQLNode*> args;
    WindowSpec* over;
    SQLNode* filter = nullptr;  // FILTER (WHERE ...)
    bool distinct = false;      // count(DISTINCT a) OVER (...)
    std::vector<SQLNode*> order_by;  // ORDER BY inside the call: string_agg(a, ',' ORDER BY b) OVER (...)
    bool named_only = false;    // written OVER w, without parentheses

    WindowFunction(std::string_view fn, WindowSpec* w)
        : SQLNode(SQLNodeKind::WINDOW_FUNCTION), function_name(fn), over(w) {}
};

/// ============================================================================
/// Table References & Joins
/// ============================================================================

struct TableRef : SQLNode {
    std::string_view database;  // Optional. With two names a.b this is a; with three a.b.c it is a
    std::string_view schema;    // Optional. With three names a.b.c this is b and table is c
    std::string_view table;
    std::string_view alias;     // Optional
    bool only = false;                     // FROM ONLY t (PostgreSQL)
    std::string_view hints;                // SQL Server: WITH (NOLOCK, ...), the text inside the parentheses
    SQLNode* system_time = nullptr;        // FOR SYSTEM_TIME AS OF expr

    explicit TableRef(std::string_view tbl)
        : SQLNode(SQLNodeKind::TABLE_REF), table(tbl) {}

    // Two-argument constructor: database.table (for parse_table_ref)
    TableRef(std::string_view db, std::string_view tbl)
        : SQLNode(SQLNodeKind::TABLE_REF), database(db), table(tbl) {}

    // Three-argument constructor: database.schema.table
    TableRef(std::string_view db, std::string_view sch, std::string_view tbl)
        : SQLNode(SQLNodeKind::TABLE_REF), database(db), schema(sch), table(tbl) {}
};

enum class JoinType { INNER, LEFT, RIGHT, FULL, CROSS, NATURAL };

struct JoinClause : SQLNode {
    JoinType join_type;
    SQLNode* left_table;
    SQLNode* right_table;
    SQLNode* condition;  // ON condition
    std::vector<std::string_view> using_columns;  // USING (a, b)
    bool natural = false;                         // NATURAL [LEFT | RIGHT | FULL] JOIN
    bool asof = false;                            // ASOF [LEFT] JOIN
    SQLNode* match_condition = nullptr;           // Snowflake ASOF JOIN ... MATCH_CONDITION (a >= b)

    JoinClause(JoinType jt, SQLNode* l, SQLNode* r, SQLNode* cond = nullptr)
        : SQLNode(SQLNodeKind::JOIN_CLAUSE), join_type(jt),
          left_table(l), right_table(r), condition(cond) {}
};

struct LateralJoin : SQLNode {
    SQLNode* table_expr;  // Subquery or table function
    bool apply = false;   // written CROSS APPLY or OUTER APPLY, and not LATERAL

    explicit LateralJoin(SQLNode* expr)
        : SQLNode(SQLNodeKind::LATERAL_JOIN), table_expr(expr) {}
};

struct ValuesClause : SQLNode {
    std::vector<std::vector<SQLNode*>> rows;

    ValuesClause()
        : SQLNode(SQLNodeKind::VALUES_CLAUSE) {}
};

enum class SampleMethod { BERNOULLI, SYSTEM };

struct Tablesample : SQLNode {
    SampleMethod method;
    SQLNode* percent;
    SQLNode* seed;  // Optional
    SQLNode* table = nullptr;        // The table that is sampled, with its alias
    std::string_view method_name;    // Method as written (BERNOULLI, SYSTEM, ...); empty when none is given

    Tablesample(SampleMethod m, SQLNode* p)
        : SQLNode(SQLNodeKind::TABLESAMPLE), method(m), percent(p), seed(nullptr) {}
};

/// ============================================================================
/// SELECT Components
/// ============================================================================

struct NamedWindow {
    std::string_view name;
    WindowSpec* spec;
};

/// SQL Server's OUTPUT ... INTO target [(columns)]: a table or a table variable
struct OutputInto {
    TableRef* table = nullptr;
    std::string_view variable;                // @table_var
    std::vector<std::string_view> columns;
    [[nodiscard]] bool present() const noexcept { return table || !variable.empty(); }
};

struct SelectStmt : SQLNode {
    WithClause* with;                     // WITH clause (CTEs)
    std::vector<SQLNode*> columns;        // SELECT columns
    SQLNode* from;                        // FROM clause
    SQLNode* where;                       // WHERE condition
    std::vector<SQLNode*> group_by;       // GROUP BY
    SQLNode* having;                      // HAVING
    QualifyClause* qualify;               // QUALIFY
    std::vector<OrderByItem*> order_by;   // ORDER BY
    SQLNode* limit;                       // LIMIT
    SQLNode* offset;                      // OFFSET
    bool distinct;
    std::vector<SQLNode*> distinct_on;    // DISTINCT ON (a, b)
    std::vector<NamedWindow> windows;     // WINDOW w AS (...)
    bool limit_percent = false;           // TOP n PERCENT, FETCH FIRST n PERCENT ROWS
    bool limit_with_ties = false;         // TOP n WITH TIES, FETCH FIRST n ROWS WITH TIES
    std::string_view lock_mode;           // FOR UPDATE: "UPDATE", "NO KEY UPDATE", "SHARE", "KEY SHARE"; empty for none
    std::vector<std::string_view> lock_of;  // FOR UPDATE OF t, u
    std::string_view lock_wait;           // "NOWAIT" or "SKIP LOCKED"; empty for none
    TableRef* into_table = nullptr;       // SELECT ... INTO new_table
    std::vector<std::string_view> into_variables;  // SELECT ... INTO @a, @b
    SQLNode* start_with = nullptr;        // Oracle START WITH cond
    SQLNode* connect_by = nullptr;        // Oracle CONNECT BY [NOCYCLE] cond (PRIOR is a UnaryOp)
    bool connect_nocycle = false;
    bool order_siblings = false;          // ORDER SIBLINGS BY

    SelectStmt()
        : SQLNode(SQLNodeKind::SELECT_STMT), with(nullptr), from(nullptr), where(nullptr),
          having(nullptr), qualify(nullptr), limit(nullptr), offset(nullptr), distinct(false) {}
};

struct CTE : SQLNode {
    std::string_view name;
    std::vector<std::string_view> columns;  // Optional column list
    SQLNode* query;  // SelectStmt, set operation, or ValuesClause

    CTE(std::string_view n, SQLNode* q)
        : SQLNode(SQLNodeKind::CTE), name(n), query(q) {}
};

struct WithClause : SQLNode {
    std::vector<CTE*> ctes;
    bool recursive;

    WithClause()
        : SQLNode(SQLNodeKind::WITH_CLAUSE), recursive(false) {}
};

struct OrderByItem : SQLNode {
    SQLNode* expr;
    bool ascending;
    bool nulls_first;  // NULLS FIRST / NULLS LAST
    bool has_nulls = false;  // NULLS FIRST or NULLS LAST was written

    OrderByItem(SQLNode* e, bool asc = true, bool nf = false)
        : SQLNode(SQLNodeKind::ORDER_BY_ITEM), expr(e), ascending(asc), nulls_first(nf) {}
};

struct LimitClause : SQLNode {
    SQLNode* limit;
    SQLNode* offset;

    LimitClause(SQLNode* l, SQLNode* o = nullptr)
        : SQLNode(SQLNodeKind::LIMIT_CLAUSE), limit(l), offset(o) {}
};

/// A composite column inside ROLLUP or CUBE, written (a, b). It is grouped on as one unit.
struct GroupingSet : SQLNode {
    std::vector<SQLNode*> exprs;

    explicit GroupingSet(std::vector<SQLNode*> e)
        : SQLNode(SQLNodeKind::GROUPING_SET), exprs(std::move(e)) {}
};

struct QualifyClause : SQLNode {
    SQLNode* condition;

    explicit QualifyClause(SQLNode* cond)
        : SQLNode(SQLNodeKind::QUALIFY_CLAUSE), condition(cond) {}
};

/// ============================================================================
/// Set Operations
/// ============================================================================

struct UnionStmt : SQLNode {
    SelectStmt* left;
    SelectStmt* right;
    bool all;

    UnionStmt(SelectStmt* l, SelectStmt* r, bool is_all = false)
        : SQLNode(SQLNodeKind::UNION_STMT), left(l), right(r), all(is_all) {}
};

struct IntersectStmt : SQLNode {
    SelectStmt* left;
    SelectStmt* right;
    bool all;

    IntersectStmt(SelectStmt* l, SelectStmt* r, bool is_all = false)
        : SQLNode(SQLNodeKind::INTERSECT_STMT), left(l), right(r), all(is_all) {}
};

struct ExceptStmt : SQLNode {
    SelectStmt* left;
    SelectStmt* right;
    bool all;

    ExceptStmt(SelectStmt* l, SelectStmt* r, bool is_all = false)
        : SQLNode(SQLNodeKind::EXCEPT_STMT), left(l), right(r), all(is_all) {}
};

/// ============================================================================
/// DML Statements
/// ============================================================================

struct InsertStmt : SQLNode {
    TableRef* table;
    std::vector<std::string_view> columns;          // Optional column list
    std::vector<std::vector<SQLNode*>> values;      // VALUES rows
    SelectStmt* select_query;                       // INSERT ... SELECT
    bool upsert = false;                            // written UPSERT INTO
    bool on_conflict = false;                       // ON CONFLICT clause
    std::vector<std::string_view> conflict_columns; // ON CONFLICT (a, b)
    std::string_view conflict_constraint;           // ON CONFLICT ON CONSTRAINT name
    SQLNode* conflict_target_where = nullptr;       // ON CONFLICT (a) WHERE ...
    bool conflict_do_nothing = false;               // DO NOTHING, otherwise DO UPDATE
    std::vector<std::pair<std::string_view, SQLNode*>> conflict_assignments;  // DO UPDATE SET column = value
    SQLNode* conflict_where = nullptr;              // DO UPDATE SET ... WHERE ...
    std::vector<SQLNode*> returning;                // RETURNING
    std::vector<SQLNode*> output;                   // OUTPUT INSERTED.a (SQL Server)
    OutputInto output_into;                         // OUTPUT ... INTO

    InsertStmt()
        : SQLNode(SQLNodeKind::INSERT_STMT), table(nullptr), select_query(nullptr) {}
};

struct UpdateStmt : SQLNode {
    TableRef* table;
    std::vector<std::pair<std::string_view, SQLNode*>> assignments;  // SET column = value
    SQLNode* where;
    SQLNode* from;  // FROM clause (for joins)
    std::vector<SQLNode*> returning;  // RETURNING
    std::vector<SQLNode*> output;     // OUTPUT INSERTED.a, DELETED.a (SQL Server)
    OutputInto output_into;           // OUTPUT ... INTO

    UpdateStmt()
        : SQLNode(SQLNodeKind::UPDATE_STMT), table(nullptr), where(nullptr), from(nullptr) {}
};

struct DeleteStmt : SQLNode {
    TableRef* table;
    SQLNode* where;
    SQLNode* using_clause;  // USING clause (for joins)
    std::vector<SQLNode*> returning;  // RETURNING
    std::vector<SQLNode*> output;     // OUTPUT DELETED.a (SQL Server)
    OutputInto output_into;           // OUTPUT ... INTO

    DeleteStmt()
        : SQLNode(SQLNodeKind::DELETE_STMT), table(nullptr), where(nullptr), using_clause(nullptr) {}
};

/// One WHEN clause of MERGE
struct MergeWhen {
    enum class Kind { MATCHED, NOT_MATCHED, NOT_MATCHED_BY_SOURCE };
    enum class Action { UPDATE, DELETE, INSERT };

    Kind kind = Kind::MATCHED;
    bool by_target_written = false;    // WHEN NOT MATCHED BY TARGET
    SQLNode* condition = nullptr;      // WHEN ... AND condition
    Action action = Action::UPDATE;
    std::vector<std::pair<std::string_view, SQLNode*>> assignments;  // UPDATE SET
    std::vector<std::string_view> insert_columns;
    std::vector<SQLNode*> insert_values;
};

struct MergeStmt : SQLNode {
    TableRef* target;                  // with its alias
    SQLNode* source;                   // table or subquery, with its alias
    SQLNode* on_condition;
    std::vector<MergeWhen> whens;
    std::vector<SQLNode*> output;      // OUTPUT (SQL Server)
    OutputInto output_into;

    MergeStmt()
        : SQLNode(SQLNodeKind::MERGE_STMT), target(nullptr), source(nullptr), on_condition(nullptr) {}
};

struct TruncateStmt : SQLNode {
    TableRef* table;                          // the first table
    std::vector<TableRef*> more_tables;       // TRUNCATE a, b, c
    bool cascade;                             // CASCADE
    bool restrict_ = false;                   // RESTRICT
    bool only = false;                        // TRUNCATE ONLY t
    int identity = 0;                         // 1 RESTART IDENTITY, 2 CONTINUE IDENTITY
    bool has_table_keyword = true;            // TRUNCATE TABLE t, as written
    SQLDialect source = SQLDialect::ANSI;

    TruncateStmt()
        : SQLNode(SQLNodeKind::TRUNCATE_STMT), table(nullptr), cascade(false) {}
};

/// ============================================================================
/// DDL Statements - Tables & Indexes
/// ============================================================================

/// The type of a column or of a CAST target in DDL: INT, VARCHAR(10), DOUBLE PRECISION, TIMESTAMP WITH TIME ZONE,
/// INT[], INT UNSIGNED. The generator writes it for the target database.
struct TypeSpec {
    std::vector<std::string_view> words;   // INT; DOUBLE PRECISION; CHARACTER VARYING; a qualified name is one word
    std::vector<std::string_view> args;    // the text of each argument: 10, 2, MAX, 10 CHAR, 'a'
    int time_zone = 0;                     // 1 WITH TIME ZONE, 2 WITHOUT TIME ZONE, 3 WITH LOCAL TIME ZONE
    std::string_view array_suffix;         // [] or [3][4] after the type, as written
    std::string_view angle_args;           // BigQuery ARRAY<INT64>: the text between < and >
    bool has_angle = false;
    bool is_unsigned = false;
    bool zerofill = false;
    std::string_view character_set;
    std::string_view collate;
    SQLDialect source = SQLDialect::ANSI;
    bool empty() const { return words.empty(); }
};

/// Sequence options: CREATE SEQUENCE and GENERATED ... AS IDENTITY (...)
struct SeqOption {
    enum class Kind { START, INCREMENT, MINVALUE, MAXVALUE, NO_MINVALUE, NO_MAXVALUE, CACHE, NO_CACHE,
                      CYCLE, NO_CYCLE, AS_TYPE, ORDER, NO_ORDER };
    Kind kind;
    std::string_view value;  // a number with its sign, or the name of the type
};

enum class DropBehavior : uint8_t { NONE, CASCADE, RESTRICT };

struct ColumnConstraint {
    enum class Kind { NOT_NULL, NULL_, DEFAULT, PRIMARY_KEY, UNIQUE, REFERENCES, CHECK, GENERATED_EXPR, IDENTITY,
                      AUTO_INCREMENT, AUTOINCREMENT, COMMENT, ON_UPDATE, DISTKEY, SORTKEY, IDENTITY_FUNC };
    Kind kind;
    std::string_view name;                  // CONSTRAINT name
    SQLNode* expr = nullptr;                // DEFAULT, CHECK, GENERATED ... AS (expr), COMMENT 'text', ON UPDATE
    TableRef* ref_table = nullptr;          // REFERENCES
    std::vector<std::string_view> ref_columns;
    std::string_view on_delete;             // CASCADE, SET NULL, SET DEFAULT, RESTRICT, NO ACTION
    std::string_view on_update;
    int stored = 0;                         // GENERATED ... AS (expr): 1 STORED, 2 VIRTUAL, 0 not written
    bool generated_keyword = true;          // GENERATED ALWAYS AS (expr) and not the short AS (expr)
    bool always = true;                     // IDENTITY: GENERATED ALWAYS (and not BY DEFAULT)
    bool on_null = false;                   // GENERATED BY DEFAULT ON NULL AS IDENTITY
    std::vector<SeqOption> seq_options;     // IDENTITY (START WITH 1 ...)
    std::string_view seed, increment;       // IDENTITY(seed, increment) of SQL Server
};

struct ColumnDef : SQLNode {
    std::string_view name;
    TypeSpec type;                          // empty for SQLite columns without a type
    std::vector<ColumnConstraint> constraints;

    ColumnDef() : SQLNode(SQLNodeKind::COLUMN_DEF) {}
};

struct TableConstraint : SQLNode {
    enum class Type { PRIMARY_KEY, FOREIGN_KEY, UNIQUE, CHECK };

    Type constraint_type;
    std::string_view name;  // CONSTRAINT name
    std::vector<std::string_view> columns;
    TableRef* ref_table;  // For FOREIGN KEY
    std::vector<std::string_view> ref_columns;
    std::string_view on_delete_action;
    std::string_view on_update_action;
    SQLNode* check_expr;  // For CHECK

    TableConstraint()
        : SQLNode(SQLNodeKind::TABLE_CONSTRAINT), constraint_type(Type::PRIMARY_KEY), ref_table(nullptr), check_expr(nullptr) {}
};

/// A table option after the closing parenthesis of CREATE TABLE
struct TableOption {
    enum class Kind { ENGINE, CHARSET, COLLATE, COMMENT, AUTO_INCREMENT, ON_COMMIT, PARTITION_BY, CLUSTER_BY,
                      WITH_PARAMS, OPTIONS, WITHOUT_ROWID, STRICT, DISTSTYLE, DISTKEY, SORTKEY };
    Kind kind;
    std::string_view value;                 // InnoDB, utf8mb4, 5, PRESERVE ROWS, KEY, RANGE ...
    SQLNode* expr = nullptr;                // COMMENT 'text'
    std::vector<SQLNode*> exprs;            // PARTITION BY and CLUSTER BY lists
    std::vector<std::string_view> names;    // DISTKEY (c), SORTKEY (a, b)
    std::vector<std::pair<std::string_view, SQLNode*>> params;  // WITH (a = 1), OPTIONS (a = 'x')
    bool has_default = false;               // DEFAULT CHARSET
    bool has_eq = false;                    // ENGINE = x
    bool character_set_words = false;       // CHARACTER SET and not CHARSET
};

struct CreateTableStmt : SQLNode {
    TableRef* table;
    std::vector<ColumnDef*> columns;
    std::vector<TableConstraint*> constraints;
    bool if_not_exists;
    bool temporary;
    SelectStmt* as_select;  // CREATE TABLE AS SELECT
    bool or_replace = false;        // CREATE OR REPLACE TABLE
    bool global_temporary = false;  // CREATE GLOBAL TEMPORARY TABLE
    bool unlogged = false;          // CREATE UNLOGGED TABLE
    bool has_column_list = false;   // (...) was written
    TableRef* like_table = nullptr; // CREATE TABLE t (LIKE other) / CREATE TABLE t LIKE other
    std::vector<std::pair<bool, std::string_view>> like_options;  // INCLUDING DEFAULTS, EXCLUDING INDEXES
    bool like_paren = false;
    std::vector<TableOption> options;
    SQLDialect source = SQLDialect::ANSI;

    CreateTableStmt()
        : SQLNode(SQLNodeKind::CREATE_TABLE_STMT), table(nullptr),
          if_not_exists(false), temporary(false), as_select(nullptr) {}
};

/// What the DROP statements have in common
struct DropObjectStmt : SQLNode {
    std::vector<TableRef*> names;
    bool if_exists = false;
    DropBehavior behavior = DropBehavior::NONE;
    SQLDialect source = SQLDialect::ANSI;

    explicit DropObjectStmt(SQLNodeKind k) : SQLNode(k) {}
};

struct DropTableStmt : DropObjectStmt {
    TableRef* table = nullptr;     // the first name
    bool cascade = false;
    bool cascade_constraints = false;  // Oracle: CASCADE CONSTRAINTS
    bool purge = false;                // Oracle: PURGE
    bool temporary = false;            // MySQL: DROP TEMPORARY TABLE

    DropTableStmt() : DropObjectStmt(SQLNodeKind::DROP_TABLE_STMT) {}
};

struct AlterAction {
    enum class Kind { ADD_COLUMN, DROP_COLUMN, ALTER_TYPE, SET_DEFAULT, DROP_DEFAULT, SET_NOT_NULL, DROP_NOT_NULL,
                      RENAME_COLUMN, RENAME_TO, ADD_CONSTRAINT, DROP_CONSTRAINT, MODIFY_COLUMN, CHANGE_COLUMN };
    Kind kind = Kind::ADD_COLUMN;
    bool if_exists = false;
    bool if_not_exists = false;
    ColumnDef* column = nullptr;       // ADD COLUMN, MODIFY, CHANGE (the new definition)
    std::string_view name;             // the column or constraint named; RENAME: the old name
    std::string_view new_name;         // RENAME ... TO, RENAME TO
    TypeSpec type;                     // ALTER COLUMN ... TYPE
    bool set_data_type = false;        // SET DATA TYPE and not TYPE
    SQLNode* using_expr = nullptr;     // ALTER COLUMN ... TYPE t USING expr
    SQLNode* expr = nullptr;           // SET DEFAULT expr
    TableConstraint* constraint = nullptr;
    DropBehavior behavior = DropBehavior::NONE;
    bool null_after_type = false;      // SQL Server ALTER COLUMN c t NOT NULL: see the column definition
};

struct AlterTableStmt : SQLNode {
    TableRef* table;
    std::vector<AlterAction> actions;
    bool if_exists = false;       // ALTER TABLE IF EXISTS
    bool only = false;            // ALTER TABLE ONLY
    SQLDialect source = SQLDialect::ANSI;

    AlterTableStmt()
        : SQLNode(SQLNodeKind::ALTER_TABLE_STMT), table(nullptr) {}
};

struct IndexItem {
    SQLNode* expr = nullptr;
    bool parenthesized = false;   // ((expr)) as written
    int order = 0;                // 1 ASC, 2 DESC
    int nulls = 0;                // 1 NULLS FIRST, 2 NULLS LAST
};

struct CreateIndexStmt : SQLNode {
    TableRef* name = nullptr;          // optional in PostgreSQL
    std::string_view index_name;       // the last part of the name
    TableRef* table;
    std::vector<IndexItem> items;
    std::vector<std::string_view> columns;  // the plain column names, when every item is one
    bool unique;
    bool concurrently = false;
    bool if_not_exists;
    std::string_view method;           // USING btree
    bool method_after_columns = false; // MySQL: (cols) USING BTREE
    std::vector<std::string_view> include;
    SQLNode* where = nullptr;
    SQLDialect source = SQLDialect::ANSI;

    CreateIndexStmt()
        : SQLNode(SQLNodeKind::CREATE_INDEX_STMT), table(nullptr),
          unique(false), if_not_exists(false) {}
};

struct DropIndexStmt : DropObjectStmt {
    std::string_view index_name;
    TableRef* table = nullptr;  // DROP INDEX i ON t
    bool concurrently = false;

    DropIndexStmt() : DropObjectStmt(SQLNodeKind::DROP_INDEX_STMT) {}
};

/// ============================================================================
/// DDL Statements - Views & Schemas
/// ============================================================================

struct CreateViewStmt : SQLNode {
    std::string_view name;
    TableRef* name_ref = nullptr;
    std::vector<std::string_view> columns;  // Optional
    SelectStmt* query;
    bool or_replace;
    bool if_not_exists;
    bool materialized = false;
    bool temporary = false;
    bool or_alter = false;                  // CREATE OR ALTER VIEW (SQL Server)
    int check_option = 0;                   // 1 WITH CHECK OPTION, 2 WITH CASCADED CHECK OPTION, 3 WITH LOCAL CHECK OPTION
    bool projection = false;                // CREATE PROJECTION (Vertica) is not a view
    SQLDialect source = SQLDialect::ANSI;

    CreateViewStmt()
        : SQLNode(SQLNodeKind::CREATE_VIEW_STMT), query(nullptr),
          or_replace(false), if_not_exists(false) {}
};

struct DropViewStmt : DropObjectStmt {
    std::string_view name;
    bool cascade = false;
    bool materialized = false;

    DropViewStmt() : DropObjectStmt(SQLNodeKind::DROP_VIEW_STMT) {}
};

struct CreateSchemaStmt : SQLNode {
    std::string_view name;
    bool if_not_exists;
    bool is_database = false;           // CREATE DATABASE
    std::string_view authorization;     // AUTHORIZATION owner
    SQLDialect source = SQLDialect::ANSI;

    CreateSchemaStmt()
        : SQLNode(SQLNodeKind::CREATE_SCHEMA_STMT), if_not_exists(false) {}
};

struct DropSchemaStmt : DropObjectStmt {
    std::string_view name;
    bool cascade = false;
    bool is_database = false;

    DropSchemaStmt() : DropObjectStmt(SQLNodeKind::DROP_SCHEMA_STMT) {}
};

struct CreateSequenceStmt : SQLNode {
    TableRef* name = nullptr;
    bool if_not_exists = false;
    bool or_replace = false;
    bool temporary = false;
    std::vector<SeqOption> options;
    SQLDialect source = SQLDialect::ANSI;

    CreateSequenceStmt() : SQLNode(SQLNodeKind::CREATE_SEQUENCE_STMT) {}
};

struct DropSequenceStmt : DropObjectStmt {
    DropSequenceStmt() : DropObjectStmt(SQLNodeKind::DROP_SEQUENCE_STMT) {}
};

/// COMMENT ON TABLE t IS 'text'
struct CommentStmt : SQLNode {
    std::string_view object;                 // TABLE, COLUMN, VIEW, MATERIALIZED VIEW, INDEX, SCHEMA, SEQUENCE
    std::vector<std::string_view> parts;     // the name: a.b.c
    SQLNode* text = nullptr;                 // the string, or nullptr for IS NULL
    SQLDialect source = SQLDialect::ANSI;

    CommentStmt() : SQLNode(SQLNodeKind::COMMENT_STMT) {}
};

// Note: CREATE DATABASE / DROP DATABASE use the same structs as CREATE/DROP SCHEMA
// with is_database set

/// ============================================================================
/// Transaction Statements
/// ============================================================================

struct BeginStmt : SQLNode {
    std::string_view transaction_type;  // "WORK", "TRANSACTION", or empty

    BeginStmt() : SQLNode(SQLNodeKind::BEGIN_STMT) {}
    explicit BeginStmt(std::string_view type) : SQLNode(SQLNodeKind::BEGIN_STMT), transaction_type(type) {}
};

struct CommitStmt : SQLNode {
    CommitStmt() : SQLNode(SQLNodeKind::COMMIT_STMT) {}
};

struct RollbackStmt : SQLNode {
    std::string_view savepoint_name;  // Optional
    std::string_view keyword;         // WORK, TRANSACTION or TRAN, as written
    SQLDialect source = SQLDialect::ANSI;

    RollbackStmt() : SQLNode(SQLNodeKind::ROLLBACK_STMT) {}
};

struct SavepointStmt : SQLNode {
    std::string_view name;
    bool release = false;  // RELEASE SAVEPOINT name

    SavepointStmt() : SQLNode(SQLNodeKind::SAVEPOINT_STMT) {}
};

/// ============================================================================
/// Utility Statements
/// ============================================================================

struct SetStmt : SQLNode {
    std::vector<std::pair<std::string_view, SQLNode*>> assignments;

    SetStmt() : SQLNode(SQLNodeKind::SET_STMT) {}
};

struct ShowStmt : SQLNode {
    std::string_view what;    // TABLES, DATABASES, etc.
    std::string_view target;  // Optional

    ShowStmt() : SQLNode(SQLNodeKind::SHOW_STMT) {}
};

struct DescribeStmt : SQLNode {
    std::string_view target;

    DescribeStmt() : SQLNode(SQLNodeKind::DESCRIBE_STMT) {}
};

struct ExplainStmt : SQLNode {
    bool analyze;
    SQLNode* statement;

    ExplainStmt()
        : SQLNode(SQLNodeKind::EXPLAIN_STMT), analyze(false), statement(nullptr) {}
};

struct AnalyzeStmt : SQLNode {
    std::vector<TableRef*> tables;             // Tables to analyze (can be multiple)
    std::vector<std::string_view> columns;     // Column specifications for single table
    bool verbose;
    bool local;                                 // MySQL: LOCAL
    bool no_write_to_binlog;                   // MySQL: NO_WRITE_TO_BINLOG
    bool use_table_keyword;                     // MySQL: ANALYZE TABLE vs PostgreSQL: ANALYZE

    AnalyzeStmt() : SQLNode(SQLNodeKind::ANALYZE_STMT), verbose(false), local(false),
                    no_write_to_binlog(false), use_table_keyword(false) {}
};

struct VacuumStmt : SQLNode {
    std::vector<TableRef*> tables;             // Tables to vacuum (can be multiple)
    std::vector<std::string_view> columns;     // Column specifications for single table
    bool full;
    bool freeze;
    bool verbose;
    bool analyze;
    std::vector<std::pair<std::string_view, std::string_view>> paren_options;  // Parenthesized options like (PARALLEL 4)

    VacuumStmt() : SQLNode(SQLNodeKind::VACUUM_STMT), full(false), freeze(false),
                   verbose(false), analyze(false) {}
};

struct GrantStmt : SQLNode {
    std::vector<std::string_view> privileges;
    std::string_view object_type;
    std::string_view object_name;
    std::vector<std::string_view> grantees;
    bool with_grant_option;
    bool with_admin_option;
    bool with_hierarchy_option;

    GrantStmt()
        : SQLNode(SQLNodeKind::GRANT_STMT), with_grant_option(false),
          with_admin_option(false), with_hierarchy_option(false) {}
};

struct RevokeStmt : SQLNode {
    std::vector<std::string_view> privileges;
    std::string_view object_type;
    std::string_view object_name;
    std::vector<std::string_view> grantees;
    bool cascade;
    bool restrict;
    bool grant_option_for;
    bool admin_option_for;

    RevokeStmt()
        : SQLNode(SQLNodeKind::REVOKE_STMT), cascade(false), restrict(false),
          grant_option_for(false), admin_option_for(false) {}
};

/// ============================================================================
/// Stored Procedures & Functions (Simplified for Phase A)
/// ============================================================================

// Procedure/Function parameter (not an AST node, just a data struct)
struct ProcedureParameter {
    std::string_view mode;       // IN, OUT, INOUT (empty = IN)
    std::string_view name;
    std::string_view type;
};

struct CreateProcedureStmt : SQLNode {
    bool is_function;
    std::string_view name;
    std::vector<ProcedureParameter> parameters;
    std::string_view return_type;  // For functions
    std::string_view language;
    std::vector<SQLNode*> body;
    bool or_replace;

    CreateProcedureStmt()
        : SQLNode(SQLNodeKind::CREATE_PROCEDURE_STMT), is_function(false), or_replace(false) {}
};

struct DropProcedureStmt : SQLNode {
    bool is_function;
    std::string_view name;
    bool if_exists;

    DropProcedureStmt()
        : SQLNode(SQLNodeKind::DROP_PROCEDURE_STMT), is_function(false), if_exists(false) {}
};

struct CallProcedureStmt : SQLNode {
    std::string_view name;
    std::vector<SQLNode*> arguments;

    CallProcedureStmt() : SQLNode(SQLNodeKind::CALL_PROCEDURE_STMT) {}
};

struct DeclareVarStmt : SQLNode {
    std::string_view variable_name;
    std::string_view type;
    SQLNode* default_value;

    DeclareVarStmt()
        : SQLNode(SQLNodeKind::DECLARE_VAR_STMT), default_value(nullptr) {}
};

struct DeclareCursorStmt : SQLNode {
    std::string_view cursor_name;
    bool scroll;              // SCROLL cursor (allows backward fetch)
    SelectStmt* query;

    DeclareCursorStmt()
        : SQLNode(SQLNodeKind::DECLARE_CURSOR_STMT), scroll(false), query(nullptr) {}
};

struct AssignmentStmt : SQLNode {
    std::string_view variable_name;
    SQLNode* value;

    AssignmentStmt()
        : SQLNode(SQLNodeKind::ASSIGNMENT_STMT), value(nullptr) {}
};

struct ReturnStmt : SQLNode {
    SQLNode* return_value;

    explicit ReturnStmt(SQLNode* val = nullptr)
        : SQLNode(SQLNodeKind::RETURN_STMT), return_value(val) {}
};

struct IfStmt : SQLNode {
    SQLNode* condition;
    std::vector<SQLNode*> then_stmts;
    std::vector<std::pair<SQLNode*, std::vector<SQLNode*>>> elseif_branches;  // (condition, statements)
    std::vector<SQLNode*> else_stmts;

    IfStmt()
        : SQLNode(SQLNodeKind::IF_STMT), condition(nullptr) {}
};

struct WhileLoop : SQLNode {
    SQLNode* condition;
    std::vector<SQLNode*> body;

    WhileLoop()
        : SQLNode(SQLNodeKind::WHILE_LOOP), condition(nullptr) {}
};

struct ForLoop : SQLNode {
    std::string_view variable;
    SQLNode* start_value;
    SQLNode* end_value;
    std::vector<SQLNode*> body;

    ForLoop()
        : SQLNode(SQLNodeKind::FOR_LOOP), start_value(nullptr), end_value(nullptr) {}
};

struct LoopStmt : SQLNode {
    std::vector<SQLNode*> body;

    LoopStmt() : SQLNode(SQLNodeKind::LOOP_STMT) {}
};

struct BreakStmt : SQLNode {
    BreakStmt() : SQLNode(SQLNodeKind::BREAK_STMT) {}
};

struct ContinueStmt : SQLNode {
    ContinueStmt() : SQLNode(SQLNodeKind::CONTINUE_STMT) {}
};

struct BeginEndBlock : SQLNode {
    std::vector<SQLNode*> statements;

    BeginEndBlock() : SQLNode(SQLNodeKind::BEGIN_END_BLOCK) {}
};

struct DoBlock : SQLNode {
    std::string_view language;     // Optional LANGUAGE clause
    std::string_view code_block;    // Raw code block (including delimiters like $$...$$)
    std::vector<SQLNode*> statements;  // Parsed statements (optional, for future use)

    DoBlock() : SQLNode(SQLNodeKind::DO_BLOCK) {}
};

struct ExceptionBlock : SQLNode {
    std::vector<SQLNode*> try_statements;
    std::vector<std::pair<std::string_view, std::vector<SQLNode*>>> handlers;  // (exception_name, statements)

    ExceptionBlock() : SQLNode(SQLNodeKind::EXCEPTION_BLOCK) {}
};

struct RaiseStmt : SQLNode {
    std::string_view level;      // EXCEPTION, NOTICE, WARNING, INFO, LOG, DEBUG (PostgreSQL) or SIGNAL (MySQL)
    std::string_view sqlstate;   // SQLSTATE for SIGNAL (MySQL)
    std::string_view message;

    RaiseStmt() : SQLNode(SQLNodeKind::RAISE_STMT) {}
};

struct OpenCursorStmt : SQLNode {
    std::string_view cursor_name;
    std::vector<SQLNode*> args;  // OPEN c(1, 'a')

    OpenCursorStmt() : SQLNode(SQLNodeKind::OPEN_CURSOR_STMT) {}
};

struct FetchCursorStmt : SQLNode {
    std::string_view cursor_name;
    std::string_view direction;  // NEXT, PRIOR, FIRST, LAST, or empty
    std::vector<std::string_view> into_variables;

    FetchCursorStmt() : SQLNode(SQLNodeKind::FETCH_CURSOR_STMT) {}
};

struct CloseCursorStmt : SQLNode {
    std::string_view cursor_name;

    CloseCursorStmt() : SQLNode(SQLNodeKind::CLOSE_CURSOR_STMT) {}
};

struct DelimiterStmt : SQLNode {
    std::string_view delimiter;

    DelimiterStmt() : SQLNode(SQLNodeKind::DELIMITER_STMT) {}
};

/// ============================================================================
/// Triggers
/// ============================================================================

enum class TriggerTiming { BEFORE, AFTER, INSTEAD_OF };
enum class TriggerEvent { INSERT, UPDATE, DELETE };

struct CreateTriggerStmt : SQLNode {
    std::string_view name;
    std::string_view table;
    TriggerTiming timing;
    TriggerEvent event;
    bool for_each_row;
    std::vector<SQLNode*> body;

    CreateTriggerStmt()
        : SQLNode(SQLNodeKind::CREATE_TRIGGER_STMT), for_each_row(false) {}
};

struct DropTriggerStmt : SQLNode {
    std::string_view name;
    std::string_view table;  // Optional
    bool if_exists;

    DropTriggerStmt()
        : SQLNode(SQLNodeKind::DROP_TRIGGER_STMT), if_exists(false) {}
};

/// ============================================================================
/// Advanced Features
/// ============================================================================

/// A PIVOT aggregate or IN value with its optional alias: SUM(amount) AS total, 'Q1' AS q1
struct PivotItem {
    SQLNode* expr = nullptr;
    std::string_view alias;
};

/// table PIVOT (SUM(x) [AS a], ... FOR col IN ('v' [AS b], ...)) [AS alias]
struct PivotClause : SQLNode {
    SQLNode* table_expr;
    std::vector<PivotItem> aggregates;
    SQLNode* pivot_column;
    std::vector<PivotItem> pivot_values;
    std::string_view alias;                         // alias of the pivoted result
    std::vector<std::string_view> alias_columns;    // AS p (c1, c2)

    PivotClause()
        : SQLNode(SQLNodeKind::PIVOT_CLAUSE), table_expr(nullptr), pivot_column(nullptr) {}
};

/// table UNPIVOT [INCLUDE | EXCLUDE NULLS] (v FOR k IN (a [AS 'x'], b, c)) [AS alias]
struct UnpivotClause : SQLNode {
    SQLNode* table_expr;
    std::string_view value_column;
    std::string_view name_column;
    std::vector<std::string_view> unpivot_columns;
    std::vector<std::string_view> unpivot_aliases;  // same length as unpivot_columns; empty for none
    int nulls = 0;                                  // 0 not written, 1 INCLUDE NULLS, 2 EXCLUDE NULLS
    std::string_view alias;
    std::vector<std::string_view> alias_columns;

    UnpivotClause()
        : SQLNode(SQLNodeKind::UNPIVOT_CLAUSE), table_expr(nullptr) {}
};

/// ============================================================================
/// Grouping Extensions (SQL:1999 OLAP)
/// ============================================================================

struct GroupingSets : SQLNode {
    std::vector<std::vector<SQLNode*>> sets;  // List of grouping sets; {} is the grand total ().
                                              // A set that is one RollupClause or CubeClause is written bare.

    GroupingSets()
        : SQLNode(SQLNodeKind::GROUPING_SETS) {}
};

struct RollupClause : SQLNode {
    std::vector<SQLNode*> expressions;  // Columns for ROLLUP (a GroupingSet for a composite column)

    RollupClause()
        : SQLNode(SQLNodeKind::ROLLUP_CLAUSE) {}
};

struct CubeClause : SQLNode {
    std::vector<SQLNode*> expressions;  // Columns for CUBE (a GroupingSet for a composite column)

    CubeClause()
        : SQLNode(SQLNodeKind::CUBE_CLAUSE) {}
};

/// ============================================================================
/// BigQuery ML
/// ============================================================================

struct CreateModelStmt : SQLNode {
    std::string_view model_name;
    std::string_view model_type;
    SelectStmt* training_query;
    bool or_replace;
    bool if_not_exists = false;
    TableRef* model_ref = nullptr;
    std::vector<std::pair<std::string_view, SQLNode*>> options;  // OPTIONS (key = value, ...)

    CreateModelStmt()
        : SQLNode(SQLNodeKind::CREATE_MODEL_STMT), training_query(nullptr), or_replace(false) {}
};

struct DropModelStmt : SQLNode {
    std::string_view model_name;
    TableRef* model_ref = nullptr;
    bool if_exists;

    DropModelStmt()
        : SQLNode(SQLNodeKind::DROP_MODEL_STMT), if_exists(false) {}
};

struct MLPredictExpr : SQLNode {
    std::string_view model_name;
    SelectStmt* input_query;

    MLPredictExpr()
        : SQLNode(SQLNodeKind::ML_PREDICT_EXPR), input_query(nullptr) {}
};

struct MLEvaluateExpr : SQLNode {
    std::string_view model_name;
    SelectStmt* evaluation_query;

    MLEvaluateExpr()
        : SQLNode(SQLNodeKind::ML_EVALUATE_EXPR), evaluation_query(nullptr) {}
};

struct MLTrainingInfoExpr : SQLNode {
    std::string_view model_name;

    MLTrainingInfoExpr()
        : SQLNode(SQLNodeKind::ML_TRAINING_INFO_EXPR) {}
};

/// ============================================================================
/// Advanced DDL (Simplified for Phase A)
/// ============================================================================

enum class PartitionType { RANGE, LIST, HASH };

struct PartitionSpec : SQLNode {
    PartitionType type;
    std::vector<std::string_view> columns;

    PartitionSpec()
        : SQLNode(SQLNodeKind::PARTITION_SPEC) {}
};

struct CreateTablespaceStmt : SQLNode {
    std::string_view name;
    std::string_view location;

    CreateTablespaceStmt()
        : SQLNode(SQLNodeKind::CREATE_TABLESPACE_STMT) {}
};

struct CreateIndexAdv : SQLNode {
    std::string_view index_name;
    TableRef* table;
    std::vector<SQLNode*> columns;  // Can be expressions
    bool unique;
    bool concurrently;
    SQLNode* where_clause;  // Partial index

    CreateIndexAdv()
        : SQLNode(SQLNodeKind::CREATE_INDEX_ADV), table(nullptr),
          unique(false), concurrently(false), where_clause(nullptr) {}
};

} // namespace libglot::sql
