module;
#include <cstdint>

export module Core.Data.CsvReader;
import <charconv>;
import <concepts>;
import <filesystem>;
import <fstream>;
import <initializer_list>;
import <limits>;
import <stdexcept>;
import <string>;
import <string_view>;
import <unordered_map>;
import <utility>;
import <vector>;

export namespace Data {
    inline constexpr bool FitsInt32(uint64_t value) {
        return std::cmp_less_equal(value, std::numeric_limits<int32_t>::max());
    }

    inline bool IsValidName(std::string_view name) {
        return !name.empty() && name.find('\0') == std::string_view::npos;
    }

    class CsvReader {
    public:
        CsvReader(const std::filesystem::path& path, std::initializer_list<std::string_view> columns);
        bool ReadRow();
        std::string_view Get(std::string_view column) const;
        float GetFloat(std::string_view column) const;

        // 예외 메시지에는 파일, 줄, 열만 남긴다.
        [[noreturn]] void Fail(std::string_view column = {}) const;
        void Require(bool valid, std::string_view column = {}) const {
            if (!valid)
                Fail(column);
        }

        template<std::unsigned_integral T>
        T GetUnsigned(std::string_view column) const {
            const auto text = Get(column);
            uint64_t value = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            Require(error == std::errc{} && end == text.data() + text.size() && value <= std::numeric_limits<T>::max(), column);
            return static_cast<T>(value);
        }

    private:
        std::filesystem::path m_path;
        std::ifstream m_input;
        std::unordered_map<std::string, std::size_t> m_columns;
        std::vector<std::string> m_row;
        std::size_t m_line = 1;
        std::size_t m_rowLine = 1;
        bool m_blankRecord = false;

        bool ReadRecord(std::vector<std::string>& fields);
    };
}
