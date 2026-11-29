// Nothing the query says is left out of the SQL that libglot writes.
#include <catch2/catch_test_macros.hpp>
#include <libglot/sql/parser.h>
#include <libglot/sql/generator.h>
#include <libglot/util/arena.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace libglot::sql;

namespace {

// Writes over the stack that parse() used, so a string_view left pointing into it shows junk.
__attribute__((noinline)) void scramble_stack() {
    volatile char junk[32768];
    for (size_t i = 0; i < sizeof(junk); ++i) junk[i] = 'Z';
    (void)junk[100];
}

std::string gen(const std::string& sql, SQLDialect dialect = SQLDialect::PostgreSQL) {
    libglot::Arena arena;
    SQLParser parser(arena, sql);
    auto* ast = parser.parse_top_level();
    scramble_stack();
    SQLGenerator generator(dialect);
    return generator.generate(ast);
}

// The output, or nothing when the library raises an error.
std::optional<std::string> try_gen(const std::string& sql, SQLDialect dialect) {
    try {
        return gen(sql, dialect);
    } catch (...) {
        return std::nullopt;
    }
}

// Upper case with whitespace and identifier quotes removed, so "a" and A compare equal.
std::string norm(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c)) || c == '"' || c == '`') continue;
        out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

struct Case {
    std::string input;
    std::vector<std::string> accepted;  // normalised PostgreSQL outputs that are right
};

void check_postgres(const std::vector<Case>& cases) {
    for (const auto& c : cases) {
        INFO("input: " << c.input);
        std::string got;
        try {
            got = gen(c.input);
        } catch (const std::exception& e) {
            got = std::string("ERROR ") + e.what();
        }
        INFO("output: " << got);
        bool ok = false;
        for (const auto& a : c.accepted) ok = ok || norm(got) == a;
        CHECK(ok);
    }
}

const std::vector<SQLDialect> kDialects = {
    SQLDialect::PostgreSQL, SQLDialect::MySQL, SQLDialect::SQLite, SQLDialect::SQLServer,
    SQLDialect::Oracle, SQLDialect::BigQuery, SQLDialect::Snowflake, SQLDialect::DuckDB,
    SQLDialect::Redshift, SQLDialect::ClickHouse, SQLDialect::MariaDB, SQLDialect::DB2,
    SQLDialect::Teradata, SQLDialect::SparkSQL, SQLDialect::Trino, SQLDialect::Hive,
};

}  // namespace

TEST_CASE("nothing after :: COLLATE SIMILAR TO FILTER or WITHIN GROUP is lost") {
    check_postgres({
        {"SELECT a::int + 1 FROM t WHERE b = 2",
         {"SELECTA::INT+1FROMTWHEREB=2", "SELECTA::INTEGER+1FROMTWHEREB=2",
          "SELECTCAST(AASINT)+1FROMTWHEREB=2", "SELECTCAST(AASINTEGER)+1FROMTWHEREB=2"}},
        {"SELECT a::numeric(10, 2) FROM t",
         {"SELECTA::NUMERIC(10,2)FROMT", "SELECTCAST(AASNUMERIC(10,2))FROMT",
          "SELECTA::DECIMAL(10,2)FROMT", "SELECTCAST(AASDECIMAL(10,2))FROMT"}},
        {"SELECT a FROM t WHERE s::text = 'x' AND b = 2",
         {"SELECTAFROMTWHERES::TEXT='X'ANDB=2", "SELECTAFROMTWHERECAST(SASTEXT)='X'ANDB=2"}},
        {"SELECT s COLLATE \"C\" FROM t ORDER BY b", {"SELECTSCOLLATECFROMTORDERBYB"}},
        {"SELECT a FROM t ORDER BY s COLLATE \"C\" DESC", {"SELECTAFROMTORDERBYSCOLLATECDESC"}},
        {"SELECT a FROM t WHERE s SIMILAR TO 'a%' AND b = 2", {"SELECTAFROMTWHERESSIMILARTO'A%'ANDB=2"}},
        {"SELECT COUNT(*) FILTER (WHERE a > 1) FROM t GROUP BY b", {"SELECTCOUNT(*)FILTER(WHEREA>1)FROMTGROUPBYB"}},
        {"SELECT SUM(a) FILTER (WHERE b = 1) AS s, c FROM t GROUP BY c", {"SELECTSUM(A)FILTER(WHEREB=1)ASS,CFROMTGROUPBYC"}},
        {"SELECT percentile_cont(0.5) WITHIN GROUP (ORDER BY a) FROM t", {"SELECTPERCENTILE_CONT(0.5)WITHINGROUP(ORDERBYA)FROMT"}},
        {"SELECT c, percentile_disc(0.9) WITHIN GROUP (ORDER BY a DESC) FROM t GROUP BY c",
         {"SELECTC,PERCENTILE_DISC(0.9)WITHINGROUP(ORDERBYADESC)FROMTGROUPBYC"}},
    });
}

