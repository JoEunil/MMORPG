module;
#include <cstdint>
#include <istream>
#include <memory>
#include <string>
#include <string_view>
#include <mysqlconn/include/jdbc/cppconn/resultset.h>

export module Cache.DB.MySQLResultAdapter;
export import Cache.DB.IResultReader;
export namespace Cache {
    class MySQLResultAdapter final : public IResultReader {
        std::unique_ptr<sql::ResultSet> result_;

    public:
        explicit MySQLResultAdapter(std::unique_ptr<sql::ResultSet> result);
        ~MySQLResultAdapter() override;

        bool next() override;
        bool isNull(std::string_view column) const override;
        int32_t getInt(std::string_view column) const override;
        uint32_t getUInt(std::string_view column) const override;
        int64_t getInt64(std::string_view column) const override;
        uint64_t getUInt64(std::string_view column) const override;
        long double getDouble(std::string_view column) const override;
        std::string getString(std::string_view column) const override;
        std::unique_ptr<std::istream> getBlob(std::string_view column) const override;
    };
}
