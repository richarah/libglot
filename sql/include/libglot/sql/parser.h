#pragma once

#include "../../../../core/include/libglot/parse/parser.h"
#include "../../../../libsqlglot/include/libsqlglot/tokenizer.h"
#include "grammar.h"
#include "ast_nodes.h"
#include "dialect_traits.h"
#include <memory>
#include <optional>
#include <algorithm>
#include <iostream>
#include <cctype>
#include <string>

namespace libglot::sql {

/// ============================================================================
/// SQL Parser - CRTP Instantiation of ParserBase
/// ============================================================================
///
/// Implements SQL-specific parsing rules over the generic ParserBase template.
/// For Phase C1, supports parsing:
///   SELECT col AS alias FROM table WHERE col = 1 ORDER BY col LIMIT 10
///
/// Uses libsqlglot's existing tokenizer for the lexical analysis phase.
/// ============================================================================

class SQLParser : public libglot::ParserBase<SQLGrammarSpec, SQLParser> {
public:
    using Base = libglot::ParserBase<SQLGrammarSpec, SQLParser>;
    using TokenType = Base::TokenType;
    using TK = libsqlglot::TokenType;

    // ========================================================================
    // Construction
    // ========================================================================

    explicit SQLParser(libglot::Arena& arena, std::string_view source, SQLDialect dialect = SQLDialect::PostgreSQL)
        : SQLParser(arena, tokenize_and_copy(arena, source, dialect), dialect)
    {}

    // ========================================================================
    // Top-Level Parsing Entry Point (Required by Base)
    // ========================================================================

    /// One statement, and the semicolons after it. Several statements are read with
    /// while (!parser.at_end()) parser.parse_top_level(), or all at once with parse_script().
    /// Text of the statement that is not understood is kept in node->unparsed_tail, and
    /// generating the statement then raises GenerateError (parsing alone does not fail).
    /// When the caller never asks at_end() (it reads one statement), further statements are
    /// kept in the same way, so they do not vanish silently.
    SQLNode* parse_top_level() {
        SQLNode* stmt = parse_statement();
        if (stmt) keep_unread(stmt);
        while (match(TK::SEMICOLON)) {
        }
        if (stmt && !loop_reader_ && !is_eof() && stmt->unparsed_tail.empty()) {
            const auto& first = current();
            const char* b = first.text.data();
            const char* e = b + first.text.size();
            size_t i = this->pos_;
            while (i < this->tokens_.size() && this->tokens_[i].type != TK::EOF_TOKEN) {
                const auto& t = this->tokens_[i++];
                if (!t.text.empty() && t.text.data() >= b) e = t.text.data() + t.text.size();
            }
            stmt->unparsed_tail = std::string_view(b, static_cast<size_t>(e - b));
            stmt->tail_is_statements = true;
        }
        return stmt;
    }

    /// Keeps the text of the tokens up to the end of the statement (a semicolon or the end of the text),
    /// or up to the next comma, in node->unparsed_tail. The text is not understood, so generating the
    /// node raises an error instead of writing less than was read.
    void keep_unread(SQLNode* node, bool stop_at_comma = false) {
        if (is_eof() || check(TK::SEMICOLON) || (stop_at_comma && check(TK::COMMA))) return;
        const char* b = current().text.data();
        const char* e = b + current().text.size();
        while (!is_eof() && !check(TK::SEMICOLON) && !(stop_at_comma && check(TK::COMMA))) {
            const auto& t = current();
            if (!t.text.empty() && t.text.data() >= b) e = t.text.data() + t.text.size();
            (void)advance();
        }
        add_unread(node, std::string_view(b, static_cast<size_t>(e - b)));
    }

    /// Adds text that was read but not understood to node->unparsed_tail
    static void add_unread(SQLNode* node, std::string_view text) {
        if (text.empty()) return;
        if (node->unparsed_tail.empty()) {
            node->unparsed_tail = text;
            return;
        }
        const char* b = std::min(node->unparsed_tail.data(), text.data());
        const char* e = std::max(node->unparsed_tail.data() + node->unparsed_tail.size(), text.data() + text.size());
        node->unparsed_tail = std::string_view(b, static_cast<size_t>(e - b));
    }

    /// Everything from the token at start_pos to the last token read is not understood
    void mark_statement_unread(SQLNode* node, size_t start_pos) {
        if (start_pos >= this->tokens_.size() || this->pos_ == 0) return;
        const auto& first = this->tokens_[start_pos];
        const auto& last = this->tokens_[this->pos_ - 1];
        const char* b = first.text.data();
        const char* e = last.text.data() + last.text.size();
        if (e > b) add_unread(node, std::string_view(b, static_cast<size_t>(e - b)));
    }

    /// Every statement of the text, separated by semicolons. Write them with
    /// SQLGenerator::generate_script.
    std::vector<SQLNode*> parse_script() {
        loop_reader_ = true;
        std::vector<SQLNode*> out;
        while (match(TK::SEMICOLON)) {
        }
        while (!is_eof()) out.push_back(parse_top_level());
        return out;
    }

    /// True when no tokens are left, so there is no statement to read. A caller that asks
    /// this reads statements in a loop, so statements after the first are not treated as unread.
    [[nodiscard]] bool at_end() noexcept {
        loop_reader_ = true;
        return this->is_eof();
    }

    SQLNode* parse_statement() {
        // Dispatch to appropriate statement parser
        if (check(TK::WITH) || check(TK::SELECT)) {
            return parse_select();
        } else if (check(TK::VALUES)) {
            return parse_values_clause();
        } else if (check(TK::INSERT)) {
            return parse_insert();
        } else if (check(TK::UPDATE)) {
            return parse_update();
        } else if (check(TK::DELETE)) {
            return parse_delete();
        } else if (check(TK::MERGE)) {
            return parse_merge();
        } else if (check(TK::CREATE)) {
            return parse_create_statement();
        } else if (check(TK::DROP)) {
            return parse_drop_statement();
        } else if (check(TK::ALTER)) {
            return parse_alter_statement();
        } else if (check(TK::TRUNCATE)) {
            return parse_truncate();
        } else if (check(TK::BEGIN)) {
            return parse_begin();
        } else if (check(TK::COMMIT)) {
            return parse_commit();
        } else if (check(TK::ROLLBACK)) {
            return parse_rollback();
        } else if (check(TK::SAVEPOINT) || (cur_word("RELEASE") && name_like(peek(1))) ||
                   (cur_word("SAVE") && (peek_word(1, "TRANSACTION") || peek_word(1, "TRAN")))) {
            return parse_savepoint();
        } else if (cur_word("COMMENT") && peek_word(1, "ON")) {
            return parse_comment_on();
        } else if (check(TK::SET)) {
            return parse_set();
        } else if (check(TK::SHOW)) {
            return parse_show();
        } else if (check(TK::DESCRIBE) || check(TK::DESC)) {
            return parse_describe();
        } else if (check(TK::EXPLAIN)) {
            return parse_explain();
        } else if (check(TK::ANALYZE)) {
            return parse_analyze();
        } else if (check(TK::VACUUM)) {
            return parse_vacuum();
        } else if (check(TK::GRANT)) {
            return parse_grant();
        } else if (check(TK::REVOKE)) {
            return parse_revoke();
        } else if (check(TK::CALL)) {
            return parse_call();
        } else if (check(TK::DECLARE)) {
            return parse_declare();
        } else if (check(TK::IF_KW)) {
            return parse_if();
        } else if (check(TK::WHILE)) {
            return parse_while_loop();
        } else if (check(TK::FOR)) {
            return parse_for_loop();
        } else if (check(TK::LOOP)) {
            return parse_loop();
        } else if (check(TK::RAISE)) {
            return parse_raise();
        } else if (check(TK::SIGNAL)) {
            return parse_raise();
        } else if (check(TK::OPEN)) {
            return parse_open_cursor();
        } else if (check(TK::FETCH)) {
            return parse_fetch_cursor();
        } else if (check(TK::CLOSE)) {
            return parse_close_cursor();
        } else if (check(TK::RETURN_KW)) {
            return parse_return();
        } else if (check(TK::BREAK)) {
            return parse_break();
        } else if (check(TK::EXIT)) {
            return parse_exit();
        } else if (check(TK::CONTINUE)) {
            return parse_continue();
        } else if (check(TK::IDENTIFIER) && peek(1).type == TK::COLON_EQUALS) {
            return parse_assignment();
        } else if (check(TK::DELIMITER_KW)) {
            return parse_delimiter();
        } else if (check(TK::DO)) {
            return parse_do();
        } else if (check(TK::UPSERT)) {
            return parse_upsert();
        } else if (check(TK::TAIL)) {
            return parse_tail();
        } else if (check(TK::OPTIMIZE)) {
            return parse_optimize();
        } else if (check(TK::COMPUTE)) {
            return parse_compute_stats();
        } else if (check(TK::IDENTIFIER) && (current().text == "CACHE" || current().text == "cache")) {
            return parse_cache_table();
        }

        error("Expected SQL statement (SELECT, INSERT, UPDATE, DELETE, CREATE, DROP, ALTER, etc.)");
        return nullptr;
    }

    // ========================================================================
    // CRTP Customization Points (Required by ParserBase)
    // ========================================================================

    /// Parse prefix expression (atomic terms and unary operators), with any subscripts: a[1], a[1:2]
    [[nodiscard]] SQLNode* parse_prefix() {
        SQLNode* base = parse_primary();
        while (match(TK::LBRACKET)) {
            base = parse_subscript(base);
        }
        return base;
    }

    /// After a[ : an index a[i] or a slice a[i:j], a[:j], a[i:]
    SQLNode* parse_subscript(SQLNode* base) {
        SQLNode* lower = nullptr;
        SQLNode* upper = nullptr;
        bool slice = false;
        // The tokenizer reads :2 and :n as parameters, which here are the upper bound of a slice
        auto slice_parameter = [&]() {
            if (!check(TK::PARAMETER) || current().text.size() < 2 || current().text[0] != ':') return false;
            std::string_view name = advance().text.substr(1);
            bool digits = true;
            for (char c : name) digits = digits && c >= '0' && c <= '9';
            upper = digits ? static_cast<SQLNode*>(this->template create_node<Literal>(name))
                           : static_cast<SQLNode*>(this->template create_node<Column>(name));
            slice = true;
            return true;
        };
        if (match(TK::COLON)) {
            slice = true;
        } else if (!slice_parameter()) {
            lower = parse_expression();
            if (match(TK::COLON)) {
                slice = true;
            } else {
                (void)slice_parameter();
            }
        }
        if (slice && !upper && !check(TK::RBRACKET)) {
            upper = parse_expression();
        }
        expect(TK::RBRACKET);
        auto* node = this->template create_node<ArrayIndex>(base, lower);
        node->slice = slice;
        node->upper = upper;
        return node;
    }

    [[nodiscard]] SQLNode* parse_primary() {
        // CASE expression
        if (match(TK::CASE)) {
            return parse_case_expression();
        }

        // Oracle hierarchical operators: PRIOR a, CONNECT_BY_ROOT a
        if (check(TK::PRIOR) || check(TK::CONNECT_BY_ROOT)) {
            const TK op = advance().type;
            return this->template create_node<UnaryOp>(op, parse_prefix());
        }

        // EXISTS (subquery)
        if (match(TK::EXISTS)) {
            expect(TK::LPAREN);
            auto subquery = parse_select();
            expect(TK::RPAREN);
            return this->template create_node<ExistsExpr>(static_cast<SelectStmt*>(subquery));
        }

        // ANY (subquery or expression)
        // Note: ANY typically appears in binary comparisons like "x = ANY(subquery)"
        // This parses standalone ANY() which is less common but valid
        if (match(TK::ANY)) {
            expect(TK::LPAREN);
            SQLNode* subquery = nullptr;
            if (check(TK::SELECT)) {
                subquery = parse_select();
            } else if (!check(TK::RPAREN)) {
                subquery = parse_expression();
            }
            expect(TK::RPAREN);

            // Create AnyExpr with null left (will be filled by binary expression parser)
            // For standalone ANY, use FunctionCall fallback
            return this->template create_node<FunctionCall>("ANY", std::vector<SQLNode*>{subquery});
        }

        // ALL (subquery or expression)
        if (match(TK::ALL)) {
            expect(TK::LPAREN);
            std::vector<SQLNode*> args;
            if (check(TK::SELECT)) {
                args.push_back(parse_select());
            } else if (!check(TK::RPAREN)) {
                args.push_back(parse_expression());
            }
            expect(TK::RPAREN);
            return this->template create_node<FunctionCall>("ALL", args);
        }

        // Array literal: ARRAY[1, 2, 3]
        // Note: The tokenizer may lex [elements] as a single quoted identifier token in SQL Server mode
        if (check(TK::ARRAY) && peek(1).type == TK::LPAREN &&
            (peek(2).type == TK::SELECT || peek(2).type == TK::WITH)) {
            (void)advance();
            (void)advance();
            auto subquery = parse_select();
            expect(TK::RPAREN);
            auto* node = this->template create_node<SubqueryExpr>(subquery);
            node->array = true;
            return node;
        }
        if (match(TK::ARRAY)) {
            // Check if we have a bracket-quoted identifier (SQL Server style) vs separate bracket tokens
            if (check(TK::IDENTIFIER) && current().text.starts_with('[') && current().text.ends_with(']')) {
                // Tokenizer lexed [node_id] as a single identifier - need to parse the interior
                // This is a limitation of the generic tokenizer
                // For now, create a simple array with the unquoted identifier
                std::string_view interior = current().text.substr(1, current().text.length() - 2);
                (void)advance();
                // Parse the interior as a simple identifier
                auto elem = this->template create_node<Column>(interior);
                return this->template create_node<ArrayLiteral>(std::vector<SQLNode*>{elem});
            }

            // Normal array literal with separate bracket tokens
            expect(TK::LBRACKET);
            std::vector<SQLNode*> elements;
            if (!check(TK::RBRACKET)) {
                do {
                    elements.push_back(parse_expression());
                } while (match(TK::COMMA));
            }
            expect(TK::RBRACKET);
            auto* array = this->template create_node<ArrayLiteral>(elements);
            array->keyword = true;
            return array;
        }

        // Bracket array literal: [1, 2, 3] (BigQuery, DuckDB)
        if (match(TK::LBRACKET)) {
            std::vector<SQLNode*> elements;
            if (!check(TK::RBRACKET)) {
                do {
                    elements.push_back(parse_expression());
                } while (match(TK::COMMA));
            }
            expect(TK::RBRACKET);
            return this->template create_node<ArrayLiteral>(elements);
        }

        // Parenthesized expression or subquery
        if (match(TK::LPAREN)) {
            // Check if it's a subquery
            if (check(TK::SELECT) || check(TK::WITH)) {
                auto subquery = parse_select();
                expect(TK::RPAREN);
                return this->template create_node<SubqueryExpr>(static_cast<SelectStmt*>(subquery));
            }
            auto expr = parse_expression();
            expect(TK::RPAREN);
            return expr;
        }

        // NULL, TRUE, FALSE
        if (match(TK::NULL_KW)) {
            return this->template create_node<Literal>("NULL");
        }

        if (match(TK::TRUE)) {
            return this->template create_node<Literal>("TRUE");
        }

        if (match(TK::FALSE)) {
            return this->template create_node<Literal>("FALSE");
        }

        // Current datetime functions (no parens)
        if (match(TK::CURRENT_TIMESTAMP)) {
            return this->template create_node<Literal>("CURRENT_TIMESTAMP");
        }

        if (match(TK::CURRENT_DATE)) {
            return this->template create_node<Literal>("CURRENT_DATE");
        }

        if (match(TK::CURRENT_TIME)) {
            return this->template create_node<Literal>("CURRENT_TIME");
        }

        // Literals
        if (check(TK::NUMBER)) {
            auto tok = advance();
            return this->template create_node<Literal>(tok.text);
        }

        if (check(TK::STRING)) {
            auto tok = advance();
            return this->template create_node<Literal>(tok.text);
        }

        // Parameter (@name, :name, $1, ?)
        if (check(TK::PARAMETER)) {
            auto tok = advance();
            return this->template create_node<Parameter>(tok.text);
        }

        // Special keyword functions
        if (match(TK::COALESCE)) {
            expect(TK::LPAREN);
            std::vector<SQLNode*> args;
            do {
                args.push_back(parse_expression());
            } while (match(TK::COMMA));
            expect(TK::RPAREN);
            return this->template create_node<CoalesceExpr>(args);
        }

        if (match(TK::NULLIF)) {
            expect(TK::LPAREN);
            auto arg1 = parse_expression();
            expect(TK::COMMA);
            auto arg2 = parse_expression();
            expect(TK::RPAREN);
            return this->template create_node<NullifExpr>(arg1, arg2);
        }

        // Typed literals: DATE 'string', TIMESTAMP 'string', TIME 'string'
        // Check if it's a typed literal pattern before treating as function
        if (match(TK::DATE)) {
            if (check(TK::STRING)) {
                auto lit = advance();
                auto lit_node = this->template create_node<Literal>(lit.text);
                return this->template create_node<CastExpr>(lit_node, "DATE");
            }
            // Not followed by string, backtrack by creating identifier for DATE
            return this->template create_node<Column>("DATE");
        }

        if (match(TK::TIMESTAMP)) {
            if (check(TK::STRING)) {
                auto lit = advance();
                auto lit_node = this->template create_node<Literal>(lit.text);
                return this->template create_node<CastExpr>(lit_node, "TIMESTAMP");
            }
            return this->template create_node<Column>("TIMESTAMP");
        }

        if (match(TK::TIME)) {
            if (check(TK::STRING)) {
                auto lit = advance();
                auto lit_node = this->template create_node<Literal>(lit.text);
                return this->template create_node<CastExpr>(lit_node, "TIME");
            }
            return this->template create_node<Column>("TIME");
        }

        // INTERVAL 'text', INTERVAL 'n' UNIT, INTERVAL 'text' UNIT TO UNIT, INTERVAL n UNIT
        if (match(TK::INTERVAL)) {
            // The value binds tighter than any operator, so INTERVAL '1 day' AND x = 1
            // does not pull AND x = 1 inside.
            SQLNode* value = parse_expression(kSignOperandPrecedence);
            auto* interval = this->template create_node<IntervalExpr>(value);
            if (is_interval_unit(current())) {
                interval->unit = copy_interval_unit(advance().text);
                if (check(TK::LPAREN) && peek(1).type == TK::NUMBER && peek(2).type == TK::RPAREN) {
                    error("Unsupported precision after an INTERVAL unit");
                }
                if (is_word(current(), "TO")) {
                    (void)advance();
                    if (!is_interval_unit(current())) error("Expected an interval unit after TO");
                    interval->unit_to = copy_interval_unit(advance().text);
                }
            }
            return interval;
        }

        if (match(TK::CAST)) {
            expect(TK::LPAREN);
            auto expr = parse_expression();
            expect(TK::AS);

            std::string_view type_name = parse_cast_type();
            expect(TK::RPAREN);
            return this->template create_node<CastExpr>(expr, type_name);
        }

        if (check(TK::SAFE_CAST)) {
            (void)advance();  // consume SAFE_CAST
            expect(TK::LPAREN);
            auto expr = parse_expression();
            expect(TK::AS);

            std::string_view type_name = parse_cast_type();
            expect(TK::RPAREN);
            return this->template create_node<CastExpr>(expr, type_name, true);
        }

        if (check(TK::STRUCT_KW)) {
            (void)advance();  // consume STRUCT
            expect(TK::LPAREN);
            std::vector<SQLNode*> fields;
            if (!check(TK::RPAREN)) {
                do {
                    auto expr = parse_expression();
                    // STRUCT fields can have aliases: STRUCT(1 AS x, 'hello' AS y)
                    if (match(TK::AS)) {
                        if (check(TK::IDENTIFIER)) {
                            // Store as Alias so the alias is preserved
                            std::string_view alias = advance().text;
                            fields.push_back(this->template create_node<Alias>(expr, alias));
                        } else {
                            fields.push_back(expr);
                        }
                    } else {
                        fields.push_back(expr);
                    }
                } while (match(TK::COMMA));
            }
            expect(TK::RPAREN);
            return this->template create_node<FunctionCall>("STRUCT", fields);
        }

        // Array literal: [1, 2, 3] (BigQuery)
        if (match(TK::LBRACKET)) {
            std::vector<SQLNode*> elements;
            if (!check(TK::RBRACKET)) {
                do {
                    elements.push_back(parse_expression());
                } while (match(TK::COMMA));
            }
            expect(TK::RBRACKET);
            return this->template create_node<FunctionCall>("ARRAY", elements);
        }

        if (match(TK::EXTRACT)) {
            expect(TK::LPAREN);
            if (current().type != TK::IDENTIFIER) {
                error("Expected date/time field name (YEAR, MONTH, DAY, etc.) after EXTRACT(");
            }
            // The field name must outlive this function, so keep it in the arena
            std::string_view field = this->arena().copy_source(current().text);
            (void)advance();  // Acknowledge nodiscard warning
            expect(TK::FROM);
            auto expr = parse_expression();
            expect(TK::RPAREN);
            return this->template create_node<FunctionCall>("EXTRACT",
                std::vector<SQLNode*>{this->template create_node<Literal>(field), expr});
        }

        // Unary operators (NOT, -, +)
        // NOT covers comparisons and IS but not AND or OR. Unary - and + cover
        // only the next operand, so -a + b is (-a) + b and not -(a + b).
        if (match(TK::NOT)) {
            auto operand = parse_expression(kNotOperandPrecedence);
            return this->template create_node<UnaryOp>(TK::NOT, operand);
        }

        if (match(TK::MINUS)) {
            auto operand = parse_expression(kSignOperandPrecedence);
            return this->template create_node<UnaryOp>(TK::MINUS, operand);
        }

        if (match(TK::PLUS)) {
            auto operand = parse_expression(kSignOperandPrecedence);
            return this->template create_node<UnaryOp>(TK::PLUS, operand);
        }

        // Function call or column reference (including keywords used as identifiers)
        if (check(TK::IDENTIFIER) || ((check(TK::INSERTED) || check(TK::DELETED)) && peek(1).type == TK::DOT) ||
            check(TK::RANK) || check(TK::ORDER) || check(TK::TEMP) || check(TK::LEVEL) ||
            check(TK::COUNT) || check(TK::SUM) || check(TK::AVG) || check(TK::MIN) || check(TK::MAX) ||
            check(TK::DENSE_RANK) || check(TK::ROW_NUMBER) || check(TK::NTILE) ||
            check(TK::LEAD) || check(TK::LAG) || check(TK::FIRST_VALUE) || check(TK::LAST_VALUE) || check(TK::NTH_VALUE) ||
            check(TK::SUBSTRING) || check(TK::SUBSTR) || check(TK::CONCAT_KW) || check(TK::CONCAT_WS) || check(TK::LENGTH) || check(TK::TRIM) ||
            check(TK::UPPER) || check(TK::LOWER) || check(TK::REPLACE) || check(TK::REPLACE_KW) || check(TK::REPLACE_DDB) || check(TK::SPLIT) ||
            check(TK::ROUND) || check(TK::FLOOR) || check(TK::CEIL) || check(TK::ABS) || check(TK::POWER) || check(TK::SQRT) ||
            check(TK::TIMESTAMP) || check(TK::DATE) || check(TK::TIME) || check(TK::DATE_TRUNC) ||
            check(TK::GENERATE_SERIES) || check(TK::UNNEST) || check(TK::SYS_CONNECT_BY_PATH)) {
            auto first = advance();
            std::string_view name = first.text;

            // Function call: func(...)
            if (match(TK::LPAREN)) {
                return parse_function_call(name);
            }

            // a.b, a.b.c, a.* and a.b.* (but not the .. range operator). The names in front of the last
            // one stay together as one string with dots: Column("a.b", "c").
            if (check(TK::DOT) && !check_double_dot()) {
                std::string qualifier(name);
                while (true) {
                    (void)advance();  // consume DOT
                    if (check(TK::STAR)) {
                        (void)advance();
                        return this->template create_node<Star>(this->arena().copy_source(qualifier));
                    }
                    // Allow keywords as column names (SQL permits this)
                    if (check(TK::LPAREN) || check(TK::RPAREN) || check(TK::COMMA) ||
                        check(TK::SEMICOLON) || check(TK::EOF_TOKEN)) {
                        error("Expected column name after '.'");
                    }
                    auto next = advance();
                    if (check(TK::DOT) && !check_double_dot()) {
                        qualifier += ".";
                        qualifier += std::string(next.text);
                        continue;
                    }
                    return this->template create_node<Column>(this->arena().copy_source(qualifier), next.text);
                }
            }

            // Just a column
            return this->template create_node<Column>(name);
        }

        error("Expected expression");
    }

    /// YEAR, MONTH, DAY ... as the unit of an INTERVAL
    [[nodiscard]] static bool is_interval_unit(const auto& tok) noexcept {
        for (std::string_view unit : {"YEAR", "YEARS", "QUARTER", "MONTH", "MONTHS", "WEEK", "WEEKS", "DAY", "DAYS",
                                      "HOUR", "HOURS", "MINUTE", "MINUTES", "SECOND", "SECONDS", "MILLISECOND",
                                      "MICROSECOND"}) {
            if (is_word(tok, unit)) return true;
        }
        return false;
    }

