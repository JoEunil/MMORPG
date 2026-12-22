module;
#include <cstdint>
#include <mysqlconn/include/jdbc/cppconn/resultset.h>

export module Cache.DB.Connection:ResultAdapter;
import <istream>;
import <memory>;
import <stdexcept>;
import <string>;
import <string_view>;
import <utility>;
import Cache.DB.IResultReader;

namespace Cache {
    // 정책: sql::ResultSet을 소유하고 IResultReader로 감싸, Cache 코드가 MySQL 드라이버 타입에 의존하지 않게 한다.
    class MySQLResultAdapter final : public IResultReader {
    public:
        explicit MySQLResultAdapter(std::unique_ptr<sql::ResultSet> result)
            : result_(std::move(result)) {
            if (!result_)
                throw std::invalid_argument("MySQL result must not be null.");
        }

        bool next() override { return result_->next(); }
        bool isNull(std::string_view column) const override { return result_->isNull(Label(column)); }
        int32_t getInt(std::string_view column) const override { return result_->getInt(Label(column)); }
        uint32_t getUInt(std::string_view column) const override { return result_->getUInt(Label(column)); }
        int64_t getInt64(std::string_view column) const override { return result_->getInt64(Label(column)); }
        uint64_t getUInt64(std::string_view column) const override { return result_->getUInt64(Label(column)); }
        long double getDouble(std::string_view column) const override { return result_->getDouble(Label(column)); }
        std::string getString(std::string_view column) const override { return result_->getString(Label(column)).asStdString(); }
        std::unique_ptr<std::istream> getBlob(std::string_view column) const override {
            return std::unique_ptr<std::istream>(result_->getBlob(Label(column)));
        }

    private:
        std::unique_ptr<sql::ResultSet> result_;

        static sql::SQLString Label(std::string_view column) {
            // 제약: 빈 string_view의 data()는 null일 수 있어 SQLString에 바로 넘기지 않는다.
            return sql::SQLString(column.empty() ? "" : column.data(), column.size());
        }
    };
}
