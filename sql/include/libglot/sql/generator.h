#pragma once

#include "../../../../core/include/libglot/gen/generator.h"
#include "dialect_traits.h"
#include "ast_nodes.h"
#include "grammar.h"
#include <deque>
#include <optional>
#include <vector>
#include <sstream>
#include <cctype>
#include <stdexcept>
#include <string>

namespace libglot::sql {

/// Thrown when the target dialect has no way to write a construct, so that no SQL with a different
/// meaning is produced.
class GenerateError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// ============================================================================
/// SQL Generator Specification (for GeneratorBase template)
/// ============================================================================

struct SQLGeneratorSpec {
    using AstNodeType = SQLNode;
    using NodeKind = SQLNodeKind;
    using DialectTraitsType = SQLDialectTraits;
};

/// ============================================================================
/// SQL Generator - CRTP Instantiation of GeneratorBase
/// ============================================================================
///
/// Emits SQL text from AST nodes with dialect-specific formatting.
/// For Phase C1, supports generating:
///   SELECT col AS alias FROM table WHERE col = 1 ORDER BY col LIMIT 10
///
/// Validates that dialect dispatch works correctly (e.g., ` vs " for identifiers).
/// ============================================================================

class SQLGenerator : public libglot::GeneratorBase<SQLGeneratorSpec, SQLGenerator> {
public:
    using Base = libglot::GeneratorBase<SQLGeneratorSpec, SQLGenerator>;
    using TK = libsqlglot::TokenType;  // Using libsqlglot for Phase A (shim)

    // Expose base class public methods
    using Base::generate;
    using Base::reset;

    // Explicit constructor (CRTP doesn't always play nice with using Base::Base)
    explicit SQLGenerator(SQLDialect dialect, const typename Base::Options& opts = typename Base::Options{})
        : Base(dialect, opts)
    {}

    // ========================================================================
    // Main Visitor Dispatch (Required by GeneratorBase)
    // ========================================================================

    /// Statements separated by semicolons, as read by SQLParser::parse_script().
    std::string generate_script(const std::vector<SQLNode*>& statements) {
        std::string out;
        for (auto* stmt : statements) {
            this->reset();
            if (!out.empty()) out += "; ";
            out += this->generate(stmt);
        }
        return out;
    }

    void visit(SQLNode* node) {
        if (!node) return;
        if (!node->unparsed_tail.empty()) {
            throw GenerateError(node->tail_is_statements
                ? "text after the first statement is not part of it (use parse_script for several statements): "
                    + std::string(node->unparsed_tail)
                : "part of the statement was not understood and cannot be written: "
                    + std::string(node->unparsed_tail));
        }

        switch (node->type) {
            // ================================================================
            // Expressions
            // ================================================================
            case SQLNodeKind::COLUMN:
                visit_column(static_cast<Column*>(node));
                break;

            case SQLNodeKind::LITERAL:
                visit_literal(static_cast<Literal*>(node));
                break;

            case SQLNodeKind::STAR:
                visit_star(static_cast<Star*>(node));
                break;

            case SQLNodeKind::PARAMETER:
                visit_parameter(static_cast<Parameter*>(node));
                break;

            case SQLNodeKind::BINARY_OP:
                visit_binary_op(static_cast<BinaryOp*>(node));
                break;

            case SQLNodeKind::UNARY_OP:
                visit_unary_op(static_cast<UnaryOp*>(node));
                break;

            case SQLNodeKind::FUNCTION_CALL:
                visit_function_call(static_cast<FunctionCall*>(node));
                break;

            case SQLNodeKind::CASE_EXPR:
                visit_case_expr(static_cast<CaseExpr*>(node));
                break;

            case SQLNodeKind::CAST_EXPR:
                visit_cast_expr(static_cast<CastExpr*>(node));
                break;

            case SQLNodeKind::COALESCE_EXPR:
                visit_coalesce_expr(static_cast<CoalesceExpr*>(node));
                break;

            case SQLNodeKind::NULLIF_EXPR:
                visit_nullif_expr(static_cast<NullifExpr*>(node));
                break;

            case SQLNodeKind::BETWEEN_EXPR:
                visit_between_expr(static_cast<BetweenExpr*>(node));
                break;

            case SQLNodeKind::IN_EXPR:
                visit_in_expr(static_cast<InExpr*>(node));
                break;

            case SQLNodeKind::EXISTS_EXPR:
                visit_exists_expr(static_cast<ExistsExpr*>(node));
                break;

            case SQLNodeKind::SUBQUERY_EXPR:
                visit_subquery_expr(static_cast<SubqueryExpr*>(node));
                break;

            case SQLNodeKind::WINDOW_FUNCTION:
                visit_window_function(static_cast<WindowFunction*>(node));
                break;

            case SQLNodeKind::WINDOW_SPEC:
                visit_window_spec(static_cast<WindowSpec*>(node));
                break;

            case SQLNodeKind::ALIAS:
                visit_alias(static_cast<Alias*>(node));
                break;

            case SQLNodeKind::COLLATE_EXPR:
                visit_collate_expr(static_cast<CollateExpr*>(node));
                break;

            case SQLNodeKind::ANY_EXPR:
                visit_any_expr(static_cast<AnyExpr*>(node));
                break;

            case SQLNodeKind::ALL_EXPR:
                visit_all_expr(static_cast<AllExpr*>(node));
                break;

            case SQLNodeKind::ARRAY_LITERAL:
                visit_array_literal(static_cast<ArrayLiteral*>(node));
                break;

            case SQLNodeKind::INTERVAL_EXPR:
                visit_interval_expr(static_cast<IntervalExpr*>(node));
                break;

            case SQLNodeKind::ARRAY_INDEX:
                visit_array_index(static_cast<ArrayIndex*>(node));
                break;

            case SQLNodeKind::JSON_EXPR:
                visit_json_expr(static_cast<JsonExpr*>(node));
                break;

            case SQLNodeKind::REGEX_MATCH:
                visit_regex_match(static_cast<RegexMatch*>(node));
                break;

            // ================================================================
            // FROM Clause Elements
            // ================================================================
            case SQLNodeKind::TABLE_REF:
                visit_table_ref(static_cast<TableRef*>(node));
                break;

            case SQLNodeKind::JOIN_CLAUSE:
                visit_join_clause(static_cast<JoinClause*>(node));
                break;

            case SQLNodeKind::LATERAL_JOIN:
                visit_lateral_join(static_cast<LateralJoin*>(node));
                break;

            case SQLNodeKind::VALUES_CLAUSE:
                visit_values_clause(static_cast<ValuesClause*>(node));
                break;

            case SQLNodeKind::TABLESAMPLE:
                visit_tablesample(static_cast<Tablesample*>(node));
                break;

            // ================================================================
            // Query Structure
            // ================================================================
            case SQLNodeKind::SELECT_STMT:
                visit_select_stmt(static_cast<SelectStmt*>(node));
                break;

            case SQLNodeKind::CTE:
                visit_cte(static_cast<CTE*>(node));
                break;

            case SQLNodeKind::ORDER_BY_ITEM:
                visit_order_by_item(static_cast<OrderByItem*>(node));
                break;

            case SQLNodeKind::ROLLUP_CLAUSE:
                visit_rollup(static_cast<RollupClause*>(node));
                break;

            case SQLNodeKind::CUBE_CLAUSE:
                visit_cube(static_cast<CubeClause*>(node));
                break;

            case SQLNodeKind::GROUPING_SETS:
                visit_grouping_sets(static_cast<GroupingSets*>(node));
                break;

            case SQLNodeKind::GROUPING_SET:
                visit_grouping_set(static_cast<GroupingSet*>(node));
                break;

            // ================================================================
            // Set Operations
            // ================================================================
            case SQLNodeKind::UNION_STMT:
                visit_union_stmt(static_cast<UnionStmt*>(node));
                break;

            case SQLNodeKind::INTERSECT_STMT:
                visit_intersect_stmt(static_cast<IntersectStmt*>(node));
                break;

            case SQLNodeKind::EXCEPT_STMT:
                visit_except_stmt(static_cast<ExceptStmt*>(node));
                break;

            // ================================================================
            // DML Statements
            // ================================================================
            case SQLNodeKind::INSERT_STMT:
                visit_insert_stmt(static_cast<InsertStmt*>(node));
                break;

            case SQLNodeKind::UPDATE_STMT:
                visit_update_stmt(static_cast<UpdateStmt*>(node));
                break;

            case SQLNodeKind::DELETE_STMT:
                visit_delete_stmt(static_cast<DeleteStmt*>(node));
                break;

            case SQLNodeKind::MERGE_STMT:
                visit_merge_stmt(static_cast<MergeStmt*>(node));
                break;

            case SQLNodeKind::TRUNCATE_STMT:
                visit_truncate_stmt(static_cast<TruncateStmt*>(node));
                break;

            // ================================================================
            // DDL Statements
            // ================================================================
            case SQLNodeKind::CREATE_TABLE_STMT:
                visit_create_table_stmt(static_cast<CreateTableStmt*>(node));
                break;

            case SQLNodeKind::CREATE_VIEW_STMT:
                visit_create_view_stmt(static_cast<CreateViewStmt*>(node));
                break;

            case SQLNodeKind::CREATE_INDEX_STMT:
                visit_create_index_stmt(static_cast<CreateIndexStmt*>(node));
                break;

            case SQLNodeKind::CREATE_SCHEMA_STMT:
                visit_create_schema_stmt(static_cast<CreateSchemaStmt*>(node));
                break;

            case SQLNodeKind::DROP_TABLE_STMT:
                visit_drop_table_stmt(static_cast<DropTableStmt*>(node));
                break;

            case SQLNodeKind::DROP_VIEW_STMT:
                visit_drop_view_stmt(static_cast<DropViewStmt*>(node));
                break;

            case SQLNodeKind::DROP_INDEX_STMT:
                visit_drop_index_stmt(static_cast<DropIndexStmt*>(node));
                break;

            case SQLNodeKind::DROP_SCHEMA_STMT:
                visit_drop_schema_stmt(static_cast<DropSchemaStmt*>(node));
                break;

            case SQLNodeKind::ALTER_TABLE_STMT:
                visit_alter_table_stmt(static_cast<AlterTableStmt*>(node));
                break;

            case SQLNodeKind::COLUMN_DEF:
                visit_column_def(static_cast<ColumnDef*>(node));
                break;

            case SQLNodeKind::TABLE_CONSTRAINT:
                visit_table_constraint(static_cast<TableConstraint*>(node));
                break;

            case SQLNodeKind::CREATE_TABLESPACE_STMT:
                visit_create_tablespace_stmt(static_cast<CreateTablespaceStmt*>(node));
                break;

            case SQLNodeKind::PARTITION_SPEC:
                visit_partition_spec(static_cast<PartitionSpec*>(node));
                break;

            case SQLNodeKind::CREATE_INDEX_ADV:
                visit_create_index_adv(static_cast<CreateIndexAdv*>(node));
                break;

            // ================================================================
            // Transaction Statements
            // ================================================================
            case SQLNodeKind::BEGIN_STMT:
                visit_begin_stmt(static_cast<BeginStmt*>(node));
                break;

            case SQLNodeKind::COMMIT_STMT:
                visit_commit_stmt(static_cast<CommitStmt*>(node));
                break;

            case SQLNodeKind::ROLLBACK_STMT:
                visit_rollback_stmt(static_cast<RollbackStmt*>(node));
                break;

            case SQLNodeKind::SAVEPOINT_STMT:
                visit_savepoint_stmt(static_cast<SavepointStmt*>(node));
                break;

            // ================================================================
            // Utility Statements
            // ================================================================
            case SQLNodeKind::SET_STMT:
                visit_set_stmt(static_cast<SetStmt*>(node));
                break;

            case SQLNodeKind::SHOW_STMT:
                visit_show_stmt(static_cast<ShowStmt*>(node));
                break;

            case SQLNodeKind::DESCRIBE_STMT:
                visit_describe_stmt(static_cast<DescribeStmt*>(node));
                break;

            case SQLNodeKind::EXPLAIN_STMT:
                visit_explain_stmt(static_cast<ExplainStmt*>(node));
                break;

            case SQLNodeKind::ANALYZE_STMT:
                visit_analyze_stmt(static_cast<AnalyzeStmt*>(node));
                break;

            case SQLNodeKind::VACUUM_STMT:
                visit_vacuum_stmt(static_cast<VacuumStmt*>(node));
                break;

            case SQLNodeKind::GRANT_STMT:
                visit_grant_stmt(static_cast<GrantStmt*>(node));
                break;

            case SQLNodeKind::REVOKE_STMT:
                visit_revoke_stmt(static_cast<RevokeStmt*>(node));
                break;

            // ================================================================
            // Stored Procedures & Functions
            // ================================================================
            case SQLNodeKind::CREATE_PROCEDURE_STMT:
                visit_create_procedure_stmt(static_cast<CreateProcedureStmt*>(node));
                break;

            case SQLNodeKind::DROP_PROCEDURE_STMT:
                visit_drop_procedure_stmt(static_cast<DropProcedureStmt*>(node));
                break;

            case SQLNodeKind::CALL_PROCEDURE_STMT:
                visit_call_procedure_stmt(static_cast<CallProcedureStmt*>(node));
                break;

            case SQLNodeKind::DECLARE_VAR_STMT:
                visit_declare_var_stmt(static_cast<DeclareVarStmt*>(node));
                break;

            case SQLNodeKind::DECLARE_CURSOR_STMT:
                visit_declare_cursor_stmt(static_cast<DeclareCursorStmt*>(node));
                break;

            case SQLNodeKind::ASSIGNMENT_STMT:
                visit_assignment_stmt(static_cast<AssignmentStmt*>(node));
                break;

            case SQLNodeKind::RETURN_STMT:
                visit_return_stmt(static_cast<ReturnStmt*>(node));
                break;

            case SQLNodeKind::IF_STMT:
                visit_if_stmt(static_cast<IfStmt*>(node));
                break;

            case SQLNodeKind::WHILE_LOOP:
                visit_while_loop(static_cast<WhileLoop*>(node));
                break;

            case SQLNodeKind::FOR_LOOP:
                visit_for_loop(static_cast<ForLoop*>(node));
                break;

            case SQLNodeKind::LOOP_STMT:
                visit_loop_stmt(static_cast<LoopStmt*>(node));
                break;

            case SQLNodeKind::BREAK_STMT:
                visit_break_stmt(static_cast<BreakStmt*>(node));
                break;

            case SQLNodeKind::CONTINUE_STMT:
                visit_continue_stmt(static_cast<ContinueStmt*>(node));
                break;

            case SQLNodeKind::BEGIN_END_BLOCK:
                visit_begin_end_block(static_cast<BeginEndBlock*>(node));
                break;

            case SQLNodeKind::DO_BLOCK:
                visit_do_block(static_cast<DoBlock*>(node));
                break;

            case SQLNodeKind::EXCEPTION_BLOCK:
                visit_exception_block(static_cast<ExceptionBlock*>(node));
                break;

            case SQLNodeKind::RAISE_STMT:
                visit_raise_stmt(static_cast<RaiseStmt*>(node));
                break;

            case SQLNodeKind::OPEN_CURSOR_STMT:
                visit_open_cursor_stmt(static_cast<OpenCursorStmt*>(node));
                break;

            case SQLNodeKind::FETCH_CURSOR_STMT:
                visit_fetch_cursor_stmt(static_cast<FetchCursorStmt*>(node));
                break;

            case SQLNodeKind::CLOSE_CURSOR_STMT:
                visit_close_cursor_stmt(static_cast<CloseCursorStmt*>(node));
                break;

            case SQLNodeKind::DELIMITER_STMT:
                visit_delimiter_stmt(static_cast<DelimiterStmt*>(node));
                break;

            // ================================================================
            // Triggers
            // ================================================================
            case SQLNodeKind::CREATE_TRIGGER_STMT:
                visit_create_trigger_stmt(static_cast<CreateTriggerStmt*>(node));
                break;

            case SQLNodeKind::DROP_TRIGGER_STMT:
                visit_drop_trigger_stmt(static_cast<DropTriggerStmt*>(node));
                break;

            // ================================================================
            // Advanced Features
            // ================================================================
            case SQLNodeKind::PIVOT_CLAUSE:
                visit_pivot_clause(static_cast<PivotClause*>(node));
                break;

            case SQLNodeKind::UNPIVOT_CLAUSE:
                visit_unpivot_clause(static_cast<UnpivotClause*>(node));
                break;

            // ================================================================
            // BigQuery ML
            // ================================================================
            case SQLNodeKind::CREATE_MODEL_STMT:
                visit_create_model_stmt(static_cast<CreateModelStmt*>(node));
                break;

            case SQLNodeKind::DROP_MODEL_STMT:
                visit_drop_model_stmt(static_cast<DropModelStmt*>(node));
                break;

            case SQLNodeKind::ML_PREDICT_EXPR:
                visit_ml_predict_expr(static_cast<MLPredictExpr*>(node));
                break;

            case SQLNodeKind::ML_EVALUATE_EXPR:
                visit_ml_evaluate_expr(static_cast<MLEvaluateExpr*>(node));
                break;

            case SQLNodeKind::ML_TRAINING_INFO_EXPR:
                visit_ml_training_info_expr(static_cast<MLTrainingInfoExpr*>(node));
                break;

            default:
                // Unknown node type - skip
                break;
        }
    }

    // ========================================================================
    // Dialect-Aware Identifier Quoting (Override from Base)
    // ========================================================================

    /// A name as the target database quotes it. A name read with quotes ("a", `a`, [a]) comes in with
    /// them and is written with the quotes of the target. A quote inside the name is doubled.
    void write_identifier(std::string_view ident) {
        const auto& feat = this->features();
        const char quote = feat.identifier_quote;

        std::string name;
        bool quoted = false;
        if (ident.size() >= 2 && ((ident.front() == '"' && ident.back() == '"') ||
                                  (ident.front() == '`' && ident.back() == '`') ||
                                  (ident.front() == '[' && ident.back() == ']'))) {
            const char open_quote = ident.front();
            ident = ident.substr(1, ident.size() - 2);
            quoted = true;
            for (size_t i = 0; i < ident.size(); ++i) {
                name += ident[i];
                // a doubled quote inside the name is one quote
                if (open_quote != '[' && ident[i] == open_quote && i + 1 < ident.size() && ident[i + 1] == open_quote) ++i;
                if (open_quote == '[' && ident[i] == ']' && i + 1 < ident.size() && ident[i + 1] == ']') ++i;
            }
        } else {
            name = std::string(ident);
        }
        (void)quoted;

        const char close = quote == '[' ? ']' : quote;
        this->write(quote);
        for (char c : name) {
            this->write(c);
            if (c == close) this->write(c);  // "a""b", `a``b`, [a]]b]
        }
        this->write(close);
    }

    // ========================================================================
    // Node-Specific Visit Methods
    // ========================================================================

private:
    /// While a SQL Server OUTPUT list is written: INSERTED or DELETED, written in front of every column.
    const char* output_prefix_ = nullptr;

    /// Written in an OUTPUT list: INSERTED.a and DELETED.a as they are, or without the INSERTED. and DELETED.
    /// when the list becomes a RETURNING list.
    bool output_keep_pseudo_ = false;
    bool output_strip_pseudo_ = false;

    /// "INSERTED" or "DELETED" when the name is one of them, otherwise empty
    [[nodiscard]] static std::string pseudo_table(std::string_view name) {
        const auto n = lower_name(name);
        if (n == "inserted") return "INSERTED";
        if (n == "deleted") return "DELETED";
        return {};
    }

    void visit_column(Column* col) {
        if ((output_keep_pseudo_ || output_strip_pseudo_) && !pseudo_table(col->table).empty()) {
            if (output_keep_pseudo_) {
                this->write(pseudo_table(col->table));
                write('.');
            }
            write_identifier(col->column);
            return;
        }
        if (output_prefix_) {
            this->write(output_prefix_);
            write('.');
            write_identifier(col->column);
            return;
        }
        // Oracle's hierarchical pseudo columns are words, not names: "LEVEL" in quotes is a column called LEVEL
        if (col->table.empty() && this->dialect() == SQLDialect::Oracle &&
            (word_is(col->column, "CONNECT_BY_ISLEAF") || word_is(col->column, "CONNECT_BY_ISCYCLE") ||
             (hierarchical_depth_ > 0 && word_is(col->column, "LEVEL")))) {
            this->write(word_is(col->column, "LEVEL") ? "LEVEL" : (word_is(col->column, "CONNECT_BY_ISLEAF") ? "CONNECT_BY_ISLEAF" : "CONNECT_BY_ISCYCLE"));
            return;
        }
        if (!col->table.empty()) {
            write_qualified_name(col->table);
            write('.');
        }
        write_identifier(col->column);
    }