TEST_CASE("window frames come out as written") {
    check_postgres({
        {"SELECT SUM(a) OVER (ORDER BY b ROWS BETWEEN 1 PRECEDING AND 1 FOLLOWING) FROM t",
         {"SELECTSUM(A)OVER(ORDERBYBROWSBETWEEN1PRECEDINGAND1FOLLOWING)FROMT"}},
        {"SELECT SUM(a) OVER (ORDER BY b RANGE BETWEEN UNBOUNDED PRECEDING AND UNBOUNDED FOLLOWING) FROM t",
         {"SELECTSUM(A)OVER(ORDERBYBRANGEBETWEENUNBOUNDEDPRECEDINGANDUNBOUNDEDFOLLOWING)FROMT"}},
        {"SELECT COUNT(*) OVER (ORDER BY b ROWS BETWEEN CURRENT ROW AND 2 FOLLOWING) FROM t",
         {"SELECTCOUNT(*)OVER(ORDERBYBROWSBETWEENCURRENTROWAND2FOLLOWING)FROMT"}},
        {"SELECT SUM(a) OVER (ORDER BY b ROWS 3 PRECEDING) FROM t",
         {"SELECTSUM(A)OVER(ORDERBYBROWS3PRECEDING)FROMT", "SELECTSUM(A)OVER(ORDERBYBROWSBETWEEN3PRECEDINGANDCURRENTROW)FROMT"}},
        {"SELECT SUM(a) OVER (PARTITION BY c ORDER BY b ROWS BETWEEN UNBOUNDED PRECEDING AND CURRENT ROW) FROM t",
         {"SELECTSUM(A)OVER(PARTITIONBYCORDERBYBROWSBETWEENUNBOUNDEDPRECEDINGANDCURRENTROW)FROMT"}},
    });
}

TEST_CASE("table aliases keep their names and column names") {
    check_postgres({
        {"SELECT g.x FROM generate_series(1, 3) AS g", {"SELECTG.XFROMGENERATE_SERIES(1,3)ASG"}},
        {"SELECT g FROM generate_series(1, 3) g", {"SELECTGFROMGENERATE_SERIES(1,3)ASG", "SELECTGFROMGENERATE_SERIES(1,3)G"}},
        {"SELECT g.x FROM generate_series(1, 3) AS g(x)", {"SELECTG.XFROMGENERATE_SERIES(1,3)ASG(X)"}},
        {"SELECT x.a FROM (SELECT 1, 2) AS x(a, b)", {"SELECTX.AFROM(SELECT1,2)ASX(A,B)"}},
        {"SELECT x.b FROM (SELECT a, b FROM t) AS x(b, a) WHERE x.a > 1",
         {"SELECTX.BFROM(SELECTA,BFROMT)ASX(B,A)WHEREX.A>1"}},
    });
}

