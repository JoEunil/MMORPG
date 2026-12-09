module;
#include <cstdint>
#include <optional>
#include <vector>

export module Core.World.Interface.ISessionSnapshotReader;
export import Base.TripleBuffer;

export namespace Core {
    using SessionSnapshot = std::vector<std::vector<uint64_t>>;
    using SessionSnapshotView = Base::BufferReader<SessionSnapshot>;

    class ISessionSnapshotReader {
    public:
        virtual ~ISessionSnapshotReader() = default;
        virtual std::optional<SessionSnapshotView> ReadSessionSnapshot(uint16_t zoneID) const = 0;
    };
}