    /// How many Oracle queries with CONNECT BY the node being written is inside
    int hierarchical_depth_ = 0;

    void visit_literal(Literal* lit) {
        std::string_view val = lit->value;

        // Handle special keywords
        if (val == "NULL") {
            this->write("NULL");
            return;
        }

        if (val == "TRUE") {
            this->write(this->features().true_literal);
            return;
        }

        if (val == "FALSE") {
            this->write(this->features().false_literal);
            return;
        }

        // CURRENT_TIMESTAMP, CURRENT_DATE and CURRENT_TIME are the current time, not the text
        if (val == "CURRENT_TIMESTAMP" || val == "CURRENT_DATE" || val == "CURRENT_TIME") {
            if (this->dialect() == SQLDialect::SQLServer && val != "CURRENT_TIMESTAMP") unsupported(std::string(val));
            this->write(val);
            return;
        }

        // Check if it's already quoted (string literals from parser)
        if (!val.empty() && val[0] == '\'') {
            this->write(val);  // Already quoted
            return;
        }

        // Check if it's a number (simple heuristic)
        bool is_number = true;
        for (char c : val) {
            if (!(c >= '0' && c <= '9') && c != '.' && c != '-' && c != 'e' && c != 'E') {
                is_number = false;
                break;
            }
        }

        if (is_number) {
            this->write(val);  // Emit as-is
        } else {
            // Quote as string literal
            this->write('\'');
            this->write(val);
            this->write('\'');
        }
    }

    // ========================================================================
    // Operator precedence: parentheses are written only where the tree needs them
    // ========================================================================
    // The parser drops parentheses and keeps the tree. These levels match the
    // table in grammar.h. A child that binds more loosely than its parent gets
    // parentheses, so the new query means what the old one meant.

    static constexpr int kPrecOr = 8;
    static constexpr int kPrecAnd = 9;
    static constexpr int kPrecNot = 10;
    static constexpr int kPrecIs = 11;
    static constexpr int kPrecComparison = 12;
    static constexpr int kPrecAdditive = 13;
    static constexpr int kPrecMultiplicative = 14;
    static constexpr int kPrecSign = 15;
    static constexpr int kPrecAtom = 100;  // literals, columns, calls, subqueries

    /// Precedence of a binary operator, or kPrecAtom for one that has no entry
    [[nodiscard]] static int binary_precedence(TK op) noexcept {
        switch (op) {
            case TK::OR: return kPrecOr;
            case TK::AND: return kPrecAnd;
            case TK::IS: return kPrecIs;
            case TK::EQ: case TK::NEQ: case TK::LT: case TK::LTE: case TK::GT: case TK::GTE: case TK::NULL_SAFE_EQ:
            case TK::LIKE: case TK::ILIKE: case TK::AT_GT: case TK::LT_AT: case TK::QUESTION:
                return kPrecComparison;
            case TK::PLUS: case TK::MINUS: case TK::CONCAT:
                return kPrecAdditive;
            case TK::STAR: case TK::SLASH: case TK::PERCENT:
                return kPrecMultiplicative;
            default:
                return kPrecAtom;
        }
    }

    [[nodiscard]] int precedence_of(const SQLNode* node) const noexcept {
        if (!node) return kPrecAtom;
        switch (node->type) {
            case SQLNodeKind::BINARY_OP: {
                const auto* binary = static_cast<const BinaryOp*>(node);
                if (binary->op == TK::NULL_SAFE_EQ) {
                    const auto style = distinct_from_style(this->dialect());
                    if (binary->negated && style == DistinctFromStyle::NullSafeEq) return kPrecNot;  // NOT (a <=> b)
                    if (style == DistinctFromStyle::Native) return kPrecIs;
                    return kPrecComparison;
                }
                return binary_precedence(binary->op);
            }
            case SQLNodeKind::BETWEEN_EXPR: {
                const auto* between = static_cast<const BetweenExpr*>(node);
                if (between->symmetry == BetweenExpr::Symmetry::Symmetric &&
                    !supports_between_symmetric(this->dialect())) {
                    return kPrecAtom;  // written in parentheses
                }
                return kPrecComparison;
            }
            case SQLNodeKind::UNARY_OP:
                return static_cast<const UnaryOp*>(node)->op == TK::NOT ? kPrecNot : kPrecSign;
            case SQLNodeKind::IN_EXPR:
            case SQLNodeKind::REGEX_MATCH:
            case SQLNodeKind::ANY_EXPR:
            case SQLNodeKind::ALL_EXPR:
                return kPrecComparison;
            default:
                return kPrecAtom;
        }
    }

    /// Write child, in parentheses when it binds more loosely than min_precedence
    void write_operand(SQLNode* child, int min_precedence) {
        if (precedence_of(child) < min_precedence) {
            this->write('(');
            visit(child);
            this->write(')');
        } else {
            visit(child);
        }
    }

    /// a IS [NOT] DISTINCT FROM b, which MySQL writes a <=> b and SQLite a IS b
    void write_distinct_from(BinaryOp* op) {
        const bool distinct = op->negated;  // IS DISTINCT FROM; otherwise IS NOT DISTINCT FROM
        const auto style = distinct_from_style(this->dialect());
        if (style == DistinctFromStyle::None) unsupported(distinct ? "IS DISTINCT FROM" : "IS NOT DISTINCT FROM");
        if (style == DistinctFromStyle::NullSafeEq && distinct) this->write("NOT (");
        write_operand(op->left, kPrecComparison + 1);
        this->space();
        switch (style) {
            case DistinctFromStyle::Native:
                this->write(distinct ? "IS DISTINCT FROM" : "IS NOT DISTINCT FROM");
                break;
            case DistinctFromStyle::NullSafeEq:
                this->write("<=>");
                break;
            default:
                this->write(distinct ? "IS NOT" : "IS");
                break;
        }
        this->space();
        write_operand(op->right, kPrecComparison + 1);
        if (style == DistinctFromStyle::NullSafeEq && distinct) this->write(')');
    }

    void visit_binary_op(BinaryOp* op) {
        if (op->op == TK::NULL_SAFE_EQ) {
            write_distinct_from(op);
            return;
        }
        // ILIKE polyfill for MySQL: transform ILIKE to LOWER(col) LIKE LOWER(pattern)
        if (op->op == TK::ILIKE && this->dialect() == SQLDialect::MySQL) {
            this->write("LOWER");
            this->write('(');
            visit(op->left);
            this->write(')');
            this->space();
            this->write("LIKE");
            this->space();
            this->write("LOWER");
            this->write('(');
            visit(op->right);
            this->write(')');
            write_like_escape(op);
        } else {
            // Standard binary operator
            const int prec = binary_precedence(op->op);
            int left_min = 0;   // operators without an entry keep their operands as they are
            int right_min = 0;
            if (prec != kPrecAtom) {
                // Comparisons do not chain, so both sides need parentheses at the same level.
                // AND and OR can regroup freely. For - / % and the rest the right side
                // needs them at the same level: a - (b - c).
                const bool comparison = prec == kPrecComparison;
                left_min = comparison ? prec + 1 : prec;
                right_min = (prec == kPrecAnd || prec == kPrecOr) ? prec : prec + 1;
            }
            write_operand(op->left, left_min);
            this->space();
            this->write(operator_string(op->op));
            this->space();
            if (op->op == TK::IS && op->right && op->right->type == SQLNodeKind::UNARY_OP &&
                static_cast<UnaryOp*>(op->right)->op == TK::NOT) {
                visit(op->right);  // IS NOT NULL stays as it is
            } else {
                write_operand(op->right, right_min);
            }
            write_like_escape(op);
        }
    }

    /// LIKE pattern ESCAPE char
    void write_like_escape(BinaryOp* op) {
        if (!op->escape) return;
        write_escape(op->escape);
    }

    void write_escape(SQLNode* escape) {
        if (!supports_like_escape(this->dialect())) unsupported("ESCAPE for LIKE");
        this->space();
        this->write("ESCAPE");
        this->space();
        write_operand(escape, kPrecAdditive);
    }

    void visit_alias(Alias* alias) {
        visit(alias->expr);
        if (alias->table_alias) {
            write_table_alias(alias->alias);
        } else {
            this->space();
            this->write("AS");
            this->space();
            write_identifier(alias->alias);
        }
        write_alias_columns(alias->columns);
    }

    /// Column names after a table alias: AS x(a, b)
    void write_alias_columns(const std::vector<std::string_view>& columns, bool always_allowed = false) {
        if (columns.empty()) return;
        if (!always_allowed && !supports_alias_columns(this->dialect())) unsupported("column names after a table alias");
        this->space();
        this->write('(');
        this->write_list(columns, [this](std::string_view col) { write_identifier(col); });
        this->write(')');
    }

    void visit_collate_expr(CollateExpr* collate) {
        if (!supports_collate_expr(this->dialect())) unsupported("COLLATE");
        write_operand(collate->expr, kPrecAtom);
        this->space();
        this->write("COLLATE");
        this->space();
        write_identifier(collate->collation);
    }

    void visit_table_ref(TableRef* tbl) {
        if (!tbl->database.empty()) {
            write_identifier(tbl->database);
            this->write('.');
        }
        if (!tbl->schema.empty()) {
            write_identifier(tbl->schema);
            this->write('.');
        }
        write_identifier(tbl->table);

        // Output alias if present
        if (!tbl->alias.empty()) {
            write_table_alias(tbl->alias);
        }
    }

    /// SAFE_CAST gives NULL when a value does not convert, where CAST gives an error.
    /// Databases that have the same thing as TRY_CAST get that. The rest keep SAFE_CAST,
    /// so the query is rejected instead of quietly changing meaning.
    [[nodiscard]] static constexpr std::string_view safe_cast_keyword(SQLDialect d) noexcept {
        switch (d) {
            case SQLDialect::SQLServer: case SQLDialect::AzureSynapse: case SQLDialect::Snowflake:
            case SQLDialect::DuckDB: case SQLDialect::Presto: case SQLDialect::Trino:
            case SQLDialect::Athena: case SQLDialect::SparkSQL: case SQLDialect::Databricks:
                return "TRY_CAST";
            default:
                return "SAFE_CAST";
        }
    }

    /// Alias of a table or subquery in FROM or JOIN. Oracle does not accept AS here.
    void write_table_alias(std::string_view alias) {
        this->space();
        if (this->dialect() != SQLDialect::Oracle) {
            this->write("AS");
            this->space();
        }
        write_identifier(alias);
    }

    void visit_order_by_item(OrderByItem* item) {
        if (item->has_nulls) {
            // Dialects without NULLS FIRST and NULLS LAST sort on a key that tells NULL from not NULL
            // MySQL, MariaDB and SQL Server already put NULL first when the order is ASC and last when it is DESC
            const auto ordering = nulls_ordering(this->dialect());
            const bool same_as_default = item->ascending == item->nulls_first;
            if (ordering != NullsOrdering::Native && !same_as_default) {
                if (item->expr->type == SQLNodeKind::LITERAL) unsupported("NULLS FIRST or NULLS LAST on a position");
                if (ordering == NullsOrdering::IsNullKey) {
                    write_operand(item->expr, kPrecIs + 1);
                    this->write(" IS NULL");
                } else {
                    this->write("CASE WHEN ");
                    visit(item->expr);
                    this->write(item->nulls_first ? " IS NULL THEN 0 ELSE 1 END" : " IS NULL THEN 1 ELSE 0 END");
                }
                if (ordering == NullsOrdering::IsNullKey && item->nulls_first) this->write(" DESC");
                this->write(", ");
            }
        }
        visit(item->expr);
        if (!item->ascending) {
            this->space();
            this->write("DESC");
        }
        // ASC is default, no need to emit
        if (item->has_nulls && nulls_ordering(this->dialect()) == NullsOrdering::Native) {
            this->write(item->nulls_first ? " NULLS FIRST" : " NULLS LAST");
        }
    }

    void visit_select_stmt(SelectStmt* stmt) {
        window_scopes_.push_back(&stmt->windows);
        write_select(stmt);
        window_scopes_.pop_back();
    }

    /// The named windows of the SELECT that is written, innermost last
    std::vector<const std::vector<NamedWindow>*> window_scopes_;
    /// How many subqueries and CTEs the node being written is inside
    int query_depth_ = 0;

    void write_with_clause(SelectStmt* stmt) {
        if (stmt->with && !stmt->with->ctes.empty()) {
            this->write("WITH");
            if (stmt->with->recursive && recursive_keyword(this->dialect())) {
                this->space();
                this->write("RECURSIVE");
            }
            this->space();
            this->write_list(stmt->with->ctes, [this](CTE* cte) {
                visit(cte);
            });
            this->space();
        }
    }

    void write_qualify_clause(SelectStmt* stmt) {
        this->space();
        this->write("QUALIFY");
        this->space();
        visit(stmt->qualify->condition);
    }

    // ------------------------------------------------------------------
    // Oracle CONNECT BY
    // ------------------------------------------------------------------

    /// Calls f on node and every expression node under it that the walker knows about
    template <class F>
    static void walk_expr(SQLNode* node, F& f) {
        if (!node) return;
        f(node);
        switch (node->type) {
            case SQLNodeKind::UNARY_OP: walk_expr(static_cast<UnaryOp*>(node)->operand, f); break;
            case SQLNodeKind::BINARY_OP: {
                auto* b = static_cast<BinaryOp*>(node);
                walk_expr(b->left, f); walk_expr(b->right, f); walk_expr(b->escape, f);
                break;
            }
            case SQLNodeKind::FUNCTION_CALL:
                for (auto* a : static_cast<FunctionCall*>(node)->args) walk_expr(a, f);
                walk_expr(static_cast<FunctionCall*>(node)->filter, f);
                break;
            case SQLNodeKind::WINDOW_FUNCTION: {
                auto* w = static_cast<WindowFunction*>(node);
                for (auto* a : w->args) walk_expr(a, f);
                if (w->over) {
                    for (auto* a : w->over->partition_by) walk_expr(a, f);
                    for (auto* o : w->over->order_by) walk_expr(o, f);
                }
                break;
            }
            case SQLNodeKind::CASE_EXPR: {
                auto* c = static_cast<CaseExpr*>(node);
                walk_expr(c->case_value, f);
                for (auto& w : c->when_clauses) { walk_expr(w.first, f); walk_expr(w.second, f); }
                walk_expr(c->else_expr, f);
                break;
            }
            case SQLNodeKind::CAST_EXPR: walk_expr(static_cast<CastExpr*>(node)->expr, f); break;
            case SQLNodeKind::COALESCE_EXPR:
                for (auto* a : static_cast<CoalesceExpr*>(node)->args) walk_expr(a, f);
                break;
            case SQLNodeKind::NULLIF_EXPR:
                walk_expr(static_cast<NullifExpr*>(node)->expr1, f);
                walk_expr(static_cast<NullifExpr*>(node)->expr2, f);
                break;
            case SQLNodeKind::BETWEEN_EXPR: {
                auto* b = static_cast<BetweenExpr*>(node);
                walk_expr(b->expr, f); walk_expr(b->lower, f); walk_expr(b->upper, f);
                break;
            }
            case SQLNodeKind::IN_EXPR: {
                auto* in = static_cast<InExpr*>(node);
                walk_expr(in->expr, f);
                for (auto* v : in->values) walk_expr(v, f);
                break;
            }
            case SQLNodeKind::ALIAS: walk_expr(static_cast<Alias*>(node)->expr, f); break;
            case SQLNodeKind::ORDER_BY_ITEM: walk_expr(static_cast<OrderByItem*>(node)->expr, f); break;
            default: break;
        }
    }

    static bool word_is(std::string_view text, std::string_view upper) noexcept {
        if (text.size() != upper.size()) return false;
        for (size_t i = 0; i < text.size(); ++i) {
            if (std::toupper(static_cast<unsigned char>(text[i])) != upper[i]) return false;
        }
        return true;
    }

    /// START WITH ... CONNECT BY PRIOR child = parent as WITH RECURSIVE, when the query is the simple form
    void write_connect_by_as_recursive_cte(SelectStmt* stmt) {
        if (!supports_recursive_cte(this->dialect())) unsupported("CONNECT BY");
        if (!stmt->connect_by) unsupported("START WITH without CONNECT BY");
        if (stmt->connect_nocycle) unsupported("CONNECT BY NOCYCLE");
        if (stmt->order_siblings) unsupported("ORDER SIBLINGS BY");
        if (!stmt->from || stmt->from->type != SQLNodeKind::TABLE_REF) unsupported("CONNECT BY over anything but one table");
        auto* table = static_cast<TableRef*>(stmt->from);

        // CONNECT BY PRIOR a = b, or CONNECT BY b = PRIOR a
        auto* cond = stmt->connect_by;
        if (cond->type != SQLNodeKind::BINARY_OP || static_cast<BinaryOp*>(cond)->op != TK::EQ) {
            unsupported("CONNECT BY condition other than PRIOR column = column");
        }
        auto* eq = static_cast<BinaryOp*>(cond);
        auto is_prior = [](SQLNode* n) {
            return n->type == SQLNodeKind::UNARY_OP && static_cast<UnaryOp*>(n)->op == TK::PRIOR &&
                   static_cast<UnaryOp*>(n)->operand->type == SQLNodeKind::COLUMN;
        };
        SQLNode* prior_side = nullptr;
        SQLNode* child_side = nullptr;
        if (is_prior(eq->left)) { prior_side = eq->left; child_side = eq->right; }
        else if (is_prior(eq->right)) { prior_side = eq->right; child_side = eq->left; }
        if (!prior_side || child_side->type != SQLNodeKind::COLUMN) {
            unsupported("CONNECT BY condition other than PRIOR column = column");
        }
        const auto parent_name = static_cast<Column*>(static_cast<UnaryOp*>(prior_side)->operand)->column;
        const auto child_name = static_cast<Column*>(child_side)->column;

        // LEVEL is the depth; the other hierarchical pseudo columns have no equivalent here
        std::string_view level_name;
        bool bad = false;
        bool level_mismatch = false;
        bool has_star = false;
        std::string what;
        auto check = [&](SQLNode* n) {
            if (n->type == SQLNodeKind::STAR) has_star = true;
            if (n->type == SQLNodeKind::UNARY_OP) {
                const auto op = static_cast<UnaryOp*>(n)->op;
                if (op == TK::CONNECT_BY_ROOT) { bad = true; what = "CONNECT_BY_ROOT"; }
                if (op == TK::PRIOR) { bad = true; what = "PRIOR outside CONNECT BY"; }
            } else if (n->type == SQLNodeKind::FUNCTION_CALL) {
                if (word_is(static_cast<FunctionCall*>(n)->name, "SYS_CONNECT_BY_PATH")) { bad = true; what = "SYS_CONNECT_BY_PATH"; }
            } else if (n->type == SQLNodeKind::COLUMN) {
                auto* c = static_cast<Column*>(n);
                if (word_is(c->column, "CONNECT_BY_ISLEAF") || word_is(c->column, "CONNECT_BY_ISCYCLE")) {
                    bad = true; what = std::string(c->column);
                } else if (c->table.empty() && word_is(c->column, "LEVEL")) {
                    if (level_name.empty()) level_name = c->column;
                    else if (level_name != c->column) level_mismatch = true;
                }
            }
        };
        for (auto* col : stmt->columns) walk_expr(col, check);
        walk_expr(stmt->where, check);
        walk_expr(stmt->having, check);
        for (auto* g : stmt->group_by) walk_expr(g, check);
        for (auto* o : stmt->order_by) walk_expr(o->expr, check);
        if (bad) unsupported(what + " in a hierarchical query");
        if (level_mismatch) unsupported("LEVEL written in different letter cases");
        if (!level_name.empty() && has_star) unsupported("LEVEL together with * in a hierarchical query");
        // START WITH is checked on its own: LEVEL there would be 1
        bool start_bad = false;
        auto check_start = [&](SQLNode* n) {
            if (n->type == SQLNodeKind::UNARY_OP || n->type == SQLNodeKind::FUNCTION_CALL ||
                (n->type == SQLNodeKind::COLUMN && static_cast<Column*>(n)->table.empty() &&
                 (word_is(static_cast<Column*>(n)->column, "LEVEL") ||
                  word_is(static_cast<Column*>(n)->column, "CONNECT_BY_ISLEAF")))) {
                if (n->type != SQLNodeKind::FUNCTION_CALL) start_bad = true;
                else if (word_is(static_cast<FunctionCall*>(n)->name, "SYS_CONNECT_BY_PATH")) start_bad = true;
            }
        };
        walk_expr(stmt->start_with, check_start);
        if (start_bad) unsupported("START WITH that uses LEVEL or a hierarchical operator");

        const std::string_view cte_name = "_hierarchy";
        const std::string_view alias = !table->alias.empty() ? table->alias : table->table;

        Literal one("1");
        Star star;
        star.table = alias;
        Literal level_start("1");
        Alias level_alias_base(&level_start, level_name);
        Column cte_level(cte_name, level_name);
        Literal level_step("1");
        BinaryOp level_plus(TK::PLUS, &cte_level, &level_step);
        Alias level_alias_rec(&level_plus, level_name);

        SelectStmt base;
        base.columns.push_back(&star);
        if (!level_name.empty()) base.columns.push_back(&level_alias_base);
        base.from = table;
        base.where = stmt->start_with;

        TableRef cte_ref(cte_name);
        Column parent_col(cte_name, parent_name);
        Column child_col(alias, child_name);
        BinaryOp join_cond(TK::EQ, &parent_col, &child_col);
        JoinClause join(JoinType::INNER, table, &cte_ref, &join_cond);
        SelectStmt step;
        step.columns.push_back(&star);
        if (!level_name.empty()) step.columns.push_back(&level_alias_rec);
        step.from = &join;

        UnionStmt both(&base, &step, true);
        CTE cte(cte_name, &both);
        WithClause with;
        if (stmt->with) with.ctes = stmt->with->ctes;
        with.ctes.push_back(&cte);
        with.recursive = true;

        TableRef outer_ref(cte_name);
        outer_ref.alias = alias;
        // The statement is written with the new WITH and FROM, then put back as it was
        struct Restore {
            SelectStmt* s; WithClause* with; SQLNode* from; SQLNode* start_with; SQLNode* connect_by;
            ~Restore() { s->with = with; s->from = from; s->start_with = start_with; s->connect_by = connect_by; }
        } restore{stmt, stmt->with, stmt->from, stmt->start_with, stmt->connect_by};
        stmt->with = &with;
        stmt->from = &outer_ref;
        stmt->start_with = nullptr;
        stmt->connect_by = nullptr;
        write_select(stmt);
    }

