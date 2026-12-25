// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

struct sqlite3;
struct sqlite3_stmt;

namespace Kobold
{

struct SqlBlob {
    std::string bytes;
    bool operator==(const SqlBlob &other) const = default;
};
// A value of a row, with the type SQLite gave it; std::monostate is NULL.
using SqlValue = std::variant<std::monostate, std::int64_t, double, std::string, SqlBlob>;

// A connection to an SQLite file, for one thread at a time.
class Database
{
public:
    enum class Mode {
        ReadOnly,
        ReadWrite,
        // Creates the file when it does not exist.
        Create,
    };

    // Of the SQLite library.
    static std::string version();

    Database() = default;
    ~Database();
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    bool open(const std::string &path, Mode mode);
    bool isOpen() const
    {
        return m_handle != nullptr;
    }
    void close();
    // One or several statements without values.
    bool execute(const std::string &sql);
    bool begin();
    bool commit();
    bool rollback();

    std::int64_t lastInsertedId() const;
    // Rows the last statement changed.
    int changes() const;
    std::string lastError() const;

private:
    friend class Query;
    sqlite3 *m_handle = nullptr;
    std::string m_openError;
};

// A prepared statement. Its values are bound in order:
//
//     Query query(database, "SELECT name FROM shelves WHERE id = ?");
//     query.bind(id);
//     while (query.next()) { query.text(0); }
//     if (query.failed()) { … }
class Query
{
public:
    Query(Database &database, const std::string &sql);
    ~Query();
    Query(const Query &) = delete;
    Query &operator=(const Query &) = delete;

    Query &bind(std::int64_t value);
    Query &bind(int value)
    {
        return bind(std::int64_t(value));
    }
    Query &bind(bool value)
    {
        return bind(std::int64_t(value));
    }
    Query &bind(double value);
    Query &bind(std::string_view value);
    Query &bind(const std::string &value)
    {
        return bind(std::string_view(value));
    }
    Query &bind(const char *value)
    {
        return bind(std::string_view(value));
    }
    Query &bind(const SqlValue &value);
    Query &bindNull();

    // Runs a statement that gives no row to read.
    bool run();
    // Goes to the first row, then to the next one; false at the end or on an error.
    bool next();
    bool failed() const
    {
        return m_failed;
    }
    // Makes the statement ready for other values.
    void reset();

    int columnCount() const;
    std::string columnName(int column) const;
    bool isNull(int column) const;
    std::string text(int column) const;
    std::int64_t integer(int column) const;
    double number(int column) const;
    // Kobo writes its booleans as numbers or as the text "true".
    bool boolean(int column) const;
    SqlValue value(int column) const;

private:
    bool check(int code);

    sqlite3_stmt *m_statement = nullptr;
    int m_bound = 0;
    bool m_failed = false;
};

} // namespace Kobold
