module;

#include <any>
#include <cstdint>
#include <vector>

export module Cache.Persistence.FlushCommand;
import Cache.DB.StatementId;

export namespace Cache {
    struct FlushCommand {
        StatementId stmtID{};
        uint64_t generation = 0;
        std::vector<std::any> params;
    };
}