    void write_select(SelectStmt* stmt) {
        struct Hier { int& depth; bool on; Hier(int& d, bool o) : depth(d), on(o) { if (on) ++depth; } ~Hier() { if (on) --depth; } }
            hier{hierarchical_depth_, this->dialect() == SQLDialect::Oracle && stmt->connect_by != nullptr};
        if ((stmt->start_with || stmt->connect_by || stmt->order_siblings) && this->dialect() != SQLDialect::Oracle) {
            write_connect_by_as_recursive_cte(stmt);
            return;
        }
        if (stmt->qualify && !supports_qualify(this->dialect())) {
            write_qualify_as_subquery(stmt);
            return;
        }
        if (!stmt->into_variables.empty()) unsupported("SELECT ... INTO a variable");
        const bool has_into = stmt->into_table != nullptr;
        if (has_into && select_into_style(this->dialect()) != SelectIntoStyle::Keep) {
            write_select_into_as_create_table(stmt);
            return;
        }
        write_with_clause(stmt);

        this->write("SELECT");

        // DISTINCT
        if (stmt->distinct) {
            this->space();
            this->write("DISTINCT");
            if (!stmt->distinct_on.empty()) {
                if (!supports_distinct_on(this->dialect())) unsupported("DISTINCT ON");
                this->write(" ON (");
                this->write_list(stmt->distinct_on, [this](SQLNode* expr) { visit(expr); });
                this->write(')');
            }
        }

        write_row_limit_prefix(stmt);

        this->space();

        // Columns
        this->write_list(stmt->columns, [this](SQLNode* col) {
            visit(col);
        });

        if (stmt->into_table) {
            this->write(" INTO ");
            write_into_table_name(stmt->into_table);
        }

        // FROM clause
        if (stmt->from) {
            this->space();
            this->write("FROM");
            this->space();
            visit(stmt->from);
        }

        // WHERE clause
        if (stmt->where) {
            this->space();
            this->write("WHERE");
            this->space();
            visit(stmt->where);
        }

        // Oracle hierarchical query
        if (stmt->start_with) {
            this->write(" START WITH ");
            visit(stmt->start_with);
        }
        if (stmt->connect_by) {
            this->write(stmt->connect_nocycle ? " CONNECT BY NOCYCLE " : " CONNECT BY ");
            visit(stmt->connect_by);
        }

        // GROUP BY clause
        if (!stmt->group_by.empty()) {
            this->space();
            this->write("GROUP BY");
            this->space();
            write_group_by(stmt->group_by);
        }

        // HAVING clause
        if (stmt->having) {
            this->space();
            this->write("HAVING");
            this->space();
            visit(stmt->having);
        }

        if (stmt->qualify && qualify_before_window(this->dialect())) write_qualify_clause(stmt);

        // WINDOW clause. A dialect without one has every window written where OVER name is used.
        if (!stmt->windows.empty() && supports_window_clause(this->dialect())) {
            this->write(" WINDOW ");
            this->write_list(stmt->windows, [this](const NamedWindow& window) {
                write_identifier(window.name);
                this->write(" AS ");
                visit_window_spec(window.spec);
            });
        }

        if (stmt->qualify && !qualify_before_window(this->dialect())) write_qualify_clause(stmt);

        // ORDER BY clause
        if (!stmt->order_by.empty()) {
            this->space();
            this->write(stmt->order_siblings ? "ORDER SIBLINGS BY" : "ORDER BY");
            this->space();
            this->write_list(stmt->order_by, [this](OrderByItem* item) {
                visit(item);
            });
        }

        write_row_limit(stmt);

        write_lock_clause(stmt);
    }

    /// Window functions of a QUALIFY condition that are written as columns of the subquery
    std::vector<std::pair<const SQLNode*, std::string>> qualify_columns_;

    /// A name for the output column of a select item, empty when it has none that an outer query can use
    [[nodiscard]] static std::string_view output_name(SQLNode* item) {
        if (item->type == SQLNodeKind::COLUMN) return static_cast<Column*>(item)->column;
        if (item->type == SQLNodeKind::ALIAS) return static_cast<Alias*>(item)->alias;
        return {};
    }

    /// Finds the window functions of a QUALIFY condition. The condition may only compare window functions
    /// with numbers, strings and the names of output columns, joined by AND, OR and NOT.
    void collect_qualify_windows(SQLNode* node, const std::vector<std::string>& outputs,
                                 std::vector<WindowFunction*>& found) {
        if (!node) unsupported("QUALIFY (condition)");
        switch (node->type) {
            case SQLNodeKind::WINDOW_FUNCTION:
                found.push_back(static_cast<WindowFunction*>(node));
                return;
            case SQLNodeKind::LITERAL:
            case SQLNodeKind::PARAMETER:
                return;
            case SQLNodeKind::COLUMN: {
                auto* col = static_cast<Column*>(node);
                if (!col->table.empty()) unsupported("QUALIFY on a qualified column (it cannot be rewritten as a subquery)");
                const auto name = lower_name(col->column);
                for (const auto& out : outputs) if (out == name) return;
                unsupported("QUALIFY on a column that is not selected (it cannot be rewritten as a subquery)");
            }
            case SQLNodeKind::BINARY_OP: {
                auto* op = static_cast<BinaryOp*>(node);
                switch (op->op) {
                    case TK::AND: case TK::OR: case TK::EQ: case TK::NEQ: case TK::LT: case TK::LTE:
                    case TK::GT: case TK::GTE:
                        break;
                    default:
                        unsupported("QUALIFY with this condition (it cannot be rewritten as a subquery)");
                }
                collect_qualify_windows(op->left, outputs, found);
                collect_qualify_windows(op->right, outputs, found);
                return;
            }
            case SQLNodeKind::UNARY_OP: {
                auto* op = static_cast<UnaryOp*>(node);
                if (op->op != TK::NOT) unsupported("QUALIFY with this condition (it cannot be rewritten as a subquery)");
                collect_qualify_windows(op->operand, outputs, found);
                return;
            }
            default:
                unsupported("QUALIFY with this condition (it cannot be rewritten as a subquery)");
        }
    }

    /// SELECT cols FROM (SELECT cols, <window> AS "_qualify" FROM ... WHERE ...) AS "_q" WHERE <condition>
    void write_qualify_as_subquery(SelectStmt* stmt) {
        if (!qualify_rewrite_allowed(this->dialect())) unsupported("QUALIFY");
        if (stmt->distinct || !stmt->distinct_on.empty() || !stmt->group_by.empty() || stmt->having ||
            !stmt->lock_mode.empty() || stmt->columns.empty()) {
            unsupported("QUALIFY (only a plain list of columns can be rewritten as a subquery)");
        }
        std::vector<std::string> outputs;
        std::vector<std::string_view> names;
        for (auto* col : stmt->columns) {
            const auto name = output_name(col);
            if (name.empty()) unsupported("QUALIFY (every selected item needs a column name or alias to be rewritten as a subquery)");
            outputs.push_back(lower_name(name));
            names.push_back(name);
        }
        for (size_t i = 0; i < outputs.size(); ++i) {
            for (size_t j = i + 1; j < outputs.size(); ++j) {
                if (outputs[i] == outputs[j]) unsupported("QUALIFY (two selected columns have the same name)");
            }
        }
        std::vector<WindowFunction*> windows;
        collect_qualify_windows(stmt->qualify->condition, outputs, windows);
        for (auto* item : stmt->order_by) {
            if (item->expr->type == SQLNodeKind::LITERAL) continue;
            if (item->expr->type == SQLNodeKind::COLUMN) {
                auto* col = static_cast<Column*>(item->expr);
                if (col->table.empty()) {
                    const auto name = lower_name(col->column);
                    bool found = false;
                    for (const auto& out : outputs) found = found || out == name;
                    if (found) continue;
                }
            }
            unsupported("QUALIFY with ORDER BY on something that is not a selected column");
        }

        std::vector<std::string> window_names;
        window_names.reserve(windows.size());
        std::deque<Alias> window_items;
        for (size_t i = 0; i < windows.size(); ++i) {
            window_names.push_back(i == 0 ? "_qualify" : "_qualify" + std::to_string(i + 1));
            window_items.emplace_back(windows[i], window_names.back());
        }

        write_with_clause(stmt);
        SelectStmt inner;
        inner.columns = stmt->columns;
        inner.from = stmt->from;
        inner.where = stmt->where;
        inner.windows = stmt->windows;
        for (auto& item : window_items) inner.columns.push_back(&item);

        SelectStmt outer;
        outer.limit = stmt->limit;
        outer.offset = stmt->offset;
        outer.limit_percent = stmt->limit_percent;
        outer.limit_with_ties = stmt->limit_with_ties;

        this->write("SELECT");
        write_row_limit_prefix(&outer);
        this->space();
        this->write_list(names, [this](std::string_view name) { write_identifier(name); });
        this->write(" FROM (");
        ++query_depth_;
        window_scopes_.push_back(&stmt->windows);
        write_select(&inner);
        window_scopes_.pop_back();
        --query_depth_;
        this->write(')');
        write_table_alias("_q");
        this->write(" WHERE ");
        const auto saved = qualify_columns_.size();
        for (size_t i = 0; i < windows.size(); ++i) qualify_columns_.emplace_back(windows[i], window_names[i]);
        visit(stmt->qualify->condition);
        qualify_columns_.resize(saved);
        if (!stmt->order_by.empty()) {
            this->write(" ORDER BY ");
            this->write_list(stmt->order_by, [this](OrderByItem* item) { visit(item); });
        }
        write_row_limit(&outer);
    }

    /// How many set operations (UNION ...) the SELECT that is written is a part of
    int set_operation_depth_ = 0;

    /// SELECT a INTO t FROM x is CREATE TABLE t AS SELECT a FROM x where there is no SELECT ... INTO
    void write_select_into_as_create_table(SelectStmt* stmt) {
        if (select_into_style(this->dialect()) == SelectIntoStyle::None) unsupported("SELECT ... INTO");
        if (query_depth_ > 0 || set_operation_depth_ > 0) unsupported("SELECT ... INTO inside another query");
        TableRef* table = stmt->into_table;
        if (!table->table.empty() && table->table[0] == '#') {
            unsupported("local temporary table " + std::string(table->table));
        }
        this->write("CREATE TABLE ");
        visit(table);
        this->write(" AS ");
        stmt->into_table = nullptr;
        try {
            write_select(stmt);
        } catch (...) {
            stmt->into_table = table;
            throw;
        }
        stmt->into_table = table;
    }

    /// FOR UPDATE and its relatives
    void write_lock_clause(SelectStmt* stmt) {
        if (stmt->lock_mode.empty()) return;
        const auto lock = lock_syntax(this->dialect());
        const bool update = stmt->lock_mode == "UPDATE";
        const bool share = stmt->lock_mode == "SHARE";
        if (update ? !lock.update : (share ? !lock.share : !lock.key_variants)) {
            unsupported("FOR " + std::string(stmt->lock_mode));
        }
        if (!stmt->lock_of.empty() && !lock.of) unsupported("FOR " + std::string(stmt->lock_mode) + " OF");
        if (stmt->lock_wait == "NOWAIT" && !lock.nowait) unsupported("NOWAIT");
        if (stmt->lock_wait == "SKIP LOCKED" && !lock.skip_locked) unsupported("SKIP LOCKED");
        this->space();
        this->write("FOR ");
        this->write(stmt->lock_mode);
        if (!stmt->lock_of.empty()) {
            this->write(" OF ");
            this->write_list(stmt->lock_of, [this](std::string_view name) { write_qualified_name(name); });
        }
        if (!stmt->lock_wait.empty()) {
            this->space();
            this->write(stmt->lock_wait);
        }
    }

    /// A name that may have dots: a.b. A dot inside quotes belongs to the name.
    void write_qualified_name(std::string_view name) {
        size_t start = 0;
        char open_quote = 0;
        for (size_t i = 0; i <= name.size(); ++i) {
            if (i < name.size()) {
                const char c = name[i];
                if (open_quote) {
                    if (c == (open_quote == '[' ? ']' : open_quote)) open_quote = 0;
                    continue;
                }
                if (c == '"' || c == '`' || c == '[') {
                    open_quote = c;
                    continue;
                }
                if (c != '.') continue;
            }
            write_identifier(name.substr(start, i - start));
            if (i < name.size()) this->write('.');
            start = i + 1;
        }
    }

    // ========================================================================
    // GROUP BY extensions and row limits
    //
    // What each dialect can write comes from grouping_syntax() and row_limit_syntax()
    // in dialect_traits.h. Nothing here looks at the dialect by name.
    // ========================================================================

    [[noreturn]] void unsupported(const std::string& what) const {
        throw GenerateError(std::string(SQLDialectTraits::name(this->dialect())) + " has no " + what);
    }

    void write_group_by(const std::vector<SQLNode*>& items) {
        const auto g = grouping_syntax(this->dialect());
        if (g.rollup_as_with_rollup) {
            // GROUP BY a, b WITH ROLLUP is ROLLUP (a, b), so it can only stand for one ROLLUP over
            // plain columns that is the whole GROUP BY.
            for (auto* item : items) {
                if (item->type == SQLNodeKind::CUBE_CLAUSE) unsupported("CUBE");
                if (item->type == SQLNodeKind::GROUPING_SETS) unsupported("GROUPING SETS");
            }
            if (items.size() == 1 && items[0]->type == SQLNodeKind::ROLLUP_CLAUSE) {
                auto* rollup = static_cast<RollupClause*>(items[0]);
                for (auto* col : rollup->expressions) {
                    if (col->type == SQLNodeKind::GROUPING_SET) {
                        unsupported("composite columns in WITH ROLLUP");
                    }
                }
                this->write_list(rollup->expressions, [this](SQLNode* expr) { visit(expr); });
                this->space();
                this->write("WITH ROLLUP");
                return;
            }
            for (auto* item : items) {
                if (item->type == SQLNodeKind::ROLLUP_CLAUSE) {
                    unsupported("ROLLUP that is not over the whole GROUP BY (only GROUP BY ... WITH ROLLUP)");
                }
            }
        }
        this->write_list(items, [this](SQLNode* expr) { visit(expr); });
    }

    void write_grouping_columns(const std::vector<SQLNode*>& cols) {
        this->write('(');
        this->write_list(cols, [this](SQLNode* expr) { visit(expr); });
        this->write(')');
    }

    void visit_rollup(RollupClause* rollup) {
        const auto g = grouping_syntax(this->dialect());
        if (!g.rollup) unsupported("ROLLUP");
        if (g.rollup_as_with_rollup) {
            unsupported("ROLLUP that is not over the whole GROUP BY (only GROUP BY ... WITH ROLLUP)");
        }
        this->write("ROLLUP");
        write_grouping_columns(rollup->expressions);
    }

    void visit_cube(CubeClause* cube) {
        if (!grouping_syntax(this->dialect()).cube) unsupported("CUBE");
        this->write("CUBE");
        write_grouping_columns(cube->expressions);
    }

    void visit_grouping_sets(GroupingSets* sets) {
        if (!grouping_syntax(this->dialect()).grouping_sets) unsupported("GROUPING SETS");
        this->write("GROUPING SETS");
        this->space();
        this->write('(');
        this->write_list(sets->sets, [this](const std::vector<SQLNode*>& set) {
            if (set.size() == 1 && (set[0]->type == SQLNodeKind::ROLLUP_CLAUSE ||
                                    set[0]->type == SQLNodeKind::CUBE_CLAUSE ||
                                    set[0]->type == SQLNodeKind::GROUPING_SETS)) {
                visit(set[0]);
            } else {
                write_grouping_columns(set);
            }
        });
        this->write(')');
    }

    void visit_grouping_set(GroupingSet* set) {
        write_grouping_columns(set->exprs);
    }

    /// Fail before anything is written if the dialect cannot say what the query asks for.
    void check_row_limit(SelectStmt* stmt) const {
        const auto rl = row_limit_syntax(this->dialect());
        if (stmt->limit_percent && !rl.percent) unsupported("PERCENT row limit");
        if (stmt->limit_with_ties) {
            if (!rl.with_ties) unsupported("WITH TIES");
            if (rl.ties_needs_order_by && stmt->order_by.empty()) unsupported("WITH TIES without ORDER BY");
        }
        if (rl.style == RowLimitStyle::Top && stmt->offset) {
            // TOP cannot be combined with an offset, so SQL Server gets OFFSET ... FETCH, which needs ORDER BY
            // and has neither PERCENT nor WITH TIES.
            if (stmt->order_by.empty()) unsupported("OFFSET without ORDER BY");
            if (stmt->limit_percent) unsupported("PERCENT row limit together with OFFSET");
            if (stmt->limit_with_ties) unsupported("WITH TIES together with OFFSET");
        }
    }

    /// The part of a row limit that goes before the column list: TOP n, or FIRST n SKIP m.
    void write_row_limit_prefix(SelectStmt* stmt) {
        check_row_limit(stmt);
        switch (row_limit_syntax(this->dialect()).style) {
            case RowLimitStyle::Top:
                if (stmt->limit && !stmt->offset) {
                    this->space();
                    this->write("TOP");
                    this->space();
                    write_count(stmt->limit);
                    if (stmt->limit_percent) this->write(" PERCENT");
                    if (stmt->limit_with_ties) this->write(" WITH TIES");
                }
                break;
            case RowLimitStyle::FirstSkip:
                if (stmt->limit) {
                    this->space();
                    this->write("FIRST");
                    this->space();
                    visit(stmt->limit);
                }
                if (stmt->offset) {
                    this->space();
                    this->write("SKIP");
                    this->space();
                    visit(stmt->offset);
                }
                break;
            case RowLimitStyle::LimitOffset:
            case RowLimitStyle::OffsetFetch:
                break;
        }
    }