    /// The unit in upper case, in the arena
    [[nodiscard]] std::string_view copy_interval_unit(std::string_view text) {
        std::string upper(text);
        for (auto& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (upper.size() > 3 && upper.back() == 'S') upper.pop_back();  // DAYS is DAY
        return this->arena().copy_source(upper);
    }

    /// Type name of CAST and SAFE_CAST, up to the closing parenthesis of the call.
    /// Parentheses inside the type are kept, so DECIMAL(10, 2) and VARCHAR(10) stay whole.
    /// The text is copied into the arena because the parser's tokens do not outlive it.
    [[nodiscard]] std::string_view parse_cast_type() {
        std::string type_str;
        int depth = 0;
        while (!this->is_eof() && !(depth == 0 && check(TK::RPAREN))) {
            const TK kind = current().type;
            const std::string text(current().text);
            if (kind == TK::LPAREN) {
                ++depth;
                type_str += "(";
            } else if (kind == TK::RPAREN) {
                --depth;
                type_str += ")";
            } else if (kind == TK::COMMA) {
                type_str += ", ";
            } else if (!text.empty()) {
                if (!type_str.empty() && type_str.back() != '(' && type_str.back() != ' ') type_str += " ";
                type_str += text;
            }
            (void)advance();
        }
        return this->arena().copy_source(type_str);
    }

    /// Check if we're at a ".." range operator
    [[nodiscard]] bool check_double_dot() const noexcept {
        return check(TK::DOT) && peek(1).type == TK::DOT;
    }

    /// Precedence levels used for operands of unary operators (see grammar.h)
    static constexpr int kNotOperandPrecedence = 11;   // above AND and OR
    static constexpr int kSignOperandPrecedence = 15;  // above * / %
    static constexpr int kIsPrecedence = 11;
    static constexpr int kComparisonPrecedence = 12;
    static constexpr int kBetweenBoundPrecedence = 13; // above comparisons

    /// Operators that are not in the precedence table: expr IN (...)
    /// IN ranks with the comparisons, so a + b IN (1, 2) is (a + b) IN (1, 2) and
    /// x IN (1, 2) AND y = 1 keeps everything after the list.
    /// NOT IN, NOT BETWEEN, NOT LIKE and NOT ILIKE rank the same way.
    [[nodiscard]] bool parse_infix_extension(SQLNode*& left, int min_precedence) {
        // expr::type and expr COLLATE name bind tighter than every operator
        if (check(TK::DOUBLE_COLON)) {
            (void)advance();
            left = this->template create_node<CastExpr>(left, parse_double_colon_type());
            return true;
        }
        if (check(TK::COLLATE)) {
            (void)advance();
            if (this->is_eof() || check(TK::LPAREN) || check(TK::RPAREN) || check(TK::COMMA) || check(TK::SEMICOLON)) {
                error("Expected collation name after COLLATE");
            }
            std::string_view name = advance().text;
            if (name.size() >= 2 && (name.front() == '"' || name.front() == '`') && name.back() == name.front()) {
                name = name.substr(1, name.size() - 2);  // written quoted: COLLATE "C"
            }
            left = this->template create_node<CollateExpr>(left, name);
            return true;
        }
        // expr IS [NOT] DISTINCT FROM expr. a <=> b is the same as a IS NOT DISTINCT FROM b.
        if (check(TK::IS)) {
            const size_t words = peek(1).type == TK::NOT ? 2 : 1;
            if (peek(words).type == TK::DISTINCT && peek(words + 1).type == TK::FROM) {
                if (kIsPrecedence < min_precedence) return false;
                for (size_t i = 0; i < words + 2; ++i) (void)advance();
                SQLNode* right = parse_expression(kComparisonPrecedence);
                auto* node = this->template create_node<BinaryOp>(TK::NULL_SAFE_EQ, left, right);
                node->negated = words == 1;
                left = node;
                return true;
            }
        }
        if (kComparisonPrecedence < min_precedence) {
            return false;
        }
        // expr [NOT] SIMILAR TO pattern [ESCAPE char]
        const bool not_similar = check(TK::NOT) && peek(1).type == TK::SIMILAR;
        if (check(TK::SIMILAR) || not_similar) {
            if (not_similar) (void)advance();
            (void)advance();  // SIMILAR
            if (!is_word(current(), "TO")) {
                error("Expected TO after SIMILAR");
            }
            (void)advance();
            SQLNode* pattern = parse_expression(kComparisonPrecedence + 1);
            auto* match_node = this->template create_node<RegexMatch>(left, pattern, true);
            if (is_word(current(), "ESCAPE")) {
                (void)advance();
                match_node->escape = parse_expression(kComparisonPrecedence + 1);
            }
            left = not_similar ? static_cast<SQLNode*>(this->template create_node<UnaryOp>(TK::NOT, match_node))
                               : static_cast<SQLNode*>(match_node);
            return true;
        }
        const bool negated = check(TK::NOT) &&
            (peek(1).type == TK::IN || peek(1).type == TK::BETWEEN ||
             peek(1).type == TK::LIKE || peek(1).type == TK::ILIKE);
        if (!negated && !check(TK::IN) && !check(TK::BETWEEN)) {
            return false;
        }
        if (negated || check(TK::BETWEEN)) {
            if (negated) (void)advance();  // Consume NOT
            const TK pred = current().type;
            if (pred == TK::BETWEEN) {
                (void)advance();
                // BETWEEN [SYMMETRIC | ASYMMETRIC] lower AND upper
                auto symmetry = BetweenExpr::Symmetry::None;
                if (is_word(current(), "SYMMETRIC")) {
                    (void)advance();
                    symmetry = BetweenExpr::Symmetry::Symmetric;
                } else if (is_word(current(), "ASYMMETRIC")) {
                    (void)advance();
                    symmetry = BetweenExpr::Symmetry::Asymmetric;
                }
                // The bounds stop before any further AND or OR, so x BETWEEN 1 AND 10 AND y = 2 has two parts.
                SQLNode* lower = parse_expression(kBetweenBoundPrecedence);
                expect(TK::AND);
                SQLNode* upper = parse_expression(kBetweenBoundPrecedence);
                auto* between = this->template create_node<BetweenExpr>(left, lower, upper, negated);
                between->symmetry = symmetry;
                left = between;
                return true;
            }
            if (pred == TK::LIKE || pred == TK::ILIKE) {
                (void)advance();
                SQLNode* right = parse_expression(kComparisonPrecedence + 1);
                auto* like = this->template create_node<BinaryOp>(pred, left, right);
                parse_like_escape(like);
                left = this->template create_node<UnaryOp>(TK::NOT, like);
                return true;
            }
        }
        (void)advance();  // Consume IN
        expect(TK::LPAREN);

        if (check(TK::SELECT)) {
            // IN (SELECT ...) - subquery form
            auto subquery = parse_select();
            expect(TK::RPAREN);
            left = this->template create_node<InExpr>(left, std::vector<SQLNode*>{subquery}, negated);
        } else {
            // IN (value1, value2, ...) - value list form
            std::vector<SQLNode*> values;
            if (!check(TK::RPAREN)) {
                do {
                    values.push_back(parse_expression());
                } while (match(TK::COMMA));
            }
            expect(TK::RPAREN);
            left = this->template create_node<InExpr>(left, values, negated);
        }
        return true;
    }

    /// Parse postfix expression (array indexing, JSON operators, etc.)
    [[nodiscard]] SQLNode* parse_postfix(SQLNode* base) {
        while (true) {
            // Array indexing: expr[index]
            if (match(TK::LBRACKET)) {
                auto index = parse_expression();
                expect(TK::RBRACKET);
                base = this->template create_node<ArrayIndex>(base, index);
                continue;
            }

            // Snowflake colon notation: data:field.sub[0]
            // Only in Snowflake dialect to avoid conflicts with other uses of colon
            if (dialect_ == SQLDialect::Snowflake && match(TK::COLON)) {
                base = parse_snowflake_path(base);
                continue;
            }

            // No more postfix operators
            break;
        }
        return base;
    }

    // ------------------------------------------------------------------
    // JSON access
    // ------------------------------------------------------------------

    /// The text of a string literal without its quotes ('' is one quote); false for anything else
    [[nodiscard]] static bool string_literal_text(SQLNode* node, std::string& out) {
        if (!node || node->type != SQLNodeKind::LITERAL) return false;
        const auto v = static_cast<Literal*>(node)->value;
        if (v.size() < 2 || v.front() != '\'' || v.back() != '\'') return false;
        out.clear();
        for (size_t i = 1; i + 1 < v.size(); ++i) {
            out += v[i];
            if (v[i] == '\'' && i + 2 < v.size() && v[i + 1] == '\'') ++i;
        }
        return true;
    }

    [[nodiscard]] static bool int_literal_value(SQLNode* node, long long& out) {
        if (!node || node->type != SQLNodeKind::LITERAL) return false;
        const auto v = static_cast<Literal*>(node)->value;
        if (v.empty() || v.size() > 9) return false;
        long long n = 0;
        for (char c : v) {
            if (c < '0' || c > '9') return false;
            n = n * 10 + (c - '0');
        }
        out = n;
        return true;
    }

    [[nodiscard]] static bool json_name_char(char c) noexcept {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    }

    /// $.a."b c"[0]['d'] (or a.b[0] without the $) as steps; false when the path says more than keys and indexes
    [[nodiscard]] static bool parse_json_path(std::string_view text, bool with_dollar, std::vector<JsonStep>& out) {
        size_t i = 0;
        out.clear();
        if (with_dollar) {
            if (text.empty() || text[0] != '$') return false;
            i = 1;
        }
        bool first = !with_dollar;
        while (i < text.size()) {
            JsonStep step;
            const char c = text[i];
            if (c == '.' || (first && c != '[')) {
                if (c == '.') ++i;
                first = false;
                if (i >= text.size()) return false;
                if (text[i] == '"') {
                    const size_t end = text.find('"', i + 1);
                    if (end == std::string_view::npos || end == i + 1) return false;
                    step.key = std::string(text.substr(i + 1, end - i - 1));
                    if (step.key.find('\\') != std::string::npos) return false;
                    i = end + 1;
                } else {
                    const size_t start = i;
                    while (i < text.size() && json_name_char(text[i])) ++i;
                    if (i == start) return false;
                    step.key = std::string(text.substr(start, i - start));
                }
                out.push_back(std::move(step));
            } else if (c == '[') {
                first = false;
                ++i;
                if (i >= text.size()) return false;
                if (text[i] == '\'' || text[i] == '"') {
                    const char q = text[i];
                    const size_t end = text.find(q, i + 1);
                    if (end == std::string_view::npos || end == i + 1 || end + 1 >= text.size() || text[end + 1] != ']') return false;
                    step.key = std::string(text.substr(i + 1, end - i - 1));
                    if (step.key.find('\\') != std::string::npos) return false;
                    i = end + 2;
                } else {
                    const size_t start = i;
                    long long n = 0;
                    while (i < text.size() && text[i] >= '0' && text[i] <= '9' && i - start < 9) n = n * 10 + (text[i++] - '0');
                    if (i == start || i >= text.size() || text[i] != ']') return false;
                    ++i;
                    step.kind = JsonStep::Kind::Index;
                    step.index = n;
                }
                out.push_back(std::move(step));
            } else {
                return false;
            }
        }
        return !out.empty();
    }

    /// '{a,"b c",0}' as steps; false for anything that is not that
    [[nodiscard]] static bool parse_pg_path_array(const std::string& text, std::vector<JsonStep>& out) {
        out.clear();
        if (text.size() < 3 || text.front() != '{' || text.back() != '}') return false;
        size_t i = 1;
        const size_t end = text.size() - 1;
        while (i < end) {
            while (i < end && text[i] == ' ') ++i;
            JsonStep step;
            if (text[i] == '"') {
                const size_t close = text.find('"', i + 1);
                if (close == std::string::npos || close >= end || close == i + 1) return false;
                step.key = text.substr(i + 1, close - i - 1);
                if (step.key.find('\\') != std::string::npos) return false;
                i = close + 1;
                while (i < end && text[i] == ' ') ++i;
                out.push_back(std::move(step));
            } else {
                const size_t start = i;
                while (i < end && text[i] != ',') ++i;
                size_t stop = i;
                while (stop > start && text[stop - 1] == ' ') --stop;
                if (stop == start) return false;
                const std::string word = text.substr(start, stop - start);
                if (word.find_first_of("{}\"\\") != std::string::npos) return false;
                bool digits = word.size() <= 9;
                for (char c : word) digits = digits && c >= '0' && c <= '9';
                if (digits) {
                    step.kind = JsonStep::Kind::Index;
                    step.index = std::stoll(word);
                } else {
                    step.key = word;
                }
                out.push_back(std::move(step));
            }
            if (i < end) {
                if (text[i] != ',') return false;
                ++i;
                if (i >= end) return false;
            }
        }
        return !out.empty();
    }

    /// left -> right, ->>, #> and #>>
    [[nodiscard]] SQLNode* make_json_access(TK op, SQLNode* left, SQLNode* right) {
        using Form = JsonExpr::Form;
        const bool text = op == TK::LONG_ARROW || op == TK::HASH_LONG_ARROW;
        const bool hash = op == TK::HASH_ARROW || op == TK::HASH_LONG_ARROW;
        const bool path_dialect = json_arrow_takes_path(dialect_);
        const auto result = text ? JsonExpr::Result::Text : JsonExpr::Result::Json;

        // a -> 'x' -> 'y' is one path, when the first part is not text
        JsonExpr* chain = nullptr;
        if (left->type == SQLNodeKind::JSON_EXPR) {
            auto* l = static_cast<JsonExpr*>(left);
            if (l->result == JsonExpr::Result::Json && !l->verbatim() &&
                (l->form == Form::PgArrow || l->form == Form::PathArrow || l->form == Form::PgHashArrow)) chain = l;
        }
        std::vector<JsonStep> steps;
        Form form = hash ? Form::PgHashArrow : (path_dialect ? Form::PathArrow : Form::PgArrow);
        std::string key;
        long long index = 0;
        bool ok = false;
        if (hash) {
            ok = string_literal_text(right, key) && parse_pg_path_array(key, steps);
        } else if (string_literal_text(right, key)) {
            if (path_dialect && !key.empty() && key[0] == '$') {
                ok = parse_json_path(key, true, steps);
            } else {
                JsonStep step;
                step.key = key;
                steps.push_back(std::move(step));
                ok = true;
            }
        } else if (int_literal_value(right, index)) {
            JsonStep step;
            step.kind = JsonStep::Kind::Index;
            step.index = index;
            steps.push_back(std::move(step));
            ok = true;
        } else if (!hash && right->type != SQLNodeKind::LITERAL) {
            JsonStep step;
            step.kind = JsonStep::Kind::Dynamic;
            step.expr = right;
            steps.push_back(std::move(step));
            ok = true;
        }
        if (!ok) {
            auto* node = this->template create_node<JsonExpr>(left, form, result, dialect_);
            node->verbatim_rhs = right;
            node->verbatim_op = op;
            return node;
        }
        auto* node = this->template create_node<JsonExpr>(chain ? chain->json_expr : left, form, result, dialect_);
        if (chain) node->steps = chain->steps;
        for (auto& st : steps) node->steps.push_back(std::move(st));
        return node;
    }

    /// data:a.b[0] (Snowflake), after the colon
    [[nodiscard]] SQLNode* parse_snowflake_path(SQLNode* base) {
        auto* node = this->template create_node<JsonExpr>(base, JsonExpr::Form::SnowColon, JsonExpr::Result::Json, dialect_);
        auto name = [&]() {
            if (!at_name()) error("Expected field name after ':' in Snowflake JSON access");
            std::string_view t = advance().text;
            JsonStep step;
            step.key = (t.size() >= 2 && t.front() == '"' && t.back() == '"') ? std::string(t.substr(1, t.size() - 2)) : std::string(t);
            node->steps.push_back(std::move(step));
        };
        name();
        while (true) {
            if (check(TK::DOT) && !check_double_dot()) {
                (void)advance();
                name();
            } else if (check(TK::COLON) && peek(1).type != TK::COLON) {
                (void)advance();
                name();
            } else if (check(TK::LBRACKET)) {
                (void)advance();
                SQLNode* idx = parse_expression();
                expect(TK::RBRACKET);
                JsonStep step;
                std::string key;
                long long n = 0;
                if (int_literal_value(idx, n)) { step.kind = JsonStep::Kind::Index; step.index = n; }
                else if (string_literal_text(idx, key)) step.key = key;
                else { step.kind = JsonStep::Kind::Dynamic; step.expr = idx; }
                node->steps.push_back(std::move(step));
            } else {
                break;
            }
        }
        return node;
    }

    /// JSON_EXTRACT(a, '$.k'), JSON_VALUE, JSON_QUERY, JSON_UNQUOTE, JSON_EXTRACT_SCALAR and GET_PATH are JSON access
    [[nodiscard]] SQLNode* convert_json_function(FunctionCall* call) {
        using Form = JsonExpr::Form;
        using Result = JsonExpr::Result;
        if (call->distinct || call->filter || !call->within_group.empty() || !call->order_by.empty() || call->separator) return call;
        std::string name(call->name);
        for (auto& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (name == "JSON_UNQUOTE" && call->args.size() == 1 && call->args[0]->type == SQLNodeKind::JSON_EXPR) {
            auto* inner = static_cast<JsonExpr*>(call->args[0]);
            if (inner->result == Result::Json && !inner->verbatim() &&
                (inner->form == Form::FnExtract || inner->form == Form::PathArrow)) {
                auto* node = this->template create_node<JsonExpr>(inner->json_expr, Form::FnUnquote, Result::Text, dialect_);
                node->steps = inner->steps;
                return node;
            }
            return call;
        }
        Form form;
        Result result;
        bool dollar = true;
        if (name == "JSON_EXTRACT") { form = Form::FnExtract; result = dialect_ == SQLDialect::SQLite ? Result::Text : Result::Json; }
        else if (name == "JSON_VALUE") { form = Form::FnValue; result = Result::TextScalar; }
        else if (name == "JSON_EXTRACT_SCALAR") { form = Form::FnExtractScalar; result = Result::TextScalar; }
        else if (name == "JSON_QUERY") { form = Form::FnQuery; result = dialect_ == SQLDialect::BigQuery ? Result::Json : Result::JsonComposite; }
        else if (name == "GET_PATH") { form = Form::SnowGetPath; result = Result::Json; dollar = false; }
        else return call;
        std::string path;
        if (call->args.size() != 2 || !string_literal_text(call->args[1], path)) return call;
        auto* node = this->template create_node<JsonExpr>(call->args[0], form, result, dialect_);
        if (!parse_json_path(path, dollar, node->steps)) {
            node->steps.clear();
            node->verbatim_call = call;
        }
        return node;
    }

    /// Create binary operator node (required for precedence climbing)
    [[nodiscard]] SQLNode* make_binary_operator(TK op, SQLNode* left, SQLNode* right) {
        if (op == TK::ARROW || op == TK::LONG_ARROW || op == TK::HASH_ARROW || op == TK::HASH_LONG_ARROW) {
            return make_json_access(op, left, right);
        }
        if (op == TK::BETWEEN) {
            // right is the lower bound. The upper bound follows AND and stops before
            // any further AND or OR, so x BETWEEN 1 AND 10 AND y = 2 has two parts.
            expect(TK::AND);
            SQLNode* upper = parse_expression(kBetweenBoundPrecedence);
            return this->template create_node<BetweenExpr>(left, right, upper);
        }
        auto* node = this->template create_node<BinaryOp>(op, left, right);
        if (op == TK::LIKE || op == TK::ILIKE) {
            parse_like_escape(node);
        }
        return node;
    }

    /// The optional ESCAPE char after LIKE or ILIKE
    void parse_like_escape(BinaryOp* like) {
        if (is_word(current(), "ESCAPE")) {
            (void)advance();
            like->escape = parse_expression(kComparisonPrecedence + 1);
        }
    }

    /// Type after expr:: as written: NUMERIC(10, 2), DOUBLE PRECISION, TIMESTAMP WITH TIME ZONE, INT[], schema.name
    [[nodiscard]] std::string_view parse_double_colon_type() {
        std::string type_str;
        auto add_word = [&]() {
            if (!type_str.empty() && type_str.back() != '.') type_str += " ";
            type_str += std::string(advance().text);
        };
        auto is_name = [&]() {
            if (this->is_eof() || current().text.empty()) return false;
            const char c = current().text[0];
            return std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '"' || c == '`';
        };
        if (!is_name()) {
            error("Expected type name after '::'");
        }
        add_word();
        while (check(TK::DOT) && peek(1).type != TK::EOF_TOKEN) {  // schema.type
            (void)advance();
            type_str += ".";
            add_word();
        }
        // Words that continue a type name
        auto upper_is = [&](std::string_view word) { return is_word(current(), word); };
        if (upper_is("PRECISION") || upper_is("VARYING")) {
            add_word();
        }
        if (check(TK::LPAREN)) {
            int depth = 0;
            do {
                if (check(TK::LPAREN)) {
                    ++depth;
                    type_str += "(";
                } else if (check(TK::RPAREN)) {
                    --depth;
                    type_str += ")";
                } else if (check(TK::COMMA)) {
                    type_str += ", ";
                } else {
                    type_str += std::string(current().text);
                }
                (void)advance();
            } while (depth > 0 && !this->is_eof());
            if (depth != 0) error("Expected ')' after type arguments");
        }
        if ((check(TK::WITH) || upper_is("WITHOUT")) && is_word(peek(1), "TIME")) {
            add_word();  // WITH / WITHOUT
            add_word();  // TIME
            if (!upper_is("ZONE")) error("Expected ZONE after TIME");
            add_word();
        }
        while (check(TK::LBRACKET) && peek(1).type == TK::RBRACKET) {  // INT[]
            (void)advance();
            (void)advance();
            type_str += "[]";
        }
        return this->arena().copy_source(type_str);
    }

    // ========================================================================
    // SQL-Specific Parsing Rules
    // ========================================================================

    /// Parse SELECT statement (may return set operation for UNION/INTERSECT/EXCEPT)
    SQLNode* parse_select() {
        auto stmt = this->template create_node<SelectStmt>();

        // WITH clause (CTEs)
        if (check(TK::WITH)) {
            stmt->with = parse_with_clause();
        }

        expect(TK::SELECT);

        // DISTINCT?
        if (match(TK::DISTINCT)) {
            stmt->distinct = true;
            if (check(TK::ON) && peek(1).type == TK::LPAREN) {
                (void)advance();
                (void)advance();
                do {
                    stmt->distinct_on.push_back(parse_expression());
                } while (match(TK::COMMA));
                expect(TK::RPAREN);
            }
        }

        // TOP n (SQL Server, Access)
        if (match(TK::TOP)) {
            stmt->limit = parse_expression();
            if (is_word(current(), "PERCENT")) {
                (void)advance();
                stmt->limit_percent = true;
            }
            if (check(TK::WITH) && is_word(peek(1), "TIES")) {
                (void)advance();
                (void)advance();
                stmt->limit_with_ties = true;
            }
        }

        // FIRST n [SKIP m] (Firebird, Informix)
        bool has_first = false;
        if (match(TK::FIRST)) {
            has_first = true;
            stmt->limit = parse_prefix(); // Parse just the number
            // Optional: SKIP m (offset)
            if (match(TK::SKIP)) {
                stmt->offset = parse_prefix(); // Parse just the number
            }
        }

        // SELECT list
        stmt->columns = parse_select_list();

        // Validate that we have at least one column
        if (stmt->columns.empty()) {
            error("Expected column list after SELECT");
        }

        // INTO new_table, or INTO @a, @b
        if (match(TK::INTO)) {
            if (check(TK::PARAMETER)) {
                do {
                    stmt->into_variables.push_back(advance().text);
                } while (match(TK::COMMA));
            } else {
                stmt->into_table = parse_table_ref();
            }
        }

        // FROM clause
        if (match(TK::FROM)) {
            stmt->from = parse_from_clause();
        }

        // WHERE clause
        if (match(TK::WHERE)) {
            stmt->where = parse_expression();
        }

        // Oracle hierarchical query: START WITH cond, CONNECT BY [NOCYCLE] cond, in either order
        while (true) {
            if (is_word(current(), "START") && peek(1).type == TK::WITH) {
                (void)advance();
                (void)advance();
                stmt->start_with = parse_expression();
            } else if (check(TK::CONNECT) && peek(1).type == TK::BY) {
                (void)advance();
                (void)advance();
                stmt->connect_nocycle = match(TK::NOCYCLE);
                stmt->connect_by = parse_expression();
            } else {
                break;
            }
        }

        // GROUP BY: plain expressions, ROLLUP (...), CUBE (...), GROUPING SETS (...), and MySQL's
        // trailing WITH ROLLUP, which is read as ROLLUP over the whole list.
        if (match(TK::GROUP)) {
            expect(TK::BY);
            do {
                stmt->group_by.push_back(parse_grouping_element());
            } while (match(TK::COMMA));
            if (check(TK::WITH) && (is_word(peek(1), "ROLLUP") || is_word(peek(1), "CUBE"))) {
                (void)advance();
                const bool is_cube = !is_word(current(), "ROLLUP");
                (void)advance();
                std::vector<SQLNode*> items;
                for (auto* item : stmt->group_by) {
                    if (is_grouping_construct(item)) {
                        error("WITH ROLLUP and WITH CUBE cannot be combined with ROLLUP, CUBE or GROUPING SETS");
                    }
                    items.push_back(item);
                }
                if (is_cube) {
                    auto* cube = this->template create_node<CubeClause>();
                    cube->expressions = std::move(items);
                    stmt->group_by.assign(1, cube);
                } else {
                    auto* rollup = this->template create_node<RollupClause>();
                    rollup->expressions = std::move(items);
                    stmt->group_by.assign(1, rollup);
                }
            }
        }

        // HAVING
        if (match(TK::HAVING)) {
            stmt->having = parse_expression();
        }

        // WINDOW w AS (...), ... comes before QUALIFY in most databases and after it in BigQuery
        parse_window_clause(stmt);

        // QUALIFY clause (Snowflake, BigQuery)
        if (match(TK::QUALIFY)) {
            auto condition = parse_expression();
            stmt->qualify = this->template create_node<QualifyClause>(condition);
        }

        parse_window_clause(stmt);

        // ORDER BY
        if (match(TK::ORDER)) {
            if (is_word(current(), "SIBLINGS") && peek(1).type == TK::BY) {
                (void)advance();
                stmt->order_siblings = true;
            }
            expect(TK::BY);
            stmt->order_by = parse_order_by_list();
        }

        // Row limit: LIMIT n, OFFSET m [ROW | ROWS] and FETCH { FIRST | NEXT } [n] { ROW | ROWS } ONLY
        // all set the same limit and offset.
        parse_row_limit(stmt);

        // Locking: FOR UPDATE | FOR SHARE | FOR NO KEY UPDATE | FOR KEY SHARE [OF t, ...] [NOWAIT | SKIP LOCKED]
        parse_lock_clause(stmt);

        // Set operations: UNION, INTERSECT, EXCEPT
        if (check(TK::UNION) || check(TK::INTERSECT) || check(TK::EXCEPT)) {
            return parse_set_operation(stmt);
        }

        return stmt;
    }

    /// WINDOW name AS (...): not a table alias called window
    [[nodiscard]] bool starts_window_clause() const noexcept {
        return is_word(current(), "WINDOW") && peek(1).type != TK::LPAREN && peek(2).type == TK::AS;
    }

    /// START WITH after the table of a hierarchical query: not a table alias
    [[nodiscard]] bool starts_start_with() const noexcept {
        return is_word(current(), "START") && peek(1).type == TK::WITH;
    }

    /// MATCH_CONDITION (...) after the right table of a Snowflake ASOF JOIN: not a table alias
    [[nodiscard]] bool starts_match_condition() const noexcept {
        return is_word(current(), "MATCH_CONDITION") && peek(1).type == TK::LPAREN;
    }

    /// A word that can be a column name: a keyword like KEY or VALUE too, but not punctuation
    [[nodiscard]] bool at_name() const noexcept {
        if (this->is_eof() || current().text.empty()) return false;
        const char c = current().text[0];
        return std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '"' || c == '`' || c == '[';
    }

    /// A parenthesised list of column names, after the opening parenthesis
    std::vector<std::string_view> parse_column_names_after_paren() {
        std::vector<std::string_view> names;
        do {
            if (!at_name()) error("Expected a column name");
            names.push_back(advance().text);
        } while (match(TK::COMMA));
        expect(TK::RPAREN);
        return names;
    }

    /// VALUES (1, 'a'), (2, 'b') and MySQL's VALUES ROW(1, 'a'), ROW(2, 'b')
    SQLNode* parse_values_clause() {
        expect(TK::VALUES);
        auto* values = this->template create_node<ValuesClause>();
        do {
            (void)match(TK::ROW);
            expect(TK::LPAREN);
            std::vector<SQLNode*> row;
            do {
                row.push_back(parse_expression());
            } while (match(TK::COMMA));
            expect(TK::RPAREN);
            values->rows.push_back(std::move(row));
        } while (match(TK::COMMA));
        if (check(TK::ORDER) || check(TK::LIMIT) || check(TK::OFFSET) || check(TK::FETCH) || check(TK::UNION) ||
            check(TK::INTERSECT) || check(TK::EXCEPT)) {
            error("Unsupported clause after VALUES");
        }
        return values;
    }

    /// A SELECT, or VALUES
    SQLNode* parse_query_body() {
        return check(TK::VALUES) ? parse_values_clause() : parse_select();
    }

    /// WINDOW name AS (spec), name2 AS (spec)
    void parse_window_clause(SelectStmt* stmt) {
        if (!starts_window_clause()) return;
        (void)advance();
        do {
            std::string_view name = advance().text;
            expect(TK::AS);
            expect(TK::LPAREN);
            stmt->windows.push_back({name, parse_window_spec()});
        } while (match(TK::COMMA));
    }

    /// FOR UPDATE and its relatives. Anything else after FOR is left alone.
    void parse_lock_clause(SelectStmt* stmt) {
        if (!check(TK::FOR)) return;
        std::string_view mode;
        size_t words = 0;
        if (peek(1).type == TK::UPDATE) {
            mode = "UPDATE";
            words = 1;
        } else if (peek(1).type == TK::SHARE) {
            mode = "SHARE";
            words = 1;
        } else if (is_word(peek(1), "NO") && is_word(peek(2), "KEY") && peek(3).type == TK::UPDATE) {
            mode = "NO KEY UPDATE";
            words = 3;
        } else if (is_word(peek(1), "KEY") && peek(2).type == TK::SHARE) {
            mode = "KEY SHARE";
            words = 2;
        } else {
            return;
        }
        (void)advance();  // FOR
        for (size_t i = 0; i < words; ++i) (void)advance();
        stmt->lock_mode = mode;

        if (is_word(current(), "OF")) {
            (void)advance();
            do {
                if (!check(TK::IDENTIFIER)) error("Expected table name after OF");
                std::string name(advance().text);
                while (check(TK::DOT) && peek(1).type != TK::EOF_TOKEN) {
                    (void)advance();
                    name += "." + std::string(advance().text);
                }
                stmt->lock_of.push_back(this->arena().copy_source(name));
            } while (match(TK::COMMA));
        }
        if (match(TK::NOWAIT)) {
            stmt->lock_wait = "NOWAIT";
        } else if (check(TK::SKIP) && peek(1).type == TK::LOCKED) {
            (void)advance();
            (void)advance();
            stmt->lock_wait = "SKIP LOCKED";
        }
        if (check(TK::FOR)) {
            error("Only one locking clause is supported");
        }
    }

    /// Case-insensitive check of a token's text against an upper-case word.
    [[nodiscard]] static bool is_word(const auto& tok, std::string_view word) noexcept {
        if (tok.text.size() != word.size()) return false;
        for (size_t i = 0; i < word.size(); ++i) {
            char c = tok.text[i];
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            if (c != word[i]) return false;
        }
        return true;
    }

    [[nodiscard]] static bool is_grouping_construct(SQLNode* node) noexcept {
        return node && (node->type == SQLNodeKind::ROLLUP_CLAUSE || node->type == SQLNodeKind::CUBE_CLAUSE ||
                        node->type == SQLNodeKind::GROUPING_SETS);
    }

    /// One element of GROUP BY: ROLLUP (...), CUBE (...), GROUPING SETS (...) or an expression.
    SQLNode* parse_grouping_element() {
        if (is_word(current(), "ROLLUP") && peek(1).type == TK::LPAREN) {
            (void)advance();
            auto* rollup = this->template create_node<RollupClause>();
            rollup->expressions = parse_grouping_columns();
            return rollup;
        }
        if (is_word(current(), "CUBE") && peek(1).type == TK::LPAREN) {
            (void)advance();
            auto* cube = this->template create_node<CubeClause>();
            cube->expressions = parse_grouping_columns();
            return cube;
        }
        if (is_word(current(), "GROUPING") && is_word(peek(1), "SETS")) {
            (void)advance();
            (void)advance();
            expect(TK::LPAREN);
            auto* sets = this->template create_node<GroupingSets>();
            do {
                sets->sets.push_back(parse_grouping_set());
            } while (match(TK::COMMA));
            expect(TK::RPAREN);
            return sets;
        }
        return parse_expression();
    }

    /// The list inside ROLLUP (...) or CUBE (...): expressions, or (a, b) for a composite column.
    std::vector<SQLNode*> parse_grouping_columns() {
        expect(TK::LPAREN);
        std::vector<SQLNode*> cols;
        do {
            if (auto composite = try_parse_parenthesised_list(); composite && composite->size() != 1) {
                if (composite->empty()) {
                    error("() is only allowed inside GROUPING SETS");
                }
                cols.push_back(this->template create_node<GroupingSet>(std::move(*composite)));
            } else if (composite) {
                cols.push_back((*composite)[0]);
            } else {
                cols.push_back(parse_expression());
            }
        } while (match(TK::COMMA));
        expect(TK::RPAREN);
        return cols;
    }

    /// One set inside GROUPING SETS (...): (a, b), (), a bare expression, or a nested ROLLUP, CUBE or
    /// GROUPING SETS.
    std::vector<SQLNode*> parse_grouping_set() {
        if (auto list = try_parse_parenthesised_list()) {
            return std::move(*list);
        }
        return {parse_grouping_element()};
    }

    /// Parse "(e1, e2, ...)" or "()" when it stands alone as a grouping item, that is when it is
    /// followed by a comma or a closing parenthesis. Otherwise leave the position alone (it is a
    /// parenthesised expression such as (a + b) * 2) and return nothing.
    std::optional<std::vector<SQLNode*>> try_parse_parenthesised_list() {
        if (!check(TK::LPAREN)) return std::nullopt;
        const size_t start = pos_;
        try {
            (void)advance();
            std::vector<SQLNode*> exprs;
            if (!check(TK::RPAREN)) {
                do {
                    exprs.push_back(parse_expression());
                } while (match(TK::COMMA));
            }
            if (match(TK::RPAREN) && (check(TK::COMMA) || check(TK::RPAREN))) {
                return exprs;
            }
        } catch (const ParseError&) {
        }
        pos_ = start;
        return std::nullopt;
    }

    /// LIMIT, OFFSET and FETCH, in any order, each at most once. LIMIT and FETCH both set the limit,
    /// so only one of them may appear.
    void parse_row_limit(SelectStmt* stmt) {
        bool seen_limit = stmt->limit != nullptr, seen_offset = stmt->offset != nullptr;
        while (true) {
            if (check(TK::LIMIT)) {
                if (seen_limit) error("Only one LIMIT, FETCH or TOP is allowed");
                (void)advance();
                seen_limit = true;
                if (match(TK::ALL)) {
                    stmt->limit = nullptr;  // LIMIT ALL: no limit
                    continue;
                }
                SQLNode* first = parse_expression();
                if (match(TK::COMMA)) {
                    // MySQL LIMIT offset, count
                    if (seen_offset) error("Only one OFFSET is allowed");
                    seen_offset = true;
                    stmt->offset = first;
                    stmt->limit = parse_expression();
                } else {
                    stmt->limit = first;
                }
            } else if (check(TK::OFFSET)) {
                if (seen_offset) error("Only one OFFSET is allowed");
                (void)advance();
                seen_offset = true;
                stmt->offset = parse_expression();
                if (check(TK::ROW) || check(TK::ROWS)) (void)advance();
            } else if (check(TK::FETCH) && (check_word_at(1, TK::FIRST) || check_word_at(1, TK::NEXT))) {
                if (seen_limit) error("Only one LIMIT, FETCH or TOP is allowed");
                (void)advance();
                (void)advance();
                seen_limit = true;
                if (check(TK::ROW) || check(TK::ROWS)) {
                    stmt->limit = this->template create_node<Literal>("1");
                } else {
                    stmt->limit = parse_expression();
                }
                if (is_word(current(), "PERCENT")) {
                    (void)advance();
                    stmt->limit_percent = true;
                }
                if (!(match(TK::ROW) || match(TK::ROWS))) error("Expected ROW or ROWS after FETCH count");
                if (check(TK::WITH) && is_word(peek(1), "TIES")) {
                    (void)advance();
                    (void)advance();
                    stmt->limit_with_ties = true;
                } else if (!match(TK::ONLY)) {
                    error("Expected ONLY or WITH TIES after FETCH ... ROWS");
                }
            } else {
                break;
            }
        }
    }

    [[nodiscard]] bool check_word_at(size_t offset, TK type) const noexcept { return peek(offset).type == type; }

    /// Parse SELECT list (comma-separated expressions, possibly aliased)
    std::vector<SQLNode*> parse_select_list() {
        std::vector<SQLNode*> items;

        // Parse first item
        items.push_back(parse_select_item());

        // Parse remaining items (comma-separated)
        while (match(TK::COMMA)) {
            // Strict: disallow trailing comma before FROM
            if (check(TK::FROM)) {
                error("Unexpected trailing comma before FROM");
            }
            if (is_eof()) {
                error("Expected column after comma in SELECT list");
            }
            items.push_back(parse_select_item());
        }

        return items;
    }

    /// Parse single SELECT item (expression or expression AS alias)
    SQLNode* parse_select_item() {
        // Handle SELECT *
        if (this->check(TK::STAR)) {
            (void)this->advance();
            return this->template create_node<Star>();
        }

        auto expr = this->parse_expression();

        // Check for AS alias
        if (this->match(TK::AS)) {
            // Accept almost any token as an alias (SQL allows keywords as identifiers when used as aliases)
            // The only tokens we reject are structural ones like parentheses, commas, operators
            if (this->check(TK::LPAREN) || this->check(TK::RPAREN) || this->check(TK::COMMA) ||
                this->check(TK::SEMICOLON) || this->check(TK::EOF_TOKEN)) {
                this->error("Expected alias after AS");
            }
            auto alias_tok = this->advance();
            return this->template create_node<Alias>(expr, alias_tok.text);
        }

        return expr;
    }

    /// Parse table reference: [ONLY] [database.][schema.]table
    TableRef* parse_table_ref() {
        bool only = false;
        if (this->check(TK::ONLY) && this->peek(1).type == TK::IDENTIFIER) {
            (void)this->advance();
            only = true;
        }
        TableRef* ref = parse_table_ref_name();
        ref->only = only;
        return ref;
    }

    TableRef* parse_table_ref_name() {
        // SQL Server temporary tables: #table or ##table
        std::string_view prefix = "";
        if (this->check(TK::HASH)) {
            prefix = "#";
            (void)this->advance();
            // Check for ## (global temp table)
            if (this->check(TK::HASH)) {
                prefix = "##";
                (void)this->advance();
            }
        }

        // Accept identifiers or keywords as table names (SQL allows reserved words as identifiers when quoted)
        // Also accept TEMP, TEMPORARY, SETTINGS, and other common keywords that might appear in table names
        if (!this->check(TK::IDENTIFIER) && !this->check(TK::TABLE) && !this->check(TK::DUAL) &&
            !this->check(TK::TEMP) && !this->check(TK::TEMPORARY) && !this->check(TK::LEVEL) &&
            !this->check(TK::SETTINGS)) {
            // For SQL Server temp tables with # prefix, be more permissive
            if (prefix.empty()) {
                this->error("Expected table name");
            }
            // With prefix, allow any token as table name (will consume it anyway)
        }

        auto first = this->advance();
        std::string_view first_name = first.text;

        // Handle SQL Server temp tables where name might be tokenized as multiple tokens
        // If the next token is an identifier starting with underscore, concatenate
        // (e.g., "temp" + "_data" = "temp_data", "global" + "_temp" = "global_temp")
        if (!prefix.empty() && this->check(TK::IDENTIFIER)) {
            auto next_tok = this->current();
            if (!next_tok.text.empty() && next_tok.text[0] == '_') {
                // Concatenate: first_name + _xxx = first_name_xxx
                std::string combined = std::string(first_name) + std::string(next_tok.text);
                first_name = this->arena().copy_source(combined);
                (void)this->advance(); // Consume the _xxx part
            }
        }

        // Apply prefix if present
        if (!prefix.empty()) {
            std::string prefixed = std::string(prefix) + std::string(first_name);
            first_name = this->arena().copy_source(prefixed);
        }

        // Check for database.schema.table or database.table
        if (this->match(TK::DOT)) {
            // Allow keywords as identifiers in qualified names
            if (!this->check(TK::IDENTIFIER) && !this->check(TK::TABLE) && !this->check(TK::SCHEMA)) {
                this->error("Expected table name after '.'");
            }
            auto second = this->advance();
            std::string_view second_name = second.text;

            // Check for third part (database.schema.table)
            if (this->match(TK::DOT)) {
                if (!this->check(TK::IDENTIFIER) && !this->check(TK::TABLE)) {
                    this->error("Expected table name after second '.'");
                }
                auto third = this->advance();
                return this->template create_node<TableRef>(first_name, second_name, third.text);
            }

            return this->template create_node<TableRef>(first_name, second_name);
        }

        // Just a table name
        return this->template create_node<TableRef>(first_name);
    }

    /// Parse ORDER BY list
    std::vector<OrderByItem*> parse_order_by_list() {
        std::vector<OrderByItem*> items;

        // Parse at least one item
        items.push_back(parse_order_by_item());

        // Parse additional items (comma-separated)
        while (match(TK::COMMA)) {
            items.push_back(parse_order_by_item());
        }

        return items;
    }

    /// Parse single ORDER BY item (expression [ASC|DESC])
    OrderByItem* parse_order_by_item() {
        auto expr = this->parse_expression();

        bool ascending = true;
        if (this->match(TK::DESC)) {
            ascending = false;
        } else {
            // ASC is optional (default)
            (void)this->match(TK::ASC);  // Acknowledge nodiscard warning
        }

        // NULLS FIRST / NULLS LAST
        bool has_nulls = false;
        bool nulls_first = false;
        if (this->match(TK::NULLS)) {
            has_nulls = true;
            if (this->match(TK::FIRST)) {
                nulls_first = true;
            } else {
                this->expect(TK::LAST);
            }
        }

        auto* item = this->template create_node<OrderByItem>(expr, ascending, nulls_first);
        item->has_nulls = has_nulls;
        return item;
    }

    /// Parse CASE expression
    CaseExpr* parse_case_expression() {
        auto case_expr = this->template create_node<CaseExpr>();

        // CASE expr? (if present, this is a "simple" CASE)
        if (!check(TK::WHEN)) {
            case_expr->case_value = parse_expression();
        }

        // Parse WHEN clauses
        while (match(TK::WHEN)) {
            auto condition = parse_expression();
            expect(TK::THEN);
            auto result = parse_expression();
            case_expr->when_clauses.push_back({condition, result});
        }

        // ELSE clause (optional)
        if (match(TK::ELSE)) {
            case_expr->else_expr = parse_expression();
        }

        expect(TK::END);
        return case_expr;
    }

    /// Parse function call (already consumed function name and opening paren)
    SQLNode* parse_function_call(std::string_view func_name) {
        std::vector<SQLNode*> args;

        // Check for DISTINCT in aggregates: COUNT(DISTINCT col)
        bool distinct = match(TK::DISTINCT);

        // Special handling for COUNT(*), SUM(*), etc.
        if (match(TK::STAR)) {
            args.push_back(this->template create_node<Star>());
        } else if (!check(TK::RPAREN) && !check(TK::ORDER)) {
            do {
                args.push_back(parse_expression());
            } while (match(TK::COMMA));
        }

        // ORDER BY inside the call: string_agg(a, ',' ORDER BY b), and MySQL's GROUP_CONCAT(a ORDER BY b SEPARATOR ',')
        std::vector<SQLNode*> call_order_by;
        if (match(TK::ORDER)) {
            expect(TK::BY);
            for (auto* item : parse_order_by_list()) {
                call_order_by.push_back(item);
            }
        }
        SQLNode* separator = nullptr;
        if (is_word(current(), "SEPARATOR") && peek(1).type == TK::STRING) {
            (void)advance();
            separator = parse_primary();
        }

        expect(TK::RPAREN);

        // WITHIN GROUP (ORDER BY ...)
        std::vector<SQLNode*> within_group;
        if (is_word(current(), "WITHIN") && peek(1).type == TK::GROUP) {
            (void)advance();
            (void)advance();
            expect(TK::LPAREN);
            expect(TK::ORDER);
            expect(TK::BY);
            for (auto* item : parse_order_by_list()) {
                within_group.push_back(item);
            }
            expect(TK::RPAREN);
        }

        // FILTER (WHERE ...)
        SQLNode* filter = nullptr;
        if (is_word(current(), "FILTER") && peek(1).type == TK::LPAREN) {
            (void)advance();
            (void)advance();
            expect(TK::WHERE);
            filter = parse_expression();
            expect(TK::RPAREN);
        }

        // Window function: func(...) OVER (...)
        if (check(TK::OVER)) {
            if (!within_group.empty()) {
                error("WITHIN GROUP cannot be combined with OVER");
            }
            if (separator) error("SEPARATOR cannot be combined with OVER");
            auto* window = parse_window_function(func_name, args, filter);
            window->distinct = distinct;
            window->order_by = std::move(call_order_by);
            return window;
        }

        // Regular function call
        auto func = this->template create_node<FunctionCall>(func_name, args);
        func->distinct = distinct;
        func->order_by = std::move(call_order_by);
        func->separator = separator;
        func->filter = filter;
        func->within_group = std::move(within_group);
        return convert_json_function(func);
    }

    /// Parse window function (OVER clause): OVER (spec) or OVER name
    WindowFunction* parse_window_function(std::string_view func_name, std::vector<SQLNode*> args,
                                          SQLNode* filter = nullptr) {
        expect(TK::OVER);
        WindowSpec* window_spec = nullptr;
        bool named_only = false;
        if (match(TK::LPAREN)) {
            window_spec = parse_window_spec();
        } else {
            if (!check(TK::IDENTIFIER)) error("Expected ( or a window name after OVER");
            window_spec = this->template create_node<WindowSpec>();
            window_spec->base = advance().text;
            named_only = true;
        }

        auto window_func = this->template create_node<WindowFunction>(func_name, window_spec);
        window_func->args = args;
        window_func->filter = filter;
        window_func->named_only = named_only;
        return window_func;
    }

    /// The inside of a window specification, after the opening parenthesis and up to and including the
    /// closing one: [name] [PARTITION BY ...] [ORDER BY ...] [frame]
    WindowSpec* parse_window_spec() {
        auto window_spec = this->template create_node<WindowSpec>();

        // The name of a window this one extends
        if (check(TK::IDENTIFIER) && !is_word(current(), "GROUPS")) {
            window_spec->base = advance().text;
        }

        // PARTITION BY
        if (match(TK::PARTITION)) {
            expect(TK::BY);
            do {
                window_spec->partition_by.push_back(parse_expression());
            } while (match(TK::COMMA));
        }

        // ORDER BY
        if (match(TK::ORDER)) {
            expect(TK::BY);
            auto order_by_items = parse_order_by_list();
            // Convert OrderByItem* to SQLNode* for storage in WindowSpec
            for (auto* item : order_by_items) {
                window_spec->order_by.push_back(item);
            }
        }

        // Frame clause: ROWS/RANGE/GROUPS [BETWEEN ...]
        if (check(TK::ROWS) || check(TK::RANGE) || is_word(current(), "GROUPS")) {
            window_spec->frame = parse_frame_clause();
        }

        expect(TK::RPAREN);
        return window_spec;
    }

    /// Parse window frame clause: ROWS/RANGE [BETWEEN] ...
    FrameClause* parse_frame_clause() {
        // Frame type: ROWS or RANGE
        FrameType frame_type;
        if (match(TK::ROWS)) {
            frame_type = FrameType::ROWS;
        } else if (match(TK::RANGE)) {
            frame_type = FrameType::RANGE;
        } else if (is_word(current(), "GROUPS")) {
            (void)advance();
            frame_type = FrameType::GROUPS;
        } else {
            error("Expected ROWS, RANGE or GROUPS for window frame");
        }

        // BETWEEN start AND end
        if (match(TK::BETWEEN)) {
            auto [start_bound, start_offset] = parse_frame_bound();
            expect(TK::AND);
            auto [end_bound, end_offset] = parse_frame_bound();

            auto frame = this->template create_node<FrameClause>(frame_type, start_bound);
            frame->start_offset = start_offset;
            frame->end_bound = end_bound;
            frame->end_offset = end_offset;
            frame->between = true;
            return frame;
        } else {
            // Single boundary (implies BETWEEN start AND CURRENT ROW)
            auto [bound, offset] = parse_frame_bound();
            auto frame = this->template create_node<FrameClause>(frame_type, bound);
            frame->start_offset = offset;
            return frame;
        }
    }

    /// Parse frame boundary: UNBOUNDED PRECEDING | N PRECEDING | CURRENT ROW | N FOLLOWING | UNBOUNDED FOLLOWING
    std::pair<FrameBound, SQLNode*> parse_frame_bound() {
        if (match(TK::UNBOUNDED)) {
            if (match(TK::PRECEDING)) {
                return {FrameBound::UNBOUNDED_PRECEDING, nullptr};
            } else if (match(TK::FOLLOWING)) {
                return {FrameBound::UNBOUNDED_FOLLOWING, nullptr};
            } else {
                error("Expected PRECEDING or FOLLOWING after UNBOUNDED");
            }
        } else if (match(TK::CURRENT)) {
            expect(TK::ROW);
            return {FrameBound::CURRENT_ROW, nullptr};
        } else {
            // N PRECEDING or N FOLLOWING
            auto offset = parse_expression();
            if (match(TK::PRECEDING)) {
                return {FrameBound::PRECEDING, offset};
            } else if (match(TK::FOLLOWING)) {
                return {FrameBound::FOLLOWING, offset};
            } else {
                error("Expected PRECEDING or FOLLOWING after frame offset");
            }
        }
    }

    /// Parse WITH clause (CTEs - Common Table Expressions)
    WithClause* parse_with_clause() {
        expect(TK::WITH);
        auto with_clause = this->template create_node<WithClause>();

        // Check for RECURSIVE keyword
        if (check(TK::RECURSIVE)) {
            (void)advance();
            with_clause->recursive = true;
        }

        // Parse CTEs
        do {
            // Check for RECURSIVE before individual CTE (non-standard but some dialects support)
            if (match(TK::RECURSIVE)) {
                with_clause->recursive = true;
            }

            // CTE name
            if (!check(TK::IDENTIFIER)) {
                error("Expected CTE name");
            }
            std::string_view cte_name = advance().text;

            // Optional column list: (col1, col2, ...)
            std::vector<std::string_view> columns;
            if (match(TK::LPAREN)) {
                columns = parse_column_names_after_paren();
            }

            expect(TK::AS);
            expect(TK::LPAREN);
            auto query = parse_query_body();
            expect(TK::RPAREN);

            auto cte = this->template create_node<CTE>(cte_name, query);
            cte->columns = std::move(columns);

            with_clause->ctes.push_back(cte);
        } while (match(TK::COMMA));

        return with_clause;
    }

    /// Parse FROM clause with JOINs
    SQLNode* parse_from_clause() {
        auto table = parse_table_or_subquery();

        // Handle comma-separated tables (old-style implicit CROSS JOIN) and explicit JOINs
        while (check(TK::COMMA) || check(TK::JOIN) || check(TK::INNER) || check(TK::LEFT) ||
               check(TK::RIGHT) || check(TK::FULL) || check(TK::CROSS) || check(TK::OUTER) ||
               check(TK::NATURAL) || check(TK::ASOF)) {

            // Comma-separated tables are implicit CROSS JOINs
            if (match(TK::COMMA)) {
                auto right_table = parse_table_or_subquery();
                table = this->template create_node<JoinClause>(JoinType::CROSS, table, right_table, nullptr);
                continue;
            }

            // Explicit JOIN syntax
            JoinType join_type = JoinType::INNER;
            bool saw_apply = false;
            const bool natural = match(TK::NATURAL);
            const bool asof = match(TK::ASOF);

            if (match(TK::INNER)) {
                expect(TK::JOIN);
            } else if (match(TK::LEFT)) {
                join_type = JoinType::LEFT;
                (void)match(TK::OUTER);  // OUTER is optional
                expect(TK::JOIN);
            } else if (match(TK::RIGHT)) {
                join_type = JoinType::RIGHT;
                (void)match(TK::OUTER);
                expect(TK::JOIN);
            } else if (match(TK::FULL)) {
                join_type = JoinType::FULL;
                (void)match(TK::OUTER);
                expect(TK::JOIN);
            } else if (match(TK::CROSS)) {
                join_type = JoinType::CROSS;
                // SQL Server: CROSS APPLY instead of CROSS JOIN
                if (match(TK::APPLY)) {
                    saw_apply = true;
                } else {
                    expect(TK::JOIN);
                }
            } else if (match(TK::OUTER)) {
                // SQL Server: OUTER APPLY (or standalone OUTER JOIN which is non-standard)
                if (match(TK::APPLY)) {
                    join_type = JoinType::LEFT;  // OUTER APPLY is like LEFT JOIN LATERAL
                    saw_apply = true;
                } else {
                    // Standalone OUTER JOIN (treat as LEFT OUTER JOIN)
                    join_type = JoinType::LEFT;
                    expect(TK::JOIN);
                }
            } else {
                (void)match(TK::JOIN);
            }

            if (natural && (join_type == JoinType::CROSS || saw_apply)) {
                error("NATURAL cannot be combined with CROSS JOIN or APPLY");
            }
            if (asof && (natural || saw_apply || join_type == JoinType::CROSS)) {
                error("ASOF JOIN cannot be combined with NATURAL, CROSS or APPLY");
            }

            auto right_table = parse_table_or_subquery();

            // Wrap in LATERAL node if we saw APPLY keyword
            if (saw_apply) {
                auto* lateral_node = this->template create_node<LateralJoin>(right_table);
                lateral_node->apply = true;
                right_table = lateral_node;
            }

            SQLNode* condition = nullptr;
            SQLNode* match_condition = nullptr;
            std::vector<std::string_view> using_columns;
            if (asof && is_word(current(), "MATCH_CONDITION") && peek(1).type == TK::LPAREN) {
                (void)advance();
                (void)advance();
                match_condition = parse_expression();
                expect(TK::RPAREN);
            }
            if (match(TK::ON)) {
                if (natural) error("NATURAL JOIN cannot have an ON condition");
                condition = parse_expression();
            } else if (match(TK::USING)) {
                if (natural) error("NATURAL JOIN cannot have a USING list");
                using_columns = parse_identifier_list();
            }

            auto* join = this->template create_node<JoinClause>(join_type, table, right_table, condition);
            join->using_columns = std::move(using_columns);
            join->natural = natural;
            join->asof = asof;
            join->match_condition = match_condition;
            table = join;
        }

        return table;
    }

    /// Parenthesised list of names: (a, b, c)
    std::vector<std::string_view> parse_identifier_list() {
        std::vector<std::string_view> names;
        expect(TK::LPAREN);
        do {
            if (check(TK::LPAREN) || check(TK::RPAREN) || check(TK::COMMA) || check(TK::SEMICOLON) || is_eof()) {
                error("Expected a name in the list");
            }
            names.push_back(advance().text);
        } while (match(TK::COMMA));
        expect(TK::RPAREN);
        return names;
    }

    /// Parse table reference or subquery in FROM clause
    SQLNode* parse_table_or_subquery() {
        SQLNode* table = parse_table_primary();
        while (check(TK::PIVOT) || check(TK::UNPIVOT)) {
            table = check(TK::PIVOT) ? parse_pivot(table) : parse_unpivot(table);
        }
        return table;
    }

    /// An optional [AS] name after PIVOT (...), with an optional column list
    void parse_pivot_alias(std::string_view& alias, std::vector<std::string_view>& columns) {
        if (match(TK::AS)) {
            if (this->is_eof() || check(TK::LPAREN) || check(TK::RPAREN) || check(TK::COMMA) || check(TK::SEMICOLON)) {
                error("Expected alias after AS");
            }
            alias = advance().text;
        } else if (check(TK::IDENTIFIER) && !starts_window_clause() && !starts_start_with()) {
            alias = advance().text;
        }
        if (!alias.empty() && check(TK::LPAREN)) columns = parse_identifier_list();
    }

    /// [AS] name after an expression in a PIVOT list
    std::string_view parse_pivot_item_alias() {
        if (match(TK::AS)) return advance().text;
        if (check(TK::IDENTIFIER) && !is_word(current(), "FOR")) return advance().text;
        return {};
    }

    /// A name inside PIVOT or UNPIVOT: a plain or quoted word, or SQL Server's [name] (one word only)
    std::string_view parse_pivot_name() {
        if (match(TK::LBRACKET)) {
            if (this->is_eof() || peek(1).type != TK::RBRACKET) error("Expected a single name inside [ ]");
            std::string name = "[" + std::string(advance().text) + "]";
            (void)advance();
            return this->arena().copy_source(name);
        }
        return advance().text;
    }

    SQLNode* parse_pivot(SQLNode* table) {
        (void)advance();  // PIVOT
        auto* pivot = this->template create_node<PivotClause>();
        pivot->table_expr = table;
        expect(TK::LPAREN);
        do {
            PivotItem agg;
            agg.expr = parse_expression();
            agg.alias = parse_pivot_item_alias();
            pivot->aggregates.push_back(agg);
        } while (match(TK::COMMA));
        expect(TK::FOR);
        pivot->pivot_column = parse_primary();
        expect(TK::IN);
        expect(TK::LPAREN);
        do {
            PivotItem val;
            if (check(TK::LBRACKET)) {
                val.expr = this->template create_node<Column>(parse_pivot_name());
            } else {
                val.expr = parse_expression();
            }
            val.alias = parse_pivot_item_alias();
            pivot->pivot_values.push_back(val);
        } while (match(TK::COMMA));
        expect(TK::RPAREN);
        expect(TK::RPAREN);
        parse_pivot_alias(pivot->alias, pivot->alias_columns);
        return pivot;
    }

    SQLNode* parse_unpivot(SQLNode* table) {
        (void)advance();  // UNPIVOT
        auto* unpivot = this->template create_node<UnpivotClause>();
        unpivot->table_expr = table;
        if (is_word(current(), "INCLUDE") || is_word(current(), "EXCLUDE")) {
            unpivot->nulls = is_word(current(), "INCLUDE") ? 1 : 2;
            (void)advance();
            if (!is_word(current(), "NULLS")) error("Expected NULLS after INCLUDE or EXCLUDE");
            (void)advance();
        }
        expect(TK::LPAREN);
        unpivot->value_column = parse_pivot_name();
        expect(TK::FOR);
        unpivot->name_column = parse_pivot_name();
        expect(TK::IN);
        expect(TK::LPAREN);
        do {
            unpivot->unpivot_columns.push_back(parse_pivot_name());
            unpivot->unpivot_aliases.push_back(parse_pivot_item_alias());
        } while (match(TK::COMMA));
        expect(TK::RPAREN);
        expect(TK::RPAREN);
        parse_pivot_alias(unpivot->alias, unpivot->alias_columns);
        return unpivot;
    }

    SQLNode* parse_table_primary() {
        // LATERAL join (PostgreSQL, Oracle 12c+)
        if (match(TK::LATERAL)) {
            SQLNode* lateral_expr = nullptr;

            // LATERAL (SELECT ...) or LATERAL function_name(...) or LATERAL UNNEST(...)
            if (match(TK::LPAREN)) {
                if (check(TK::SELECT) || check(TK::WITH)) {
                    lateral_expr = parse_select();
                } else {
                    error("Expected SELECT after LATERAL (");
                }
                expect(TK::RPAREN);
            } else if (check(TK::IDENTIFIER) || check(TK::UNNEST) || check(TK::GENERATE_SERIES)) {
                // LATERAL function_call(...) including table-valued functions that are keywords
                lateral_expr = parse_expression();
            }

            // Optional alias
            std::string_view alias = "";
            if (match(TK::AS)) {
                if (check(TK::LPAREN) || check(TK::RPAREN) || check(TK::COMMA) ||
                    check(TK::SEMICOLON) || check(TK::EOF_TOKEN)) {
                    error("Expected alias after AS");
                }
                alias = advance().text;
            } else if (check(TK::IDENTIFIER)) {
                // Check if this is actually an alias or a SQL keyword
                std::string_view next_word = current().text;
                if (next_word != "WHERE" && next_word != "ORDER" && next_word != "GROUP" &&
                    next_word != "HAVING" && next_word != "LIMIT" && next_word != "UNION" &&
                    next_word != "INTERSECT" && next_word != "EXCEPT" && next_word != "JOIN" &&
                    next_word != "INNER" && next_word != "LEFT" && next_word != "RIGHT" &&
                    next_word != "FULL" && next_word != "CROSS" && next_word != "LATERAL") {
                    alias = advance().text;
                }
            }

            // Column list after alias: alias(col1, col2, ...)
            std::vector<std::string_view> alias_columns;
            if (check(TK::LPAREN)) {
                alias_columns = parse_identifier_list();
            }

            // A subquery keeps its parentheses and its alias, a function keeps its alias
            if (lateral_expr && (lateral_expr->type == SQLNodeKind::SELECT_STMT ||
                                 lateral_expr->type == SQLNodeKind::UNION_STMT ||
                                 lateral_expr->type == SQLNodeKind::WITH_CLAUSE)) {
                auto* subquery = this->template create_node<SubqueryExpr>(lateral_expr, alias);
                subquery->alias_columns = std::move(alias_columns);
                lateral_expr = subquery;
            } else if (!alias.empty()) {
                auto* aliased = this->template create_node<Alias>(lateral_expr, alias);
                aliased->columns = std::move(alias_columns);
                lateral_expr = aliased;
            }
            auto lateral_node = this->template create_node<LateralJoin>(lateral_expr);
            return lateral_node;
        }

        // Subquery: (SELECT ...) AS alias
        if (match(TK::LPAREN)) {
            if (check(TK::SELECT) || check(TK::WITH) || check(TK::VALUES)) {
                auto select = parse_query_body();
                expect(TK::RPAREN);

                // Check for optional alias after subquery
                std::string_view alias;
                if (match(TK::AS)) {
                    if (check(TK::LPAREN) || check(TK::RPAREN) || check(TK::COMMA) ||
                        check(TK::SEMICOLON) || check(TK::EOF_TOKEN)) {
                        error("Expected alias after AS");
                    }
                    alias = advance().text;
                } else if (check(TK::IDENTIFIER) && !starts_window_clause() && !starts_start_with()) {
                    // Alias without AS keyword
                    alias = advance().text;
                }

                auto* subquery = this->template create_node<SubqueryExpr>(select, alias);
                if (!alias.empty() && check(TK::LPAREN)) {
                    subquery->alias_columns = parse_identifier_list();
                }
                return subquery;
            }
            error("Expected SELECT subquery after '('");
        }

        // Check if this is a table-valued function: function_name(...)
        // by looking ahead for IDENTIFIER( or function_keyword(
        // Many table-valued functions like generate_series, unnest are keywords
        bool is_function_call = (pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TK::LPAREN) &&
                                (check(TK::IDENTIFIER) || check(TK::GENERATE_SERIES) || check(TK::UNNEST));

        if (is_function_call) {
            // This is a function call in FROM clause (table-valued function)
            auto func_expr = parse_expression();  // This will parse the function call

            // Optional alias, with an optional column list: g, AS g, AS g(x, y)
            std::string_view alias = "";
            if (match(TK::AS)) {
                if (check(TK::IDENTIFIER)) {
                    alias = advance().text;
                }
            } else if (check(TK::IDENTIFIER) && !starts_window_clause() && !starts_start_with()) {
                // Alias without AS
                std::string_view next_word = current().text;
                // Make sure this isn't a keyword
                if (next_word != "WHERE" && next_word != "ORDER" && next_word != "GROUP" &&
                    next_word != "HAVING" && next_word != "LIMIT" && next_word != "UNION" &&
                    next_word != "INTERSECT" && next_word != "EXCEPT" && next_word != "JOIN" &&
                    next_word != "INNER" && next_word != "LEFT" && next_word != "RIGHT" &&
                    next_word != "FULL" && next_word != "CROSS") {
                    alias = advance().text;
                }
            }

            // A table-valued function keeps its alias and column names
            if (!alias.empty()) {
                auto* aliased = this->template create_node<Alias>(func_expr, alias);
                aliased->table_alias = true;
                if (check(TK::LPAREN)) {
                    aliased->columns = parse_identifier_list();
                }
                return aliased;
            }
            return func_expr;
        }

        // Regular table reference
        auto table = parse_table_ref();

        // FOR SYSTEM_TIME AS OF expr
        auto parse_system_time = [&]() {
            if (check(TK::FOR) && peek_word(1, "SYSTEM_TIME") && peek_word(2, "AS") && peek_word(3, "OF")) {
                for (int i = 0; i < 4; ++i) (void)advance();
                table->system_time = parse_expression();
            }
        };
        parse_system_time();

        // Check for optional alias: table_name AS alias or table_name alias
        if (match(TK::AS)) {
            if (check(TK::LPAREN) || check(TK::RPAREN) || check(TK::COMMA) ||
                check(TK::SEMICOLON) || check(TK::EOF_TOKEN)) {
                error("Expected alias after AS");
            }
            table->alias = advance().text;
        } else if (check(TK::IDENTIFIER) && !starts_window_clause() && !starts_match_condition() && !starts_start_with()) {
            // Check if this identifier is actually an alias (not a keyword like TABLESAMPLE or JOIN)
            std::string_view next_word = current().text;
            if (next_word != "TABLESAMPLE" && next_word != "tablesample" &&
                next_word != "JOIN" && next_word != "INNER" && next_word != "LEFT" &&
                next_word != "RIGHT" && next_word != "FULL" && next_word != "CROSS" &&
                next_word != "WHERE" && next_word != "ORDER" && next_word != "GROUP" &&
                next_word != "HAVING" && next_word != "LIMIT" && next_word != "OFFSET" &&
                next_word != "UNION" && next_word != "INTERSECT" && next_word != "EXCEPT") {
                // This is an alias without AS
                table->alias = advance().text;
            }
        }

        if (!table->system_time) parse_system_time();

        // SQL Server table hints: WITH (NOLOCK, INDEX (i))
        if (check(TK::WITH) && peek(1).type == TK::LPAREN) {
            (void)advance();
            (void)advance();
            const size_t hint_start = this->pos_;
            int depth = 1;
            while (!is_eof() && !check(TK::SEMICOLON)) {
                if (check(TK::LPAREN)) ++depth;
                else if (check(TK::RPAREN) && --depth == 0) break;
                (void)advance();
            }
            if (this->pos_ == hint_start || !check(TK::RPAREN)) error("Expected a table hint");
            table->hints = text_between(hint_start, this->pos_);
            expect(TK::RPAREN);
        }

        // TABLESAMPLE [method] (percent) [REPEATABLE (seed)]
        if (match(TK::TABLESAMPLE)) {
            std::string_view method_name;
            SampleMethod method = SampleMethod::BERNOULLI;
            if (!check(TK::LPAREN)) {
                method_name = advance().text;
                if (method_name == "SYSTEM" || method_name == "system") {
                    method = SampleMethod::SYSTEM;
                }
            }
            expect(TK::LPAREN);
            auto percent = parse_expression();
            expect(TK::RPAREN);

            auto* sample = this->template create_node<Tablesample>(method, percent);
            sample->method_name = method_name;
            sample->table = table;
            if (match(TK::REPEATABLE)) {
                expect(TK::LPAREN);
                sample->seed = parse_expression();
                expect(TK::RPAREN);
            }
            return sample;
        }

        return table;
    }

    /// Parse set operation (UNION, INTERSECT, EXCEPT)
    SQLNode* parse_set_operation(SelectStmt* left) {
        bool all = false;
        SQLNode* result = nullptr;

        if (match(TK::UNION)) {
            all = match(TK::ALL);
            auto right = static_cast<SelectStmt*>(parse_select());
            result = this->template create_node<UnionStmt>(left, right, all);
        } else if (match(TK::INTERSECT)) {
            all = match(TK::ALL);
            auto right = static_cast<SelectStmt*>(parse_select());
            result = this->template create_node<IntersectStmt>(left, right, all);
        } else if (match(TK::EXCEPT)) {
            all = match(TK::ALL);
            auto right = static_cast<SelectStmt*>(parse_select());
            result = this->template create_node<ExceptStmt>(left, right, all);
        } else {
            error("Expected UNION, INTERSECT, or EXCEPT");
        }

        return result;
    }

    /// SQL Server: OUTPUT INSERTED.a, DELETED.b [INTO @table_var | table [(columns)]]
    void parse_output_clause(std::vector<SQLNode*>& output, OutputInto& into) {
        if (!match(TK::OUTPUT)) return;
        output = parse_select_list();
        if (match(TK::INTO)) {
            if (check(TK::PARAMETER)) {
                into.variable = advance().text;
            } else {
                into.table = parse_table_ref();
            }
            if (check(TK::LPAREN)) into.columns = parse_identifier_list();
        }
    }

    /// Parse INSERT statement
    InsertStmt* parse_insert() {
        auto stmt = this->template create_node<InsertStmt>();
        expect(TK::INSERT);
        expect(TK::INTO);

        // Table name
        stmt->table = parse_table_ref();

        // Optional column list: (col1, col2, ...)
        if (match(TK::LPAREN)) {
            stmt->columns = parse_column_names_after_paren();
        }

        parse_output_clause(stmt->output, stmt->output_into);

        // VALUES or SELECT
        if (check(TK::SELECT) || check(TK::WITH)) {
            stmt->select_query = static_cast<SelectStmt*>(parse_select());
        } else {
            expect(TK::VALUES);
            // Parse value rows: VALUES (val1, val2), (val3, val4), ...
            do {
                expect(TK::LPAREN);
                std::vector<SQLNode*> row;
                do {
                    row.push_back(parse_expression());
                } while (match(TK::COMMA));
                expect(TK::RPAREN);
                stmt->values.push_back(row);
            } while (match(TK::COMMA));
        }

        if (check(TK::ON) && is_word(peek(1), "CONFLICT")) {
            parse_on_conflict(stmt);
        }
        if (match(TK::RETURNING)) {
            stmt->returning = parse_select_list();
        }

        return stmt;
    }

    /// ON CONFLICT [(a, b) [WHERE ...] | ON CONSTRAINT name] DO NOTHING | DO UPDATE SET a = x, ... [WHERE ...]
    void parse_on_conflict(InsertStmt* stmt) {
        (void)advance();  // ON
        (void)advance();  // CONFLICT
        stmt->on_conflict = true;
        if (check(TK::LPAREN)) {
            stmt->conflict_columns = parse_identifier_list();
            if (match(TK::WHERE)) {
                stmt->conflict_target_where = parse_expression();
            }
        } else if (match(TK::ON)) {
            if (!is_word(current(), "CONSTRAINT")) error("Expected CONSTRAINT after ON");
            (void)advance();
            stmt->conflict_constraint = advance().text;
        }
        expect(TK::DO);
        if (is_word(current(), "NOTHING")) {
            (void)advance();
            stmt->conflict_do_nothing = true;
            return;
        }
        expect(TK::UPDATE);
        expect(TK::SET);
        do {
            if (!check(TK::IDENTIFIER)) {
                error("Expected column name in DO UPDATE SET");
            }
            std::string_view column = advance().text;
            expect(TK::EQ);
            stmt->conflict_assignments.push_back({column, parse_expression()});
        } while (match(TK::COMMA));
        if (match(TK::WHERE)) {
            stmt->conflict_where = parse_expression();
        }
    }

    /// Parse UPDATE statement
    UpdateStmt* parse_update() {
        auto stmt = this->template create_node<UpdateStmt>();
        expect(TK::UPDATE);

        // Table name
        stmt->table = parse_table_ref();

        // SET clause
        expect(TK::SET);
        do {
            if (!check(TK::IDENTIFIER)) {
                error("Expected column name in SET clause");
            }
            std::string_view column = advance().text;  // Store string_view directly
            expect(TK::EQ);
            SQLNode* value = parse_expression();
            stmt->assignments.push_back({column, value});
        } while (match(TK::COMMA));

        parse_output_clause(stmt->output, stmt->output_into);

        // Optional FROM clause (PostgreSQL extension)
        if (match(TK::FROM)) {
            stmt->from = parse_from_clause();
        }

        // WHERE clause
        if (match(TK::WHERE)) {
            stmt->where = parse_expression();
        }

        if (match(TK::RETURNING)) {
            stmt->returning = parse_select_list();
        }

        return stmt;
    }

    /// Parse DELETE statement
    DeleteStmt* parse_delete() {
        auto stmt = this->template create_node<DeleteStmt>();
        expect(TK::DELETE);
        expect(TK::FROM);

        // Table name
        stmt->table = parse_table_ref();

        parse_output_clause(stmt->output, stmt->output_into);

        // Optional USING clause (PostgreSQL)
        if (match(TK::USING)) {
            stmt->using_clause = parse_from_clause();
        }

        // WHERE clause
        if (match(TK::WHERE)) {
            stmt->where = parse_expression();
        }

        if (match(TK::RETURNING)) {
            stmt->returning = parse_select_list();
        }

        return stmt;
    }

    /// MERGE INTO t [AS] a USING (table | subquery) [AS] b ON cond  and any number of
    /// WHEN [NOT] MATCHED [BY TARGET | BY SOURCE] [AND cond] THEN UPDATE SET ... | DELETE | INSERT [(cols)] VALUES (...)
    MergeStmt* parse_merge() {
        auto stmt = this->template create_node<MergeStmt>();
        expect(TK::MERGE);
        (void)match(TK::INTO);

        stmt->target = parse_table_ref();
        if (match(TK::AS)) {
            stmt->target->alias = advance().text;
        } else if (check(TK::IDENTIFIER)) {
            stmt->target->alias = advance().text;
        }

        expect(TK::USING);
        stmt->source = parse_table_or_subquery();

        expect(TK::ON);
        stmt->on_condition = parse_expression();

        while (check(TK::WHEN)) {
            (void)advance();
            MergeWhen when;
            if (match(TK::MATCHED)) {
                when.kind = MergeWhen::Kind::MATCHED;
            } else {
                expect(TK::NOT);
                expect(TK::MATCHED);
                when.kind = MergeWhen::Kind::NOT_MATCHED;
                if (match(TK::BY)) {
                    if (is_word(current(), "SOURCE")) {
                        (void)advance();
                        when.kind = MergeWhen::Kind::NOT_MATCHED_BY_SOURCE;
                    } else if (is_word(current(), "TARGET")) {
                        (void)advance();
                        when.by_target_written = true;
                    } else {
                        error("Expected SOURCE or TARGET after BY");
                    }
                }
            }
            if (match(TK::AND)) when.condition = parse_expression();
            expect(TK::THEN);

            if (check(TK::UPDATE) && when.kind != MergeWhen::Kind::NOT_MATCHED) {
                (void)advance();
                expect(TK::SET);
                when.action = MergeWhen::Action::UPDATE;
                do {
                    if (!at_name()) error("Expected column name");
                    std::string_view col = advance().text;
                    // t.value: the table in front of the column is dropped, the column is in the target
                    while (match(TK::DOT)) {
                        if (!at_name()) error("Expected column name after '.'");
                        col = advance().text;
                    }
                    expect(TK::EQ);
                    when.assignments.push_back({col, parse_expression()});
                } while (match(TK::COMMA));
            } else if (check(TK::DELETE) && when.kind != MergeWhen::Kind::NOT_MATCHED) {
                (void)advance();
                when.action = MergeWhen::Action::DELETE;
            } else if (check(TK::INSERT) && when.kind == MergeWhen::Kind::NOT_MATCHED) {
                (void)advance();
                when.action = MergeWhen::Action::INSERT;
                if (match(TK::LPAREN)) when.insert_columns = parse_column_names_after_paren();
                expect(TK::VALUES);
                expect(TK::LPAREN);
                do {
                    when.insert_values.push_back(parse_expression());
                } while (match(TK::COMMA));
                expect(TK::RPAREN);
            } else {
                error("Expected UPDATE SET, DELETE or INSERT after THEN");
            }
            stmt->whens.push_back(std::move(when));
        }
        if (stmt->whens.empty()) error("Expected WHEN in MERGE");

        parse_output_clause(stmt->output, stmt->output_into);
        return stmt;
    }

    // ========================================================================
    // DDL helpers
    // ========================================================================

    [[nodiscard]] bool cur_word(std::string_view w) const noexcept { return !is_eof() && is_word(current(), w); }
    [[nodiscard]] bool peek_word(size_t n, std::string_view w) const noexcept { return is_word(peek(n), w); }

    /// A word that can be a name: a plain word, a "quoted" or [quoted] name, a #temp name
    [[nodiscard]] static bool name_like(const TokenType& t) noexcept {
        if (t.text.empty() || t.type == TK::STRING || t.text == "[]") return false;
        const unsigned char c = static_cast<unsigned char>(t.text[0]);
        return std::isalpha(c) || c == '_' || c == '"' || c == '`' || c == '[' || c == '#' || c == '@';
    }

    /// IF NOT EXISTS (true when it was there)
    bool match_if_not_exists() {
        if (cur_word("IF") && peek_word(1, "NOT") && peek_word(2, "EXISTS")) {
            for (int i = 0; i < 3; ++i) (void)advance();
            return true;
        }
        return false;
    }

    /// IF EXISTS (true when it was there)
    bool match_if_exists() {
        if (cur_word("IF") && peek_word(1, "EXISTS")) {
            (void)advance();
            (void)advance();
            return true;
        }
        return false;
    }

    /// MySQL index lines inside CREATE TABLE: KEY name (cols), INDEX (cols). A column can be called key or index:
    /// key VARCHAR(10) is a column, because VARCHAR is a type.
    [[nodiscard]] bool at_mysql_index_definition() const noexcept {
        if (!(cur_word("KEY") || cur_word("INDEX"))) return false;
        if (peek(1).type == TK::LPAREN) return true;
        if (!name_like(peek(1)) || peek(2).type != TK::LPAREN) return false;
        static constexpr std::string_view types[] = {"INT", "INTEGER", "BIGINT", "SMALLINT", "TINYINT", "MEDIUMINT", "TEXT",
            "VARCHAR", "CHAR", "CHARACTER", "BOOLEAN", "BOOL", "DATE", "TIME", "TIMESTAMP", "DATETIME", "DOUBLE", "FLOAT",
            "REAL", "DECIMAL", "NUMERIC", "NUMBER", "BLOB", "JSON", "UUID", "BINARY", "VARBINARY", "BIT", "ENUM", "STRING",
            "NVARCHAR", "NCHAR", "VARCHAR2", "DEC", "YEAR", "SET", "VECTOR"};
        for (auto t : types) if (peek_word(1, t)) return false;
        return true;
    }

    /// The source text from the token at index from up to and including the token before index to
    [[nodiscard]] std::string_view text_between(size_t from, size_t to) const {
        const auto& a = this->tokens_[from];
        const auto& b = this->tokens_[to - 1];
        return std::string_view(a.text.data(), static_cast<size_t>(b.text.data() + b.text.size() - a.text.data()));
    }

    /// The rest of a list item (up to the next comma or closing parenthesis) is not read
    void skip_item_unread(SQLNode* owner) {
        if (is_eof() || check(TK::COMMA) || check(TK::RPAREN) || check(TK::SEMICOLON)) return;
        const size_t start = this->pos_;
        int depth = 0;
        while (!is_eof() && !check(TK::SEMICOLON)) {
            if (depth == 0 && (check(TK::COMMA) || check(TK::RPAREN))) break;
            if (check(TK::LPAREN)) ++depth;
            else if (check(TK::RPAREN)) --depth;
            (void)advance();
        }
        mark_statement_unread(owner, start);
    }

    [[nodiscard]] static std::string upper_word(std::string_view w) {
        std::string s(w);
        for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return s;
    }

    /// A word that starts a column constraint, so it cannot be a type name
    [[nodiscard]] bool at_constraint_word() const noexcept {
        static constexpr std::string_view words[] = {"CONSTRAINT", "NOT", "NULL", "DEFAULT", "PRIMARY", "UNIQUE", "CHECK",
            "REFERENCES", "COLLATE", "GENERATED", "AS", "AUTO_INCREMENT", "AUTOINCREMENT", "COMMENT", "IDENTITY",
            "DISTKEY", "SORTKEY", "ON"};
        for (auto w : words) if (is_word(current(), w)) return true;
        return false;
    }

    /// A type: INT, VARCHAR(10), DOUBLE PRECISION, TIMESTAMP(3) WITH TIME ZONE, INT[], INT UNSIGNED, ARRAY<INT64>.
    /// Returns an empty type when the current word is not a type (SQLite columns can have none).
    TypeSpec parse_type_spec(SQLNode* owner) {
        (void)owner;
        TypeSpec t;
        t.source = dialect_;
        if (is_eof() || !name_like(current()) || at_constraint_word()) return t;
        auto read_name = [&]() {
            const size_t s = this->pos_;
            (void)advance();
            while (check(TK::DOT) && name_like(peek(1))) {
                (void)advance();
                (void)advance();
            }
            std::string_view text = text_between(s, this->pos_);
            // [int] is the type int
            if (text.size() > 2 && text.front() == '[' && text.back() == ']' && text.find('.') == std::string_view::npos) {
                bool plain = true;
                for (size_t i = 1; i + 1 < text.size(); ++i) {
                    const unsigned char c = static_cast<unsigned char>(text[i]);
                    plain = plain && (std::isalnum(c) || c == '_');
                }
                if (plain) text = text.substr(1, text.size() - 2);
            }
            return text;
        };
        t.words.push_back(read_name());
        const std::string first = upper_word(t.words[0]);
        if (first == "DOUBLE" && cur_word("PRECISION")) {
            t.words.push_back(advance().text);
        } else if ((first == "CHARACTER" || first == "CHAR" || first == "NCHAR" || first == "BIT") && cur_word("VARYING")) {
            t.words.push_back(advance().text);
        } else if (first == "NATIONAL" && (cur_word("CHARACTER") || cur_word("CHAR"))) {
            t.words.push_back(advance().text);
            if (cur_word("VARYING")) t.words.push_back(advance().text);
        }
        if (check(TK::LPAREN)) {
            (void)advance();
            while (true) {
                const size_t s = this->pos_;
                int depth = 0;
                while (!is_eof()) {
                    if (check(TK::LPAREN)) ++depth;
                    else if (check(TK::RPAREN)) {
                        if (depth == 0) break;
                        --depth;
                    } else if (check(TK::COMMA) && depth == 0) break;
                    (void)advance();
                }
                if (this->pos_ == s) error("Expected a type argument");
                t.args.push_back(text_between(s, this->pos_));
                if (!match(TK::COMMA)) break;
            }
            expect(TK::RPAREN);
        }
        if (cur_word("WITH") && (peek_word(1, "TIME") || (peek_word(1, "LOCAL") && peek_word(2, "TIME")))) {
            (void)advance();
            t.time_zone = 1;
            if (cur_word("LOCAL")) {
                (void)advance();
                t.time_zone = 3;
            }
            (void)advance();
            if (!cur_word("ZONE")) error("Expected ZONE");
            (void)advance();
        } else if (cur_word("WITHOUT") && peek_word(1, "TIME")) {
            (void)advance();
            (void)advance();
            if (!cur_word("ZONE")) error("Expected ZONE");
            (void)advance();
            t.time_zone = 2;
        }
        if (check(TK::LT)) {
            (void)advance();
            const char* begin = current().text.data();
            int depth = 1;
            const char* end = nullptr;
            while (!is_eof() && !check(TK::SEMICOLON)) {
                const auto& tok = current();
                if (tok.text == "<") ++depth;
                else if (tok.text == ">" || tok.text == ">>") {
                    depth -= static_cast<int>(tok.text.size());
                    if (depth <= 0) {
                        end = tok.text.data() + tok.text.size() - 1;
                        (void)advance();
                        break;
                    }
                }
                (void)advance();
            }
            if (!end || depth != 0) error("Expected > to close the type arguments");
            t.has_angle = true;
            t.angle_args = std::string_view(begin, static_cast<size_t>(end - begin));
        }
        {
            const size_t s = this->pos_;
            bool any = false;
            while (true) {
                if (!is_eof() && current().text == "[]") {
                    (void)advance();
                    any = true;
                } else if (check(TK::LBRACKET)) {
                    (void)advance();
                    if (check(TK::NUMBER)) (void)advance();
                    expect(TK::RBRACKET);
                    any = true;
                } else {
                    break;
                }
            }
            if (any) t.array_suffix = text_between(s, this->pos_);
        }
        while (true) {
            if (cur_word("UNSIGNED")) {
                (void)advance();
                t.is_unsigned = true;
            } else if (cur_word("ZEROFILL")) {
                (void)advance();
                t.zerofill = true;
            } else if (cur_word("CHARACTER") && peek_word(1, "SET")) {
                (void)advance();
                (void)advance();
                t.character_set = advance().text;
            } else if (cur_word("CHARSET")) {
                (void)advance();
                t.character_set = advance().text;
            } else if (cur_word("COLLATE")) {
                (void)advance();
                t.collate = read_name();
            } else {
                break;
            }
        }
        return t;
    }

    /// The action after ON DELETE or ON UPDATE
    std::string_view parse_fk_action() {
        if (cur_word("CASCADE")) { (void)advance(); return "CASCADE"; }
        if (cur_word("RESTRICT")) { (void)advance(); return "RESTRICT"; }
        if (cur_word("SET") && peek_word(1, "NULL")) { (void)advance(); (void)advance(); return "SET NULL"; }
        if (cur_word("SET") && peek_word(1, "DEFAULT")) { (void)advance(); (void)advance(); return "SET DEFAULT"; }
        if (cur_word("NO") && peek_word(1, "ACTION")) { (void)advance(); (void)advance(); return "NO ACTION"; }
        error("Expected CASCADE, RESTRICT, SET NULL, SET DEFAULT or NO ACTION");
        return {};
    }

    [[nodiscard]] bool at_fk_action(size_t n) const noexcept {
        return peek_word(n, "CASCADE") || peek_word(n, "RESTRICT") || peek_word(n, "SET") || peek_word(n, "NO");
    }

    /// REFERENCES t (a, b) ON DELETE x ON UPDATE y
    void parse_references(TableRef*& table, std::vector<std::string_view>& columns, std::string_view& on_delete,
                          std::string_view& on_update) {
        (void)advance();  // REFERENCES
        table = parse_table_ref();
        if (check(TK::LPAREN)) columns = parse_identifier_list();
        while (cur_word("ON") && (peek_word(1, "DELETE") || peek_word(1, "UPDATE")) && at_fk_action(2)) {
            const bool del = peek_word(1, "DELETE");
            (void)advance();
            (void)advance();
            (del ? on_delete : on_update) = parse_fk_action();
        }
    }

    /// A signed number: 5, -5, +5
    std::string_view parse_signed_number() {
        const size_t s = this->pos_;
        if (check(TK::MINUS) || check(TK::PLUS)) (void)advance();
        if (!check(TK::NUMBER)) error("Expected a number");
        (void)advance();
        return text_between(s, this->pos_);
    }

    /// START WITH 1 INCREMENT BY 2 MINVALUE 1 NO MAXVALUE CACHE 10 CYCLE AS bigint ORDER
    void parse_sequence_options(std::vector<SeqOption>& options) {
        using K = SeqOption::Kind;
        while (!is_eof() && !check(TK::SEMICOLON) && !check(TK::RPAREN)) {
            (void)match(TK::COMMA);
            if (cur_word("START")) {
                (void)advance();
                if (cur_word("WITH")) (void)advance();
                options.push_back({K::START, parse_signed_number()});
            } else if (cur_word("INCREMENT")) {
                (void)advance();
                if (cur_word("BY")) (void)advance();
                options.push_back({K::INCREMENT, parse_signed_number()});
            } else if (cur_word("MINVALUE")) {
                (void)advance();
                options.push_back({K::MINVALUE, parse_signed_number()});
            } else if (cur_word("MAXVALUE")) {
                (void)advance();
                options.push_back({K::MAXVALUE, parse_signed_number()});
            } else if (cur_word("NOMINVALUE") || (cur_word("NO") && peek_word(1, "MINVALUE"))) {
                (void)advance();
                if (cur_word("MINVALUE")) (void)advance();
                options.push_back({K::NO_MINVALUE, {}});
            } else if (cur_word("NOMAXVALUE") || (cur_word("NO") && peek_word(1, "MAXVALUE"))) {
                (void)advance();
                if (cur_word("MAXVALUE")) (void)advance();
                options.push_back({K::NO_MAXVALUE, {}});
            } else if (cur_word("CACHE")) {
                (void)advance();
                options.push_back({K::CACHE, parse_signed_number()});
            } else if (cur_word("NOCACHE") || (cur_word("NO") && peek_word(1, "CACHE"))) {
                (void)advance();
                if (cur_word("CACHE")) (void)advance();
                options.push_back({K::NO_CACHE, {}});
            } else if (cur_word("CYCLE")) {
                (void)advance();
                options.push_back({K::CYCLE, {}});
            } else if (cur_word("NOCYCLE") || (cur_word("NO") && peek_word(1, "CYCLE"))) {
                (void)advance();
                if (cur_word("CYCLE")) (void)advance();
                options.push_back({K::NO_CYCLE, {}});
            } else if (cur_word("ORDER")) {
                (void)advance();
                options.push_back({K::ORDER, {}});
            } else if (cur_word("NOORDER") || (cur_word("NO") && peek_word(1, "ORDER"))) {
                (void)advance();
                if (cur_word("ORDER")) (void)advance();
                options.push_back({K::NO_ORDER, {}});
            } else if (cur_word("AS") && name_like(peek(1))) {
                (void)advance();
                options.push_back({K::AS_TYPE, advance().text});
            } else {
                return;  // not read: the caller keeps the rest
            }
        }
    }

    /// name type constraints
    ColumnDef* parse_column_def(SQLNode* owner) {
        auto* col = this->template create_node<ColumnDef>();
        if (!name_like(current())) error("Expected a column name");
        col->name = advance().text;
        col->type = parse_type_spec(owner);
        parse_column_constraints(col, owner);
        return col;
    }

    void parse_column_constraints(ColumnDef* col, SQLNode* owner) {
        using K = ColumnConstraint::Kind;
        while (!is_eof() && !check(TK::COMMA) && !check(TK::RPAREN) && !check(TK::SEMICOLON)) {
            ColumnConstraint c;
            if (cur_word("CONSTRAINT") && name_like(peek(1))) {
                (void)advance();
                c.name = advance().text;
            }
            if (cur_word("NOT") && peek_word(1, "NULL")) {
                (void)advance();
                (void)advance();
                c.kind = K::NOT_NULL;
            } else if (cur_word("NULL")) {
                (void)advance();
                c.kind = K::NULL_;
            } else if (cur_word("DEFAULT")) {
                (void)advance();
                c.kind = K::DEFAULT;
                c.expr = parse_expression();
            } else if (cur_word("PRIMARY") && peek_word(1, "KEY")) {
                (void)advance();
                (void)advance();
                c.kind = K::PRIMARY_KEY;
            } else if (cur_word("UNIQUE")) {
                (void)advance();
                c.kind = K::UNIQUE;
            } else if (cur_word("REFERENCES")) {
                c.kind = K::REFERENCES;
                parse_references(c.ref_table, c.ref_columns, c.on_delete, c.on_update);
            } else if (cur_word("CHECK") && peek(1).type == TK::LPAREN) {
                (void)advance();
                (void)advance();
                c.kind = K::CHECK;
                c.expr = parse_expression();
                expect(TK::RPAREN);
            } else if (cur_word("GENERATED")) {
                (void)advance();
                bool always = true;
                bool on_null = false;
                if (cur_word("ALWAYS")) {
                    (void)advance();
                } else if (cur_word("BY") && peek_word(1, "DEFAULT")) {
                    (void)advance();
                    (void)advance();
                    always = false;
                    if (cur_word("ON") && peek_word(1, "NULL")) {
                        (void)advance();
                        (void)advance();
                        on_null = true;
                    }
                } else {
                    error("Expected ALWAYS or BY DEFAULT after GENERATED");
                }
                if (!cur_word("AS")) error("Expected AS after GENERATED");
                (void)advance();
                if (cur_word("IDENTITY")) {
                    (void)advance();
                    c.kind = K::IDENTITY;
                    c.always = always;
                    c.on_null = on_null;
                    if (match(TK::LPAREN)) {
                        parse_sequence_options(c.seq_options);
                        expect(TK::RPAREN);
                    }
                } else {
                    expect(TK::LPAREN);
                    c.kind = K::GENERATED_EXPR;
                    c.expr = parse_expression();
                    expect(TK::RPAREN);
                    if (cur_word("STORED")) { (void)advance(); c.stored = 1; }
                    else if (cur_word("VIRTUAL")) { (void)advance(); c.stored = 2; }
                }
            } else if (cur_word("AS") && peek(1).type == TK::LPAREN) {
                (void)advance();
                (void)advance();
                c.kind = K::GENERATED_EXPR;
                c.generated_keyword = false;
                c.expr = parse_expression();
                expect(TK::RPAREN);
                if (cur_word("STORED")) { (void)advance(); c.stored = 1; }
                else if (cur_word("VIRTUAL")) { (void)advance(); c.stored = 2; }
            } else if (cur_word("AUTO_INCREMENT")) {
                (void)advance();
                c.kind = K::AUTO_INCREMENT;
            } else if (cur_word("AUTOINCREMENT")) {
                (void)advance();
                c.kind = K::AUTOINCREMENT;
            } else if (cur_word("COMMENT") && peek(1).type == TK::STRING) {
                (void)advance();
                c.kind = K::COMMENT;
                c.expr = parse_primary();
            } else if (cur_word("ON") && peek_word(1, "UPDATE")) {
                (void)advance();
                (void)advance();
                c.kind = K::ON_UPDATE;
                c.expr = parse_expression();
            } else if (cur_word("DISTKEY")) {
                (void)advance();
                c.kind = K::DISTKEY;
            } else if (cur_word("SORTKEY")) {
                (void)advance();
                c.kind = K::SORTKEY;
            } else if (cur_word("IDENTITY")) {
                (void)advance();
                c.kind = K::IDENTITY_FUNC;
                if (match(TK::LPAREN)) {
                    c.seed = parse_signed_number();
                    expect(TK::COMMA);
                    c.increment = parse_signed_number();
                    expect(TK::RPAREN);
                }
            } else if (cur_word("COLLATE") && name_like(peek(1))) {
                (void)advance();
                col->type.collate = advance().text;
                continue;
            } else {
                skip_item_unread(owner);  // a column option that is not read
                return;
            }
            col->constraints.push_back(std::move(c));
        }
    }

    /// [CONSTRAINT name] PRIMARY KEY (a) | UNIQUE (a) | FOREIGN KEY (a) REFERENCES t (b) | CHECK (expr).
    /// Returns nullptr and reads nothing when the item is not a constraint.
    TableConstraint* parse_table_constraint(SQLNode* owner) {
        (void)owner;
        const size_t start = this->pos_;
        std::string_view name;
        if (cur_word("CONSTRAINT") && name_like(peek(1))) {
            (void)advance();
            name = advance().text;
        }
        auto* tc = this->template create_node<TableConstraint>();
        tc->name = name;
        if (cur_word("PRIMARY") && peek_word(1, "KEY")) {
            (void)advance();
            (void)advance();
            tc->constraint_type = TableConstraint::Type::PRIMARY_KEY;
            tc->columns = parse_identifier_list();
        } else if (cur_word("UNIQUE") && peek(1).type == TK::LPAREN) {
            (void)advance();
            tc->constraint_type = TableConstraint::Type::UNIQUE;
            tc->columns = parse_identifier_list();
        } else if (cur_word("FOREIGN") && peek_word(1, "KEY")) {
            (void)advance();
            (void)advance();
            tc->constraint_type = TableConstraint::Type::FOREIGN_KEY;
            tc->columns = parse_identifier_list();
            if (!cur_word("REFERENCES")) error("Expected REFERENCES after FOREIGN KEY");
            parse_references(tc->ref_table, tc->ref_columns, tc->on_delete_action, tc->on_update_action);
        } else if (cur_word("CHECK") && peek(1).type == TK::LPAREN) {
            (void)advance();
            (void)advance();
            tc->constraint_type = TableConstraint::Type::CHECK;
            tc->check_expr = parse_expression();
            expect(TK::RPAREN);
        } else {
            this->pos_ = start;
            return nullptr;
        }
        return tc;
    }

    [[nodiscard]] bool at_table_constraint() const noexcept {
        size_t n = 0;
        if (cur_word("CONSTRAINT")) n = 2;
        return peek_word(n, "PRIMARY") || peek_word(n, "FOREIGN") ||
               ((peek_word(n, "UNIQUE") || peek_word(n, "CHECK")) && peek(n + 1).type == TK::LPAREN);
    }

    /// (key = value, ...) of WITH (...) and OPTIONS (...)
    void parse_option_params(std::vector<std::pair<std::string_view, SQLNode*>>& params) {
        expect(TK::LPAREN);
        if (check(TK::RPAREN)) {
            (void)advance();
            return;
        }
        do {
            if (!name_like(current())) error("Expected an option name");
            const size_t s = this->pos_;
            (void)advance();
            while (check(TK::DOT) && name_like(peek(1))) {
                (void)advance();
                (void)advance();
            }
            std::string_view key = text_between(s, this->pos_);
            expect(TK::EQ);
            params.emplace_back(key, parse_expression());
        } while (match(TK::COMMA));
        expect(TK::RPAREN);
    }

    /// An expression in PARTITION BY or CLUSTER BY. DATE(ts) and the like are functions with a type keyword as name.
    SQLNode* parse_partition_expression() {
        if (name_like(current()) && peek(1).type == TK::LPAREN && current().type != TK::IDENTIFIER) {
            const std::string_view name = advance().text;
            (void)advance();
            std::vector<SQLNode*> args;
            if (!check(TK::RPAREN)) {
                do { args.push_back(parse_expression()); } while (match(TK::COMMA));
            }
            expect(TK::RPAREN);
            return this->template create_node<FunctionCall>(name, args);
        }
        return parse_expression();
    }

    void parse_table_options(CreateTableStmt* stmt) {
        using K = TableOption::Kind;
        while (!is_eof() && !check(TK::SEMICOLON)) {
            (void)match(TK::COMMA);
            if (is_eof() || check(TK::SEMICOLON)) break;
            TableOption o;
            o.kind = K::ENGINE;
            const size_t start = this->pos_;
            if (cur_word("DEFAULT") && (peek_word(1, "CHARSET") || peek_word(1, "CHARACTER") || peek_word(1, "COLLATE"))) {
                (void)advance();
                o.has_default = true;
            }
            if (cur_word("ENGINE")) {
                (void)advance();
                o.has_eq = match(TK::EQ);
                o.value = advance().text;
            } else if (cur_word("CHARSET") || (cur_word("CHARACTER") && peek_word(1, "SET"))) {
                o.kind = K::CHARSET;
                o.character_set_words = cur_word("CHARACTER");
                (void)advance();
                if (o.character_set_words) (void)advance();
                o.has_eq = match(TK::EQ);
                o.value = advance().text;
            } else if (cur_word("COLLATE")) {
                o.kind = K::COLLATE;
                (void)advance();
                o.has_eq = match(TK::EQ);
                o.value = advance().text;
            } else if (cur_word("COMMENT") && (peek(1).type == TK::STRING || (peek(1).type == TK::EQ && peek(2).type == TK::STRING))) {
                o.kind = K::COMMENT;
                (void)advance();
                o.has_eq = match(TK::EQ);
                o.expr = parse_primary();
            } else if (cur_word("AUTO_INCREMENT")) {
                o.kind = K::AUTO_INCREMENT;
                (void)advance();
                o.has_eq = match(TK::EQ);
                if (!check(TK::NUMBER)) error("Expected a number after AUTO_INCREMENT");
                o.value = advance().text;
            } else if (cur_word("ON") && peek_word(1, "COMMIT")) {
                o.kind = K::ON_COMMIT;
                (void)advance();
                (void)advance();
                if ((cur_word("PRESERVE") || cur_word("DELETE")) && peek_word(1, "ROWS")) {
                    const size_t s = this->pos_;
                    (void)advance();
                    (void)advance();
                    o.value = text_between(s, this->pos_);
                } else if (cur_word("DROP")) {
                    o.value = advance().text;
                } else {
                    error("Expected PRESERVE ROWS, DELETE ROWS or DROP after ON COMMIT");
                }
            } else if (cur_word("PARTITION") && peek_word(1, "BY")) {
                o.kind = K::PARTITION_BY;
                (void)advance();
                (void)advance();
                if ((cur_word("RANGE") || cur_word("LIST") || cur_word("HASH")) && peek(1).type == TK::LPAREN) {
                    o.value = advance().text;
                    (void)advance();
                    do { o.exprs.push_back(parse_partition_expression()); } while (match(TK::COMMA));
                    expect(TK::RPAREN);
                } else {
                    do { o.exprs.push_back(parse_partition_expression()); } while (match(TK::COMMA));
                }
            } else if (cur_word("CLUSTER") && peek_word(1, "BY")) {
                o.kind = K::CLUSTER_BY;
                (void)advance();
                (void)advance();
                do { o.exprs.push_back(parse_partition_expression()); } while (match(TK::COMMA));
            } else if (cur_word("WITH") && peek(1).type == TK::LPAREN) {
                o.kind = K::WITH_PARAMS;
                (void)advance();
                parse_option_params(o.params);
            } else if (cur_word("OPTIONS") && peek(1).type == TK::LPAREN) {
                o.kind = K::OPTIONS;
                (void)advance();
                parse_option_params(o.params);
            } else if (cur_word("WITHOUT") && peek_word(1, "ROWID")) {
                o.kind = K::WITHOUT_ROWID;
                (void)advance();
                (void)advance();
            } else if (cur_word("STRICT")) {
                o.kind = K::STRICT;
                (void)advance();
            } else if (cur_word("DISTSTYLE") && name_like(peek(1))) {
                o.kind = K::DISTSTYLE;
                (void)advance();
                o.value = advance().text;
            } else if ((cur_word("DISTKEY") || cur_word("SORTKEY")) && peek(1).type == TK::LPAREN) {
                o.kind = cur_word("DISTKEY") ? K::DISTKEY : K::SORTKEY;
                (void)advance();
                o.names = parse_identifier_list();
            } else {
                this->pos_ = start;
                keep_unread(stmt);  // an option that is not read
                return;
            }
            stmt->options.push_back(std::move(o));
        }
    }

    /// Parse TRUNCATE statement
    TruncateStmt* parse_truncate() {
        auto stmt = this->template create_node<TruncateStmt>();
        stmt->source = dialect_;
        expect(TK::TRUNCATE);
        stmt->has_table_keyword = match(TK::TABLE);

        stmt->table = parse_table_ref();
        while (match(TK::COMMA)) stmt->more_tables.push_back(parse_table_ref());
        if (cur_word("RESTART") && peek_word(1, "IDENTITY")) {
            (void)advance();
            (void)advance();
            stmt->identity = 1;
        } else if (cur_word("CONTINUE") && peek_word(1, "IDENTITY")) {
            (void)advance();
            (void)advance();
            stmt->identity = 2;
        }
        if (cur_word("CASCADE")) {
            (void)advance();
            stmt->cascade = true;
        } else if (cur_word("RESTRICT")) {
            (void)advance();
            stmt->restrict_ = true;
        }
        return stmt;
    }

    /// Parse CREATE statement (dispatch to specific type)
    SQLNode* parse_create_statement() {
        expect(TK::CREATE);

        // OR REPLACE? (SQL Server writes OR ALTER)
        bool or_replace = false;
        bool or_alter = false;
        if (match(TK::OR)) {
            if (match(TK::REPLACE) || match(TK::REPLACE_KW)) {
                or_replace = true;
            } else if (match(TK::ALTER)) {
                or_alter = true;
            } else {
                error("Expected REPLACE after OR");
            }
        }

        bool is_temporary = false;
        bool is_global = false;
        bool unlogged = false;
        bool materialized = false;
        bool unique = false;
        while (true) {
            if (cur_word("GLOBAL")) { (void)advance(); is_global = true; }
            else if (check(TK::TEMPORARY) || check(TK::TEMP)) { (void)advance(); is_temporary = true; }
            else if (cur_word("UNLOGGED")) { (void)advance(); unlogged = true; }
            else if (cur_word("MATERIALIZED")) { (void)advance(); materialized = true; }
            else if (check(TK::UNIQUE)) { (void)advance(); unique = true; }
            else break;
        }

        if (check(TK::TABLE)) {
            return parse_create_table(is_temporary, is_global, or_replace, unlogged);
        } else if (check(TK::VIEW)) {
            return parse_create_view(or_replace, or_alter, is_temporary, materialized);
        } else if (check(TK::INDEX)) {
            return parse_create_index(unique);
        } else if (cur_word("SEQUENCE")) {
            return parse_create_sequence(or_replace, is_temporary);
        } else if (check(TK::SCHEMA) || check(TK::DATABASE)) {
            return parse_create_schema();
        } else if (check(TK::PROCEDURE) || check(TK::PROCEDURE_KW) || check(TK::FUNCTION)) {
            return parse_create_procedure(or_replace);
        } else if (check(TK::TRIGGER)) {
            return parse_create_trigger();
        } else if (check(TK::IDENTIFIER) && (current().text == "MODEL" || current().text == "model")) {
            return parse_create_model(or_replace);
        } else if (check(TK::PROJECTION)) {
            return parse_create_projection();
        } else if (check(TK::IDENTIFIER) && (current().text == "REFLECTION" || current().text == "reflection")) {
            return parse_create_reflection();
        }

        error("Expected TABLE, VIEW, INDEX, SEQUENCE, SCHEMA, PROCEDURE, FUNCTION, TRIGGER, MODEL, PROJECTION, or REFLECTION after CREATE");
        return nullptr;
    }

    /// Parse CREATE TABLE
    CreateTableStmt* parse_create_table(bool is_temporary = false, bool is_global = false, bool or_replace = false,
                                        bool unlogged = false) {
        auto stmt = this->template create_node<CreateTableStmt>();
        expect(TK::TABLE);

        stmt->temporary = is_temporary;
        stmt->global_temporary = is_global;
        stmt->or_replace = or_replace;
        stmt->unlogged = unlogged;
        stmt->source = dialect_;

        // IF NOT EXISTS?
        stmt->if_not_exists = match_if_not_exists();

        // Table name - must be present (including SQL Server #temp syntax)
        // Be permissive for SQL Server temp tables with # or ## prefix
        bool has_hash_prefix = check(TK::HASH);
        if (!has_hash_prefix && !check(TK::IDENTIFIER) && !check(TK::TABLE) && !check(TK::DUAL) && !check(TK::TEMP)) {
            error("Expected table name after CREATE TABLE");
        }
        stmt->table = parse_table_ref();

        // Check for AS SELECT (CREATE TABLE ... AS SELECT ...)
        if (match(TK::AS)) {
            stmt->as_select = static_cast<SelectStmt*>(parse_select());
            return stmt;
        }

        // CREATE TABLE t LIKE other
        if (cur_word("LIKE")) {
            (void)advance();
            stmt->like_table = parse_table_ref();
            return stmt;
        }

        // Column definitions: (col1 type, col2 type, ...)
        expect(TK::LPAREN);
        stmt->has_column_list = true;
        if (!check(TK::RPAREN)) {
            do {
                if (cur_word("LIKE") && name_like(peek(1))) {
                    (void)advance();
                    stmt->like_table = parse_table_ref();
                    stmt->like_paren = true;
                    while ((cur_word("INCLUDING") || cur_word("EXCLUDING")) && name_like(peek(1))) {
                        const bool including = cur_word("INCLUDING");
                        (void)advance();
                        stmt->like_options.emplace_back(including, advance().text);
                    }
                } else if (at_table_constraint()) {
                    if (auto* tc = parse_table_constraint(stmt)) stmt->constraints.push_back(tc);
                    skip_item_unread(stmt);  // a constraint option that is not read
                } else if (at_mysql_index_definition() || cur_word("FULLTEXT") || cur_word("SPATIAL") ||
                           (cur_word("UNIQUE") && !(peek(1).type == TK::LPAREN))) {
                    skip_item_unread(stmt);  // MySQL index definitions are not read
                } else {
                    stmt->columns.push_back(parse_column_def(stmt));
                }
            } while (match(TK::COMMA));
        }
        expect(TK::RPAREN);

        // CREATE TABLE t (a, b) AS SELECT ...
        if (match(TK::AS)) {
            stmt->as_select = static_cast<SelectStmt*>(parse_select());
            return stmt;
        }

        parse_table_options(stmt);
        return stmt;
    }

    /// Parse CREATE VIEW
    CreateViewStmt* parse_create_view(bool or_replace, bool or_alter = false, bool temporary = false,
                                      bool materialized = false) {
        auto stmt = this->template create_node<CreateViewStmt>();
        stmt->or_replace = or_replace;
        stmt->or_alter = or_alter;
        stmt->temporary = temporary;
        stmt->materialized = materialized;
        stmt->source = dialect_;
        expect(TK::VIEW);

        stmt->if_not_exists = match_if_not_exists();

        // View name
        if (!check(TK::IDENTIFIER)) {
            error("Expected view name");
        }
        stmt->name_ref = parse_table_ref();
        stmt->name = stmt->name_ref->table;
        if (check(TK::LPAREN)) stmt->columns = parse_identifier_list();

        expect(TK::AS);
        stmt->query = static_cast<SelectStmt*>(parse_select());

        if (check(TK::WITH) && (peek(1).type == TK::CHECK || peek_word(1, "CASCADED") || peek_word(1, "LOCAL"))) {
            (void)advance();
            int option = 1;
            if (cur_word("CASCADED")) { (void)advance(); option = 2; }
            else if (cur_word("LOCAL")) { (void)advance(); option = 3; }
            expect(TK::CHECK);
            if (!cur_word("OPTION")) error("Expected OPTION after CHECK");
            (void)advance();
            stmt->check_option = option;
        }

        return stmt;
    }

    /// Parse CREATE INDEX
    CreateIndexStmt* parse_create_index(bool unique = false) {
        auto stmt = this->template create_node<CreateIndexStmt>();
        stmt->unique = unique;
        stmt->source = dialect_;
        expect(TK::INDEX);

        if (cur_word("CONCURRENTLY")) {
            (void)advance();
            stmt->concurrently = true;
        }
        stmt->if_not_exists = match_if_not_exists();

        // Index name (optional in PostgreSQL)
        if (!check(TK::ON)) {
            stmt->name = parse_table_ref();
            stmt->index_name = stmt->name->table;
        }

        expect(TK::ON);
        stmt->table = parse_table_ref();

        if (cur_word("USING") && name_like(peek(1))) {
            (void)advance();
            stmt->method = advance().text;
        }

        // Column list: names, expressions, ASC | DESC, NULLS FIRST | LAST
        expect(TK::LPAREN);
        do {
            IndexItem item;
            if (check(TK::LPAREN)) {
                (void)advance();
                item.expr = parse_expression();
                expect(TK::RPAREN);
                item.parenthesized = true;
            } else {
                item.expr = parse_expression();
            }
            if (match(TK::DESC)) item.order = 2;
            else if (match(TK::ASC)) item.order = 1;
            if (match(TK::NULLS)) {
                if (match(TK::FIRST)) item.nulls = 1;
                else {
                    expect(TK::LAST);
                    item.nulls = 2;
                }
            }
            stmt->items.push_back(item);
        } while (match(TK::COMMA));
        expect(TK::RPAREN);

        if (cur_word("USING") && name_like(peek(1)) && stmt->method.empty()) {
            (void)advance();
            stmt->method = advance().text;
            stmt->method_after_columns = true;
        }
        if (cur_word("INCLUDE") && peek(1).type == TK::LPAREN) {
            (void)advance();
            stmt->include = parse_identifier_list();
        }
        if (match(TK::WHERE)) stmt->where = parse_expression();

        return stmt;
    }

    /// Parse CREATE SEQUENCE
    CreateSequenceStmt* parse_create_sequence(bool or_replace, bool temporary) {
        auto stmt = this->template create_node<CreateSequenceStmt>();
        stmt->or_replace = or_replace;
        stmt->temporary = temporary;
        stmt->source = dialect_;
        (void)advance();  // SEQUENCE
        stmt->if_not_exists = match_if_not_exists();
        stmt->name = parse_table_ref();
        parse_sequence_options(stmt->options);
        return stmt;
    }

    /// Parse CREATE SCHEMA/DATABASE
    CreateSchemaStmt* parse_create_schema() {
        auto stmt = this->template create_node<CreateSchemaStmt>();
        stmt->source = dialect_;
        if (match(TK::SCHEMA)) {
            // CREATE SCHEMA
        } else if (match(TK::DATABASE)) {
            stmt->is_database = true;
        }

        // IF NOT EXISTS?
        stmt->if_not_exists = match_if_not_exists();

        // Schema name
        if (name_like(current()) && !cur_word("AUTHORIZATION")) {
            stmt->name = advance().text;
        }
        if (cur_word("AUTHORIZATION") && name_like(peek(1))) {
            (void)advance();
            stmt->authorization = advance().text;
        }

        return stmt;
    }

    /// Parse CREATE PROJECTION (Vertica)
    CreateViewStmt* parse_create_projection() {
        auto stmt = this->template create_node<CreateViewStmt>();
        stmt->projection = true;
        stmt->source = dialect_;
        expect(TK::PROJECTION);

        // Projection name
        if (check(TK::IDENTIFIER)) {
            stmt->name = advance().text;
        }

        expect(TK::AS);
        stmt->query = static_cast<SelectStmt*>(parse_select());

        // SEGMENTED BY and ALL NODES are kept as text that was not understood
        keep_unread(stmt);

        return stmt;
    }

    /// Parse CREATE REFLECTION (Dremio)
    CreateViewStmt* parse_create_reflection() {
        auto stmt = this->template create_node<CreateViewStmt>();
        stmt->projection = true;
        if (check(TK::IDENTIFIER) && (current().text == "REFLECTION" || current().text == "reflection")) {
            (void)advance();  // consume REFLECTION
        }

        // Reflection name
        if (check(TK::IDENTIFIER)) {
            stmt->name = advance().text;
        }

        // ON table
        if (match(TK::ON)) {
            keep_unread(stmt);
        }

        return stmt;
    }

    /// Parse DROP statement (dispatch to specific type)
    SQLNode* parse_drop_statement() {
        expect(TK::DROP);

        bool temporary = false;
        if (check(TK::TEMPORARY) || check(TK::TEMP)) {
            (void)advance();
            temporary = true;
        }
        bool materialized = false;
        if (cur_word("MATERIALIZED") && peek(1).type == TK::VIEW) {
            (void)advance();
            materialized = true;
        }

        if (check(TK::TABLE)) {
            auto* stmt = parse_drop_table();
            stmt->temporary = temporary;
            return stmt;
        } else if (check(TK::VIEW)) {
            auto* stmt = parse_drop_view();
            stmt->materialized = materialized;
            return stmt;
        } else if (check(TK::INDEX)) {
            return parse_drop_index();
        } else if (check(TK::SCHEMA) || check(TK::DATABASE)) {
            return parse_drop_schema();
        } else if (cur_word("SEQUENCE")) {
            return parse_drop_sequence();
        } else if (check(TK::PROCEDURE) || check(TK::PROCEDURE_KW) || check(TK::FUNCTION)) {
            return parse_drop_procedure();
        } else if (check(TK::TRIGGER)) {
            return parse_drop_trigger();
        } else if (check(TK::IDENTIFIER) && (current().text == "MODEL" || current().text == "model")) {
            return parse_drop_model();
        }

        error("Expected TABLE, VIEW, INDEX, SEQUENCE, SCHEMA, PROCEDURE, FUNCTION, TRIGGER, or MODEL after DROP");
        return nullptr;
    }

    /// IF EXISTS, the names, CASCADE or RESTRICT of a DROP statement
    void parse_drop_names(DropObjectStmt* stmt) {
        stmt->source = dialect_;
        stmt->if_exists = match_if_exists();
        do {
            stmt->names.push_back(parse_table_ref());
        } while (match(TK::COMMA));
    }

    void parse_drop_behavior(DropObjectStmt* stmt) {
        if (cur_word("CASCADE")) {
            (void)advance();
            stmt->behavior = DropBehavior::CASCADE;
        } else if (cur_word("RESTRICT")) {
            (void)advance();
            stmt->behavior = DropBehavior::RESTRICT;
        }
    }

    /// Parse DROP TABLE
    DropTableStmt* parse_drop_table() {
        auto stmt = this->template create_node<DropTableStmt>();
        expect(TK::TABLE);
        parse_drop_names(stmt);
        stmt->table = stmt->names.front();
        parse_drop_behavior(stmt);
        stmt->cascade = stmt->behavior == DropBehavior::CASCADE;
        if (stmt->cascade && cur_word("CONSTRAINTS")) {
            (void)advance();
            stmt->cascade_constraints = true;
        }
        if (cur_word("PURGE")) {
            (void)advance();
            stmt->purge = true;
        }
        return stmt;
    }

    /// Parse DROP VIEW
    DropViewStmt* parse_drop_view() {
        auto stmt = this->template create_node<DropViewStmt>();
        expect(TK::VIEW);
        parse_drop_names(stmt);
        stmt->name = stmt->names.front()->table;
        parse_drop_behavior(stmt);
        stmt->cascade = stmt->behavior == DropBehavior::CASCADE;
        return stmt;
    }

    /// Parse DROP INDEX
    DropIndexStmt* parse_drop_index() {
        auto stmt = this->template create_node<DropIndexStmt>();
        expect(TK::INDEX);
        if (cur_word("CONCURRENTLY")) {
            (void)advance();
            stmt->concurrently = true;
        }
        parse_drop_names(stmt);
        stmt->index_name = stmt->names.front()->table;
        if (match(TK::ON)) stmt->table = parse_table_ref();
        parse_drop_behavior(stmt);
        return stmt;
    }

    /// Parse DROP SCHEMA/DATABASE
    DropSchemaStmt* parse_drop_schema() {
        auto stmt = this->template create_node<DropSchemaStmt>();
        if (match(TK::SCHEMA)) {
            // DROP SCHEMA
        } else if (match(TK::DATABASE)) {
            stmt->is_database = true;
        }
        parse_drop_names(stmt);
        stmt->name = stmt->names.front()->table;
        parse_drop_behavior(stmt);
        stmt->cascade = stmt->behavior == DropBehavior::CASCADE;
        return stmt;
    }

    DropSequenceStmt* parse_drop_sequence() {
        auto stmt = this->template create_node<DropSequenceStmt>();
        (void)advance();  // SEQUENCE
        parse_drop_names(stmt);
        parse_drop_behavior(stmt);
        return stmt;
    }

    /// COMMENT ON TABLE t IS 'text'
    CommentStmt* parse_comment_on() {
        auto stmt = this->template create_node<CommentStmt>();
        stmt->source = dialect_;
        (void)advance();  // COMMENT
        (void)advance();  // ON
        if (cur_word("MATERIALIZED") && peek(1).type == TK::VIEW) {
            (void)advance();
            (void)advance();
            stmt->object = "MATERIALIZED VIEW";
        } else if (check(TK::TABLE)) {
            (void)advance();
            stmt->object = "TABLE";
        } else if (check(TK::VIEW)) {
            (void)advance();
            stmt->object = "VIEW";
        } else if (check(TK::INDEX)) {
            (void)advance();
            stmt->object = "INDEX";
        } else if (check(TK::SCHEMA)) {
            (void)advance();
            stmt->object = "SCHEMA";
        } else if (cur_word("COLUMN")) {
            (void)advance();
            stmt->object = "COLUMN";
        } else if (cur_word("SEQUENCE")) {
            (void)advance();
            stmt->object = "SEQUENCE";
        } else {
            keep_unread(stmt);  // other objects are not read
            return stmt;
        }
        do {
            if (!name_like(current())) error("Expected a name in COMMENT ON");
            stmt->parts.push_back(advance().text);
        } while (match(TK::DOT));
        if (!cur_word("IS")) {
            if (!check(TK::IS)) error("Expected IS in COMMENT ON");
        }
        (void)advance();
        if (cur_word("NULL")) {
            (void)advance();
        } else if (check(TK::STRING)) {
            stmt->text = parse_primary();
        } else {
            error("Expected a string or NULL after IS");
        }
        return stmt;
    }

    [[nodiscard]] bool starts_alter_action(const TokenType& t) const noexcept {
        static constexpr std::string_view words[] = {"ADD", "DROP", "ALTER", "RENAME", "MODIFY", "CHANGE", "SET", "OWNER",
            "ENABLE", "DISABLE", "VALIDATE", "ATTACH", "DETACH", "CLUSTER", "RESET", "INHERIT", "NO", "FORCE", "REPLICA"};
        for (auto w : words) if (is_word(t, w)) return true;
        return false;
    }

    /// Parse ALTER TABLE statement
    SQLNode* parse_alter_statement() {
        auto stmt = this->template create_node<AlterTableStmt>();
        stmt->source = dialect_;
        expect(TK::ALTER);
        expect(TK::TABLE);

        stmt->if_exists = match_if_exists();

        // Table name
        stmt->table = parse_table_ref();

        do {
            parse_alter_action(stmt);
        } while (!is_eof() && !check(TK::SEMICOLON) && match(TK::COMMA));

        return stmt;
    }

    void parse_alter_action(AlterTableStmt* stmt) {
        using K = AlterAction::Kind;
        AlterAction a;
        if (cur_word("ADD")) {
            (void)advance();
            const bool constraint = cur_word("CONSTRAINT") || (cur_word("PRIMARY") && peek_word(1, "KEY")) ||
                                    (cur_word("FOREIGN") && peek_word(1, "KEY")) ||
                                    ((cur_word("UNIQUE") || cur_word("CHECK")) && peek(1).type == TK::LPAREN);
            if (constraint) {
                a.kind = K::ADD_CONSTRAINT;
                a.constraint = parse_table_constraint(stmt);
                if (!a.constraint) error("Expected a constraint after ADD");
                skip_item_unread(stmt);
                stmt->actions.push_back(std::move(a));
                return;
            }
            if (check(TK::LPAREN) && name_like(peek(1))) {  // Oracle: ADD (a INT, b INT)
                (void)advance();
                do {
                    AlterAction each;
                    each.kind = K::ADD_COLUMN;
                    each.column = parse_column_def(stmt);
                    stmt->actions.push_back(std::move(each));
                } while (match(TK::COMMA));
                expect(TK::RPAREN);
                return;
            }
            if (cur_word("COLUMN")) (void)advance();
            a.if_not_exists = match_if_not_exists();
            a.kind = K::ADD_COLUMN;
            a.column = parse_column_def(stmt);
            stmt->actions.push_back(std::move(a));
            // SQL Server: ADD a INT, b INT
            while (check(TK::COMMA) && name_like(peek(1)) && !starts_alter_action(peek(1))) {
                (void)advance();
                AlterAction each;
                each.kind = K::ADD_COLUMN;
                each.column = parse_column_def(stmt);
                stmt->actions.push_back(std::move(each));
            }
            return;
        }
        if (cur_word("DROP")) {
            (void)advance();
            const bool constraint = cur_word("CONSTRAINT");
            if (constraint) {
                (void)advance();
                a.kind = K::DROP_CONSTRAINT;
            } else if (cur_word("COLUMN")) {
                (void)advance();
                a.kind = K::DROP_COLUMN;
            } else if (name_like(current()) && !cur_word("PRIMARY") && !cur_word("FOREIGN") && !cur_word("INDEX") &&
                       !cur_word("KEY") && !cur_word("CHECK") && !cur_word("PARTITION")) {
                a.kind = K::DROP_COLUMN;
            } else {
                keep_unread(stmt);  // other DROP actions are not read
                return;
            }
            a.if_exists = match_if_exists();
            if (!name_like(current())) error("Expected a name after DROP");
            a.name = advance().text;
            if (cur_word("CASCADE")) { (void)advance(); a.behavior = DropBehavior::CASCADE; }
            else if (cur_word("RESTRICT")) { (void)advance(); a.behavior = DropBehavior::RESTRICT; }
            stmt->actions.push_back(std::move(a));
            return;
        }
        if (cur_word("ALTER")) {
            (void)advance();
            if (cur_word("COLUMN")) (void)advance();
            if (!name_like(current())) error("Expected a column name after ALTER COLUMN");
            const std::string_view column = advance().text;
            a.name = column;
            if (cur_word("SET") && peek_word(1, "DEFAULT")) {
                (void)advance();
                (void)advance();
                a.kind = K::SET_DEFAULT;
                a.expr = parse_expression();
            } else if (cur_word("DROP") && peek_word(1, "DEFAULT")) {
                (void)advance();
                (void)advance();
                a.kind = K::DROP_DEFAULT;
            } else if (cur_word("SET") && peek_word(1, "NOT") && peek_word(2, "NULL")) {
                for (int i = 0; i < 3; ++i) (void)advance();
                a.kind = K::SET_NOT_NULL;
            } else if (cur_word("DROP") && peek_word(1, "NOT") && peek_word(2, "NULL")) {
                for (int i = 0; i < 3; ++i) (void)advance();
                a.kind = K::DROP_NOT_NULL;
            } else if ((cur_word("SET") && peek_word(1, "DATA") && peek_word(2, "TYPE")) || cur_word("TYPE")) {
                if (cur_word("SET")) {
                    for (int i = 0; i < 3; ++i) (void)advance();
                    a.set_data_type = true;
                } else {
                    (void)advance();
                }
                a.kind = K::ALTER_TYPE;
                a.type = parse_type_spec(stmt);
                if (a.type.empty()) error("Expected a type");
                if (check(TK::USING)) {
                    (void)advance();
                    a.using_expr = parse_expression();
                }
            } else if (cur_word("SET") || cur_word("DROP") || cur_word("ADD") || cur_word("RESET") || cur_word("RESTART")) {
                keep_unread(stmt);  // other ALTER COLUMN actions are not read
                return;
            } else {
                // SQL Server: ALTER COLUMN c type [NOT NULL]
                a.kind = K::MODIFY_COLUMN;
                auto* col = this->template create_node<ColumnDef>();
                col->name = column;
                col->type = parse_type_spec(stmt);
                parse_column_constraints(col, stmt);
                a.column = col;
                a.null_after_type = true;
            }
            stmt->actions.push_back(std::move(a));
            return;
        }
        if (cur_word("MODIFY")) {
            (void)advance();
            if (check(TK::LPAREN)) {  // Oracle: MODIFY (a INT, b INT)
                (void)advance();
                do {
                    AlterAction each;
                    each.kind = K::MODIFY_COLUMN;
                    each.column = parse_column_def(stmt);
                    stmt->actions.push_back(std::move(each));
                } while (match(TK::COMMA));
                expect(TK::RPAREN);
                return;
            }
            if (cur_word("COLUMN")) (void)advance();
            a.kind = K::MODIFY_COLUMN;
            a.column = parse_column_def(stmt);
            stmt->actions.push_back(std::move(a));
            return;
        }
        if (cur_word("CHANGE")) {
            (void)advance();
            if (cur_word("COLUMN")) (void)advance();
            if (!name_like(current())) error("Expected a column name after CHANGE");
            a.kind = K::CHANGE_COLUMN;
            a.name = advance().text;
            a.column = parse_column_def(stmt);
            stmt->actions.push_back(std::move(a));
            return;
        }
        if (cur_word("RENAME")) {
            (void)advance();
            if (cur_word("TO")) {
                (void)advance();
                a.kind = K::RENAME_TO;
                a.new_name = advance().text;
            } else if (cur_word("CONSTRAINT") || cur_word("INDEX") || cur_word("KEY")) {
                keep_unread(stmt);  // renaming constraints and indexes is not read
                return;
            } else {
                if (cur_word("COLUMN")) (void)advance();
                if (!name_like(current())) error("Expected a column name after RENAME");
                a.kind = K::RENAME_COLUMN;
                a.name = advance().text;
                if (!cur_word("TO")) error("Expected TO after the column name");
                (void)advance();
                a.new_name = advance().text;
            }
            stmt->actions.push_back(std::move(a));
            return;
        }
        keep_unread(stmt);  // other ALTER TABLE actions are not read
    }

    // ========================================================================
    // Transaction Statement Parsers
    // ========================================================================

    SQLNode* parse_begin() {
        expect(TK::BEGIN);

        // Check if this is a BEGIN...END block with statements or a transaction BEGIN
        // Transaction BEGIN is typically followed by WORK/TRANSACTION or a semicolon/EOF
        if (check(TK::TRANSACTION)) {
            std::string_view type = current().text;
            (void)advance();
            return this->template create_node<BeginStmt>(type);
        }

        if (check(TK::WORK)) {
            std::string_view type = current().text;
            (void)advance();
            return this->template create_node<BeginStmt>(type);
        }

        // Check if immediately followed by semicolon/EOF - standalone transaction BEGIN
        if (check(TK::SEMICOLON) || is_eof()) {
            return this->template create_node<BeginStmt>("");
        }

        // Otherwise, this is a BEGIN...END block with statements (possibly with EXCEPTION handlers)
        std::vector<SQLNode*> statements;

        // Parse statements until EXCEPTION or END
        while (!check(TK::END) && !check(TK::EXCEPTION) && !is_eof()) {
            // Skip semicolons
            if (match(TK::SEMICOLON)) {
                continue;
            }
            statements.push_back(parse_statement());
        }

        // Check if we have EXCEPTION handlers
        if (check(TK::EXCEPTION)) {
            auto exc_block = this->template create_node<ExceptionBlock>();
            exc_block->try_statements = statements;

            expect(TK::EXCEPTION);

            // Parse WHEN handlers
            while (check(TK::WHEN) || check(TK::WHEN_KW)) {
                if (check(TK::WHEN)) {
                    (void)advance();
                } else {
                    expect(TK::WHEN_KW);
                }

                // Exception name (identifier like division_by_zero, others, etc.)
                std::string_view exception_name;
                if (check(TK::IDENTIFIER)) {
                    exception_name = advance().text;
                } else {
                    error("Expected exception name after WHEN");
                }

                expect(TK::THEN);

                // Parse handler statements until next WHEN or END
                std::vector<SQLNode*> handler_stmts;
                while (!check(TK::WHEN) && !check(TK::WHEN_KW) && !check(TK::END) && !is_eof()) {
                    // Skip semicolons
                    if (match(TK::SEMICOLON)) {
                        continue;
                    }
                    handler_stmts.push_back(parse_statement());
                }

                exc_block->handlers.push_back({exception_name, handler_stmts});
            }

            expect(TK::END);
            return exc_block;
        } else {
            // No EXCEPTION handlers - return BeginEndBlock
            auto block = this->template create_node<BeginEndBlock>();
            block->statements = statements;
            expect(TK::END);
            return block;
        }
    }

    CommitStmt* parse_commit() {
        expect(TK::COMMIT);
        return this->template create_node<CommitStmt>();
    }

    RollbackStmt* parse_rollback() {
        auto stmt = this->template create_node<RollbackStmt>();
        stmt->source = dialect_;
        expect(TK::ROLLBACK);
        if (cur_word("WORK") || cur_word("TRANSACTION") || cur_word("TRAN")) stmt->keyword = advance().text;
        if (cur_word("TO")) {
            (void)advance();
            if (cur_word("SAVEPOINT") && name_like(peek(1))) (void)advance();
            if (!name_like(current())) error("Expected a savepoint name after TO");
            stmt->savepoint_name = advance().text;
        } else if (dialect_ == SQLDialect::SQLServer && name_like(current())) {
            stmt->savepoint_name = advance().text;  // ROLLBACK TRANSACTION name
        }
        return stmt;
    }

    /// SAVEPOINT name, SAVE TRANSACTION name (SQL Server), RELEASE [SAVEPOINT] name
    SavepointStmt* parse_savepoint() {
        auto stmt = this->template create_node<SavepointStmt>();
        if (cur_word("RELEASE")) {
            (void)advance();
            stmt->release = true;
            if (cur_word("SAVEPOINT") && name_like(peek(1))) (void)advance();
        } else if (cur_word("SAVE")) {
            (void)advance();
            if (!(cur_word("TRANSACTION") || cur_word("TRAN"))) error("Expected TRANSACTION after SAVE");
            (void)advance();
        } else {
            expect(TK::SAVEPOINT);
        }
        if (!name_like(current())) error("Expected a savepoint name");
        stmt->name = advance().text;
        return stmt;
    }

    // ========================================================================
    // Utility Statement Parsers
    // ========================================================================

    SetStmt* parse_set() {
        auto stmt = this->template create_node<SetStmt>();
        expect(TK::SET);
        do {
            if (!check(TK::IDENTIFIER)) {
                error("Expected variable name in SET statement");
            }
            std::string_view var = advance().text;
            expect(TK::EQ);
            SQLNode* val = parse_expression();
            stmt->assignments.push_back({var, val});
        } while (match(TK::COMMA));
        return stmt;
    }

    ShowStmt* parse_show() {
        auto stmt = this->template create_node<ShowStmt>();
        expect(TK::SHOW);
        if (check(TK::IDENTIFIER)) {
            stmt->what = advance().text;
        }
        if (check(TK::IDENTIFIER)) {
            stmt->target = advance().text;
        }
        return stmt;
    }

    DescribeStmt* parse_describe() {
        auto stmt = this->template create_node<DescribeStmt>();
        if (!match(TK::DESCRIBE)) {
            expect(TK::DESC);
        }
        if (check(TK::IDENTIFIER)) {
            stmt->target = advance().text;
        }
        return stmt;
    }

    ExplainStmt* parse_explain() {
        auto stmt = this->template create_node<ExplainStmt>();
        expect(TK::EXPLAIN);
        if (match(TK::ANALYZE)) {
            stmt->analyze = true;
        }
        stmt->statement = parse_statement();
        return stmt;
    }

    AnalyzeStmt* parse_analyze() {
        auto stmt = this->template create_node<AnalyzeStmt>();
        expect(TK::ANALYZE);

        // MySQL-specific: LOCAL or NO_WRITE_TO_BINLOG keywords
        if (match(TK::LOCAL)) {
            stmt->local = true;
        } else if (match(TK::NO_WRITE_TO_BINLOG)) {
            stmt->no_write_to_binlog = true;
        }

        // VERBOSE keyword (PostgreSQL)
        if (match(TK::VERBOSE)) {
            stmt->verbose = true;
        }

        // MySQL-specific: TABLE keyword
        if (check(TK::TABLE)) {
            stmt->use_table_keyword = true;
            (void)advance();
        }

        // Parse table list (optional - ANALYZE with no tables analyzes all tables)
        if (check(TK::IDENTIFIER) && !check(TK::SEMICOLON) && !is_eof()) {
            do {
                auto table = parse_table_ref();

                // Check for column specifications: table_name(col1, col2, ...)
                if (match(TK::LPAREN)) {
                    // Column list only supported for single table
                    if (!stmt->tables.empty()) {
                        error("Column list can only be specified for a single table");
                    }

                    // Check for empty column list (should error)
                    if (check(TK::RPAREN)) {
                        error("Empty column list not allowed");
                    }

                    if (!check(TK::RPAREN)) {
                        do {
                            if (check(TK::IDENTIFIER)) {
                                stmt->columns.push_back(advance().text);
                            }
                        } while (match(TK::COMMA));
                    }
                    expect(TK::RPAREN);
                }

                stmt->tables.push_back(table);
            } while (match(TK::COMMA));
        }

        return stmt;
    }

    VacuumStmt* parse_vacuum() {
        auto stmt = this->template create_node<VacuumStmt>();
        expect(TK::VACUUM);

        // Check for parenthesized options: VACUUM (FULL, VERBOSE) users
        if (match(TK::LPAREN)) {
            do {
                std::string_view option;

                // Option names can be keywords (FULL, VERBOSE, ANALYZE) or identifiers (PARALLEL, FREEZE)
                if (check(TK::FULL)) {
                    option = advance().text;
                    stmt->full = true;
                    stmt->paren_options.push_back({option, ""});
                } else if (check(TK::VERBOSE)) {
                    option = advance().text;
                    stmt->verbose = true;
                    stmt->paren_options.push_back({option, ""});
                } else if (check(TK::ANALYZE)) {
                    option = advance().text;
                    stmt->analyze = true;
                    stmt->paren_options.push_back({option, ""});
                } else if (check(TK::IDENTIFIER)) {
                    option = current().text;
                    (void)advance();

                    // Check if there's a value following
                    if (!check(TK::COMMA) && !check(TK::RPAREN)) {
                        // This option has a value (e.g., PARALLEL 4)
                        std::string_view value = advance().text;
                        stmt->paren_options.push_back({option, value});
                    } else {
                        // Boolean option
                        stmt->paren_options.push_back({option, ""});

                        // Set boolean flags for known options
                        if (option == "FREEZE" || option == "freeze") {
                            stmt->freeze = true;
                        }
                    }
                }
            } while (match(TK::COMMA));
            expect(TK::RPAREN);
        } else {
            // Traditional syntax: VACUUM FULL FREEZE VERBOSE ANALYZE users
            while (true) {
                if (match(TK::FULL)) {
                    stmt->full = true;
                } else if (match(TK::VERBOSE)) {
                    stmt->verbose = true;
                } else if (match(TK::ANALYZE)) {
                    stmt->analyze = true;
                } else if (check(TK::IDENTIFIER)) {
                    std::string_view word = current().text;
                    if (word == "FREEZE" || word == "freeze") {
                        stmt->freeze = true;
                        (void)advance();
                    } else {
                        break;  // Not a VACUUM option
                    }
                } else {
                    break;  // No more options
                }
            }
        }

        // Parse table list (optional - VACUUM with no tables vacuums all tables)
        if (check(TK::IDENTIFIER) && !check(TK::SEMICOLON) && !is_eof()) {
            do {
                auto table = parse_table_ref();

                // Check for column specifications: table_name(col1, col2, ...)
                if (match(TK::LPAREN)) {
                    // Column list only supported for single table
                    if (!stmt->tables.empty()) {
                        error("Column list can only be specified for a single table");
                    }

                    if (!check(TK::RPAREN)) {
                        do {
                            if (check(TK::IDENTIFIER)) {
                                stmt->columns.push_back(advance().text);
                            }
                        } while (match(TK::COMMA));
                    }
                    expect(TK::RPAREN);
                }

                stmt->tables.push_back(table);
            } while (match(TK::COMMA));
        }

        return stmt;
    }

    GrantStmt* parse_grant() {
        auto stmt = this->template create_node<GrantStmt>();
        expect(TK::GRANT);
        // Parse privileges - can be keywords (SELECT, INSERT, UPDATE, DELETE, ALL, etc.) or identifiers
        // Can also have column lists: UPDATE(col1, col2) or REFERENCES(col)
        do {
            if (!is_eof() && !check(TK::ON)) {
                auto priv = advance().text;

                // Check for column-level privilege: PRIVILEGE(col1, col2, ...)
                if (check(TK::LPAREN)) {
                    // Capture the privilege with its column list as a single string
                    size_t start = priv.data() - source_.data();
                    (void)advance();  // consume LPAREN

                    // Skip to closing paren, counting nested parens
                    int paren_depth = 1;
                    bool has_content = false;  // Track if there's anything between parens
                    while (!is_eof() && paren_depth > 0) {
                        if (check(TK::LPAREN)) paren_depth++;
                        if (check(TK::RPAREN)) paren_depth--;
                        if (paren_depth > 0) {
                            has_content = true;  // Found at least one token
                            (void)advance();
                        }
                    }

                    if (check(TK::RPAREN)) {
                        size_t end = current().end;
                        (void)advance();  // consume RPAREN

                        // Validate that column list is not empty
                        if (!has_content) {
                            error("Column list cannot be empty in privilege specification");
                        }

                        // Store entire privilege with column list
                        std::string_view full_priv = source_.substr(start, end - start);
                        stmt->privileges.push_back(this->arena().copy_source(std::string(full_priv)));
                    } else {
                        error("Expected closing parenthesis for column-level privilege");
                    }
                } else {
                    // Regular privilege without columns
                    stmt->privileges.push_back(priv);

                    // Handle multi-word privileges by checking for known second words
                    // This handles: ALL PRIVILEGES, SHOW VIEW, CREATE VIEW, LOCK TABLES, GRANT OPTION,
                    // TAKE OWNERSHIP, VIEW DEFINITION, ALTER ANY, BIGQUERY READER/EDITOR/OWNER/VIEWER
                    if (!is_eof() && !check(TK::ON) && !check(TK::COMMA)) {
                        std::string_view next = current().text;
                        bool is_multiword = false;

                        if ((priv == "ALL" || priv == "all") && (next == "PRIVILEGES" || next == "privileges")) {
                            is_multiword = true;
                        } else if ((priv == "SHOW" || priv == "show") && (next == "VIEW" || next == "view")) {
                            is_multiword = true;
                        } else if ((priv == "CREATE" || priv == "create") && (next == "VIEW" || next == "view")) {
                            is_multiword = true;
                        } else if ((priv == "LOCK" || priv == "lock") && (next == "TABLES" || next == "tables")) {
                            is_multiword = true;
                        } else if ((priv == "GRANT" || priv == "grant") && (next == "OPTION" || next == "option")) {
                            is_multiword = true;
                        } else if ((priv == "TAKE" || priv == "take") && (next == "OWNERSHIP" || next == "ownership")) {
                            is_multiword = true;
                        } else if ((priv == "VIEW" || priv == "view") && (next == "DEFINITION" || next == "definition")) {
                            is_multiword = true;
                        } else if ((priv == "ALTER" || priv == "alter") && (next == "ANY" || next == "any")) {
                            // ALTER ANY is a two-word prefix for three-word privileges (ALTER ANY USER, ALTER ANY ROLE)
                            is_multiword = true;
                        } else if ((priv == "BIGQUERY" || priv == "bigquery") &&
                                   (next == "READER" || next == "reader" || next == "EDITOR" || next == "editor" ||
                                    next == "OWNER" || next == "owner" || next == "VIEWER" || next == "viewer")) {
                            is_multiword = true;
                        }

                        if (is_multiword) {
                            stmt->privileges.push_back(advance().text);  // Include second word

                            // Check for three-word privileges like "ALTER ANY USER"
                            if (!is_eof() && !check(TK::ON) && !check(TK::COMMA) &&
                                ((priv == "ALTER" || priv == "alter") || (priv == "GRANT" || priv == "grant"))) {
                                std::string_view third = current().text;
                                if (third == "USER" || third == "user" || third == "ROLE" || third == "role" ||
                                    third == "TABLE" || third == "table" || third == "VIEW" || third == "view" ||
                                    third == "INDEX" || third == "index" || third == "PROCEDURE" || third == "procedure" ||
                                    third == "FUNCTION" || third == "function" || third == "SCHEMA" || third == "schema" ||
                                    third == "DATABASE" || third == "database" || third == "SEQUENCE" || third == "sequence" ||
                                    third == "FOR" || third == "for") {
                                    stmt->privileges.push_back(advance().text);  // Include third word
                                }
                            }
                        }
                    }
                }
            }
        } while (match(TK::COMMA));

        // Check if this is a role grant (no ON clause) or privilege grant (has ON clause)
        // Role grants: GRANT role_name TO user
        // Privilege grants: GRANT privilege ON object TO user
        if (check(TK::ON)) {
            (void)advance();  // consume ON

            // Parse optional object type (TABLE, SCHEMA, DATABASE, etc.) and object name(s)
            // Strategy: consume tokens until we hit TO keyword
            // Need to capture entire text including commas for multiple objects
            size_t object_start = current().start;
            size_t object_end = object_start;

            std::vector<std::string_view> object_parts;
            while (!is_eof() && current().text != "TO" && current().text != "to") {
                object_parts.push_back(current().text);
                object_end = current().end;
                (void)advance();

                // Skip DOT for qualified names (schema.table)
                if (check(TK::DOT)) {
                    (void)advance();  // Skip the DOT token
                    if (!is_eof() && current().text != "TO" && current().text != "to") {
                        // Append the next part after the dot
                        object_parts.back() = this->arena().copy_source(
                            std::string(object_parts.back()) + "." + std::string(current().text));
                        object_end = current().end;
                        (void)advance();
                    }
                }

                // Handle DOUBLE_COLON for SQL Server LOGIN::name syntax
                // Unlike DOT, we push :: as a separate qualified name (not merged with previous)
                if (!is_eof() && current().text == "::") {
                    std::string colon_name = "::";
                    object_end = current().end;
                    (void)advance();  // Skip the :: token
                    if (!is_eof() && current().text != "TO" && current().text != "to") {
                        // Create "::name" as a separate element
                        colon_name += std::string(current().text);
                        object_end = current().end;
                        (void)advance();
                    }
                    object_parts.push_back(this->arena().copy_source(colon_name));
                }

                // Skip comma for multiple objects
                if (check(TK::COMMA)) {
                    object_end = current().end;
                    (void)advance();
                }
            }

            // Check if first part is an object type keyword (TABLE, SCHEMA, DATABASE, FUNCTION, etc.)
            if (object_parts.size() >= 2 &&
                (object_parts[0] == "TABLE" || object_parts[0] == "SCHEMA" || object_parts[0] == "DATABASE" ||
                 object_parts[0] == "FUNCTION" || object_parts[0] == "PROCEDURE" || object_parts[0] == "SEQUENCE" ||
                 object_parts[0] == "WAREHOUSE" || object_parts[0] == "STAGE" || object_parts[0] == "DATASET" ||
                 object_parts[0] == "LOGIN")) {
                stmt->object_type = object_parts[0];
                // Concatenate remaining parts without spaces (DOT already merged, DOUBLE_COLON preserved)
                std::string name;
                for (size_t i = 1; i < object_parts.size(); ++i) {
                    name += object_parts[i];
                }
                // Trim leading/trailing whitespace
                size_t start = 0;
                while (start < name.size() && (name[start] == ' ' || name[start] == '\t')) ++start;
                size_t end = name.size();
                while (end > start && (name[end-1] == ' ' || name[end-1] == '\t')) --end;
                stmt->object_name = this->arena().copy_source(name.substr(start, end - start));
            } else {
                // No object type - use entire range as object name(s)
                stmt->object_name = this->arena().copy_source(std::string(source_.substr(object_start, object_end - object_start)));
            }
        }
        // else: role grant - no ON clause, object_name remains empty

        // Expect TO keyword
        if (!is_eof() && (current().text == "TO" || current().text == "to")) {
            (void)advance();
        } else {
            error("Expected TO keyword in GRANT statement");
        }

        // Parse grantees (can be keywords like PUBLIC or identifiers)
        do {
            if (!is_eof() && !check(TK::WITH) && !check(TK::SEMICOLON)) {
                stmt->grantees.push_back(advance().text);
            }
        } while (match(TK::COMMA));

        // Validate that we have at least one grantee
        if (stmt->grantees.empty()) {
            error("Expected grantee name after TO");
        }

        if (match(TK::WITH)) {
            // WITH GRANT OPTION, WITH ADMIN OPTION, or WITH HIERARCHY OPTION
            if (check(TK::GRANT)) {
                (void)advance();  // consume GRANT
                if (check(TK::IDENTIFIER) && (current().text == "OPTION" || current().text == "option")) {
                    (void)advance();
                    stmt->with_grant_option = true;
                }
            } else if (check(TK::IDENTIFIER) && (current().text == "ADMIN" || current().text == "admin")) {
                (void)advance();  // consume ADMIN
                if (check(TK::IDENTIFIER) && (current().text == "OPTION" || current().text == "option")) {
                    (void)advance();
                    stmt->with_admin_option = true;
                }
            } else if (check(TK::IDENTIFIER) && (current().text == "HIERARCHY" || current().text == "hierarchy")) {
                (void)advance();  // consume HIERARCHY
                if (check(TK::IDENTIFIER) && (current().text == "OPTION" || current().text == "option")) {
                    (void)advance();
                    stmt->with_hierarchy_option = true;
                }
            }
        }
        return stmt;
    }

    RevokeStmt* parse_revoke() {
        auto stmt = this->template create_node<RevokeStmt>();
        expect(TK::REVOKE);

        // Check for GRANT OPTION FOR or ADMIN OPTION FOR prefixes
        if (check(TK::GRANT)) {
            (void)advance();  // consume GRANT
            if (check(TK::IDENTIFIER) && (current().text == "OPTION" || current().text == "option")) {
                (void)advance();  // consume OPTION
                if (check(TK::FOR) || (check(TK::IDENTIFIER) && (current().text == "FOR" || current().text == "for"))) {
                    (void)advance();  // consume FOR
                    stmt->grant_option_for = true;
                }
            }
        } else if (check(TK::IDENTIFIER) && (current().text == "ADMIN" || current().text == "admin")) {
            (void)advance();  // consume ADMIN
            if (check(TK::IDENTIFIER) && (current().text == "OPTION" || current().text == "option")) {
                (void)advance();  // consume OPTION
                if (check(TK::FOR) || (check(TK::IDENTIFIER) && (current().text == "FOR" || current().text == "for"))) {
                    (void)advance();  // consume FOR
                    stmt->admin_option_for = true;
                }
            }
        }

        // Parse privileges - can be keywords (SELECT, INSERT, UPDATE, DELETE, ALL, etc.) or identifiers
        // Can also have column lists: UPDATE(col1, col2) or REFERENCES(col)
        do {
            if (!is_eof() && !check(TK::ON)) {
                auto priv = advance().text;

                // Check for column-level privilege: PRIVILEGE(col1, col2, ...)
                if (check(TK::LPAREN)) {
                    // Capture the privilege with its column list as a single string
                    size_t start = priv.data() - source_.data();
                    (void)advance();  // consume LPAREN

                    // Skip to closing paren, counting nested parens
                    int paren_depth = 1;
                    bool has_content = false;  // Track if there's anything between parens
                    while (!is_eof() && paren_depth > 0) {
                        if (check(TK::LPAREN)) paren_depth++;
                        if (check(TK::RPAREN)) paren_depth--;
                        if (paren_depth > 0) {
                            has_content = true;  // Found at least one token
                            (void)advance();
                        }
                    }

                    if (check(TK::RPAREN)) {
                        size_t end = current().end;
                        (void)advance();  // consume RPAREN

                        // Validate that column list is not empty
                        if (!has_content) {
                            error("Column list cannot be empty in privilege specification");
                        }

                        // Store entire privilege with column list
                        std::string_view full_priv = source_.substr(start, end - start);
                        stmt->privileges.push_back(this->arena().copy_source(std::string(full_priv)));
                    } else {
                        error("Expected closing parenthesis for column-level privilege");
                    }
                } else {
                    // Regular privilege without columns
                    stmt->privileges.push_back(priv);

                    // Handle multi-word privileges by checking for known second words
                    // This handles: ALL PRIVILEGES, SHOW VIEW, CREATE VIEW, LOCK TABLES, GRANT OPTION,
                    // TAKE OWNERSHIP, VIEW DEFINITION, ALTER ANY, BIGQUERY READER/EDITOR/OWNER/VIEWER
                    if (!is_eof() && !check(TK::ON) && !check(TK::COMMA)) {
                        std::string_view next = current().text;
                        bool is_multiword = false;

                        if ((priv == "ALL" || priv == "all") && (next == "PRIVILEGES" || next == "privileges")) {
                            is_multiword = true;
                        } else if ((priv == "SHOW" || priv == "show") && (next == "VIEW" || next == "view")) {
                            is_multiword = true;
                        } else if ((priv == "CREATE" || priv == "create") && (next == "VIEW" || next == "view")) {
                            is_multiword = true;
                        } else if ((priv == "LOCK" || priv == "lock") && (next == "TABLES" || next == "tables")) {
                            is_multiword = true;
                        } else if ((priv == "GRANT" || priv == "grant") && (next == "OPTION" || next == "option")) {
                            is_multiword = true;
                        } else if ((priv == "TAKE" || priv == "take") && (next == "OWNERSHIP" || next == "ownership")) {
                            is_multiword = true;
                        } else if ((priv == "VIEW" || priv == "view") && (next == "DEFINITION" || next == "definition")) {
                            is_multiword = true;
                        } else if ((priv == "ALTER" || priv == "alter") && (next == "ANY" || next == "any")) {
                            // ALTER ANY is a two-word prefix for three-word privileges (ALTER ANY USER, ALTER ANY ROLE)
                            is_multiword = true;
                        } else if ((priv == "BIGQUERY" || priv == "bigquery") &&
                                   (next == "READER" || next == "reader" || next == "EDITOR" || next == "editor" ||
                                    next == "OWNER" || next == "owner" || next == "VIEWER" || next == "viewer")) {
                            is_multiword = true;
                        }

                        if (is_multiword) {
                            stmt->privileges.push_back(advance().text);  // Include second word

                            // Check for three-word privileges like "ALTER ANY USER"
                            if (!is_eof() && !check(TK::ON) && !check(TK::COMMA) &&
                                ((priv == "ALTER" || priv == "alter") || (priv == "GRANT" || priv == "grant"))) {
                                std::string_view third = current().text;
                                if (third == "USER" || third == "user" || third == "ROLE" || third == "role" ||
                                    third == "TABLE" || third == "table" || third == "VIEW" || third == "view" ||
                                    third == "INDEX" || third == "index" || third == "PROCEDURE" || third == "procedure" ||
                                    third == "FUNCTION" || third == "function" || third == "SCHEMA" || third == "schema" ||
                                    third == "DATABASE" || third == "database" || third == "SEQUENCE" || third == "sequence" ||
                                    third == "FOR" || third == "for") {
                                    stmt->privileges.push_back(advance().text);  // Include third word
                                }
                            }
                        }
                    }
                }
            }
        } while (match(TK::COMMA));

        // Check if this is a role revoke (no ON clause) or privilege revoke (has ON clause)
        if (!check(TK::ON)) {
            // Role revoke: REVOKE role_name FROM user (no ON clause)
            // Skip object parsing and go straight to FROM
            expect(TK::FROM);
            // Parse grantees
            do {
                if (!is_eof() && !check(TK::SEMICOLON) &&
                    !(check(TK::IDENTIFIER) && (current().text == "CASCADE" || current().text == "cascade" ||
                                               current().text == "RESTRICT" || current().text == "restrict"))) {
                    stmt->grantees.push_back(advance().text);
                }
            } while (match(TK::COMMA));

            // Validate that we have at least one grantee
            if (stmt->grantees.empty()) {
                error("Expected grantee name after FROM");
            }

            // Check for CASCADE or RESTRICT keyword
            if (check(TK::IDENTIFIER) && (current().text == "CASCADE" || current().text == "cascade")) {
                (void)advance();
                stmt->cascade = true;
            } else if (check(TK::IDENTIFIER) && (current().text == "RESTRICT" || current().text == "restrict")) {
                (void)advance();
                stmt->restrict = true;
            }
            return stmt;
        }

        expect(TK::ON);
        // Parse optional object type and object name(s) - consume tokens until we hit FROM keyword
        // Need to capture entire text including commas for multiple objects
        size_t object_start = current().start;
        size_t object_end = object_start;

        std::vector<std::string_view> object_parts;
        while (!is_eof() && current().text != "FROM" && current().text != "from") {
            object_parts.push_back(current().text);
            object_end = current().end;
            (void)advance();

            // Skip DOT for qualified names (schema.table)
            if (check(TK::DOT)) {
                (void)advance();  // Skip the DOT token
                if (!is_eof() && current().text != "FROM" && current().text != "from") {
                    // Append the next part after the dot
                    object_parts.back() = this->arena().copy_source(
                        std::string(object_parts.back()) + "." + std::string(current().text));
                    object_end = current().end;
                    (void)advance();
                }
            }

            // Handle DOUBLE_COLON for SQL Server LOGIN::name syntax
            // Unlike DOT, we push :: as a separate qualified name (not merged with previous)
            if (!is_eof() && current().text == "::") {
                std::string colon_name = "::";
                object_end = current().end;
                (void)advance();  // Skip the :: token
                if (!is_eof() && current().text != "FROM" && current().text != "from") {
                    // Create "::name" as a separate element
                    colon_name += std::string(current().text);
                    object_end = current().end;
                    (void)advance();
                }
                object_parts.push_back(this->arena().copy_source(colon_name));
            }

            // Skip comma for multiple objects
            if (check(TK::COMMA)) {
                object_end = current().end;
                (void)advance();
            }
        }

        // Check if first part is an object type keyword (TABLE, SCHEMA, DATABASE, FUNCTION, etc.)
        if (object_parts.size() >= 2 &&
            (object_parts[0] == "TABLE" || object_parts[0] == "SCHEMA" || object_parts[0] == "DATABASE" ||
             object_parts[0] == "FUNCTION" || object_parts[0] == "PROCEDURE" || object_parts[0] == "SEQUENCE" ||
             object_parts[0] == "LOGIN")) {
            stmt->object_type = object_parts[0];
            // Concatenate remaining parts without spaces (DOT already merged, DOUBLE_COLON preserved)
            std::string name;
            for (size_t i = 1; i < object_parts.size(); ++i) {
                name += object_parts[i];
            }
            // Trim leading/trailing whitespace
            size_t start = 0;
            while (start < name.size() && (name[start] == ' ' || name[start] == '\t')) ++start;
            size_t end = name.size();
            while (end > start && (name[end-1] == ' ' || name[end-1] == '\t')) --end;
            stmt->object_name = this->arena().copy_source(name.substr(start, end - start));
        } else {
            // No object type - use entire range as object name(s)
            stmt->object_name = this->arena().copy_source(std::string(source_.substr(object_start, object_end - object_start)));
        }

        expect(TK::FROM);
        // Parse grantees
        do {
            if (!is_eof() && !check(TK::SEMICOLON) &&
                !(check(TK::IDENTIFIER) && (current().text == "CASCADE" || current().text == "cascade" ||
                                           current().text == "RESTRICT" || current().text == "restrict"))) {
                stmt->grantees.push_back(advance().text);
            }
        } while (match(TK::COMMA));

        // Validate that we have at least one grantee
        if (stmt->grantees.empty()) {
            error("Expected grantee name after FROM");
        }

        // Check for CASCADE or RESTRICT keyword
        if (check(TK::IDENTIFIER) && (current().text == "CASCADE" || current().text == "cascade")) {
            (void)advance();
            stmt->cascade = true;
        } else if (check(TK::IDENTIFIER) && (current().text == "RESTRICT" || current().text == "restrict")) {
            (void)advance();
            stmt->restrict = true;
        }
        return stmt;
    }

    CallProcedureStmt* parse_call() {
        auto stmt = this->template create_node<CallProcedureStmt>();
        expect(TK::CALL);
        if (check(TK::IDENTIFIER)) {
            stmt->name = advance().text;
        }
        expect(TK::LPAREN);
        if (!check(TK::RPAREN)) {
            do {
                stmt->arguments.push_back(parse_expression());
            } while (match(TK::COMMA));
        }
        expect(TK::RPAREN);
        return stmt;
    }

    DelimiterStmt* parse_delimiter() {
        auto stmt = this->template create_node<DelimiterStmt>();
        expect(TK::DELIMITER_KW);

        // The delimiter can be any sequence of characters
        // Special case: if delimiter is semicolon itself, consume it
        std::string delimiter_str;

        if (check(TK::SEMICOLON)) {
            // Special case: DELIMITER ;
            delimiter_str = ";";
            (void)advance();
        } else {
            // Consume all tokens until semicolon/EOF and concatenate their text
            while (!is_eof() && !check(TK::SEMICOLON)) {
                const auto& tok = current();
                if (!tok.text.empty()) {
                    delimiter_str += std::string(tok.text);
                }
                (void)advance();
            }
        }

        // Copy the concatenated string into the arena
        stmt->delimiter = this->arena().copy_source(delimiter_str);

        return stmt;
    }

    DoBlock* parse_do() {
        auto stmt = this->template create_node<DoBlock>();
        expect(TK::DO);

        // Optional LANGUAGE clause - check if next token text is "LANGUAGE"
        if (!is_eof() && !check(TK::SEMICOLON)) {
            std::string_view token_text = current().text;
            // Check if current token is "LANGUAGE" (case-insensitive)
            if ((token_text.size() == 8) &&
                (token_text[0] == 'L' || token_text[0] == 'l') &&
                (token_text[1] == 'A' || token_text[1] == 'a') &&
                (token_text[2] == 'N' || token_text[2] == 'n') &&
                (token_text[3] == 'G' || token_text[3] == 'g') &&
                (token_text[4] == 'U' || token_text[4] == 'u') &&
                (token_text[5] == 'A' || token_text[5] == 'a') &&
                (token_text[6] == 'G' || token_text[6] == 'g') &&
                (token_text[7] == 'E' || token_text[7] == 'e')) {
                (void)advance();  // consume LANGUAGE
                // Next token is the language name
                if (!is_eof() && !check(TK::SEMICOLON)) {
                    stmt->language = advance().text;
                }
            }
        }

        // Code block - capture everything from current position to end
        // The code includes the delimiters ($$, $custom$, etc.)
        size_t block_start = current().start;
        size_t block_end = block_start;

        // Capture all remaining tokens until EOF or semicolon
        while (!is_eof() && !check(TK::SEMICOLON)) {
            block_end = current().end;
            (void)advance();
        }

        // Extract the code block from source (preserves original text including delimiters)
        if (block_end > block_start) {
            stmt->code_block = source_.substr(block_start, block_end - block_start);
        }

        return stmt;
    }

    // ========================================================================
    // Dialect-Specific Statement Parsers
    // ========================================================================

    InsertStmt* parse_upsert() {
        // UPSERT INTO is CockroachDB's insert-or-update. The generator writes it only where it exists.
        auto stmt = this->template create_node<InsertStmt>();
        stmt->upsert = true;
        expect(TK::UPSERT);
        expect(TK::INTO);

        // Table name
        stmt->table = parse_table_ref();

        // Optional column list
        if (match(TK::LPAREN)) {
            stmt->columns = parse_column_names_after_paren();
        }

        // VALUES
        if (check(TK::SELECT) || check(TK::WITH)) {
            stmt->select_query = static_cast<SelectStmt*>(parse_select());
        } else {
            expect(TK::VALUES);
            do {
                expect(TK::LPAREN);
                std::vector<SQLNode*> row;
                do {
                    row.push_back(parse_expression());
                } while (match(TK::COMMA));
                expect(TK::RPAREN);
                stmt->values.push_back(row);
            } while (match(TK::COMMA));
        }

        return stmt;
    }

    ShowStmt* parse_tail() {
        // TAIL table_name (Materialize)
        auto stmt = this->template create_node<ShowStmt>();
        expect(TK::TAIL);
        if (check(TK::IDENTIFIER)) {
            stmt->what = advance().text;
        }
        return stmt;
    }

    TruncateStmt* parse_optimize() {
        // OPTIMIZE table ZORDER BY (col) (Databricks) - use TruncateStmt as generic container
        auto stmt = this->template create_node<TruncateStmt>();
        const size_t start = this->pos_;
        expect(TK::OPTIMIZE);
        stmt->table = parse_table_ref();
        keep_unread(stmt);
        // It is not a TRUNCATE: the whole statement is text that cannot be written
        mark_statement_unread(stmt, start);
        return stmt;
    }

    AnalyzeStmt* parse_compute_stats() {
        // COMPUTE STATS table (Impala/Hive) - treat as ANALYZE
        auto stmt = this->template create_node<AnalyzeStmt>();
        expect(TK::COMPUTE);
        expect(TK::STATS);
        if (check(TK::IDENTIFIER)) {
            stmt->tables.push_back(parse_table_ref());
        }
        return stmt;
    }

    TruncateStmt* parse_cache_table() {
        // CACHE TABLE table (Spark) - use TruncateStmt as generic container
        auto stmt = this->template create_node<TruncateStmt>();
        const size_t start = this->pos_;
        if (check(TK::IDENTIFIER) && (current().text == "CACHE" || current().text == "cache")) {
            (void)advance();  // consume CACHE
        }
        expect(TK::TABLE);
        stmt->table = parse_table_ref();
        keep_unread(stmt);
        // It is not a TRUNCATE: the whole statement is text that cannot be written
        mark_statement_unread(stmt, start);
        return stmt;
    }

    // ========================================================================
    // Stored Procedure/Function Parsers
    // ========================================================================

    CreateProcedureStmt* parse_create_procedure(bool or_replace) {
        auto stmt = this->template create_node<CreateProcedureStmt>();
        stmt->or_replace = or_replace;

        // PROCEDURE or FUNCTION (handle both PROCEDURE and PROCEDURE_KW token types)
        if (match(TK::PROCEDURE) || match(TK::PROCEDURE_KW)) {
            stmt->is_function = false;
        } else if (match(TK::FUNCTION)) {
            stmt->is_function = true;
        } else {
            error("Expected PROCEDURE or FUNCTION");
        }

        // Procedure/function name (allow keywords as identifiers)
        if (!check(TK::IDENTIFIER) && !check(TK::ADD) && !check(TK::COUNT) &&
            !check(TK::SUM) && !check(TK::MAX) && !check(TK::MIN) && !check(TK::AVG)) {
            error("Expected procedure/function name");
        }
        stmt->name = advance().text;

        // Parameters: ([mode] name type, ...) or (name [mode] type, ...)
        expect(TK::LPAREN);
        if (!check(TK::RPAREN)) {
            do {
                ProcedureParameter param;

                // Check for mode before name: IN, OUT, INOUT (PostgreSQL/T-SQL style)
                if (check(TK::IN)) {
                    param.mode = advance().text;
                } else if (check(TK::IDENTIFIER)) {
                    std::string_view word = current().text;
                    if (word == "OUT" || word == "out") {
                        param.mode = advance().text;
                    } else if (word == "INOUT" || word == "inout") {
                        param.mode = advance().text;
                    }
                }

                // Parameter name
                if (check(TK::IDENTIFIER)) {
                    param.name = advance().text;
                }

                // Check for mode after name: IN, OUT, INOUT (Oracle style)
                if (param.mode.empty()) {
                    if (check(TK::IN)) {
                        param.mode = advance().text;
                    } else if (check(TK::IDENTIFIER)) {
                        std::string_view word = current().text;
                        if (word == "OUT" || word == "out") {
                            param.mode = advance().text;
                        } else if (word == "INOUT" || word == "inout") {
                            param.mode = advance().text;
                        }
                    }
                }

                // Parameter type - extract from source preserving original spacing
                // Need to count parentheses to handle types like VARCHAR(100)
                size_t type_start = current().start;
                size_t type_end = type_start;
                int paren_depth = 0;
                while (true) {
                    if (is_eof()) break;
                    if (check(TK::LPAREN)) {
                        paren_depth++;
                    } else if (check(TK::RPAREN)) {
                        if (paren_depth == 0) break;  // Parameter list closing paren
                        paren_depth--;
                    } else if (check(TK::COMMA) && paren_depth == 0) {
                        break;  // Next parameter
                    }
                    type_end = current().end;
                    (void)advance();
                }
                // Extract substring from source (preserves original spacing)
                std::string_view type_view = source_.substr(type_start, type_end - type_start);
                param.type = this->arena().copy_source(std::string(type_view));

                stmt->parameters.push_back(param);
            } while (match(TK::COMMA));
        }
        expect(TK::RPAREN);

        // RETURNS type (for functions) - capture full return type including parentheses
        if (stmt->is_function && (check(TK::RETURNS) ||
            (check(TK::IDENTIFIER) && (current().text == "RETURNS" || current().text == "returns")))) {
            (void)advance();  // consume RETURNS

            if (!check(TK::AS) && !check(TK::BEGIN) && !is_eof()) {
                // Capture complete return type with parentheses (e.g., VARCHAR(100))
                // Similar to parameter type parsing
                size_t type_start = current().start;
                size_t type_end = type_start;
                int paren_depth = 0;

                while (!is_eof() && !check(TK::AS) && !check(TK::BEGIN) &&
                       !check(TK::LANGUAGE) &&
                       !(check(TK::IDENTIFIER) && (current().text == "LANGUAGE" || current().text == "language"))) {
                    if (check(TK::LPAREN)) {
                        paren_depth++;
                    } else if (check(TK::RPAREN)) {
                        if (paren_depth == 0) break;  // Not part of type
                        paren_depth--;
                    }
                    type_end = current().end;
                    (void)advance();
                }

                // Extract substring from source (preserves original spacing and parentheses)
                std::string_view type_view = source_.substr(type_start, type_end - type_start);
                stmt->return_type = this->arena().copy_source(std::string(type_view));
            }
        }

        // LANGUAGE clause (optional, PostgreSQL)
        if (check(TK::LANGUAGE) || (check(TK::IDENTIFIER) && (current().text == "LANGUAGE" || current().text == "language"))) {
            (void)advance();  // consume LANGUAGE
            // Accept any token type for the language name (could be keyword like plpgsql, not just IDENTIFIER)
            if (!check(TK::AS) && !check(TK::BEGIN) && !is_eof()) {
                stmt->language = advance().text;
            }
        }

        // AS keyword (optional)
        (void)match(TK::AS);

        // Body: BEGIN ... END (may contain EXCEPTION handlers)
        if (check(TK::BEGIN)) {
            auto body_block = parse_begin();

            // Extract statements from the block (could be BeginEndBlock or ExceptionBlock)
            if (body_block->type == SQLNodeKind::BEGIN_END_BLOCK) {
                auto* block = static_cast<BeginEndBlock*>(body_block);
                stmt->body = block->statements;
            } else if (body_block->type == SQLNodeKind::EXCEPTION_BLOCK) {
                // If there's an EXCEPTION block, store it as a single statement in the body
                stmt->body.push_back(body_block);
            }
        }

        return stmt;
    }

    DropProcedureStmt* parse_drop_procedure() {
        auto stmt = this->template create_node<DropProcedureStmt>();

        // PROCEDURE or FUNCTION (handle both PROCEDURE and PROCEDURE_KW token types)
        if (match(TK::PROCEDURE) || match(TK::PROCEDURE_KW)) {
            stmt->is_function = false;
        } else if (match(TK::FUNCTION)) {
            stmt->is_function = true;
        } else {
            error("Expected PROCEDURE or FUNCTION");
        }

        // IF EXISTS?
        if (match(TK::IF)) {
            expect(TK::EXISTS);
            stmt->if_exists = true;
        }

        if (check(TK::IDENTIFIER)) {
            stmt->name = advance().text;
        }

        return stmt;
    }

    SQLNode* parse_declare() {
        expect(TK::DECLARE);

        // Skip whitespace tokens if tokenizer produces them
        while (!is_eof() && current().text.empty()) {
            (void)advance();
        }

        // Check if it's a cursor or variable declaration
        // Many keywords can be used as identifiers in DECLARE context
        if (check(TK::IDENTIFIER) || check(TK::TEMP) || check(TK::COUNT) ||
            check(TK::SUM) || check(TK::AVG) || check(TK::MIN) || check(TK::MAX) ||
            check(TK::ORDER) || check(TK::RANK)) {
            auto name_tok = current();
            (void)advance();

            // Skip whitespace after variable name too
            while (!is_eof() && current().text.empty()) {
                (void)advance();
            }

            // Check for SCROLL or CURSOR keywords (cursor declaration)
            bool is_cursor = check(TK::CURSOR) || check(TK::SCROLL);

            if (is_cursor) {
                // Cursor declaration: DECLARE name [SCROLL] CURSOR FOR query
                auto stmt = this->template create_node<DeclareCursorStmt>();
                stmt->cursor_name = name_tok.text;

                // Check for SCROLL keyword (optional, comes before CURSOR)
                if (check(TK::SCROLL)) {
                    stmt->scroll = true;
                    (void)advance();

                    // Skip whitespace
                    while (!is_eof() && current().text.empty()) {
                        (void)advance();
                    }
                }

                // CURSOR keyword (required)
                if (check(TK::CURSOR)) {
                    (void)advance();
                } else {
                    error("Expected CURSOR keyword in cursor declaration");
                }

                // FOR keyword
                if (check(TK::FOR)) {
                    (void)advance();
                    stmt->query = static_cast<SelectStmt*>(parse_select());
                }

                return stmt;
            } else {
                // Variable declaration: DECLARE var_name type [DEFAULT value]
                auto stmt = this->template create_node<DeclareVarStmt>();
                stmt->variable_name = name_tok.text;

                // Parse type - concatenate tokens and copy to arena
                std::string type_str;
                while (!check(TK::SEMICOLON) && !check(TK::DEFAULT) &&
                       !check(TK::EQ) && !check(TK::END) && !check(TK::COLON_EQUALS) && !is_eof()) {
                    if (!current().text.empty()) {
                        type_str += std::string(current().text);
                    }
                    (void)advance();
                }
                // Copy the type string into the arena so it persists
                stmt->type = this->arena().copy_source(type_str);

                // DEFAULT value? (supports =, :=, or DEFAULT keyword)
                if (match(TK::DEFAULT) || match(TK::EQ) || match(TK::COLON_EQUALS)) {
                    stmt->default_value = parse_expression();
                }

                return stmt;
            }
        }

        error("Expected variable or cursor name after DECLARE");
        return nullptr;
    }

    IfStmt* parse_if() {
        auto stmt = this->template create_node<IfStmt>();
        expect(TK::IF_KW);

        stmt->condition = parse_expression();
        expect(TK::THEN);

        // Parse THEN body until ELSIF, ELSEIF, ELSE or END IF
        while (!check(TK::END) && !check(TK::ELSE) && !check(TK::ELSEIF) && !cur_word("ELSIF") && !check(TK::ENDIF) && !is_eof()) {
            // Skip semicolons
            if (match(TK::SEMICOLON)) {
                continue;
            }
            stmt->then_stmts.push_back(parse_statement());
        }

        // ELSIF and ELSEIF clauses - use elseif_branches field (supports multiple)
        while (check(TK::ELSEIF) || cur_word("ELSIF")) {
            (void)advance();
            SQLNode* elsif_condition = parse_expression();
            expect(TK::THEN);

            std::vector<SQLNode*> elsif_stmts;
            while (!check(TK::END) && !check(TK::ELSE) && !check(TK::ELSEIF) && !cur_word("ELSIF") && !check(TK::ENDIF) && !is_eof()) {
                // Skip semicolons
                if (match(TK::SEMICOLON)) {
                    continue;
                }
                elsif_stmts.push_back(parse_statement());
            }

            stmt->elseif_branches.emplace_back(elsif_condition, elsif_stmts);
        }

        // ELSE clause
        if (match(TK::ELSE)) {
            while (!check(TK::END) && !check(TK::ENDIF) && !is_eof()) {
                // Skip semicolons
                if (match(TK::SEMICOLON)) {
                    continue;
                }
                stmt->else_stmts.push_back(parse_statement());
            }
        }

        // END IF or ENDIF
        if (match(TK::ENDIF)) {
            // ENDIF (single token) - already consumed
        } else {
            expect(TK::END);
            // Optional IF after END (use IF_KW token type, not IF)
            if (check(TK::IF_KW) || (check(TK::IDENTIFIER) && (current().text == "IF" || current().text == "if"))) {
                (void)advance();
            }
        }

        return stmt;
    }

    WhileLoop* parse_while_loop() {
        auto stmt = this->template create_node<WhileLoop>();
        expect(TK::WHILE);

        stmt->condition = parse_expression();

        // DO or LOOP keyword (optional in some dialects)
        if (check(TK::DO) || check(TK::LOOP)) {
            (void)advance();
        }

        // Parse body until END WHILE, ENDWHILE, or END LOOP
        while (!check(TK::END) && !check(TK::ENDWHILE) && !is_eof()) {
            // Skip semicolons
            if (match(TK::SEMICOLON)) {
                continue;
            }
            stmt->body.push_back(parse_statement());
        }

        // END WHILE, ENDWHILE, or END LOOP
        if (match(TK::ENDWHILE)) {
            // ENDWHILE (single token) - already consumed
        } else {
            expect(TK::END);
            // Optional LOOP or WHILE after END
            if (check(TK::LOOP) || check(TK::WHILE)) {
                (void)advance();
            }
        }

        return stmt;
    }

    ForLoop* parse_for_loop() {
        auto stmt = this->template create_node<ForLoop>();
        expect(TK::FOR);

        // Loop variable
        if (check(TK::IDENTIFIER) || check(TK::TEMP)) {
            stmt->variable = advance().text;
        }

        // IN keyword
        expect(TK::IN);

        // Range: start..end
        stmt->start_value = parse_expression();
        expect(TK::DOUBLE_DOT);
        stmt->end_value = parse_expression();

        // LOOP keyword
        if (check(TK::LOOP)) {
            (void)advance();
        }

        // Parse body
        while (!check(TK::END) && !check(TK::ENDLOOP) && !is_eof()) {
            // Skip semicolons
            if (match(TK::SEMICOLON)) {
                continue;
            }
            stmt->body.push_back(parse_statement());
        }

        // END LOOP or ENDLOOP
        if (match(TK::ENDLOOP)) {
            // ENDLOOP (single token) - already consumed
        } else {
            expect(TK::END);
            // Optional LOOP after END
            if (check(TK::LOOP)) {
                (void)advance();
            }
        }

        return stmt;
    }

    LoopStmt* parse_loop() {
        auto stmt = this->template create_node<LoopStmt>();
        expect(TK::LOOP);

        // Parse body until END LOOP or ENDLOOP
        while (!check(TK::END) && !check(TK::ENDLOOP) && !is_eof()) {
            // Skip semicolons
            if (match(TK::SEMICOLON)) {
                continue;
            }
            stmt->body.push_back(parse_statement());
        }

        // END LOOP or ENDLOOP
        if (match(TK::ENDLOOP)) {
            // ENDLOOP (single token) - already consumed
        } else {
            expect(TK::END);
            // Optional LOOP after END
            if (check(TK::LOOP)) {
                (void)advance();
            }
        }

        return stmt;
    }

    RaiseStmt* parse_raise() {
        auto stmt = this->template create_node<RaiseStmt>();

        // Check if this is RAISE or SIGNAL
        if (check(TK::RAISE)) {
            (void)advance();

            // PostgreSQL RAISE: RAISE level 'message'
            // Level: EXCEPTION, NOTICE, WARNING, INFO, LOG, DEBUG
            if (check(TK::IDENTIFIER) || check(TK::EXCEPTION)) {
                stmt->level = advance().text;
            }

            // Message string
            if (check(TK::STRING)) {
                stmt->message = advance().text;
            }
        } else if (check(TK::SIGNAL)) {
            (void)advance();
            stmt->level = "SIGNAL";

            // MySQL SIGNAL: SIGNAL SQLSTATE 'value' [SET MESSAGE_TEXT = 'msg']
            if (check(TK::IDENTIFIER) &&
                (current().text == "SQLSTATE" || current().text == "sqlstate")) {
                (void)advance();
                if (check(TK::STRING)) {
                    stmt->sqlstate = advance().text;
                }
            }

            // SET MESSAGE_TEXT = 'message'
            if (check(TK::SET)) {
                (void)advance();
                // Skip to message text
                while (!check(TK::STRING) && !check(TK::SEMICOLON) && !is_eof()) {
                    (void)advance();
                }
                if (check(TK::STRING)) {
                    stmt->message = advance().text;
                }
            }
        }

        return stmt;
    }

    OpenCursorStmt* parse_open_cursor() {
        auto stmt = this->template create_node<OpenCursorStmt>();
        expect(TK::OPEN);

        if (check(TK::IDENTIFIER)) {
            stmt->cursor_name = advance().text;
        }
        if (match(TK::LPAREN)) {
            if (!check(TK::RPAREN)) {
                do {
                    stmt->args.push_back(parse_expression());
                } while (match(TK::COMMA));
            }
            expect(TK::RPAREN);
        }

        return stmt;
    }

    FetchCursorStmt* parse_fetch_cursor() {
        auto stmt = this->template create_node<FetchCursorStmt>();
        expect(TK::FETCH);

        // Direction keyword (NEXT, PRIOR, FIRST, LAST) - optional
        if (check(TK::NEXT)) {
            stmt->direction = advance().text;
        } else if (check(TK::PRIOR)) {
            stmt->direction = advance().text;
        } else if (check(TK::FIRST)) {
            stmt->direction = advance().text;
        } else if (check(TK::LAST)) {
            stmt->direction = advance().text;
        }

        // FROM keyword (optional)
        if (check(TK::FROM)) {
            (void)advance();
        }

        // Cursor name
        if (check(TK::IDENTIFIER)) {
            stmt->cursor_name = advance().text;
        }

        // INTO variables
        if (check(TK::INTO)) {
            (void)advance();
            do {
                if (check(TK::IDENTIFIER)) {
                    stmt->into_variables.push_back(advance().text);
                }
            } while (match(TK::COMMA));
        }

        return stmt;
    }

    CloseCursorStmt* parse_close_cursor() {
        auto stmt = this->template create_node<CloseCursorStmt>();
        expect(TK::CLOSE);

        if (check(TK::IDENTIFIER)) {
            stmt->cursor_name = advance().text;
        }

        return stmt;
    }

    ReturnStmt* parse_return() {
        expect(TK::RETURN_KW);

        // Optional return value
        SQLNode* return_value = nullptr;
        if (!check(TK::END) && !check(TK::SEMICOLON) && !check(TK::EXCEPTION) && !is_eof() &&
            !check(TK::ELSE) && !check(TK::ELSEIF) && !check(TK::ENDIF) &&
            !check(TK::ENDLOOP) && !check(TK::ENDWHILE)) {
            return_value = parse_expression();
        }

        return this->template create_node<ReturnStmt>(return_value);
    }

    BreakStmt* parse_break() {
        expect(TK::BREAK);
        return this->template create_node<BreakStmt>();
    }

    BreakStmt* parse_exit() {
        // EXIT is an alias for BREAK
        expect(TK::EXIT);
        return this->template create_node<BreakStmt>();
    }

    ContinueStmt* parse_continue() {
        expect(TK::CONTINUE);
        return this->template create_node<ContinueStmt>();
    }

    AssignmentStmt* parse_assignment() {
        auto stmt = this->template create_node<AssignmentStmt>();

        // Variable name
        if (!check(TK::IDENTIFIER)) {
            error("Expected variable name in assignment");
        }
        stmt->variable_name = advance().text;

        // := operator
        expect(TK::COLON_EQUALS);

        // Value expression
        stmt->value = parse_expression();

        return stmt;
    }

    // ========================================================================
    // Trigger Parsers
    // ========================================================================

    CreateTriggerStmt* parse_create_trigger() {
        auto stmt = this->template create_node<CreateTriggerStmt>();
        expect(TK::TRIGGER);

        // Trigger name
        if (!check(TK::IDENTIFIER)) {
            error("Expected trigger name");
        }
        stmt->name = advance().text;

        // Timing: BEFORE, AFTER, INSTEAD OF
        if (check(TK::IDENTIFIER)) {
            std::string_view timing_word = current().text;
            if (timing_word == "BEFORE" || timing_word == "before") {
                stmt->timing = TriggerTiming::BEFORE;
                (void)advance();
            } else if (timing_word == "AFTER" || timing_word == "after") {
                stmt->timing = TriggerTiming::AFTER;
                (void)advance();
            } else if (timing_word == "INSTEAD" || timing_word == "instead") {
                (void)advance();
                // OF keyword
                if (check(TK::IDENTIFIER) && (current().text == "OF" || current().text == "of")) {
                    (void)advance();
                }
                stmt->timing = TriggerTiming::INSTEAD_OF;
            }
        }

        // Event: INSERT, UPDATE, DELETE
        if (check(TK::INSERT)) {
            stmt->event = TriggerEvent::INSERT;
            (void)advance();
        } else if (check(TK::UPDATE)) {
            stmt->event = TriggerEvent::UPDATE;
            (void)advance();
        } else if (check(TK::DELETE)) {
            stmt->event = TriggerEvent::DELETE;
            (void)advance();
        }

        // ON table_name
        expect(TK::ON);
        if (check(TK::IDENTIFIER)) {
            stmt->table = advance().text;
        }

        // FOR EACH ROW (optional)
        if (check(TK::FOR)) {
            (void)advance();
            if (check(TK::IDENTIFIER) && (current().text == "EACH" || current().text == "each")) {
                (void)advance();
                if (check(TK::ROW) || (check(TK::IDENTIFIER) && (current().text == "ROW" || current().text == "row"))) {
                    (void)advance();
                    stmt->for_each_row = true;
                }
            }
        }

        // Body: BEGIN ... END or just a statement
        if (check(TK::BEGIN)) {
            const size_t body_start = this->pos_;
            (void)advance();
            int depth = 1;
            while (depth > 0 && !is_eof()) {
                if (check(TK::BEGIN)) depth++;
                else if (check(TK::END)) depth--;
                if (depth > 0) (void)advance();
            }
            expect(TK::END);
            mark_statement_unread(stmt, body_start);  // the body is not read
        } else {
            keep_unread(stmt);  // the body is not read
        }

        return stmt;
    }

    DropTriggerStmt* parse_drop_trigger() {
        auto stmt = this->template create_node<DropTriggerStmt>();
        expect(TK::TRIGGER);

        // IF EXISTS?
        if (match(TK::IF)) {
            expect(TK::EXISTS);
            stmt->if_exists = true;
        }

        // Trigger name
        if (check(TK::IDENTIFIER)) {
            stmt->name = advance().text;
        }

        // ON table (optional, dialect-specific)
        if (match(TK::ON)) {
            if (check(TK::IDENTIFIER)) {
                stmt->table = advance().text;
            }
        }

        return stmt;
    }

    // ========================================================================
    // BigQuery ML Parsers
    // ========================================================================

    CreateModelStmt* parse_create_model(bool or_replace) {
        auto stmt = this->template create_node<CreateModelStmt>();
        stmt->or_replace = or_replace;

        // MODEL keyword
        if (check(TK::IDENTIFIER) && (current().text == "MODEL" || current().text == "model")) {
            (void)advance();
        }

        // IF NOT EXISTS?
        stmt->if_not_exists = match_if_not_exists();

        // Model name
        if (check(TK::IDENTIFIER)) {
            stmt->model_ref = parse_table_ref();
            stmt->model_name = stmt->model_ref->table;
        }

        // OPTIONS (key = value, ...)
        if (cur_word("OPTIONS") && peek(1).type == TK::LPAREN) {
            (void)advance();
            parse_option_params(stmt->options);
            for (const auto& opt : stmt->options) {
                if (opt.first == "model_type" && opt.second && opt.second->type == SQLNodeKind::LITERAL) {
                    std::string_view v = static_cast<Literal*>(opt.second)->value;
                    if (v.size() >= 2 && (v.front() == '\'' || v.front() == '"')) v = v.substr(1, v.size() - 2);
                    stmt->model_type = v;
                }
            }
        }

        // AS SELECT ...
        if (match(TK::AS)) {
            stmt->training_query = static_cast<SelectStmt*>(parse_select());
        }

        return stmt;
    }

    DropModelStmt* parse_drop_model() {
        auto stmt = this->template create_node<DropModelStmt>();

        // MODEL keyword
        if (check(TK::IDENTIFIER) && (current().text == "MODEL" || current().text == "model")) {
            (void)advance();
        }

        // IF EXISTS?
        stmt->if_exists = match_if_exists();

        // Model name
        if (check(TK::IDENTIFIER)) {
            stmt->model_ref = parse_table_ref();
            stmt->model_name = stmt->model_ref->table;
        }

        return stmt;
    }

    /// Override token_name for better error messages
    [[nodiscard]] std::string token_name(TK type) const override {
        return std::string(libsqlglot::token_type_name(type));
    }

private:
    bool loop_reader_ = false;  // the caller reads statements in a loop (at_end) or with parse_script

    // ========================================================================
    // Lifetime-Safe Tokenization Helper
    // ========================================================================

    /// Convert SQLDialect to TokenizerConfig
    static libsqlglot::TokenizerConfig dialect_to_tokenizer_config(SQLDialect dialect) noexcept {
        switch (dialect) {
            case SQLDialect::SQLServer:
                return libsqlglot::TokenizerConfig::sqlserver();
            case SQLDialect::MySQL:
                return libsqlglot::TokenizerConfig::mysql();
            case SQLDialect::PostgreSQL:
                return libsqlglot::TokenizerConfig::postgresql();
            case SQLDialect::Snowflake:
                return libsqlglot::TokenizerConfig::snowflake();
            default:
                // Most dialects support # comments (MySQL-style)
                // SQL Server is the exception
                return libsqlglot::TokenizerConfig::default_config();
        }
    }

    struct TokenizeResult {
        std::vector<TokenType> tokens;
        std::string_view source;
    };

    /// Delegating constructor that receives pre-tokenized result
    SQLParser(libglot::Arena& arena, TokenizeResult&& result, SQLDialect dialect)
        : source_(result.source)
        , dialect_(dialect)
        , Base(arena, std::move(result.tokens))
    {}

    /// Copy source into arena and tokenize the arena-owned copy
    /// This ensures all token string_views point to arena memory
    static TokenizeResult tokenize_and_copy(libglot::Arena& arena, std::string_view source, SQLDialect dialect) {
        auto arena_source = arena.copy_source(source);
        auto tokens = tokenize(arena_source, dialect);
        return {std::move(tokens), arena_source};
    }

    // ========================================================================
    // Tokenization (uses libsqlglot's existing tokenizer)
    // ========================================================================

    static std::vector<TokenType> tokenize(std::string_view source, SQLDialect dialect) {
        libsqlglot::LocalStringPool pool;

        // Convert SQLDialect to TokenizerConfig
        libsqlglot::TokenizerConfig config = dialect_to_tokenizer_config(dialect);

        libsqlglot::Tokenizer tokenizer(source, &pool, config);
        auto tokens = tokenizer.tokenize_all();

        // Convert libsqlglot::Token to libglot::Token<TokenKind>
        std::vector<TokenType> result;
        result.reserve(tokens.size());

        for (const auto& tok : tokens) {
            // Extract text from source using start/end offsets (libsqlglot's text is pool-allocated)
            std::string_view token_text = tok.view(source);

            // "a""b" and `a``b` are one name with a quote in it. The tokenizer ends the name at the first
            // closing quote, so the next token starts at once with the same quote: join them.
            if (!result.empty() && tok.type == libsqlglot::TokenType::IDENTIFIER && token_text.size() >= 2 &&
                (token_text.front() == '"' || token_text.front() == '`')) {
                auto& prev = result.back();
                if (prev.type == libsqlglot::TokenType::IDENTIFIER && prev.end == tok.start && prev.text.size() >= 2 &&
                    prev.text.front() == token_text.front() && prev.text.back() == token_text.front()) {
                    prev.end = tok.end;
                    prev.text = source.substr(prev.start, tok.end - prev.start);
                    continue;
                }
            }

            result.push_back(TokenType{
                tok.type,     // type
                tok.start,    // start
                tok.end,      // end
                tok.line,     // line
                tok.col,      // col
                token_text    // text (from source, not pool)
            });
        }

        return result;
    }

    std::string_view source_;
    SQLDialect dialect_;
};

} // namespace libglot::sql