TEST_CASE("USING and NATURAL joins are kept") {
    check_postgres({
        {"SELECT a FROM t JOIN u USING (a)", {"SELECTAFROMTJOINUUSING(A)", "SELECTAFROMTINNERJOINUUSING(A)"}},
        {"SELECT a FROM t LEFT JOIN u USING (a, b) WHERE c = 1",
         {"SELECTAFROMTLEFTJOINUUSING(A,B)WHEREC=1", "SELECTAFROMTLEFTOUTERJOINUUSING(A,B)WHEREC=1"}},
        {"SELECT a FROM t NATURAL JOIN u", {"SELECTAFROMTNATURALJOINU", "SELECTAFROMTNATURALINNERJOINU"}},
        {"SELECT a FROM t NATURAL LEFT JOIN u WHERE b = 1",
         {"SELECTAFROMTNATURALLEFTJOINUWHEREB=1", "SELECTAFROMTNATURALLEFTOUTERJOINUWHEREB=1"}},
    });
}

TEST_CASE("TABLESAMPLE ESCAPE NULLS FIRST NULLS LAST and FOR UPDATE are kept") {
    check_postgres({
        {"SELECT a FROM t TABLESAMPLE BERNOULLI (10)", {"SELECTAFROMTTABLESAMPLEBERNOULLI(10)"}},
        {"SELECT x.a FROM t AS x TABLESAMPLE SYSTEM (5) WHERE x.b = 1", {"SELECTX.AFROMTASXTABLESAMPLESYSTEM(5)WHEREX.B=1"}},
        {"SELECT a FROM t WHERE s LIKE 'a!%%' ESCAPE '!'", {"SELECTAFROMTWHERESLIKE'A!%%'ESCAPE'!'"}},
        {"SELECT a FROM t WHERE s ILIKE 'a!_%' ESCAPE '!' AND b = 1", {"SELECTAFROMTWHERESILIKE'A!_%'ESCAPE'!'ANDB=1"}},
        {"SELECT a FROM t ORDER BY a NULLS FIRST", {"SELECTAFROMTORDERBYANULLSFIRST", "SELECTAFROMTORDERBYAASCNULLSFIRST"}},
        {"SELECT a FROM t ORDER BY a NULLS LAST", {"SELECTAFROMTORDERBYANULLSLAST", "SELECTAFROMTORDERBYAASCNULLSLAST"}},
        {"SELECT a FROM t ORDER BY a DESC NULLS LAST, b", {"SELECTAFROMTORDERBYADESCNULLSLAST,B"}},
        {"SELECT ROW_NUMBER() OVER (ORDER BY a DESC NULLS LAST) FROM t", {"SELECTROW_NUMBER()OVER(ORDERBYADESCNULLSLAST)FROMT"}},
        {"SELECT a FROM t WHERE b = 1 FOR UPDATE", {"SELECTAFROMTWHEREB=1FORUPDATE"}},
    });
}

TEST_CASE("RETURNING and ON CONFLICT are kept") {
    check_postgres({
        {"INSERT INTO t (a) VALUES (1) RETURNING a", {"INSERTINTOT(A)VALUES(1)RETURNINGA"}},
        {"UPDATE t SET a = 1 WHERE b = 2 RETURNING a, b", {"UPDATETSETA=1WHEREB=2RETURNINGA,B"}},
        {"DELETE FROM t WHERE a = 1 RETURNING *", {"DELETEFROMTWHEREA=1RETURNING*"}},
        {"INSERT INTO k (a, b) VALUES (1, 5) ON CONFLICT (a) DO NOTHING", {"INSERTINTOK(A,B)VALUES(1,5)ONCONFLICT(A)DONOTHING"}},
        {"INSERT INTO k (a, b) VALUES (1, 5) ON CONFLICT DO NOTHING", {"INSERTINTOK(A,B)VALUES(1,5)ONCONFLICTDONOTHING"}},
        {"INSERT INTO k (a, b) VALUES (1, 5) ON CONFLICT (a) DO UPDATE SET b = EXCLUDED.b",
         {"INSERTINTOK(A,B)VALUES(1,5)ONCONFLICT(A)DOUPDATESETB=EXCLUDED.B"}},
        {"INSERT INTO k (a) VALUES (1) ON CONFLICT (a) DO NOTHING RETURNING a",
         {"INSERTINTOK(A)VALUES(1)ONCONFLICT(A)DONOTHINGRETURNINGA"}},
    });
}