    /// The part of a row limit that goes after ORDER BY: LIMIT, OFFSET and FETCH.
    void write_row_limit(SelectStmt* stmt) {
        SQLNode* limit = stmt->limit;
        SQLNode* offset = stmt->offset;
        if (!limit && !offset) return;
        const auto rl = row_limit_syntax(this->dialect());

        switch (rl.style) {
            case RowLimitStyle::FirstSkip:
                return;  // already written before the column list
            case RowLimitStyle::Top:
                if (!offset) return;  // already written as TOP
                write_offset_rows(offset);
                if (limit) write_fetch(stmt, "NEXT");
                return;
            case RowLimitStyle::OffsetFetch:
                if (offset) write_offset_rows(offset);
                if (limit) write_fetch(stmt, offset ? "NEXT" : "FIRST");
                return;
            case RowLimitStyle::LimitOffset:
                break;
        }

        if (stmt->limit_with_ties) {
            // WITH TIES only exists in the standard FETCH form.
            if (offset) write_offset_rows(offset);
            write_fetch(stmt, offset ? "NEXT" : "FIRST");
            return;
        }

        if (limit) {
            this->space();
            this->write("LIMIT");
            this->space();
            visit(limit);
        } else if (rl.offset_only == OffsetOnly::MaxLimit) {
            // MySQL has no OFFSET without LIMIT; its manual gives the largest LIMIT for "all rows".
            this->space();
            this->write("LIMIT 18446744073709551615");
        } else if (rl.offset_only == OffsetOnly::NegativeLimit) {
            // SQLite has no OFFSET without LIMIT; a negative LIMIT means no limit.
            this->space();
            this->write("LIMIT -1");
        }
        if (offset) {
            this->space();
            this->write("OFFSET");
            this->space();
            visit(offset);
        }
    }

    void write_offset_rows(SQLNode* offset) {
        this->space();
        this->write("OFFSET");
        this->space();
        visit(offset);
        this->space();
        this->write("ROWS");
    }

    void write_fetch(SelectStmt* stmt, const char* first_or_next) {
        this->space();
        this->write("FETCH");
        this->space();
        this->write(first_or_next);
        this->space();
        write_count(stmt->limit);
        if (stmt->limit_percent) this->write(" PERCENT");
        this->write(stmt->limit_with_ties ? " ROWS WITH TIES" : " ROWS ONLY");
    }

    /// A TOP or FETCH count: a literal or parameter as is, anything else in parentheses.
    void write_count(SQLNode* count) {
        if (count->type == SQLNodeKind::LITERAL || count->type == SQLNodeKind::PARAMETER) {
            visit(count);
            return;
        }
        this->write('(');
        visit(count);
        this->write(')');
    }

    // ========================================================================
    // Expression Visitors
    // ========================================================================

    void visit_star(Star* star) {
        if ((output_keep_pseudo_ || output_strip_pseudo_) && !pseudo_table(star->table).empty()) {
            if (output_keep_pseudo_) {
                this->write(pseudo_table(star->table));
                this->write('.');
            }
            this->write('*');
            return;
        }
        if (output_prefix_) {
            this->write(output_prefix_);
            this->write(".*");
            return;
        }
        if (!star->table.empty()) {
            write_qualified_name(star->table);
            this->write('.');
        }
        this->write('*');
    }

    void visit_parameter(Parameter* param) {
        this->write(param->name);
    }

    void visit_unary_op(UnaryOp* op) {
        const char* op_str = unary_operator_string(op->op);

        // Always use prefix notation
        this->write(op_str);
        this->space();
        write_operand(op->operand, op->op == TK::NOT ? kPrecNot : kPrecSign);
    }

    [[nodiscard]] static bool is_grouping_function(std::string_view name) noexcept {
        constexpr std::string_view word = "GROUPING";
        if (name.size() != word.size()) return false;
        for (size_t i = 0; i < word.size(); ++i) {
            if (std::toupper(static_cast<unsigned char>(name[i])) != word[i]) return false;
        }
        return true;
    }

    /// EXTRACT(field FROM expr): the parser keeps the field as the first argument
    [[nodiscard]] static bool is_extract_call(const FunctionCall* func) noexcept {
        constexpr std::string_view word = "EXTRACT";
        if (func->name.size() != word.size() || func->args.size() != 2) return false;
        for (size_t i = 0; i < word.size(); ++i) {
            if (std::toupper(static_cast<unsigned char>(func->name[i])) != word[i]) return false;
        }
        return func->args[0] && func->args[0]->type == SQLNodeKind::LITERAL;
    }

    void visit_function_call(FunctionCall* func) {
        if (is_extract_call(func)) {
            this->write("EXTRACT");
            this->write('(');
            this->write(static_cast<Literal*>(func->args[0])->value);  // the field is a keyword
            this->space();
            this->write("FROM");
            this->space();
            visit(func->args[1]);
            this->write(')');
            return;
        }
        if (!func->order_by.empty() || func->separator) {
            if (!func->within_group.empty()) unsupported("ORDER BY inside an aggregate together with WITHIN GROUP");
            write_ordered_aggregate(func);
            write_filter(func->filter);
            return;
        }
        bool grouping_id = false;
        if (is_grouping_function(func->name)) {
            const auto g = grouping_syntax(this->dialect());
            if (!g.grouping_function) unsupported("GROUPING() function");
            grouping_id = g.grouping_id_for_many_args && func->args.size() > 1;
        }
        this->write(grouping_id ? std::string_view("GROUPING_ID") : func->name);
        this->write('(');

        if (func->distinct) {
            this->write("DISTINCT");
            this->space();
        }

        this->write_list(func->args, [this](SQLNode* arg) {
            visit(arg);
        });

        this->write(')');

        if (!func->within_group.empty()) {
            if (!supports_within_group(this->dialect())) unsupported("WITHIN GROUP");
            this->write(" WITHIN GROUP (ORDER BY ");
            this->write_list(func->within_group, [this](SQLNode* item) { visit(item); });
            this->write(')');
        }
        write_filter(func->filter);
    }

    [[nodiscard]] static bool name_is(std::string_view name, std::string_view upper_word) noexcept {
        if (name.size() != upper_word.size()) return false;
        for (size_t i = 0; i < name.size(); ++i) {
            if (std::toupper(static_cast<unsigned char>(name[i])) != upper_word[i]) return false;
        }
        return true;
    }

    void write_order_by_items(const std::vector<SQLNode*>& items) {
        this->write("ORDER BY ");
        this->write_list(items, [this](SQLNode* item) { visit(item); });
    }

    /// An aggregate that sorts its input: string_agg(a, ',' ORDER BY b), array_agg(a ORDER BY b),
    /// GROUP_CONCAT(a ORDER BY b SEPARATOR ',')
    void write_ordered_aggregate(FunctionCall* func) {
        const auto style = agg_order_style(this->dialect());
        const bool string_agg = name_is(func->name, "STRING_AGG");
        const bool group_concat = name_is(func->name, "GROUP_CONCAT");
        const std::string name_text = std::string(func->name);
        if (style == AggOrderStyle::None) unsupported("ORDER BY inside " + name_text + "()");

        if (!string_agg && !group_concat) {
            // Any other aggregate: only where ORDER BY goes inside the call
            if (style != AggOrderStyle::Inside) unsupported("ORDER BY inside " + name_text + "()");
            this->write(func->name);
            this->write('(');
            if (func->distinct) this->write("DISTINCT ");
            this->write_list(func->args, [this](SQLNode* arg) { visit(arg); });
            this->write(' ');
            write_order_by_items(func->order_by);
            this->write(')');
            return;
        }

        // string_agg(value, separator) and GROUP_CONCAT(value [SEPARATOR separator]), or
        // group_concat(value, separator)
        SQLNode* value = nullptr;
        SQLNode* separator = func->separator;
        if (string_agg && func->args.size() == 2 && !separator) {
            value = func->args[0];
            separator = func->args[1];
        } else if (group_concat && func->args.size() == 1) {
            value = func->args[0];
        } else if (group_concat && func->args.size() == 2 && !separator) {
            value = func->args[0];
            separator = func->args[1];
        } else {
            unsupported(name_text + "() with this argument list and ORDER BY or SEPARATOR");
        }
        const bool ordered = !func->order_by.empty();
        auto write_separator_default = [this]() { this->write("','"); };
        auto write_value = [&]() {
            if (func->distinct) this->write("DISTINCT ");
            visit(value);
        };

        switch (style) {
            case AggOrderStyle::Inside: {
                if (this->dialect() != SQLDialect::PostgreSQL && !is_postgres_family(this->dialect()) &&
                    this->dialect() != SQLDialect::DuckDB && this->dialect() != SQLDialect::BigQuery &&
                    !string_agg) {
                    unsupported("GROUP_CONCAT()");
                }
                this->write(string_agg ? func->name : std::string_view("STRING_AGG"));
                this->write('(');
                write_value();
                this->write(", ");
                if (separator) visit(separator); else write_separator_default();
                if (ordered) {
                    this->write(' ');
                    write_order_by_items(func->order_by);
                }
                this->write(')');
                break;
            }
            case AggOrderStyle::GroupConcat: {
                if (separator && separator->type != SQLNodeKind::LITERAL) unsupported("GROUP_CONCAT() with a separator that is not a string");
                this->write("GROUP_CONCAT(");
                write_value();
                if (ordered) {
                    this->write(' ');
                    write_order_by_items(func->order_by);
                }
                if (separator) {
                    this->write(" SEPARATOR ");
                    visit(separator);
                }
                this->write(')');
                break;
            }
            case AggOrderStyle::SqliteGroupConcat: {
                if (func->distinct && separator) unsupported("group_concat(DISTINCT ...) with a separator");
                this->write("group_concat(");
                write_value();
                if (separator) {
                    this->write(", ");
                    visit(separator);
                }
                if (ordered) {
                    this->write(' ');
                    write_order_by_items(func->order_by);
                }
                this->write(')');
                break;
            }
            case AggOrderStyle::WithinGroup:
            case AggOrderStyle::ListAgg: {
                const bool list_agg = style == AggOrderStyle::ListAgg;
                if (func->distinct && (!list_agg || this->dialect() == SQLDialect::DB2)) {
                    unsupported(std::string(list_agg ? "LISTAGG" : "STRING_AGG") + "(DISTINCT ...)");
                }
                this->write(list_agg ? "LISTAGG(" : "STRING_AGG(");
                write_value();
                this->write(", ");
                if (separator) visit(separator); else write_separator_default();
                this->write(')');
                if (ordered) {
                    this->write(" WITHIN GROUP (");
                    write_order_by_items(func->order_by);
                    this->write(')');
                }
                break;
            }
            default:
                unsupported("ORDER BY inside " + name_text + "()");
        }
    }

    /// FILTER (WHERE ...)
    void write_filter(SQLNode* filter) {
        if (!filter) return;
        if (!supports_filter_clause(this->dialect())) unsupported("FILTER (WHERE ...)");
        this->write(" FILTER (WHERE ");
        visit(filter);
        this->write(')');
    }

    void visit_case_expr(CaseExpr* case_expr) {
        this->write("CASE");

        if (case_expr->case_value) {
            this->space();
            visit(case_expr->case_value);
        }

        // when_clauses is vector<pair<SQLNode*, SQLNode*>>
        for (const auto& when : case_expr->when_clauses) {
            this->space();
            this->write("WHEN");
            this->space();
            visit(when.first);  // condition
            this->space();
            this->write("THEN");
            this->space();
            visit(when.second);  // result
        }

        if (case_expr->else_expr) {
            this->space();
            this->write("ELSE");
            this->space();
            visit(case_expr->else_expr);
        }

        this->space();
        this->write("END");
    }

    void visit_cast_expr(CastExpr* cast) {
        this->write(cast->safe ? safe_cast_keyword(this->dialect()) : "CAST");
        this->write('(');
        visit(cast->expr);
        this->space();
        this->write("AS");
        this->space();
        this->write(cast->target_type);
        this->write(')');
    }

    void visit_coalesce_expr(CoalesceExpr* coalesce) {
        this->write("COALESCE");
        this->write('(');
        this->write_list(coalesce->args, [this](SQLNode* arg) {
            visit(arg);
        });
        this->write(')');
    }

    void visit_nullif_expr(NullifExpr* nullif) {
        this->write("NULLIF");
        this->write('(');
        visit(nullif->expr1);
        this->write(',');
        this->space();
        visit(nullif->expr2);
        this->write(')');
    }

    void visit_between_expr(BetweenExpr* between) {
        using Symmetry = BetweenExpr::Symmetry;
        if (between->symmetry == Symmetry::Symmetric && !supports_between_symmetric(this->dialect())) {
            // x BETWEEN SYMMETRIC l AND h is x BETWEEN l AND h OR x BETWEEN h AND l
            this->write('(');
            for (int pass = 0; pass < 2; ++pass) {
                if (pass == 1) this->write(between->not_between ? " AND " : " OR ");
                write_operand(between->expr, kPrecAdditive);
                this->write(between->not_between ? " NOT BETWEEN " : " BETWEEN ");
                write_operand(pass == 0 ? between->lower : between->upper, kPrecAdditive);
                this->write(" AND ");
                write_operand(pass == 0 ? between->upper : between->lower, kPrecAdditive);
            }
            this->write(')');
            return;
        }
        write_operand(between->expr, kPrecAdditive);
        this->space();
        if (between->not_between) {
            this->write("NOT");
            this->space();
        }
        this->write("BETWEEN");
        this->space();
        if (supports_between_symmetric(this->dialect()) && between->symmetry != Symmetry::None) {
            this->write(between->symmetry == Symmetry::Symmetric ? "SYMMETRIC " : "ASYMMETRIC ");
        }
        write_operand(between->lower, kPrecAdditive);
        this->space();
        this->write("AND");
        this->space();
        write_operand(between->upper, kPrecAdditive);
    }

    void visit_in_expr(InExpr* in_expr) {
        write_operand(in_expr->expr, kPrecAdditive);
        this->space();
        if (in_expr->not_in) {
            this->write("NOT");
            this->space();
        }
        this->write("IN");
        this->space();
        this->write('(');

        // values vector may contain a subquery or literal values
        this->write_list(in_expr->values, [this](SQLNode* val) {
            visit(val);
        });

        this->write(')');
    }

    void visit_exists_expr(ExistsExpr* exists) {
        this->write("EXISTS");
        this->space();
        this->write('(');
        visit(exists->subquery);
        this->write(')');
    }

    void visit_subquery_expr(SubqueryExpr* subquery) {
        if (subquery->array) {
            if (!supports_array_subquery(this->dialect())) unsupported("ARRAY(SELECT ...)");
            this->write("ARRAY");
        }
        this->write('(');
        ++query_depth_;
        visit(subquery->query);
        --query_depth_;
        this->write(')');
        // A subquery in FROM or JOIN keeps its alias, or x.a points at nothing
        if (!subquery->alias.empty()) {
            write_table_alias(subquery->alias);
            const bool values_list = subquery->query && subquery->query->type == SQLNodeKind::VALUES_CLAUSE &&
                                     values_style(this->dialect()) == ValuesStyle::MySqlRow;
            write_alias_columns(subquery->alias_columns, values_list);
        }
    }

    void visit_window_function(WindowFunction* wf) {
        for (const auto& [node, name] : qualify_columns_) {
            if (node == wf) {
                write_identifier(name);
                return;
            }
        }
        if (!wf->order_by.empty() && agg_order_style(this->dialect()) != AggOrderStyle::Inside) {
            unsupported("ORDER BY inside " + std::string(wf->function_name) + "() used as a window function");
        }
        this->write(wf->function_name);
        this->write('(');
        if (wf->distinct) this->write("DISTINCT ");

        this->write_list(wf->args, [this](SQLNode* arg) {
            visit(arg);
        });
        if (!wf->order_by.empty()) {
            this->write(' ');
            write_order_by_items(wf->order_by);
        }

        this->write(')');
        write_filter(wf->filter);
        this->space();
        this->write("OVER");
        this->space();

        if (wf->over) {
            if (!wf->over->base.empty() && !supports_window_clause(this->dialect())) {
                // No WINDOW clause here: the window is written out where it is used
                WindowSpec inlined;
                resolve_window(*wf->over, inlined, 0);
                visit_window_spec(&inlined);
            } else if (wf->named_only) {
                write_identifier(wf->over->base);
            } else {
                visit(wf->over);
            }
        } else {
            this->write("()");
        }
    }

    [[nodiscard]] static std::string lower_name(std::string_view name) {
        if (name.size() >= 2 && (name.front() == '"' || name.front() == '`' || name.front() == '[')) {
            name = name.substr(1, name.size() - 2);
        }
        std::string out(name);
        for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    }

    /// Fills result with the window that spec names or extends, with everything the other windows say written in
    void resolve_window(const WindowSpec& spec, WindowSpec& result, int depth) {
        if (spec.base.empty()) {
            result.partition_by = spec.partition_by;
            result.order_by = spec.order_by;
            result.frame = spec.frame;
            return;
        }
        if (depth > 32 || window_scopes_.empty()) unsupported("window that cannot be written out");
        const NamedWindow* found = nullptr;
        for (const auto& window : *window_scopes_.back()) {
            if (lower_name(window.name) == lower_name(spec.base)) found = &window;
        }
        if (!found) unsupported("window named " + std::string(spec.base) + " that is not defined in the query");
        resolve_window(*found->spec, result, depth + 1);
        if (!spec.partition_by.empty()) unsupported("PARTITION BY in a window that extends another window");
        if (!spec.order_by.empty()) {
            if (!result.order_by.empty()) unsupported("ORDER BY in a window that extends a window with an ORDER BY");
            result.order_by = spec.order_by;
        }
        if (spec.frame) {
            if (result.frame) unsupported("frame in a window that extends a window with a frame");
            result.frame = spec.frame;
        }
    }

    void visit_window_spec(WindowSpec* spec) {
        this->write('(');

        bool need_space = false;

        if (!spec->base.empty()) {
            write_identifier(spec->base);
            need_space = true;
        }

        // PARTITION BY
        if (!spec->partition_by.empty()) {
            if (need_space) this->space();
            this->write("PARTITION BY");
            this->space();
            this->write_list(spec->partition_by, [this](SQLNode* expr) {
                visit(expr);
            });
            need_space = true;
        }

        // ORDER BY
        if (!spec->order_by.empty()) {
            if (need_space) this->space();
            this->write("ORDER BY");
            this->space();
            this->write_list(spec->order_by, [this](SQLNode* expr) {
                visit(expr);  // Will dispatch to visit_order_by_item if it's an OrderByItem
            });
            need_space = true;
        }

        // Frame clause (ROWS/RANGE)
        if (spec->frame) {
            if (need_space) this->space();

            switch (spec->frame->frame_type) {
                case FrameType::ROWS:
                    this->write("ROWS");
                    break;
                case FrameType::RANGE:
                    this->write("RANGE");
                    break;
                case FrameType::GROUPS:
                    if (!supports_groups_frame(this->dialect())) unsupported("GROUPS window frame");
                    this->write("GROUPS");
                    break;
            }

            // BETWEEN start AND end. A start alone means BETWEEN start AND CURRENT ROW.
            this->space();
            this->write("BETWEEN ");
            write_frame_bound(spec->frame->start_bound, spec->frame->start_offset);
            this->write(" AND ");
            write_frame_bound(spec->frame->end_bound, spec->frame->end_offset);
        }

        this->write(')');
    }

    void write_frame_bound(FrameBound bound, SQLNode* offset) {
        switch (bound) {
            case FrameBound::UNBOUNDED_PRECEDING:
                this->write("UNBOUNDED PRECEDING");
                break;
            case FrameBound::UNBOUNDED_FOLLOWING:
                this->write("UNBOUNDED FOLLOWING");
                break;
            case FrameBound::CURRENT_ROW:
                this->write("CURRENT ROW");
                break;
            case FrameBound::PRECEDING:
                visit(offset);
                this->write(" PRECEDING");
                break;
            case FrameBound::FOLLOWING:
                visit(offset);
                this->write(" FOLLOWING");
                break;
        }
    }

    void visit_cte(CTE* cte) {
        write_identifier(cte->name);

        // Column list
        if (!cte->columns.empty()) {
            this->space();
            this->write('(');
            this->write_list(cte->columns, [this](std::string_view col) {
                write_identifier(col);
            });
            this->write(')');
        }

        this->space();
        this->write("AS");
        this->space();
        this->write('(');
        visit(cte->query);
        this->write(')');
    }

    // ========================================================================
    // FROM Clause Visitors
    // ========================================================================

