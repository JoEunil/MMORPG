module;
#include <cstddef>
#include <cstdint>

export module Net.ClientContext.IReceiveContext;
import <span>;

export namespace Net {
    class IReceiveContext {
    public:
        virtual ~IReceiveContext() = default;
        virtual std::span<std::byte> BeginRecvIO(uint64_t expectedSessionID) = 0;
        virtual void CompleteRecvIO(uint64_t expectedSessionID) = 0;
        virtual bool IsSessionAlive(uint64_t expectedSessionID) const = 0;
        virtual bool CheckGameSession() const = 0;
        virtual bool EnqueueRecvQ(uint64_t expectedSessionID, std::byte* buffer, size_t length) = 0;
    };
}
