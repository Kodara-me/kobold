// SPDX-License-Identifier: MIT

#include "database.h"
#include "text.h"

#include <sqlite3.h>

namespace Kobold
{

std::string Database::version()
{
    return sqlite3_libversion();
}

Database::~Database()
{
    close();
}

bool Database::open(const std::string &path, Mode mode)
{
    close();
    const int flags = mode == Mode::ReadOnly ? SQLITE_OPEN_READONLY
        : mode == Mode::ReadWrite            ? SQLITE_OPEN_READWRITE
                                             : SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
    const int code = sqlite3_open_v2(path.c_str(), &m_handle, flags | SQLITE_OPEN_NOMUTEX, nullptr);
    if (code != SQLITE_OK) {
        m_openError = m_handle ? sqlite3_errmsg(m_handle) : sqlite3_errstr(code);
        close();
        return false;
    }
    m_openError.clear();
    sqlite3_busy_timeout(m_handle, 5000);
    return true;
}

void Database::close()
{
    // Waits for the statements that are still alive.
    sqlite3_close_v2(m_handle);
    m_handle = nullptr;
}

bool Database::execute(const std::string &sql)
{
    return m_handle && sqlite3_exec(m_handle, sql.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK;
}

bool Database::begin()
{
    return execute("BEGIN");
}

bool Database::commit()
{
    return execute("COMMIT");
}

bool Database::rollback()
{
    return execute("ROLLBACK");
}

std::int64_t Database::lastInsertedId() const
{
    return m_handle ? sqlite3_last_insert_rowid(m_handle) : 0;
}

int Database::changes() const
{
    return m_handle ? sqlite3_changes(m_handle) : 0;
}

std::string Database::lastError() const
{
    return m_handle ? sqlite3_errmsg(m_handle) : m_openError;
}

Query::Query(Database &database, const std::string &sql)
{
    check(database.m_handle ? sqlite3_prepare_v2(database.m_handle, sql.data(), int(sql.size()), &m_statement, nullptr) : SQLITE_MISUSE);
}

Query::~Query()
{
    sqlite3_finalize(m_statement);
}

bool Query::check(int code)
{
    m_failed = m_failed || (code != SQLITE_OK && code != SQLITE_ROW && code != SQLITE_DONE);
    return !m_failed;
}

Query &Query::bind(std::int64_t value)
{
    check(sqlite3_bind_int64(m_statement, ++m_bound, value));
    return *this;
}

Query &Query::bind(double value)
{
    check(sqlite3_bind_double(m_statement, ++m_bound, value));
    return *this;
}

Query &Query::bind(std::string_view value)
{
    // A null pointer would be NULL instead of an empty text.
    check(sqlite3_bind_text64(m_statement, ++m_bound, value.empty() ? "" : value.data(), value.size(), SQLITE_TRANSIENT, SQLITE_UTF8));
    return *this;
}

Query &Query::bind(const SqlValue &value)
{
    if (const auto *integer = std::get_if<std::int64_t>(&value)) {
        return bind(*integer);
    }
    if (const auto *number = std::get_if<double>(&value)) {
        return bind(*number);
    }
    if (const auto *text = std::get_if<std::string>(&value)) {
        return bind(std::string_view(*text));
    }
    if (const auto *blob = std::get_if<SqlBlob>(&value)) {
        check(sqlite3_bind_blob64(m_statement, ++m_bound, blob->bytes.empty() ? "" : blob->bytes.data(), blob->bytes.size(), SQLITE_TRANSIENT));
        return *this;
    }
    return bindNull();
}

Query &Query::bindNull()
{
    check(sqlite3_bind_null(m_statement, ++m_bound));
    return *this;
}

bool Query::run()
{
    while (next()) {
    }
    return !m_failed;
}

bool Query::next()
{
    if (m_failed || !m_statement) {
        return false;
    }
    const int code = sqlite3_step(m_statement);
    check(code);
    return code == SQLITE_ROW;
}

void Query::reset()
{
    sqlite3_reset(m_statement);
    sqlite3_clear_bindings(m_statement);
    m_bound = 0;
    m_failed = m_statement == nullptr;
}

int Query::columnCount() const
{
    return sqlite3_column_count(m_statement);
}

std::string Query::columnName(int column) const
{
    const char *const name = sqlite3_column_name(m_statement, column);
    return name ? name : "";
}

bool Query::isNull(int column) const
{
    return sqlite3_column_type(m_statement, column) == SQLITE_NULL;
}

std::string Query::text(int column) const
{
    const auto *const text = reinterpret_cast<const char *>(sqlite3_column_text(m_statement, column));
    return text ? std::string(text, std::size_t(sqlite3_column_bytes(m_statement, column))) : std::string();
}

std::int64_t Query::integer(int column) const
{
    return sqlite3_column_int64(m_statement, column);
}

double Query::number(int column) const
{
    return sqlite3_column_double(m_statement, column);
}

bool Query::boolean(int column) const
{
    if (sqlite3_column_type(m_statement, column) != SQLITE_TEXT) {
        return integer(column) != 0;
    }
    const std::string value = Text::toLower(text(column));
    return !value.empty() && value != "0" && value != "false";
}

SqlValue Query::value(int column) const
{
    switch (sqlite3_column_type(m_statement, column)) {
    case SQLITE_INTEGER:
        return integer(column);
    case SQLITE_FLOAT:
        return number(column);
    case SQLITE_TEXT:
        return text(column);
    case SQLITE_BLOB: {
        const auto *const bytes = static_cast<const char *>(sqlite3_column_blob(m_statement, column));
        return SqlBlob{bytes ? std::string(bytes, std::size_t(sqlite3_column_bytes(m_statement, column))) : std::string()};
    }
    default:
        return std::monostate();
    }
}

} // namespace Kobold