    [[nodiscard]] static bool is_true_literal(SQLNode* node) {
        if (!node || node->type != SQLNodeKind::LITERAL) return false;
        return lower_name(static_cast<Literal*>(node)->value) == "true";
    }

    /// a AND b AND c as a list; a condition that is not an AND is one item
    static void split_and(SQLNode* cond, std::vector<SQLNode*>& out) {
        if (cond && cond->type == SQLNodeKind::BINARY_OP && static_cast<BinaryOp*>(cond)->op == TK::AND) {
            split_and(static_cast<BinaryOp*>(cond)->left, out);
            split_and(static_cast<BinaryOp*>(cond)->right, out);
        } else if (cond) {
            out.push_back(cond);
        }
    }

    static bool is_inequality(SQLNode* n) {
        if (!n || n->type != SQLNodeKind::BINARY_OP) return false;
        const auto op = static_cast<BinaryOp*>(n)->op;
        return op == TK::LT || op == TK::LTE || op == TK::GT || op == TK::GTE;
    }

    static bool is_equality(SQLNode* n) {
        return n && n->type == SQLNodeKind::BINARY_OP && static_cast<BinaryOp*>(n)->op == TK::EQ;
    }

    /// DuckDB and ClickHouse: ASOF [LEFT] JOIN t ON k = k AND a >= b. Snowflake: ASOF JOIN t MATCH_CONDITION (a >= b) ON k = k.
    /// The two forms are exchanged only when the condition is equalities and exactly one inequality.
    void visit_asof_join(JoinClause* join) {
        const auto dialect = this->dialect();
        if (!supports_asof_join(dialect)) unsupported("ASOF JOIN");
        if (join->join_type != JoinType::INNER && join->join_type != JoinType::LEFT &&
            !(dialect == SQLDialect::DuckDB && (join->join_type == JoinType::RIGHT || join->join_type == JoinType::FULL))) {
            unsupported("this kind of ASOF JOIN");
        }
        if (dialect == SQLDialect::Snowflake && join->join_type != JoinType::INNER) unsupported("ASOF LEFT JOIN");
        std::deque<BinaryOp> tmp;
        SQLNode* on = join->condition;
        SQLNode* match = join->match_condition;
        const bool want_match = asof_uses_match_condition(dialect);
        if (match && !want_match) {
            // MATCH_CONDITION (ineq) ON eqs  ->  ON eqs AND ineq
            if (!is_inequality(match)) unsupported("ASOF JOIN whose MATCH_CONDITION is not one comparison");
            if (!join->using_columns.empty()) unsupported("ASOF JOIN with MATCH_CONDITION and USING");
            if (!on) {
                on = match;
            } else {
                tmp.emplace_back(TK::AND, on, match);
                on = &tmp.back();
            }
            match = nullptr;
        } else if (!match && want_match && (on || !join->using_columns.empty())) {
            if (!join->using_columns.empty()) unsupported("ASOF JOIN ... USING");
            std::vector<SQLNode*> parts;
            split_and(on, parts);
            SQLNode* ineq = nullptr;
            SQLNode* rest = nullptr;
            for (auto* part : parts) {
                if (is_inequality(part) && !ineq) {
                    ineq = part;
                } else if (is_equality(part)) {
                    if (rest) { tmp.emplace_back(TK::AND, rest, part); rest = &tmp.back(); } else { rest = part; }
                } else {
                    unsupported("ASOF JOIN condition that is not equalities and exactly one inequality");
                }
            }
            if (!ineq) unsupported("ASOF JOIN condition without an inequality");
            match = ineq;
            on = rest;
        } else if (!match && want_match) {
            unsupported("ASOF JOIN without a condition");
        }
        if (dialect == SQLDialect::ClickHouse && on == nullptr && join->using_columns.empty()) {
            unsupported("ASOF JOIN without a condition");
        }
        visit(join->left_table);
        this->space();
        this->write(join->join_type == JoinType::LEFT ? "ASOF LEFT JOIN"
                    : join->join_type == JoinType::RIGHT ? "ASOF RIGHT JOIN"
                    : join->join_type == JoinType::FULL ? "ASOF FULL JOIN" : "ASOF JOIN");
        this->space();
        visit(join->right_table);
        if (match) {
            this->write(" MATCH_CONDITION (");
            visit(match);
            this->write(')');
        }
        if (on) {
            this->write(" ON ");
            visit(on);
        }
        if (!join->using_columns.empty()) {
            this->write(" USING (");
            this->write_list(join->using_columns, [this](std::string_view col) { write_identifier(col); });
            this->write(')');
        }
    }

    void visit_join_clause(JoinClause* join) {
        if (join->asof) {
            visit_asof_join(join);
            return;
        }
        visit(join->left_table);
        this->space();

        // A subquery or function that uses columns on its left: LATERAL or APPLY
        const bool is_lateral = (join->right_table && join->right_table->type == SQLNodeKind::LATERAL_JOIN);
        const auto dialect = this->dialect();
        const auto lateral = lateral_style(dialect);
        if (is_lateral && lateral == LateralStyle::None) unsupported("LATERAL");
        const bool no_condition = !join->condition || is_true_literal(join->condition);
        // Oracle keeps APPLY where it was written, and uses it for a LEFT JOIN LATERAL that has no ON condition
        const bool use_apply =
            is_lateral && (lateral == LateralStyle::Apply ||
                           (lateral == LateralStyle::ApplyOrLateral && no_condition && join->using_columns.empty() &&
                            (static_cast<LateralJoin*>(join->right_table)->apply || join->join_type == JoinType::LEFT)));
        if (use_apply) {
            // APPLY has no ON condition: only a condition that is always true can be left out
            if (!no_condition || !join->using_columns.empty() || join->natural) {
                unsupported("LATERAL join with an ON or USING condition");
            }
            if (join->join_type == JoinType::CROSS || join->join_type == JoinType::INNER) {
                this->write("CROSS APPLY");
            } else if (join->join_type == JoinType::LEFT) {
                this->write("OUTER APPLY");
            } else {
                unsupported("RIGHT or FULL JOIN LATERAL");
            }
            this->space();
            auto* lateral_node = static_cast<LateralJoin*>(join->right_table);
            visit(lateral_node->table_expr);
        } else {
            // Standard JOIN syntax
            if (join->natural) {
                if (!supports_natural_join(dialect)) unsupported("NATURAL JOIN");
                this->write("NATURAL ");
            }
            switch (join->join_type) {
                case JoinType::INNER:
                    this->write(join->natural ? "JOIN" : "INNER JOIN");
                    break;
                case JoinType::LEFT:
                    this->write("LEFT JOIN");
                    break;
                case JoinType::RIGHT:
                    this->write("RIGHT JOIN");
                    break;
                case JoinType::FULL:
                    this->write("FULL JOIN");
                    break;
                case JoinType::CROSS:
                    this->write("CROSS JOIN");
                    break;
                default:
                    this->write("JOIN");
                    break;
            }

            this->space();
            visit(join->right_table);

            // ON/USING condition. LEFT JOIN LATERAL has one even when it is OUTER APPLY, which has none.
            if (join->condition) {
                this->space();
                this->write("ON");
                this->space();
                visit(join->condition);
            } else if (is_lateral && join->using_columns.empty() &&
                       (join->join_type == JoinType::LEFT || join->join_type == JoinType::RIGHT ||
                        join->join_type == JoinType::FULL || join->join_type == JoinType::INNER)) {
                Literal always_true("TRUE");
                this->write(" ON ");
                visit(&always_true);
            }
            if (!join->using_columns.empty()) {
                if (!supports_join_using(dialect)) unsupported("JOIN ... USING");
                this->write(" USING (");
                this->write_list(join->using_columns, [this](std::string_view col) { write_identifier(col); });
                this->write(')');
            }
        }
    }

    // ========================================================================
    // Set Operation Visitors
    // ========================================================================

    void visit_union_stmt(UnionStmt* union_stmt) {
        ++set_operation_depth_;
        struct Leave { int& depth; ~Leave() { --depth; } } leave{set_operation_depth_};
        visit(union_stmt->left);
        this->space();
        this->write("UNION");
        if (union_stmt->all) {
            this->space();
            this->write("ALL");
        }
        this->space();
        visit(union_stmt->right);
    }

    void visit_intersect_stmt(IntersectStmt* intersect) {
        ++set_operation_depth_;
        struct Leave { int& depth; ~Leave() { --depth; } } leave{set_operation_depth_};
        visit(intersect->left);
        this->space();
        this->write("INTERSECT");
        if (intersect->all) {
            this->space();
            this->write("ALL");
        }
        this->space();
        visit(intersect->right);
    }

    void visit_except_stmt(ExceptStmt* except) {
        ++set_operation_depth_;
        struct Leave { int& depth; ~Leave() { --depth; } } leave{set_operation_depth_};
        visit(except->left);
        this->space();
        this->write("EXCEPT");
        if (except->all) {
            this->space();
            this->write("ALL");
        }
        this->space();
        visit(except->right);
    }

    // ========================================================================
    // DML Statement Visitors
    // ========================================================================

    void visit_insert_stmt(InsertStmt* stmt) {
        if (stmt->upsert && !supports_upsert_statement(this->dialect())) unsupported("UPSERT INTO");
        this->write(stmt->upsert ? "UPSERT INTO" : "INSERT INTO");
        this->space();
        visit(stmt->table);

        // Column list
        if (!stmt->columns.empty()) {
            this->space();
            this->write('(');
            this->write_list(stmt->columns, [this](std::string_view col) {
                write_identifier(col);
            });
            this->write(')');
        }

        write_output_clause(stmt->returning, "INSERTED");
        write_statement_output(stmt->output, stmt->output_into);
        this->space();

        // VALUES or SELECT
        if (stmt->select_query) {
            visit(stmt->select_query);
        } else if (!stmt->values.empty()) {
            this->write("VALUES");
            this->space();
            this->write_list(stmt->values, [this](const std::vector<SQLNode*>& row) {
                this->write('(');
                this->write_list(row, [this](SQLNode* val) {
                    visit(val);
                });
                this->write(')');
            });
        }

        if (stmt->on_conflict) write_on_conflict(stmt);
        write_returning(stmt->returning, returning_syntax(this->dialect()).insert, "INSERT");
        write_output_as_returning(stmt->output, stmt->output_into, returning_syntax(this->dialect()).insert,
                                  "INSERTED", "INSERT");
    }

    /// ON CONFLICT [(a, b)] DO NOTHING | DO UPDATE SET ...
    void write_on_conflict(InsertStmt* stmt) {
        if (!supports_on_conflict(this->dialect())) unsupported("ON CONFLICT");
        this->write(" ON CONFLICT");
        if (!stmt->conflict_columns.empty()) {
            this->write(" (");
            this->write_list(stmt->conflict_columns, [this](std::string_view col) { write_identifier(col); });
            this->write(')');
            if (stmt->conflict_target_where) {
                this->write(" WHERE ");
                visit(stmt->conflict_target_where);
            }
        } else if (!stmt->conflict_constraint.empty()) {
            this->write(" ON CONSTRAINT ");
            write_identifier(stmt->conflict_constraint);
        }
        if (stmt->conflict_do_nothing) {
            this->write(" DO NOTHING");
            return;
        }
        this->write(" DO UPDATE SET ");
        this->write_list(stmt->conflict_assignments, [this](const auto& assign) {
            write_identifier(assign.first);
            this->write(" = ");
            visit(assign.second);
        });
        if (stmt->conflict_where) {
            this->write(" WHERE ");
            visit(stmt->conflict_where);
        }
    }

    /// SQL Server has no RETURNING. It writes OUTPUT INSERTED.col or OUTPUT DELETED.col before VALUES, FROM or WHERE.
    bool uses_output_clause() const { return this->dialect() == SQLDialect::SQLServer; }

    void write_output_clause(const std::vector<SQLNode*>& items, const char* pseudo_table) {
        if (items.empty() || !uses_output_clause()) return;
        this->write(" OUTPUT ");
        const char* saved = output_prefix_;
        output_prefix_ = pseudo_table;
        this->write_list(items, [this](SQLNode* item) { visit(item); });
        output_prefix_ = saved;
    }

    /// RETURNING list
    void write_returning(const std::vector<SQLNode*>& items, bool supported, const char* statement) {
        if (items.empty() || uses_output_clause()) return;
        if (!supported) unsupported(std::string("RETURNING for ") + statement);
        this->write(" RETURNING ");
        this->write_list(items, [this](SQLNode* item) { visit(item); });
    }

    /// SQL Server: OUTPUT INSERTED.a, DELETED.b [INTO target [(columns)]]
    void write_statement_output(const std::vector<SQLNode*>& items, const OutputInto& into) {
        if (items.empty() || !uses_output_clause()) return;
        this->write(" OUTPUT ");
        output_keep_pseudo_ = true;
        this->write_list(items, [this](SQLNode* item) { visit(item); });
        output_keep_pseudo_ = false;
        if (into.present()) {
            this->write(" INTO ");
            if (!into.variable.empty()) {
                this->write(into.variable);
            } else {
                write_into_table_name(into.table);
            }
            if (!into.columns.empty()) {
                this->write(" (");
                this->write_list(into.columns, [this](std::string_view col) { write_identifier(col); });
                this->write(')');
            }
        }
    }

    /// Other databases: RETURNING, when every column of the OUTPUT list is from the one table (INSERTED for
    /// INSERT and UPDATE, DELETED for DELETE) and there is no INTO.
    void write_output_as_returning(const std::vector<SQLNode*>& items, const OutputInto& into, bool supported,
                                   const char* pseudo, const char* statement) {
        if (items.empty() || uses_output_clause()) return;
        if (!supported) unsupported(std::string("OUTPUT for ") + statement);
        if (into.present()) unsupported("OUTPUT ... INTO");
        for (auto* item : items) {
            SQLNode* expr = item->type == SQLNodeKind::ALIAS ? static_cast<Alias*>(item)->expr : item;
            std::string_view table;
            if (expr && expr->type == SQLNodeKind::COLUMN) table = static_cast<Column*>(expr)->table;
            else if (expr && expr->type == SQLNodeKind::STAR) table = static_cast<Star*>(expr)->table;
            else unsupported("OUTPUT that is more than INSERTED or DELETED columns");
            if (pseudo_table(table) != pseudo) {
                unsupported(std::string("OUTPUT of ") + (std::string(pseudo) == "INSERTED" ? "DELETED" : "INSERTED") +
                            " columns in " + statement);
            }
        }
        this->write(" RETURNING ");
        output_strip_pseudo_ = true;
        this->write_list(items, [this](SQLNode* item) { visit(item); });
        output_strip_pseudo_ = false;
    }

    /// A table that gets rows from INTO. SQL Server writes a #temporary name as it is, others have no such table.
    void write_into_table_name(TableRef* table) {
        if (!table->table.empty() && table->table[0] == '#') {
            if (this->dialect() != SQLDialect::SQLServer && this->dialect() != SQLDialect::AzureSynapse) {
                unsupported("local temporary table " + std::string(table->table));
            }
            this->write(table->table);
            return;
        }
        visit(table);
    }

    void visit_update_stmt(UpdateStmt* stmt) {
        this->write("UPDATE");
        this->space();
        visit(stmt->table);
        this->space();
        this->write("SET");
        this->space();

        // SET assignments (std::pair<string_view, SQLNode*>)
        this->write_list(stmt->assignments, [this](const auto& assign) {
            write_identifier(assign.first);  // column name
            this->space();
            this->write('=');
            this->space();
            visit(assign.second);  // value
        });

        write_output_clause(stmt->returning, "INSERTED");
        write_statement_output(stmt->output, stmt->output_into);

        // FROM clause (PostgreSQL)
        if (stmt->from) {
            this->space();
            this->write("FROM");
            this->space();
            visit(stmt->from);
        }

        // WHERE clause
        if (stmt->where) {
            this->space();
            this->write("WHERE");
            this->space();
            visit(stmt->where);
        }

        write_returning(stmt->returning, returning_syntax(this->dialect()).update, "UPDATE");
        write_output_as_returning(stmt->output, stmt->output_into, returning_syntax(this->dialect()).update,
                                  "INSERTED", "UPDATE");
    }

    void visit_delete_stmt(DeleteStmt* stmt) {
        this->write("DELETE FROM");
        this->space();
        visit(stmt->table);
        write_output_clause(stmt->returning, "DELETED");
        write_statement_output(stmt->output, stmt->output_into);

        // USING clause (PostgreSQL)
        if (stmt->using_clause) {
            this->space();
            this->write("USING");
            this->space();
            visit(stmt->using_clause);
        }

        // WHERE clause
        if (stmt->where) {
            this->space();
            this->write("WHERE");
            this->space();
            visit(stmt->where);
        }

        write_returning(stmt->returning, returning_syntax(this->dialect()).deletes, "DELETE");
        write_output_as_returning(stmt->output, stmt->output_into, returning_syntax(this->dialect()).deletes,
                                  "DELETED", "DELETE");
    }

    void visit_merge_stmt(MergeStmt* stmt) {
        const auto syntax = merge_syntax(this->dialect());
        if (!syntax.merge) unsupported("MERGE");
        if (!stmt->output.empty() && !uses_output_clause()) unsupported("OUTPUT for MERGE");
        if (syntax.oracle_form) check_oracle_merge(stmt);

        this->write("MERGE INTO ");
        visit(stmt->target);
        this->write(" USING ");
        visit(stmt->source);
        this->write(" ON ");
        if (syntax.oracle_form) this->write('(');
        visit(stmt->on_condition);
        if (syntax.oracle_form) this->write(')');

        for (const auto& when : stmt->whens) {
            this->write(" WHEN ");
            switch (when.kind) {
                case MergeWhen::Kind::MATCHED:
                    this->write("MATCHED");
                    break;
                case MergeWhen::Kind::NOT_MATCHED:
                    this->write("NOT MATCHED");
                    // BY TARGET is what NOT MATCHED means, so it is left out where it is not accepted
                    if (when.by_target_written && syntax.by_target_keyword) this->write(" BY TARGET");
                    break;
                case MergeWhen::Kind::NOT_MATCHED_BY_SOURCE:
                    if (!syntax.by_source) unsupported("WHEN NOT MATCHED BY SOURCE");
                    this->write("NOT MATCHED BY SOURCE");
                    break;
            }
            if (when.condition && !syntax.oracle_form) {
                this->write(" AND ");
                visit(when.condition);
            }
            this->write(" THEN ");
            switch (when.action) {
                case MergeWhen::Action::UPDATE:
                    this->write("UPDATE SET ");
                    this->write_list(when.assignments, [this](const auto& assign) {
                        write_identifier(assign.first);
                        this->write(" = ");
                        visit(assign.second);
                    });
                    break;
                case MergeWhen::Action::DELETE:
                    this->write("DELETE");
                    break;
                case MergeWhen::Action::INSERT:
                    this->write("INSERT");
                    if (!when.insert_columns.empty()) {
                        this->write(" (");
                        this->write_list(when.insert_columns, [this](std::string_view col) { write_identifier(col); });
                        this->write(')');
                    }
                    this->write(" VALUES (");
                    this->write_list(when.insert_values, [this](SQLNode* val) { visit(val); });
                    this->write(')');
                    break;
            }
            if (when.condition && syntax.oracle_form) {
                this->write(" WHERE ");
                visit(when.condition);
            }
        }
        write_statement_output(stmt->output, stmt->output_into);
    }

    /// Oracle has one UPDATE clause and one INSERT clause, a condition is a WHERE, and no DELETE action
    void check_oracle_merge(MergeStmt* stmt) {
        int updates = 0;
        int inserts = 0;
        for (const auto& when : stmt->whens) {
            if (when.kind == MergeWhen::Kind::NOT_MATCHED_BY_SOURCE) unsupported("WHEN NOT MATCHED BY SOURCE");
            if (when.action == MergeWhen::Action::DELETE) unsupported("MERGE ... THEN DELETE");
            if (when.action == MergeWhen::Action::UPDATE && ++updates > 1) unsupported("several WHEN MATCHED clauses");
            if (when.action == MergeWhen::Action::INSERT && ++inserts > 1) unsupported("several WHEN NOT MATCHED clauses");
        }
    }

    void visit_truncate_stmt(TruncateStmt* stmt) {
        this->write("TRUNCATE TABLE");
        this->space();
        visit(stmt->table);
    }

    // ========================================================================
    // DDL Statement Visitors
    // ========================================================================

