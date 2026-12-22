module;

#include <cstddef>
#include <cstdint>

#include <External/mysqlconn/include/mysql/jdbc.h>

export module Cache.DB.Connection;
import <exception>;
import <iostream>;
import <string_view>;
import <map>;
import <memory>;
import <sstream>;
import <vector>;
import Cache.DB.Config;
import Cache.DB.StatementId;
import Cache.DB.IResultReader;
export import :ResultAdapter;

namespace Cache {
    std::unique_ptr<sql::Connection> OpenDBConnection(const sql::SQLString& host,
        const sql::SQLString& user, const sql::SQLString& password) {
        sql::ConnectOptionsMap options;
        options["hostName"] = host;
        options["userName"] = user;
        options["password"] = password;
        // 제약: UPDATE가 변경 행 수가 아니라 일치 행 수를 돌려주게 한다. 값이 같은 행도 양수라서 대상 행 없음(0)과 구분된다.
        options["CLIENT_FOUND_ROWS"] = true;
        sql::Driver* driver = sql::mysql::get_driver_instance();
        return std::unique_ptr<sql::Connection>(driver->connect(options));
    }
}

namespace Cache {
    // 정책: Config마다 연결 하나와 준비된 쿼리를 소유한다. 
    // 정책: 조회 중 예외는 여기서 기록하고 처리하며, 변경 중 예외는 DBWorker로 넘긴다.
    template<typename Config>
    class DBConnection {
    public:
        void Initialize() {
            Connect(Config::host, Config::user, Config::password, Config::database);
            for (const auto& [id, sql] : Config::queries) {
                m_stmts[id] = std::unique_ptr<sql::PreparedStatement>(m_conn->prepareStatement(sql));
            }
        }

        template<typename... Args>
        std::unique_ptr<IResultReader> ExecuteSelect(StatementId stmt_id, Args&&... args) {
            auto it = m_stmts.find(stmt_id);
            if (it == m_stmts.end())
                return nullptr;

            auto& stmt = it->second;
            BindParams(*stmt, 1, std::forward<Args>(args)...);

            if (GetStatementType(stmt_id) != Config::queryType)
                return nullptr;

            try {
                auto result = std::unique_ptr<sql::ResultSet>(stmt->executeQuery());
                if (!result)
                    return nullptr;
                return std::make_unique<MySQLResultAdapter>(std::move(result));
            }
            catch (const sql::SQLException& e) {
                std::cerr << "SQL Exception: " << e.what() << "\n";
                std::cerr << "Error code: " << e.getErrorCode() << "\n";
                std::cerr << "SQL state: " << e.getSQLState() << "\n";
            }
            catch (const std::exception& e) {
                std::cerr << "Exception: " << e.what() << "\n";
            }
            return nullptr;
        }

        template<typename... Args>
        int ExecuteUpdate(StatementId stmt_id, Args&&... args) {
            auto it = m_stmts.find(stmt_id);
            if (it == m_stmts.end())
                return -1;

            auto& stmt = it->second;
            BindParams(*stmt, 1, std::forward<Args>(args)...);

            if (GetStatementType(stmt_id) != Config::updateType)
                return 0;

            return stmt->executeUpdate();
        }

        void ClearResults() {
            for (auto& [id, stmt] : m_stmts) {
                while (stmt->getMoreResults()) {
                    std::unique_ptr<sql::ResultSet> extra(stmt->getResultSet());
                }
            }
        }

    private:
        std::map<StatementId, std::unique_ptr<sql::PreparedStatement>> m_stmts;
        std::unique_ptr<sql::Connection> m_conn;
        std::unique_ptr<std::istringstream> m_blobStream;

        void Connect(const sql::SQLString& host, const sql::SQLString& user,
            const sql::SQLString& password, const sql::SQLString& database) {
            m_conn = OpenDBConnection(host, user, password);
            m_conn->setSchema(database);
        }
        
        template<typename T, typename... Rest>
        void BindParams(sql::PreparedStatement& stmt, int idx, T&& value, Rest&&... rest) {
            BindOne(stmt, idx, std::forward<T>(value));
            if constexpr (sizeof...(rest) > 0)
                BindParams(stmt, idx + 1, std::forward<Rest>(rest)...);
        }

        void BindOne(sql::PreparedStatement& stmt, int idx, int value) { stmt.setInt(idx, value); }
        void BindOne(sql::PreparedStatement& stmt, int idx, int8_t value) { stmt.setInt(idx, static_cast<int>(value)); }

        void BindOne(sql::PreparedStatement& stmt, int idx, uint8_t value) { stmt.setUInt(idx, static_cast<unsigned int>(value)); }

        void BindOne(sql::PreparedStatement& stmt, int idx, int16_t value) { stmt.setInt(idx, static_cast<int>(value)); }
        void BindOne(sql::PreparedStatement& stmt, int idx, uint16_t value) { stmt.setUInt(idx, static_cast<unsigned int>(value)); }
        void BindOne(sql::PreparedStatement& stmt, int idx, uint32_t value) { stmt.setUInt64(idx, value); }
        void BindOne(sql::PreparedStatement& stmt, int idx, uint64_t value) { stmt.setUInt64(idx, value); }
        void BindOne(sql::PreparedStatement& stmt, int idx, float value) { stmt.setDouble(idx, value); }
        void BindOne(sql::PreparedStatement& stmt, int idx, const std::string& value) { stmt.setString(idx, value); }
        void BindOne(sql::PreparedStatement& stmt, int idx, std::vector<std::byte>& value) {
            std::string blobData(reinterpret_cast<const char*>(value.data()), value.size());
            m_blobStream = std::make_unique<std::istringstream>(blobData);
            m_blobStream->seekg(0);
            // 제약: setBlob은 스트림 포인터만 보관하므로, 실행이 끝날 때까지 스트림을 멤버로 유지한다.
            stmt.setBlob(idx, m_blobStream.get());
        }
    };
}

export namespace Cache {
    using DBConnectionGame = DBConnection<GameDbConfig>;
    using DBConnectionBazaar = DBConnection<BazaarDbConfig>;
}