TEST_CASE("ARRAY comes out in a form PostgreSQL reads") {
    check_postgres({
        {"SELECT ARRAY[1, 2] FROM t", {"SELECTARRAY[1,2]FROMT"}},
        {"SELECT a FROM t WHERE b = ANY (ARRAY[1, 2])", {"SELECTAFROMTWHEREB=ANY(ARRAY[1,2])"}},
    });
}

TEST_CASE("no database gets a query with a part left out") {
    // Each pair means two different things. For every database the two outputs must differ,
    // or the library must raise an error. Equal outputs mean a part was left out.
    const std::vector<std::pair<std::string, std::string>> pairs = {
        {"SELECT a::int FROM t WHERE b = 2", "SELECT a::int FROM t"},
        {"SELECT s COLLATE x FROM t WHERE b = 2", "SELECT s COLLATE x FROM t"},
        {"SELECT a FROM t WHERE s SIMILAR TO 'a%' AND b = 2", "SELECT a FROM t WHERE s SIMILAR TO 'a%'"},
        {"SELECT COUNT(*) FILTER (WHERE a > 1) FROM t", "SELECT COUNT(*) FROM t"},
        {"SELECT percentile_cont(0.5) WITHIN GROUP (ORDER BY a) FROM t", "SELECT percentile_cont(0.5) WITHIN GROUP (ORDER BY b) FROM t"},
        {"SELECT SUM(a) OVER (ORDER BY b ROWS BETWEEN 1 PRECEDING AND 1 FOLLOWING) FROM t",
         "SELECT SUM(a) OVER (ORDER BY b ROWS BETWEEN 2 PRECEDING AND CURRENT ROW) FROM t"},
        {"SELECT SUM(a) OVER (ORDER BY b RANGE BETWEEN UNBOUNDED PRECEDING AND UNBOUNDED FOLLOWING) FROM t",
         "SELECT SUM(a) OVER (ORDER BY b) FROM t"},
        {"SELECT g.x FROM generate_series(1, 3) AS g(x)", "SELECT g.x FROM generate_series(1, 3) AS h(x)"},
        {"SELECT x.a FROM (SELECT 1, 2) AS x(a, b)", "SELECT x.a FROM (SELECT 1, 2) AS x(b, a)"},
        {"SELECT a FROM t JOIN u USING (a)", "SELECT a FROM t JOIN u USING (b)"},
        {"SELECT a FROM t NATURAL JOIN u", "SELECT a FROM t"},
        {"SELECT a FROM t TABLESAMPLE BERNOULLI (10)", "SELECT a FROM t"},
        {"SELECT a FROM t WHERE s LIKE 'a!%%' ESCAPE '!'", "SELECT a FROM t WHERE s LIKE 'a!%%'"},
        {"SELECT a FROM t ORDER BY a NULLS FIRST", "SELECT a FROM t ORDER BY a NULLS LAST"},
        {"SELECT a FROM t ORDER BY a DESC NULLS FIRST", "SELECT a FROM t ORDER BY a DESC NULLS LAST"},
        {"SELECT a FROM t WHERE b = 1 FOR UPDATE", "SELECT a FROM t WHERE b = 1"},
        {"INSERT INTO t (a) VALUES (1) RETURNING a", "INSERT INTO t (a) VALUES (1)"},
        {"DELETE FROM t WHERE a = 1 RETURNING a", "DELETE FROM t WHERE a = 1"},
        {"INSERT INTO k (a, b) VALUES (1, 5) ON CONFLICT (a) DO NOTHING", "INSERT INTO k (a, b) VALUES (1, 5)"},
        {"INSERT INTO k (a, b) VALUES (1, 5) ON CONFLICT (a) DO UPDATE SET b = EXCLUDED.b",
         "INSERT INTO k (a, b) VALUES (1, 5) ON CONFLICT (a) DO NOTHING"},
    };
    for (const auto& [first, second] : pairs) {
        for (auto dialect : kDialects) {
            INFO("dialect " << static_cast<int>(dialect) << ": " << first << " | " << second);
            const auto one = try_gen(first, dialect);
            const auto two = try_gen(second, dialect);
            INFO("outputs: " << one.value_or("ERROR") << " | " << two.value_or("ERROR"));
            CHECK((!one || !two || *one != *two));
        }
    }
}