    void visit_create_table_stmt(CreateTableStmt* stmt) {
        if (!stmt->as_select && stmt->columns.empty()) unsupported("CREATE TABLE with column definitions (column definitions are not supported yet)");
        if (stmt->or_replace && !supports_create_or_replace_table(this->dialect())) unsupported("CREATE OR REPLACE TABLE");
        if (stmt->global_temporary && this->dialect() != SQLDialect::Oracle && !is_postgres_family(this->dialect())) {
            unsupported("GLOBAL TEMPORARY table");
        }
        this->write("CREATE");
        this->space();
        if (stmt->or_replace) this->write("OR REPLACE ");
        if (stmt->global_temporary) this->write("GLOBAL ");

        if (stmt->temporary) {
            this->write("TEMPORARY");
            this->space();
        }

        this->write("TABLE");

        if (stmt->if_not_exists) {
            this->space();
            this->write("IF NOT EXISTS");
        }

        this->space();
        visit(stmt->table);

        // AS SELECT clause?
        if (stmt->as_select) {
            this->space();
            this->write("AS");
            this->space();
            visit(stmt->as_select);
        }
        // Column definitions are a later phase: until they are read, the statement is not written
    }

    void visit_create_view_stmt(CreateViewStmt* stmt) {
        this->write("CREATE");

        if (stmt->or_replace) {
            this->space();
            this->write("OR REPLACE");
        }

        this->space();
        this->write("VIEW");

        if (stmt->if_not_exists) {
            this->space();
            this->write("IF NOT EXISTS");
        }

        this->space();
        write_identifier(stmt->name);

        this->space();
        this->write("AS");
        this->space();
        visit(stmt->query);
    }

    void visit_create_index_stmt(CreateIndexStmt* stmt) {
        this->write("CREATE");

        if (stmt->unique) {
            this->space();
            this->write("UNIQUE");
        }

        this->space();
        this->write("INDEX");

        if (stmt->if_not_exists) {
            this->space();
            this->write("IF NOT EXISTS");
        }

        this->space();
        write_identifier(stmt->index_name);
        this->space();
        this->write("ON");
        this->space();
        visit(stmt->table);
        this->space();
        this->write('(');
        this->write_list(stmt->columns, [this](std::string_view col) {
            write_identifier(col);
        });
        this->write(')');
    }

    void visit_create_schema_stmt(CreateSchemaStmt* stmt) {
        this->write("CREATE");
        this->space();
        this->write("SCHEMA");

        if (stmt->if_not_exists) {
            this->space();
            this->write("IF NOT EXISTS");
        }

        this->space();
        write_identifier(stmt->name);
    }

    void visit_drop_table_stmt(DropTableStmt* stmt) {
        this->write("DROP TABLE");

        if (stmt->if_exists) {
            this->space();
            this->write("IF EXISTS");
        }

        this->space();
        visit(stmt->table);
    }

    void visit_drop_view_stmt(DropViewStmt* stmt) {
        this->write("DROP VIEW");

        if (stmt->if_exists) {
            this->space();
            this->write("IF EXISTS");
        }

        this->space();
        write_identifier(stmt->name);
    }

    void visit_drop_index_stmt(DropIndexStmt* stmt) {
        this->write("DROP INDEX");

        if (stmt->if_exists) {
            this->space();
            this->write("IF EXISTS");
        }

        this->space();
        write_identifier(stmt->index_name);
    }

    void visit_drop_schema_stmt(DropSchemaStmt* stmt) {
        this->write("DROP SCHEMA");

        if (stmt->if_exists) {
            this->space();
            this->write("IF EXISTS");
        }

        this->space();
        write_identifier(stmt->name);
    }

    // ========================================================================
    // Operator String Conversion
    // ========================================================================

    static const char* unary_operator_string(TK op) {
        switch (op) {
            case TK::NOT: return "NOT";
            case TK::MINUS: return "-";
            case TK::PLUS: return "+";
            case TK::PRIOR: return "PRIOR";
            case TK::CONNECT_BY_ROOT: return "CONNECT_BY_ROOT";
            // IS NULL / IS NOT NULL are handled as binary operators in most SQL parsers
            default: return "?";
        }
    }

    // ========================================================================
    // Operator String Conversion
    // ========================================================================

    static const char* operator_string(TK op) {
        switch (op) {
            case TK::EQ: return "=";
            case TK::NEQ: return "<>";
            case TK::LT: return "<";
            case TK::LTE: return "<=";
            case TK::GT: return ">";
            case TK::GTE: return ">=";
            case TK::PLUS: return "+";
            case TK::MINUS: return "-";
            case TK::STAR: return "*";
            case TK::SLASH: return "/";
            case TK::PERCENT: return "%";
            case TK::AND: return "AND";
            case TK::OR: return "OR";
            case TK::NOT: return "NOT";
            case TK::LIKE: return "LIKE";
            case TK::ILIKE: return "ILIKE";
            case TK::IN: return "IN";
            case TK::BETWEEN: return "BETWEEN";
            case TK::CONCAT: return "||";
            case TK::IS: return "IS";

            // JSON operators (PostgreSQL)
            case TK::ARROW: return "->";
            case TK::LONG_ARROW: return "->>";
            case TK::HASH_ARROW: return "#>";
            case TK::HASH_LONG_ARROW: return "#>>";
            case TK::AT_GT: return "@>";
            case TK::LT_AT: return "<@";
            case TK::QUESTION: return "?";

            // Snowflake JSON access operator
            case TK::COLON: return ":";

            default: return "?";
        }
    }

    // ========================================================================
    // Additional Expression Visitors
    // ========================================================================

    void visit_any_expr(AnyExpr* expr) {
        write_operand(expr->left, kPrecAdditive);
        this->space();
        this->write(operator_string(expr->comparison_op));
        this->space();
        this->write("ANY");
        this->space();
        this->write('(');
        visit(expr->subquery);
        this->write(')');
    }

    void visit_all_expr(AllExpr* expr) {
        write_operand(expr->left, kPrecAdditive);
        this->space();
        this->write(operator_string(expr->comparison_op));
        this->space();
        this->write("ALL");
        this->space();
        this->write('(');
        visit(expr->subquery);
        this->write(')');
    }

    void visit_array_literal(ArrayLiteral* arr) {
        auto style = ArrayLiteralStyle::Brackets;  // [1, 2] is written as it is
        if (arr->keyword) {
            style = array_literal_style(this->dialect());
            if (style == ArrayLiteralStyle::None) unsupported("ARRAY[...] literal");
        }
        this->write(style == ArrayLiteralStyle::Keyword ? "ARRAY[" : style == ArrayLiteralStyle::Function ? "array(" : "[");
        this->write_list(arr->elements, [this](SQLNode* elem) {
            visit(elem);
        });
        this->write(style == ArrayLiteralStyle::Function ? ')' : ']');
    }

    /// Digits with an optional fraction
    [[nodiscard]] static bool is_plain_number(std::string_view text) noexcept {
        if (text.empty()) return false;
        bool dot = false;
        for (char c : text) {
            if (c == '.' && !dot) { dot = true; continue; }
            if (c < '0' || c > '9') return false;
        }
        return true;
    }

    /// The text of a string literal without its quotes, when the node is one
    [[nodiscard]] static std::optional<std::string> string_literal_text(const SQLNode* node) {
        if (!node || node->type != SQLNodeKind::LITERAL) return std::nullopt;
        std::string_view v = static_cast<const Literal*>(node)->value;
        if (v.size() >= 2 && v.front() == '\'' && v.back() == '\'') return std::string(v.substr(1, v.size() - 2));
        return std::nullopt;
    }

    [[nodiscard]] static std::string upper_text(std::string_view text) {
        std::string out(text);
        for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return out;
    }

    /// '1 day' or '1 DAYS' split into the number and the unit in upper case (singular)
    [[nodiscard]] static bool split_number_unit(const std::string& text, std::string& number, std::string& unit) {
        size_t i = 0;
        while (i < text.size() && text[i] == ' ') ++i;
        size_t start = i;
        while (i < text.size() && ((text[i] >= '0' && text[i] <= '9') || text[i] == '.')) ++i;
        number = text.substr(start, i - start);
        while (i < text.size() && text[i] == ' ') ++i;
        size_t unit_start = i;
        while (i < text.size() && std::isalpha(static_cast<unsigned char>(text[i]))) ++i;
        unit = upper_text(std::string_view(text).substr(unit_start, i - unit_start));
        while (i < text.size() && text[i] == ' ') ++i;
        if (i != text.size() || !is_plain_number(number) || unit.empty()) return false;
        if (unit.size() > 3 && unit.back() == 'S') unit.pop_back();
        for (const char* known : {"YEAR", "QUARTER", "MONTH", "WEEK", "DAY", "HOUR", "MINUTE", "SECOND",
                                  "MILLISECOND", "MICROSECOND"}) {
            if (unit == known) return true;
        }
        return false;
    }

    void visit_interval_expr(IntervalExpr* interval) {
        const auto style = interval_style(this->dialect());
        if (style == IntervalStyle::None) unsupported("INTERVAL literal");
        const auto text = string_literal_text(interval->value);
        const std::string unit(interval->unit);
        const std::string unit_to(interval->unit_to);
        if (style == IntervalStyle::StringLiteral) {
            if (text) {
                // INTERVAL '1 day' and INTERVAL '1' DAY are written as they were
                this->write("INTERVAL '");
                this->write(*text);
                this->write('\'');
                if (!unit.empty()) {
                    this->write(' ');
                    this->write(unit);
                    if (!unit_to.empty()) this->write(" TO " + unit_to);
                }
                return;
            }
            // INTERVAL 7 DAY (MySQL) is INTERVAL '7 DAY'
            if (interval->value && interval->value->type == SQLNodeKind::LITERAL && !unit.empty() && unit_to.empty() &&
                is_plain_number(static_cast<Literal*>(interval->value)->value)) {
                this->write("INTERVAL '");
                this->write(static_cast<Literal*>(interval->value)->value);
                this->write(' ');
                this->write(unit);
                this->write('\'');
                return;
            }
            unsupported("INTERVAL with a value that is not a literal");
        }
        // INTERVAL 1 DAY and INTERVAL '1' DAY need the number and the unit apart
        std::string number;
        std::string use_unit = unit;
        bool number_is_literal = false;
        if (text && !unit.empty()) {
            if (!is_plain_number(*text)) unsupported("INTERVAL with this text");
            number = *text;
            number_is_literal = true;
        } else if (text) {
            if (!split_number_unit(*text, number, use_unit)) unsupported("INTERVAL with this text");
            number_is_literal = true;
        } else if (interval->value && interval->value->type == SQLNodeKind::LITERAL &&
                   is_plain_number(static_cast<Literal*>(interval->value)->value) && !unit.empty()) {
            number = std::string(static_cast<Literal*>(interval->value)->value);
            number_is_literal = true;
        }
        if (!unit_to.empty()) unsupported("INTERVAL with a range of units (" + unit + " TO " + unit_to + ")");
        if (use_unit.empty()) unsupported("INTERVAL without a unit");
        if (style == IntervalStyle::QuotedUnit) {
            if (!number_is_literal) unsupported("INTERVAL with a value that is not a literal");
            if (use_unit == "WEEK" || use_unit == "QUARTER" || use_unit == "MILLISECOND" || use_unit == "MICROSECOND") {
                unsupported("INTERVAL " + use_unit);
            }
            this->write("INTERVAL '" + number + "' " + use_unit);
            return;
        }
        // NumberUnit
        this->write("INTERVAL ");
        if (number_is_literal) {
            this->write(number);
        } else {
            write_operand(interval->value, kPrecSign);
        }
        this->write(' ');
        this->write(use_unit);
    }

    void visit_array_index(ArrayIndex* idx) {
        // (ARRAY[1, 2])[1]: PostgreSQL takes a subscript only after a column, a subscript or a parenthesis
        const bool bare = idx->array && (idx->array->type == SQLNodeKind::COLUMN || idx->array->type == SQLNodeKind::ARRAY_INDEX);
        if (!bare && idx->array && (idx->array->type == SQLNodeKind::ARRAY_LITERAL || is_postgres_family(this->dialect()))) {
            this->write('(');
            visit(idx->array);
            this->write(')');
        } else {
            write_operand(idx->array, kPrecAtom);
        }
        this->write('[');
        if (idx->slice && !supports_array_slice(this->dialect())) unsupported("array slice");
        if (idx->index) visit(idx->index);
        if (idx->slice) {
            this->write(':');
            if (idx->upper) visit(idx->upper);
        }
        this->write(']');
    }

    using JsonForm = JsonExpr::Form;
    using JsonResult = JsonExpr::Result;

    /// Whether the database says a JSON access in this form, with this result, and means the same by it
    [[nodiscard]] static bool json_native(JsonForm form, JsonResult result, SQLDialect d) noexcept {
        const bool json = result == JsonResult::Json;
        const bool text = result == JsonResult::Text;
        switch (form) {
            case JsonForm::PgArrow:
            case JsonForm::PgHashArrow:
                return (json || text) && is_postgres_family(d);
            case JsonForm::PathArrow:
                return (json || text) && (d == SQLDialect::MySQL || d == SQLDialect::TiDB || d == SQLDialect::SQLite ||
                                          d == SQLDialect::DuckDB);
            case JsonForm::FnExtract:
                if (text) return d == SQLDialect::SQLite;
                return json && (d == SQLDialect::MySQL || d == SQLDialect::MariaDB || d == SQLDialect::TiDB ||
                                d == SQLDialect::BigQuery || d == SQLDialect::DuckDB);
            case JsonForm::FnUnquote:
                return text && (d == SQLDialect::MySQL || d == SQLDialect::MariaDB || d == SQLDialect::TiDB);
            case JsonForm::FnValue:
                return result == JsonResult::TextScalar &&
                       (d == SQLDialect::SQLServer || d == SQLDialect::Oracle || d == SQLDialect::BigQuery);
            case JsonForm::FnExtractScalar:
                return result == JsonResult::TextScalar && d == SQLDialect::BigQuery;
            case JsonForm::FnQuery:
                if (json) return d == SQLDialect::BigQuery;
                return result == JsonResult::JsonComposite && (d == SQLDialect::SQLServer || d == SQLDialect::Oracle);
            case JsonForm::SnowColon:
            case JsonForm::SnowGetPath:
                return json && d == SQLDialect::Snowflake;
        }
        return false;
    }

    /// The form a database says for a JSON access of this kind, when it has one
    [[nodiscard]] static std::optional<JsonForm> json_canonical(JsonResult result, SQLDialect d, bool base_is_column) noexcept {
        switch (result) {
            case JsonResult::Json:
                if (is_postgres_family(d)) return JsonForm::PgArrow;
                if (d == SQLDialect::MySQL || d == SQLDialect::TiDB) return base_is_column ? JsonForm::PathArrow : JsonForm::FnExtract;
                if (d == SQLDialect::MariaDB) return JsonForm::FnExtract;
                if (d == SQLDialect::SQLite || d == SQLDialect::DuckDB) return JsonForm::PathArrow;
                if (d == SQLDialect::BigQuery) return JsonForm::FnQuery;
                if (d == SQLDialect::Snowflake) return JsonForm::SnowColon;
                return std::nullopt;
            case JsonResult::Text:
                if (is_postgres_family(d)) return JsonForm::PgArrow;
                if (d == SQLDialect::MySQL || d == SQLDialect::TiDB) return base_is_column ? JsonForm::PathArrow : JsonForm::FnUnquote;
                if (d == SQLDialect::MariaDB) return JsonForm::FnUnquote;
                if (d == SQLDialect::SQLite || d == SQLDialect::DuckDB) return JsonForm::PathArrow;
                return std::nullopt;
            case JsonResult::TextScalar:
                if (d == SQLDialect::SQLServer || d == SQLDialect::Oracle || d == SQLDialect::BigQuery) return JsonForm::FnValue;
                return std::nullopt;
            case JsonResult::JsonComposite:
                if (d == SQLDialect::SQLServer || d == SQLDialect::Oracle) return JsonForm::FnQuery;
                return std::nullopt;
        }
        return std::nullopt;
    }

    [[nodiscard]] static bool json_simple_key(const std::string& key) noexcept {
        if (key.empty() || std::isdigit(static_cast<unsigned char>(key[0]))) return false;
        for (char c : key) {
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
        }
        return true;
    }

    /// $.a."b c"[0]; with dollar false, a."b c"[0]
    std::string json_path_text(const std::vector<JsonStep>& steps, bool dollar) const {
        std::string out = dollar ? "$" : "";
        bool first = !dollar;
        for (const auto& st : steps) {
            if (st.kind == JsonStep::Kind::Dynamic) unsupported("JSON path with a value that is only known when the query runs");
            if (st.kind == JsonStep::Kind::Index) {
                out += "[" + std::to_string(st.index) + "]";
            } else if (json_simple_key(st.key)) {
                out += (first ? "" : ".") + st.key;
            } else {
                if (st.key.find_first_of("\"'\\") != std::string::npos) unsupported("JSON key with a quote or backslash");
                if (!dollar) unsupported("JSON key that is not a plain name in this path form");
                out += ".\"" + st.key + "\"";
            }
            first = false;
        }
        return out;
    }

    void write_string_literal(const std::string& text) {
        this->write('\'');
        for (char c : text) {
            if (c == '\'') this->write('\'');
            this->write(c);
        }
        this->write('\'');
    }

    /// The thing a JSON path is applied to, in brackets when it is not a plain term
    void write_json_base(SQLNode* base) {
        bool plain = false;
        switch (base->type) {
            case SQLNodeKind::COLUMN: case SQLNodeKind::FUNCTION_CALL: case SQLNodeKind::LITERAL:
            case SQLNodeKind::PARAMETER: case SQLNodeKind::ARRAY_INDEX:
                plain = true;
                break;
            case SQLNodeKind::JSON_EXPR:
                plain = static_cast<JsonExpr*>(base)->result == JsonResult::Json;
                break;
            default:
                break;
        }
        if (!plain) this->write('(');
        visit(base);
        if (!plain) this->write(')');
    }

    void write_json_function(const char* name, JsonExpr* json, bool dollar) {
        this->write(name);
        this->write('(');
        visit(json->json_expr);
        this->write(", ");
        write_string_literal(json_path_text(json->steps, dollar));
        this->write(')');
    }

