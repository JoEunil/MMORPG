module;

#include <cstdint>

export module Cache.Persistence.FlushCommand;
import <any>;
import <vector>;
import Cache.DB.StatementId;

export namespace Cache {
    struct FlushCommand {
        StatementId stmtID{};
        uint64_t generation = 0;
        std::vector<std::any> params;
    };
}