TEST_CASE("databases that can say it get it without an error") {
    const std::vector<std::string> queries = {
        "SELECT a FROM t JOIN u USING (a)",
        "SELECT a FROM t NATURAL JOIN u",
        "SELECT SUM(a) OVER (ORDER BY b ROWS BETWEEN 1 PRECEDING AND 1 FOLLOWING) FROM t",
        "SELECT a FROM t WHERE s LIKE 'a!%%' ESCAPE '!'",
    };
    for (const auto& q : queries) {
        for (auto dialect : {SQLDialect::MySQL, SQLDialect::DuckDB}) {
            INFO("dialect " << static_cast<int>(dialect) << ": " << q);
            const auto out = try_gen(q, dialect);
            CHECK(out.has_value());
        }
    }
}

TEST_CASE("queries that had nothing missing come out as they did before") {
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"SELECT SUM(a) OVER (PARTITION BY c) FROM t", R"(SELECT SUM("a") OVER (PARTITION BY "c") FROM "t")"},
        {"WITH c(a, b) AS (SELECT 1, 2) SELECT a FROM c", R"(WITH "c" ("a", "b") AS (SELECT 1, 2) SELECT "a" FROM "c")"},
        {"SELECT a FROM t ORDER BY a LIMIT 5 OFFSET 10", R"(SELECT "a" FROM "t" ORDER BY "a" LIMIT 5 OFFSET 10)"},
        {"SELECT a FROM t ORDER BY a DESC", R"(SELECT "a" FROM "t" ORDER BY "a" DESC)"},
        {"SELECT COUNT(DISTINCT a) FROM t", R"(SELECT COUNT(DISTINCT "a") FROM "t")"},
        {"SELECT a[1] FROM t", R"(SELECT "a"[1] FROM "t")"},
        {"SELECT a FROM t UNION ALL SELECT b FROM u ORDER BY 1 LIMIT 3", R"(SELECT "a" FROM "t" UNION ALL SELECT "b" FROM "u" ORDER BY 1 LIMIT 3)"},
        {"UPDATE t SET a = 1 FROM u WHERE t.b = u.b", R"(UPDATE "t" SET "a" = 1 FROM "u" WHERE "t"."b" = "u"."b")"},
        {"WITH RECURSIVE r AS (SELECT 1 UNION ALL SELECT 1 FROM r) SELECT * FROM r", R"(WITH RECURSIVE "r" AS (SELECT 1 UNION ALL SELECT 1 FROM "r") SELECT * FROM "r")"},
        {"SELECT a FROM t GROUP BY a HAVING COUNT(*) > 1 ORDER BY a", R"(SELECT "a" FROM "t" GROUP BY "a" HAVING COUNT(*) > 1 ORDER BY "a")"},
        {"SELECT CAST(a AS VARCHAR(10)) FROM t", R"(SELECT CAST("a" AS VARCHAR(10)) FROM "t")"},
        {"SELECT a FROM t WHERE b IN (SELECT c FROM u) AND d = 1", R"(SELECT "a" FROM "t" WHERE "b" IN (SELECT "c" FROM "u") AND "d" = 1)"},
        {"SELECT EXISTS (SELECT 1 FROM u) FROM t", R"(SELECT EXISTS (SELECT 1 FROM "u") FROM "t")"},
        {"SELECT a FROM t LEFT JOIN LATERAL f(t.a) AS z ON true", R"(SELECT "a" FROM "t" LEFT JOIN LATERAL f("t"."a") AS "z" ON TRUE)"},
        {"INSERT INTO t (a) VALUES (1)", R"(INSERT INTO "t" ("a") VALUES (1))"},
        {"SELECT a FROM t WHERE s LIKE 'a%'", R"(SELECT "a" FROM "t" WHERE "s" LIKE 'a%')"},
        {"SELECT * FROM t x", R"(SELECT * FROM "t" AS "x")"},
        {"SELECT x.a FROM (SELECT a FROM t) AS x", R"(SELECT "x"."a" FROM (SELECT "a" FROM "t") AS "x")"},
    };
    for (const auto& [input, expected] : cases) {
        INFO("input: " << input);
        CHECK(gen(input) == expected);
    }
}