    void visit_json_expr(JsonExpr* json) {
        const auto d = this->dialect();
        const bool base_is_column = json->json_expr->type == SQLNodeKind::COLUMN;
        bool keep = d == json->origin || json_native(json->form, json->result, d);
        if (json->verbatim()) {
            // a wildcard, a filter or the like: only a database with the same path language can say it
            if (!keep || json_family(d) != json_family(json->origin)) {
                unsupported("equivalent of this JSON path (wildcard, filter or computed key written in another database's form)");
            }
            if (json->verbatim_call) {
                visit_function_call(json->verbatim_call);
                return;
            }
            write_json_base(json->json_expr);
            this->space();
            this->write(operator_string(json->verbatim_op));
            this->space();
            visit(json->verbatim_rhs);
            return;
        }
        auto form = json->form;
        if (!keep) {
            const auto c = json_canonical(json->result, d, base_is_column);
            if (!c) {
                unsupported(json->result == JsonResult::TextScalar ? "JSON_VALUE (only a string or number) equivalent"
                            : json->result == JsonResult::JsonComposite ? "JSON_QUERY (only an object or array) equivalent"
                            : "JSON path access that means the same");
            }
            form = *c;
        }
        const bool text = json->result == JsonResult::Text;
        switch (form) {
            case JsonForm::PgArrow:
                write_json_base(json->json_expr);
                for (size_t i = 0; i < json->steps.size(); ++i) {
                    const auto& st = json->steps[i];
                    this->write(text && i + 1 == json->steps.size() ? " ->> " : " -> ");
                    if (st.kind == JsonStep::Kind::Key) write_string_literal(st.key);
                    else if (st.kind == JsonStep::Kind::Index) this->write(std::to_string(st.index));
                    else write_operand(st.expr, kPrecAdditive + 1);
                }
                break;
            case JsonForm::PgHashArrow: {
                write_json_base(json->json_expr);
                this->write(text ? " #>> " : " #> ");
                std::string arr = "{";
                for (size_t i = 0; i < json->steps.size(); ++i) {
                    const auto& st = json->steps[i];
                    if (i) arr += ",";
                    if (st.kind == JsonStep::Kind::Dynamic) unsupported("JSON path with a value that is only known when the query runs");
                    if (st.kind == JsonStep::Kind::Index) { arr += std::to_string(st.index); continue; }
                    if (st.key.find_first_of("\"\\") != std::string::npos) unsupported("JSON key with a quote or backslash");
                    if (st.key.find_first_of(",{} \t'") != std::string::npos || st.key.empty()) arr += "\"" + st.key + "\"";
                    else arr += st.key;
                }
                arr += "}";
                write_string_literal(arr);
                break;
            }
            case JsonForm::PathArrow:
                write_json_base(json->json_expr);
                this->write(text ? " ->> " : " -> ");
                if (json->steps.size() == 1 && json->steps[0].kind == JsonStep::Kind::Dynamic) {
                    if (json->form != JsonForm::PathArrow) unsupported("computed JSON key as a path");
                    write_operand(json->steps[0].expr, kPrecAdditive + 1);
                } else {
                    write_string_literal(json_path_text(json->steps, true));
                }
                break;
            case JsonForm::FnExtract: write_json_function(d == SQLDialect::SQLite ? "json_extract" : "JSON_EXTRACT", json, true); break;
            case JsonForm::FnUnquote:
                this->write("JSON_UNQUOTE(");
                write_json_function("JSON_EXTRACT", json, true);
                this->write(')');
                break;
            case JsonForm::FnValue: write_json_function("JSON_VALUE", json, true); break;
            case JsonForm::FnExtractScalar:
                write_json_function(d == SQLDialect::BigQuery || d == json->origin ? "JSON_EXTRACT_SCALAR" : "JSON_VALUE", json, true);
                break;
            case JsonForm::FnQuery: write_json_function("JSON_QUERY", json, true); break;
            case JsonForm::SnowGetPath: write_json_function("GET_PATH", json, false); break;
            case JsonForm::SnowColon: {
                write_json_base(json->json_expr);
                this->write(':');
                bool first = true;
                for (const auto& st : json->steps) {
                    if (st.kind == JsonStep::Kind::Dynamic) unsupported("JSON path with a value that is only known when the query runs");
                    if (st.kind == JsonStep::Kind::Index) {
                        this->write("[" + std::to_string(st.index) + "]");
                    } else {
                        if (!first) this->write('.');
                        if (json_simple_key(st.key)) {
                            this->write(st.key);
                        } else {
                            if (st.key.find('"') != std::string::npos) unsupported("JSON key with a quote");
                            this->write("\"" + st.key + "\"");
                        }
                    }
                    first = false;
                }
                break;
            }
        }
    }

    void visit_regex_match(RegexMatch* regex) {
        write_operand(regex->expr, kPrecAdditive);
        this->space();
        if (regex->similar_to) {
            if (!supports_similar_to(this->dialect())) unsupported("SIMILAR TO");
            this->write("SIMILAR TO");
        } else {
            this->write("REGEXP");
        }
        this->space();
        write_operand(regex->pattern, kPrecAdditive);
        if (regex->escape) write_escape(regex->escape);
    }

    // ========================================================================
    // Additional FROM Clause Visitors
    // ========================================================================

    void visit_lateral_join(LateralJoin* lateral) {
        this->write("LATERAL");
        this->space();
        visit(lateral->table_expr);
    }

    void visit_values_clause(ValuesClause* values) {
        const auto style = values_style(this->dialect());
        if (style == ValuesStyle::None) unsupported("VALUES list");
        if (query_depth_ == 0 && !supports_values_statement(this->dialect())) unsupported("VALUES as a statement");
        this->write("VALUES");
        this->space();
        this->write_list(values->rows, [this, style](const std::vector<SQLNode*>& row) {
            if (style == ValuesStyle::MySqlRow) this->write("ROW");
            this->write('(');
            this->write_list(row, [this](SQLNode* val) {
                visit(val);
            });
            this->write(')');
        });
    }

    void visit_tablesample(Tablesample* sample) {
        if (!supports_tablesample(this->dialect())) unsupported("TABLESAMPLE");
        if (sample->table) {
            visit(sample->table);
            this->space();
        }
        this->write("TABLESAMPLE");
        this->space();
        if (!sample->method_name.empty()) {
            this->write(sample->method_name);
            this->space();
        } else if (!sample->table) {
            this->write(sample->method == SampleMethod::SYSTEM ? "SYSTEM" : "BERNOULLI");
            this->space();
        }
        this->write('(');
        visit(sample->percent);
        this->write(')');
        if (sample->seed) {
            this->space();
            this->write("REPEATABLE");
            this->space();
            this->write('(');
            visit(sample->seed);
            this->write(')');
        }
    }

    // ========================================================================
    // Additional DDL Visitors
    // ========================================================================

    void visit_alter_table_stmt(AlterTableStmt* stmt) {
        this->write("ALTER TABLE");
        this->space();
        visit(stmt->table);
        this->space();

        switch (stmt->operation) {
            case AlterOperation::ADD_COLUMN:
                this->write("ADD COLUMN");
                this->space();
                if (stmt->column_def) visit_column_def(stmt->column_def);
                break;
            case AlterOperation::DROP_COLUMN:
                this->write("DROP COLUMN");
                this->space();
                write_identifier(stmt->old_name);
                break;
            case AlterOperation::MODIFY_COLUMN:
                this->write("MODIFY COLUMN");
                this->space();
                if (stmt->column_def) visit_column_def(stmt->column_def);
                break;
            case AlterOperation::RENAME_COLUMN:
                this->write("RENAME COLUMN");
                this->space();
                write_identifier(stmt->old_name);
                this->space();
                this->write("TO");
                this->space();
                write_identifier(stmt->new_name);
                break;
            case AlterOperation::RENAME_TABLE:
                this->write("RENAME TO");
                this->space();
                write_identifier(stmt->new_name);
                break;
        }
    }

    void visit_column_def(ColumnDef* col) {
        write_identifier(col->name);
        this->space();
        this->write(col->type);
        if (col->not_null) {
            this->space();
            this->write("NOT NULL");
        }
        if (col->primary_key) {
            this->space();
            this->write("PRIMARY KEY");
        }
        if (col->unique) {
            this->space();
            this->write("UNIQUE");
        }
        if (col->auto_increment) {
            this->space();
            this->write("AUTO_INCREMENT");
        }
        if (col->default_value) {
            this->space();
            this->write("DEFAULT");
            this->space();
            visit(col->default_value);
        }
    }

    void visit_table_constraint(TableConstraint* constraint) {
        switch (constraint->constraint_type) {
            case TableConstraint::Type::PRIMARY_KEY:
                this->write("PRIMARY KEY");
                this->space();
                this->write('(');
                this->write_list(constraint->columns, [this](std::string_view col) {
                    write_identifier(col);
                });
                this->write(')');
                break;
            case TableConstraint::Type::FOREIGN_KEY:
                this->write("FOREIGN KEY");
                this->space();
                this->write('(');
                this->write_list(constraint->columns, [this](std::string_view col) {
                    write_identifier(col);
                });
                this->write(')');
                this->space();
                this->write("REFERENCES");
                this->space();
                if (constraint->ref_table) visit(constraint->ref_table);
                this->space();
                this->write('(');
                this->write_list(constraint->ref_columns, [this](std::string_view col) {
                    write_identifier(col);
                });
                this->write(')');
                break;
            case TableConstraint::Type::UNIQUE:
                this->write("UNIQUE");
                this->space();
                this->write('(');
                this->write_list(constraint->columns, [this](std::string_view col) {
                    write_identifier(col);
                });
                this->write(')');
                break;
            case TableConstraint::Type::CHECK:
                this->write("CHECK");
                this->space();
                this->write('(');
                if (constraint->check_expr) visit(constraint->check_expr);
                this->write(')');
                break;
        }
    }

    void visit_create_tablespace_stmt(CreateTablespaceStmt* stmt) {
        this->write("CREATE TABLESPACE");
        this->space();
        write_identifier(stmt->name);
        this->space();
        this->write("LOCATION");
        this->space();
        this->write('\'');
        this->write(stmt->location);
        this->write('\'');
    }

    void visit_partition_spec(PartitionSpec* spec) {
        this->write("PARTITION BY");
        this->space();
        switch (spec->type) {
            case PartitionType::RANGE:
                this->write("RANGE");
                break;
            case PartitionType::LIST:
                this->write("LIST");
                break;
            case PartitionType::HASH:
                this->write("HASH");
                break;
        }
        this->space();
        this->write('(');
        this->write_list(spec->columns, [this](std::string_view col) {
            write_identifier(col);
        });
        this->write(')');
    }

    void visit_create_index_adv(CreateIndexAdv* stmt) {
        this->write("CREATE");
        if (stmt->unique) {
            this->space();
            this->write("UNIQUE");
        }
        this->space();
        this->write("INDEX");
        if (stmt->concurrently) {
            this->space();
            this->write("CONCURRENTLY");
        }
        this->space();
        write_identifier(stmt->index_name);
        this->space();
        this->write("ON");
        this->space();
        if (stmt->table) visit(stmt->table);
        this->space();
        this->write('(');
        this->write_list(stmt->columns, [this](SQLNode* col) {
            visit(col);
        });
        this->write(')');
        if (stmt->where_clause) {
            this->space();
            this->write("WHERE");
            this->space();
            visit(stmt->where_clause);
        }
    }

    // ========================================================================
    // Transaction Statement Visitors
    // ========================================================================

    void visit_begin_stmt(BeginStmt* stmt) {
        this->write("BEGIN");
        if (!stmt->transaction_type.empty()) {
            this->space();
            // Normalize to uppercase for consistency
            if (stmt->transaction_type == "work" || stmt->transaction_type == "WORK") {
                this->write("WORK");
            } else if (stmt->transaction_type == "transaction" || stmt->transaction_type == "TRANSACTION") {
                this->write("TRANSACTION");
            } else {
                this->write(stmt->transaction_type);
            }
        }
    }

    void visit_commit_stmt(CommitStmt*) {
        this->write("COMMIT");
    }

    void visit_rollback_stmt(RollbackStmt* stmt) {
        this->write("ROLLBACK");
        if (!stmt->savepoint_name.empty()) {
            this->space();
            this->write("TO");
            this->space();
            write_identifier(stmt->savepoint_name);
        }
    }

    void visit_savepoint_stmt(SavepointStmt* stmt) {
        this->write("SAVEPOINT");
        this->space();
        write_identifier(stmt->name);
    }

    // ========================================================================
    // Utility Statement Visitors
    // ========================================================================

    void visit_set_stmt(SetStmt* stmt) {
        this->write("SET");
        this->space();
        this->write_list(stmt->assignments, [this](const auto& assign) {
            write_identifier(assign.first);
            this->space();
            this->write('=');
            this->space();
            visit(assign.second);
        });
    }

    void visit_show_stmt(ShowStmt* stmt) {
        this->write("SHOW");
        this->space();
        this->write(stmt->what);
        if (!stmt->target.empty()) {
            this->space();
            write_identifier(stmt->target);
        }
    }

    void visit_describe_stmt(DescribeStmt* stmt) {
        this->write("DESCRIBE");
        this->space();
        write_identifier(stmt->target);
    }

    void visit_explain_stmt(ExplainStmt* stmt) {
        this->write("EXPLAIN");
        if (stmt->analyze) {
            this->space();
            this->write("ANALYZE");
        }
        this->space();
        if (stmt->statement) visit(stmt->statement);
    }

    void visit_analyze_stmt(AnalyzeStmt* stmt) {
        this->write("ANALYZE");

        // MySQL: LOCAL or NO_WRITE_TO_BINLOG
        if (stmt->local) {
            this->space();
            this->write("LOCAL");
        }
        if (stmt->no_write_to_binlog) {
            this->space();
            this->write("NO_WRITE_TO_BINLOG");
        }

        // VERBOSE option
        if (stmt->verbose) {
            this->space();
            this->write("VERBOSE");
        }

        // MySQL: TABLE keyword
        if (stmt->use_table_keyword) {
            this->space();
            this->write("TABLE");
        }

        // Tables (optional - if empty, analyzes all tables)
        if (!stmt->tables.empty()) {
            this->space();
            bool first = true;
            for (auto* table : stmt->tables) {
                if (!first) {
                    this->write(',');
                    this->space();
                }
                first = false;

                // Write table name (unquoted for tests)
                if (!table->database.empty()) {
                    this->write(table->database);
                    this->write('.');
                }
                this->write(table->table);

                // Column specifications (only for single table)
                if (!stmt->columns.empty() && stmt->tables.size() == 1) {
                    this->write('(');
                    bool first_col = true;
                    for (const auto& col : stmt->columns) {
                        if (!first_col) {
                            this->write(',');
                            this->space();
                        }
                        first_col = false;
                        this->write(col);
                    }
                    this->write(')');
                }
            }
        }
    }

    void visit_vacuum_stmt(VacuumStmt* stmt) {
        this->write("VACUUM");

        // Parenthesized options (PostgreSQL 9.0+)
        if (!stmt->paren_options.empty()) {
            this->space();
            this->write('(');
            bool first = true;
            for (const auto& opt : stmt->paren_options) {
                if (!first) {
                    this->write(',');
                    this->space();
                }
                first = false;
                this->write(opt.first);  // option name
                if (!opt.second.empty()) {
                    this->space();
                    this->write(opt.second);  // option value
                }
            }
            this->write(')');
        } else {
            // Traditional option syntax
            if (stmt->full) {
                this->space();
                this->write("FULL");
            }
            if (stmt->freeze) {
                this->space();
                this->write("FREEZE");
            }
            if (stmt->verbose) {
                this->space();
                this->write("VERBOSE");
            }
            if (stmt->analyze) {
                this->space();
                this->write("ANALYZE");
            }
        }

        // Tables (optional - if empty, vacuums all tables)
        if (!stmt->tables.empty()) {
            this->space();
            bool first = true;
            for (auto* table : stmt->tables) {
                if (!first) {
                    this->write(',');
                    this->space();
                }
                first = false;

                // Write table name (unquoted for tests)
                if (!table->database.empty()) {
                    this->write(table->database);
                    this->write('.');
                }
                this->write(table->table);

                // Column specifications (only for single table)
                if (!stmt->columns.empty() && stmt->tables.size() == 1) {
                    this->write('(');
                    bool first_col = true;
                    for (const auto& col : stmt->columns) {
                        if (!first_col) {
                            this->write(',');
                            this->space();
                        }
                        first_col = false;
                        this->write(col);
                    }
                    this->write(')');
                }
            }
        }
    }

    void visit_grant_stmt(GrantStmt* stmt) {
        this->write("GRANT");
        this->space();

        // Output privileges, combining multi-word privileges (separated by spaces, not commas)
        // Multi-word privileges are stored as consecutive elements: ["SHOW", "VIEW"], ["ALTER", "ANY", "USER"]
        // We need to output them with spaces between words within a privilege, and commas between privileges
        for (size_t i = 0; i < stmt->privileges.size(); ++i) {
            if (i > 0) {
                // Determine if previous was part of same privilege or separate privilege
                // Heuristic: known second/third words don't start a new privilege
                std::string_view curr = stmt->privileges[i];
                bool is_continuation = (curr == "PRIVILEGES" || curr == "privileges" ||
                                        curr == "VIEW" || curr == "view" ||
                                        curr == "TABLES" || curr == "tables" ||
                                        curr == "OPTION" || curr == "option" ||
                                        curr == "OWNERSHIP" || curr == "ownership" ||
                                        curr == "DEFINITION" || curr == "definition" ||
                                        curr == "ANY" || curr == "any" ||
                                        curr == "READER" || curr == "reader" ||
                                        curr == "EDITOR" || curr == "editor" ||
                                        curr == "OWNER" || curr == "owner" ||
                                        curr == "VIEWER" || curr == "viewer" ||
                                        curr == "USER" || curr == "user" ||
                                        curr == "ROLE" || curr == "role" ||
                                        curr == "TABLE" || curr == "table" ||
                                        curr == "INDEX" || curr == "index" ||
                                        curr == "PROCEDURE" || curr == "procedure" ||
                                        curr == "FUNCTION" || curr == "function" ||
                                        curr == "SCHEMA" || curr == "schema" ||
                                        curr == "DATABASE" || curr == "database" ||
                                        curr == "SEQUENCE" || curr == "sequence" ||
                                        curr == "FOR" || curr == "for");

                if (is_continuation) {
                    this->space();  // Space within multi-word privilege
                } else {
                    this->write(',');  // Comma between separate privileges
                    this->space();
                }
            }
            this->write(stmt->privileges[i]);
        }
        // Only write ON clause for privilege grants (not role grants)
        if (!stmt->object_name.empty()) {
            this->space();
            this->write("ON");
            if (!stmt->object_type.empty()) {
                this->space();
                this->write(stmt->object_type);  // Object type is keyword, don't quote
            }
            // Trim and write object name (handles LOGIN ::sa → LOGIN::sa)
            std::string_view obj_name = stmt->object_name;
            while (!obj_name.empty() && (obj_name[0] == ' ' || obj_name[0] == '\t')) {
                obj_name = obj_name.substr(1);
            }
            if (!obj_name.empty()) {
                // Only add space if obj_name doesn't start with punctuation
                if (obj_name[0] != ':' && obj_name[0] != '.' && obj_name[0] != ',') {
                    this->space();
                }
                this->write(obj_name);  // Object name is identifier but tests expect it unquoted
            }
        }
        this->space();
        this->write("TO");
        this->space();
        this->write_list(stmt->grantees, [this](std::string_view grantee) {
            this->write(grantee);  // Grantees can be PUBLIC keyword, don't quote
        });
        if (stmt->with_grant_option) {
            this->space();
            this->write("WITH GRANT OPTION");
        } else if (stmt->with_admin_option) {
            this->space();
            this->write("WITH ADMIN OPTION");
        } else if (stmt->with_hierarchy_option) {
            this->space();
            this->write("WITH HIERARCHY OPTION");
        }
    }

    void visit_revoke_stmt(RevokeStmt* stmt) {
        this->write("REVOKE");
        this->space();

        // Output GRANT OPTION FOR or ADMIN OPTION FOR prefix if present
        if (stmt->grant_option_for) {
            this->write("GRANT OPTION FOR");
            this->space();
        } else if (stmt->admin_option_for) {
            this->write("ADMIN OPTION FOR");
            this->space();
        }

        // Output privileges, combining multi-word privileges (separated by spaces, not commas)
        // Multi-word privileges are stored as consecutive elements: ["SHOW", "VIEW"], ["ALTER", "ANY", "USER"]
        // We need to output them with spaces between words within a privilege, and commas between privileges
        for (size_t i = 0; i < stmt->privileges.size(); ++i) {
            if (i > 0) {
                // Determine if previous was part of same privilege or separate privilege
                // Heuristic: known second/third words don't start a new privilege
                std::string_view curr = stmt->privileges[i];
                bool is_continuation = (curr == "PRIVILEGES" || curr == "privileges" ||
                                        curr == "VIEW" || curr == "view" ||
                                        curr == "TABLES" || curr == "tables" ||
                                        curr == "OPTION" || curr == "option" ||
                                        curr == "OWNERSHIP" || curr == "ownership" ||
                                        curr == "DEFINITION" || curr == "definition" ||
                                        curr == "ANY" || curr == "any" ||
                                        curr == "READER" || curr == "reader" ||
                                        curr == "EDITOR" || curr == "editor" ||
                                        curr == "OWNER" || curr == "owner" ||
                                        curr == "VIEWER" || curr == "viewer" ||
                                        curr == "USER" || curr == "user" ||
                                        curr == "ROLE" || curr == "role" ||
                                        curr == "TABLE" || curr == "table" ||
                                        curr == "INDEX" || curr == "index" ||
                                        curr == "PROCEDURE" || curr == "procedure" ||
                                        curr == "FUNCTION" || curr == "function" ||
                                        curr == "SCHEMA" || curr == "schema" ||
                                        curr == "DATABASE" || curr == "database" ||
                                        curr == "SEQUENCE" || curr == "sequence" ||
                                        curr == "FOR" || curr == "for");

                if (is_continuation) {
                    this->space();  // Space within multi-word privilege
                } else {
                    this->write(',');  // Comma between separate privileges
                    this->space();
                }
            }
            this->write(stmt->privileges[i]);
        }
        // Only write ON clause for privilege revokes (not role revokes)
        if (!stmt->object_name.empty()) {
            this->space();
            this->write("ON");
            if (!stmt->object_type.empty()) {
                this->space();
                this->write(stmt->object_type);  // Object type is keyword, don't quote
            }
            // Trim and write object name (handles LOGIN ::sa → LOGIN::sa)
            std::string_view obj_name = stmt->object_name;
            while (!obj_name.empty() && (obj_name[0] == ' ' || obj_name[0] == '\t')) {
                obj_name = obj_name.substr(1);
            }
            if (!obj_name.empty()) {
                // Only add space if obj_name doesn't start with punctuation
                if (obj_name[0] != ':' && obj_name[0] != '.' && obj_name[0] != ',') {
                    this->space();
                }
                this->write(obj_name);  // Object name is identifier but tests expect it unquoted
            }
        }
        this->space();
        this->write("FROM");
        this->space();
        this->write_list(stmt->grantees, [this](std::string_view grantee) {
            this->write(grantee);  // Grantees can be PUBLIC keyword, don't quote
        });
        if (stmt->cascade) {
            this->space();
            this->write("CASCADE");
        } else if (stmt->restrict) {
            this->space();
            this->write("RESTRICT");
        }
    }

