module;
#include <cstdint>

export module Core.World.Runtime.ZoneEventRouter.ISessionSnapshotReader;
import <optional>;
import <vector>;
import Base.TripleBuffer;

export namespace Core {
    using SessionSnapshot = std::vector<std::vector<uint64_t>>;
    using SessionSnapshotView = Base::BufferReader<SessionSnapshot>;

    class ISessionSnapshotReader {
    public:
        virtual ~ISessionSnapshotReader() = default;
        virtual std::optional<SessionSnapshotView> ReadSessionSnapshot(uint16_t zoneID) const = 0;
    };
}