TEST_CASE("the SQLite query that comes out returns the same rows") {
    const std::vector<std::pair<char, std::string>> cases = {
        {'q', "SELECT a, SUM(b) OVER (ORDER BY a, b, c, d, x, y, z, s ROWS BETWEEN 1 PRECEDING AND 1 FOLLOWING) FROM t"},
        {'q', "SELECT a, SUM(b) OVER (PARTITION BY c ORDER BY a RANGE BETWEEN UNBOUNDED PRECEDING AND UNBOUNDED FOLLOWING) FROM t"},
        {'q', "SELECT a, COUNT(*) OVER (ORDER BY a, b, c, d, x, y, z, s ROWS BETWEEN CURRENT ROW AND 2 FOLLOWING) FROM t"},
        {'q', "SELECT a, t.b, u.b FROM t JOIN u USING (a)"},
        {'q', "SELECT t.c, u.a FROM t LEFT JOIN u USING (a, b) WHERE t.c > 1"},
        {'q', "SELECT * FROM t NATURAL JOIN u"},
        {'q', "SELECT c FROM t NATURAL LEFT JOIN u WHERE c > 1"},
        {'q', "SELECT s FROM t WHERE s LIKE 'a!%%' ESCAPE '!'"},
        {'q', "SELECT s FROM t WHERE s LIKE 'x!_%' ESCAPE '!' OR a = 1"},
        {'o', "SELECT a, b FROM t ORDER BY a NULLS FIRST, b DESC NULLS LAST, c, d, x, y, z, s"},
        {'o', "SELECT a, b FROM t ORDER BY a DESC NULLS LAST, b NULLS FIRST, c, d, x, y, z, s"},
        {'q', "SELECT c, COUNT(*) FILTER (WHERE a > 1) FROM t GROUP BY c"},
        {'q', "SELECT a FROM t WHERE s = 'a%B' COLLATE NOCASE AND b = 2"},
        {'u', "INSERT INTO u (a, b) VALUES (7, 8) RETURNING a, b"},
        {'u', "DELETE FROM u WHERE a = 1 RETURNING b"},
        {'u', "UPDATE u SET b = 9 WHERE a = 2 RETURNING a"},
        {'u', "INSERT INTO k (a, b) VALUES (1, 5) ON CONFLICT (a) DO NOTHING"},
        {'u', "INSERT INTO k (a, b) VALUES (1, 5), (9, 9) ON CONFLICT (a) DO UPDATE SET b = excluded.b"},
    };
    const char* path = "/tmp/nothing_dropped_own_cases.tsv";
    {
        std::ofstream out(path);
        for (const auto& [mode, sql] : cases) {
            std::string generated;
            try {
                generated = gen(sql, SQLDialect::SQLite);
            } catch (const std::exception& e) {
                generated = std::string("ERROR ") + e.what();
            }
            out << mode << '\t' << sql << '\t' << generated << '\n';
        }
    }
    const char* script = std::getenv("NOTHING_DROPPED_CHECK");
    std::string command = std::string("python3 ") + (script ? script : NOTHING_DROPPED_CHECK_DEFAULT) + " " + path + " 2>&1";
    FILE* pipe = popen(command.c_str(), "r");
    REQUIRE(pipe != nullptr);
    std::string output;
    char buffer[512];
    while (fgets(buffer, sizeof(buffer), pipe)) output += buffer;
    const int status = pclose(pipe);
    INFO(output);
    CHECK(status == 0);
}