    // ========================================================================
    // Stored Procedure & Function Visitors
    // ========================================================================

    void visit_create_procedure_stmt(CreateProcedureStmt* stmt) {
        this->write("CREATE");
        if (stmt->or_replace) {
            this->space();
            this->write("OR REPLACE");
        }
        this->space();
        if (stmt->is_function) {
            this->write("FUNCTION");
        } else {
            this->write("PROCEDURE");
        }
        this->space();
        // Procedure names in CREATE are not quoted
        this->write(stmt->name);

        // Parameters
        this->write('(');
        if (!stmt->parameters.empty()) {
            bool first = true;
            for (const auto& param : stmt->parameters) {
                if (!first) {
                    this->write(',');
                    this->space();
                }
                first = false;

                // Output mode if specified (IN, OUT, INOUT)
                if (!param.mode.empty()) {
                    this->write(param.mode);
                    this->space();
                }

                // Output parameter name and type
                this->write(param.name);
                this->space();
                this->write(param.type);
            }
        }
        this->write(')');

        if (stmt->is_function && !stmt->return_type.empty()) {
            this->space();
            this->write("RETURNS");
            this->space();
            this->write(stmt->return_type);
        }

        // LANGUAGE clause (PostgreSQL, etc.)
        if (!stmt->language.empty()) {
            this->space();
            this->write("LANGUAGE");
            this->space();
            this->write(stmt->language);
        }

        this->space();

        // Output body:
        // If body contains a single ExceptionBlock or BeginEndBlock, visit it directly (it handles BEGIN...END)
        // Otherwise wrap in BEGIN...END
        if (stmt->body.size() == 1 &&
            (stmt->body[0]->type == SQLNodeKind::EXCEPTION_BLOCK ||
             stmt->body[0]->type == SQLNodeKind::BEGIN_END_BLOCK)) {
            this->space();
            visit(stmt->body[0]);
        } else {
            // Multiple statements or simple statements - wrap in BEGIN...END
            this->write("BEGIN");
            for (auto* s : stmt->body) {
                this->space();
                visit(s);
            }
            this->space();
            this->write("END");
        }
    }

    void visit_drop_procedure_stmt(DropProcedureStmt* stmt) {
        this->write("DROP");
        this->space();
        if (stmt->is_function) {
            this->write("FUNCTION");
        } else {
            this->write("PROCEDURE");
        }
        if (stmt->if_exists) {
            this->space();
            this->write("IF EXISTS");
        }
        this->space();
        // Procedure names in DROP are not quoted
        this->write(stmt->name);
    }

    void visit_call_procedure_stmt(CallProcedureStmt* stmt) {
        this->write("CALL");
        this->space();
        // Procedure names in CALL are not quoted
        this->write(stmt->name);
        this->write('(');
        this->write_list(stmt->arguments, [this](SQLNode* arg) {
            visit(arg);
        });
        this->write(')');
    }

    void visit_declare_var_stmt(DeclareVarStmt* stmt) {
        this->write("DECLARE");
        this->space();
        // Variable names in DECLARE are not quoted
        this->write(stmt->variable_name);
        this->space();
        this->write(stmt->type);
        if (stmt->default_value) {
            this->space();
            this->write("DEFAULT");
            this->space();
            visit(stmt->default_value);
        }
    }

    void visit_declare_cursor_stmt(DeclareCursorStmt* stmt) {
        this->write("DECLARE");
        this->space();
        // Cursor names in DECLARE are not quoted
        this->write(stmt->cursor_name);
        this->space();
        if (stmt->scroll) {
            this->write("SCROLL");
            this->space();
        }
        this->write("CURSOR FOR");
        this->space();
        if (stmt->query) visit(stmt->query);
    }

    void visit_assignment_stmt(AssignmentStmt* stmt) {
        // Dialect-specific assignment syntax
        const auto dialect = this->dialect();
        if (dialect == SQLDialect::MySQL || dialect == SQLDialect::SQLServer) {
            // MySQL and SQL Server use SET x = 10
            this->write("SET");
            this->space();
            this->write(stmt->variable_name);
            this->space();
            this->write('=');
            this->space();
            if (stmt->value) visit(stmt->value);
        } else {
            // PostgreSQL, Oracle, BigQuery use x := 10
            this->write(stmt->variable_name);
            this->space();
            this->write(":=");
            this->space();
            if (stmt->value) visit(stmt->value);
        }
    }

    void visit_return_stmt(ReturnStmt* stmt) {
        this->write("RETURN");
        if (stmt->return_value) {
            this->space();
            visit(stmt->return_value);
        }
    }

    void visit_if_stmt(IfStmt* stmt) {
        this->write("IF");
        this->space();
        if (stmt->condition) visit(stmt->condition);
        this->space();
        this->write("THEN");
        for (auto* s : stmt->then_stmts) {
            this->space();
            visit(s);
        }

        // Handle ELSEIF clauses using the proper elseif_branches field
        for (const auto& elsif_branch : stmt->elseif_branches) {
            this->space();
            this->write("ELSEIF");
            this->space();
            if (elsif_branch.first) visit(elsif_branch.first);  // condition
            this->space();
            this->write("THEN");
            for (auto* s : elsif_branch.second) {  // statements
                this->space();
                visit(s);
            }
        }

        // Handle ELSE clause
        if (!stmt->else_stmts.empty()) {
            this->space();
            this->write("ELSE");
            for (auto* s : stmt->else_stmts) {
                this->space();
                visit(s);
            }
        }

        this->space();
        this->write("END IF");
    }

    void visit_while_loop(WhileLoop* loop) {
        this->write("WHILE");
        this->space();
        if (loop->condition) visit(loop->condition);
        this->space();
        this->write("DO");
        for (auto* s : loop->body) {
            this->space();
            visit(s);
        }
        this->space();
        this->write("END WHILE");
    }

    void visit_for_loop(ForLoop* loop) {
        const auto dialect = this->dialect();

        // T-SQL doesn't support FOR..IN..LOOP syntax - transpile to WHILE loop
        if (dialect == SQLDialect::SQLServer) {
            // DECLARE @variable INT = start_value
            this->write("DECLARE @");
            this->write(loop->variable);
            this->space();
            this->write("INT =");
            this->space();
            if (loop->start_value) visit(loop->start_value);
            this->space();

            // WHILE @variable <= end_value
            this->write("WHILE @");
            this->write(loop->variable);
            this->space();
            this->write("<=");
            this->space();
            if (loop->end_value) visit(loop->end_value);
            this->space();

            // BEGIN
            this->write("BEGIN");

            // Loop body
            for (auto* s : loop->body) {
                this->space();
                visit(s);
            }

            // SET @variable = @variable + 1
            this->space();
            this->write("SET @");
            this->write(loop->variable);
            this->space();
            this->write("= @");
            this->write(loop->variable);
            this->space();
            this->write("+ 1");

            // END
            this->space();
            this->write("END");
        } else {
            // Other dialects support FOR loops natively
            this->write("FOR");
            this->space();
            // Loop variable in FOR declaration is not quoted
            this->write(loop->variable);
            this->space();
            this->write("IN");
            this->space();
            if (loop->start_value) visit(loop->start_value);
            this->write("..");
            if (loop->end_value) visit(loop->end_value);
            this->space();
            this->write("LOOP");
            for (auto* s : loop->body) {
                this->space();
                visit(s);
            }
            this->space();
            this->write("END LOOP");
        }
    }

    void visit_loop_stmt(LoopStmt* loop) {
        this->write("LOOP");
        for (auto* s : loop->body) {
            this->space();
            visit(s);
        }
        this->space();
        this->write("END LOOP");
    }

    void visit_break_stmt(BreakStmt*) {
        this->write("BREAK");
    }

    void visit_continue_stmt(ContinueStmt*) {
        this->write("CONTINUE");
    }

    void visit_begin_end_block(BeginEndBlock* block) {
        this->write("BEGIN");
        for (auto* s : block->statements) {
            this->space();
            visit(s);
        }
        this->space();
        this->write("END");
    }

    void visit_do_block(DoBlock* block) {
        this->write("DO");

        // Optional LANGUAGE clause
        if (!block->language.empty()) {
            this->space();
            this->write("LANGUAGE");
            this->space();
            this->write(block->language);
        }

        // Write the raw code block (already includes delimiters)
        if (!block->code_block.empty()) {
            this->space();
            this->write(block->code_block);
        }
    }

    void visit_exception_block(ExceptionBlock* block) {
        this->write("BEGIN");
        for (auto* s : block->try_statements) {
            this->space();
            visit(s);
        }
        for (const auto& handler : block->handlers) {
            this->space();
            this->write("EXCEPTION WHEN");
            this->space();
            this->write(handler.first);
            this->space();
            this->write("THEN");
            for (auto* s : handler.second) {
                this->space();
                visit(s);
            }
        }
        this->space();
        this->write("END");
    }

    void visit_raise_stmt(RaiseStmt* stmt) {
        const auto dialect = this->dialect();

        // MySQL uses SIGNAL, PostgreSQL uses RAISE
        if (dialect == SQLDialect::MySQL) {
            // Convert PostgreSQL RAISE to MySQL SIGNAL
            if (stmt->level == "SIGNAL" || !stmt->sqlstate.empty()) {
                // Already a SIGNAL statement
                this->write("SIGNAL SQLSTATE");
                this->space();
                if (!stmt->sqlstate.empty()) {
                    this->write(stmt->sqlstate);
                } else {
                    this->write("'45000'");  // Generic user-defined error
                }
                if (!stmt->message.empty()) {
                    this->space();
                    this->write("SET MESSAGE_TEXT =");
                    this->space();
                    this->write(stmt->message);
                }
            } else {
                // Convert RAISE to SIGNAL
                this->write("SIGNAL SQLSTATE '45000'");
                if (!stmt->message.empty()) {
                    this->space();
                    this->write("SET MESSAGE_TEXT =");
                    this->space();
                    this->write(stmt->message);
                }
            }
        } else {
            // PostgreSQL, Oracle, SQL Server use RAISE
            if (stmt->level == "SIGNAL" && !stmt->sqlstate.empty()) {
                // Convert MySQL SIGNAL to PostgreSQL RAISE
                this->write("RAISE EXCEPTION");
                if (!stmt->message.empty()) {
                    this->space();
                    this->write(stmt->message);
                }
            } else {
                // Regular RAISE statement
                this->write("RAISE");
                if (!stmt->level.empty() && stmt->level != "SIGNAL") {
                    this->space();
                    this->write(stmt->level);
                }
                if (!stmt->message.empty()) {
                    this->space();
                    this->write(stmt->message);
                }
            }
        }
    }

    void visit_open_cursor_stmt(OpenCursorStmt* stmt) {
        this->write("OPEN");
        this->space();
        // Cursor names in OPEN are not quoted
        this->write(stmt->cursor_name);
        if (!stmt->args.empty()) {
            this->write("(");
            for (size_t i = 0; i < stmt->args.size(); ++i) {
                if (i) this->write(", ");
                visit(stmt->args[i]);
            }
            this->write(")");
        }
    }

    void visit_fetch_cursor_stmt(FetchCursorStmt* stmt) {
        this->write("FETCH");
        if (!stmt->direction.empty()) {
            this->space();
            this->write(stmt->direction);
        }
        this->space();
        // Cursor names in FETCH are not quoted
        this->write(stmt->cursor_name);
        if (!stmt->into_variables.empty()) {
            this->space();
            this->write("INTO");
            this->space();
            this->write_list(stmt->into_variables, [this](std::string_view var) {
                // Variable names in INTO are not quoted
                this->write(var);
            });
        }
    }

    void visit_close_cursor_stmt(CloseCursorStmt* stmt) {
        this->write("CLOSE");
        this->space();
        // Cursor names in CLOSE are not quoted
        this->write(stmt->cursor_name);
    }

    void visit_delimiter_stmt(DelimiterStmt* stmt) {
        this->write("DELIMITER");
        this->space();
        this->write(stmt->delimiter);
    }

    // ========================================================================
    // Trigger Visitors
    // ========================================================================

    void visit_create_trigger_stmt(CreateTriggerStmt* stmt) {
        this->write("CREATE TRIGGER");
        this->space();
        write_identifier(stmt->name);
        this->space();
        switch (stmt->timing) {
            case TriggerTiming::BEFORE:
                this->write("BEFORE");
                break;
            case TriggerTiming::AFTER:
                this->write("AFTER");
                break;
            case TriggerTiming::INSTEAD_OF:
                this->write("INSTEAD OF");
                break;
        }
        this->space();
        switch (stmt->event) {
            case TriggerEvent::INSERT:
                this->write("INSERT");
                break;
            case TriggerEvent::UPDATE:
                this->write("UPDATE");
                break;
            case TriggerEvent::DELETE:
                this->write("DELETE");
                break;
        }
        this->space();
        this->write("ON");
        this->space();
        write_identifier(stmt->table);
        if (stmt->for_each_row) {
            this->space();
            this->write("FOR EACH ROW");
        }
        for (auto* s : stmt->body) {
            this->space();
            visit(s);
        }
    }

    void visit_drop_trigger_stmt(DropTriggerStmt* stmt) {
        this->write("DROP TRIGGER");
        if (stmt->if_exists) {
            this->space();
            this->write("IF EXISTS");
        }
        this->space();
        write_identifier(stmt->name);
        if (!stmt->table.empty()) {
            this->space();
            this->write("ON");
            this->space();
            write_identifier(stmt->table);
        }
    }

    // ========================================================================
    // Advanced Feature Visitors
    // ========================================================================

    /// The name a UNPIVOT IN alias stands for: 'x' and x are the same name
    static std::string unpivot_alias_name(std::string_view alias) {
        if (alias.size() >= 2 && alias.front() == '\'' && alias.back() == '\'') return std::string(alias.substr(1, alias.size() - 2));
        if (alias.size() >= 2 && (alias.front() == '"' || alias.front() == '`' || alias.front() == '[')) return std::string(alias.substr(1, alias.size() - 2));
        return std::string(alias);
    }

    void write_pivot_alias(std::string_view alias, const std::vector<std::string_view>& columns, bool required) {
        if (alias.empty()) {
            if (required) unsupported("PIVOT or UNPIVOT without a name for the result");
            return;
        }
        this->write(this->dialect() == SQLDialect::Oracle ? " " : " AS ");
        write_identifier(alias);
        if (!columns.empty()) {
            if (this->dialect() != SQLDialect::Snowflake) unsupported("column names after a PIVOT alias");
            this->write(" (");
            this->write_list(columns, [this](std::string_view col) { write_identifier(col); });
            this->write(')');
        }
    }

    void visit_pivot_clause(PivotClause* pivot) {
        const auto syn = pivot_syntax(this->dialect());
        if (!syn.has) unsupported("PIVOT");
        if (pivot->aggregates.size() > 1 && !syn.several_aggregates) unsupported("PIVOT with several aggregates");
        visit(pivot->table_expr);
        this->write(" PIVOT (");
        bool first = true;
        for (auto& agg : pivot->aggregates) {
            if (!first) this->write(", ");
            first = false;
            visit(agg.expr);
            if (!agg.alias.empty()) {
                if (!syn.aggregate_alias) unsupported("alias on a PIVOT aggregate");
                this->write(" AS ");
                write_identifier(agg.alias);
            }
        }
        this->write(" FOR ");
        visit(pivot->pivot_column);
        this->write(" IN (");
        first = true;
        for (auto& val : pivot->pivot_values) {
            const bool is_name = val.expr && val.expr->type == SQLNodeKind::COLUMN;
            if (syn.values_are_names != is_name) unsupported(syn.values_are_names ? "PIVOT ... IN list of anything but column names" : "PIVOT ... IN list of column names");
            if (!first) this->write(", ");
            first = false;
            visit(val.expr);
            if (!val.alias.empty()) {
                if (!syn.value_alias) unsupported("alias on a PIVOT ... IN value");
                this->write(" AS ");
                write_identifier(val.alias);
            }
        }
        this->write("))");
        write_pivot_alias(pivot->alias, pivot->alias_columns, syn.needs_alias);
    }

    void visit_unpivot_clause(UnpivotClause* unpivot) {
        const auto syn = pivot_syntax(this->dialect());
        if (!syn.has) unsupported("UNPIVOT");
        visit(unpivot->table_expr);
        this->write(" UNPIVOT");
        if (unpivot->nulls == 1) {
            if (!syn.include_nulls) unsupported("UNPIVOT INCLUDE NULLS");
            this->write(" INCLUDE NULLS");
        } else if (unpivot->nulls == 2 && syn.include_nulls) {
            this->write(" EXCLUDE NULLS");
        }
        this->write(" (");
        write_identifier(unpivot->value_column);
        this->write(" FOR ");
        write_identifier(unpivot->name_column);
        this->write(" IN (");
        for (size_t i = 0; i < unpivot->unpivot_columns.size(); ++i) {
            if (i) this->write(", ");
            write_identifier(unpivot->unpivot_columns[i]);
            if (i < unpivot->unpivot_aliases.size() && !unpivot->unpivot_aliases[i].empty()) {
                if (!syn.unpivot_alias) unsupported("alias on an UNPIVOT ... IN column");
                const auto name = unpivot_alias_name(unpivot->unpivot_aliases[i]);
                this->write(" AS ");
                if (syn.unpivot_alias_literal) {
                    this->write('\'');
                    for (char c : name) { if (c == '\'') this->write('\''); this->write(c); }
                    this->write('\'');
                } else {
                    write_identifier(name);
                }
            }
        }
        this->write("))");
        write_pivot_alias(unpivot->alias, unpivot->alias_columns, syn.needs_alias);
    }

    // ========================================================================
    // BigQuery ML Visitors
    // ========================================================================

    void visit_create_model_stmt(CreateModelStmt* stmt) {
        this->write("CREATE");
        if (stmt->or_replace) {
            this->space();
            this->write("OR REPLACE");
        }
        this->space();
        this->write("MODEL");
        this->space();
        write_identifier(stmt->model_name);
        this->space();
        this->write("OPTIONS");
        this->space();
        this->write('(');
        this->write("model_type=");
        this->write('\'');
        this->write(stmt->model_type);
        this->write('\'');
        this->write(')');
        this->space();
        this->write("AS");
        this->space();
        if (stmt->training_query) visit(stmt->training_query);
    }

    void visit_drop_model_stmt(DropModelStmt* stmt) {
        this->write("DROP MODEL");
        if (stmt->if_exists) {
            this->space();
            this->write("IF EXISTS");
        }
        this->space();
        write_identifier(stmt->model_name);
    }

    void visit_ml_predict_expr(MLPredictExpr* expr) {
        this->write("ML.PREDICT");
        this->write('(');
        this->write("MODEL");
        this->space();
        write_identifier(expr->model_name);
        this->write(',');
        this->space();
        if (expr->input_query) visit(expr->input_query);
        this->write(')');
    }

    void visit_ml_evaluate_expr(MLEvaluateExpr* expr) {
        this->write("ML.EVALUATE");
        this->write('(');
        this->write("MODEL");
        this->space();
        write_identifier(expr->model_name);
        this->write(',');
        this->space();
        if (expr->evaluation_query) visit(expr->evaluation_query);
        this->write(')');
    }

    void visit_ml_training_info_expr(MLTrainingInfoExpr* expr) {
        this->write("ML.TRAINING_INFO");
        this->write('(');
        this->write("MODEL");
        this->space();
        write_identifier(expr->model_name);
        this->write(')');
    }
};

} // namespace libglot::sql