TEST_CASE("a database that cannot say it raises an error") {
    const std::vector<std::pair<std::string, SQLDialect>> cases = {
        {"INSERT INTO t (a) VALUES (1) RETURNING a", SQLDialect::MySQL},
        {"UPDATE t SET a = 1 RETURNING a", SQLDialect::MariaDB},
        {"INSERT INTO t (a) VALUES (1) ON CONFLICT DO NOTHING", SQLDialect::MySQL},
        {"SELECT a FROM t FOR UPDATE", SQLDialect::SQLite},
        {"SELECT a FROM t WHERE s SIMILAR TO 'a%'", SQLDialect::MySQL},
        {"SELECT a FROM t JOIN u USING (a)", SQLDialect::SQLServer},
        {"SELECT a FROM t NATURAL JOIN u", SQLDialect::SQLServer},
        {"SELECT x.a FROM (SELECT 1) AS x(a)", SQLDialect::SQLite},
        {"SELECT a FROM t TABLESAMPLE BERNOULLI (10)", SQLDialect::MySQL},
        {"SELECT SUM(a) OVER (ORDER BY b GROUPS 1 PRECEDING) FROM t", SQLDialect::MySQL},
        {"SELECT a FROM t WHERE s LIKE 'a!%' ESCAPE '!'", SQLDialect::BigQuery},
    };
    for (const auto& [sql, dialect] : cases) {
        INFO(sql);
        CHECK_THROWS_AS(gen(sql, dialect), GenerateError);
    }
}

TEST_CASE("NULLS FIRST and NULLS LAST are written as a sort key where the database has none") {
    // MySQL and SQL Server sort NULL first for ASC and last for DESC, so those two come out without a key
    CHECK(gen("SELECT a FROM t ORDER BY a NULLS FIRST", SQLDialect::MySQL) == "SELECT `a` FROM `t` ORDER BY `a`");
    CHECK(gen("SELECT a FROM t UNION SELECT b FROM u ORDER BY 1 DESC NULLS LAST", SQLDialect::SQLServer) ==
          "SELECT [a] FROM [t] UNION SELECT [b] FROM [u] ORDER BY 1 DESC");
    CHECK(gen("SELECT a FROM t ORDER BY a NULLS LAST", SQLDialect::MySQL) ==
          "SELECT `a` FROM `t` ORDER BY `a` IS NULL, `a`");
    CHECK(gen("SELECT a FROM t ORDER BY a DESC NULLS FIRST", SQLDialect::MySQL) ==
          "SELECT `a` FROM `t` ORDER BY `a` IS NULL DESC, `a` DESC");
    CHECK(gen("SELECT a FROM t ORDER BY a NULLS LAST", SQLDialect::SQLServer) ==
          "SELECT [a] FROM [t] ORDER BY CASE WHEN [a] IS NULL THEN 1 ELSE 0 END, [a]");
}

TEST_CASE("the rest of the query is kept after a postfix cast and a table function alias") {
    CHECK(gen("SELECT a::int + 1 FROM t WHERE b = 2") == R"(SELECT CAST("a" AS int) + 1 FROM "t" WHERE "b" = 2)");
    CHECK(gen("SELECT g.x FROM generate_series(1, 3) AS g(x)") ==
          R"(SELECT "g"."x" FROM generate_series(1, 3) AS "g" ("x"))");
}
