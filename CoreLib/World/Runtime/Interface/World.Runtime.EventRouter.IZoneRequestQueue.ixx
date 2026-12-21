module;
#include <cstdint>

export module Core.World.Runtime.EventRouter.IZoneRequestQueue;

export namespace Core {
    // 요청 대상 Zone과 요청 당시의 epoch이다. 현재 소유를 증명하지 않으므로 받는 쪽이 다시 확인한다.
    // 로비 진입 요청에서는 zoneID가 들어갈 Zone이다.
    struct ZoneSessionContext {
        uint64_t sessionID = 0;
        uint16_t zoneID = 0;
        uint64_t ownershipEpoch = 0;
    };

    struct ProfileVersionUpdate {
        uint64_t sessionID = 0;
        uint32_t profileID = 0;
        uint32_t version = 0;
    };

    class IZoneRequestQueue {
    public:
        virtual ~IZoneRequestQueue() = default;
        virtual bool TryEnqueueLobbyEntry(const ZoneSessionContext& context) = 0;
        virtual bool TryEnqueueRespawn(const ZoneSessionContext& context) = 0;
        virtual bool TryEnqueueBootstrap(const ZoneSessionContext& context) = 0;
        virtual bool TryEnqueueProfileVersion(uint16_t zoneID, const ProfileVersionUpdate& update) = 0;
        virtual bool TryEnqueueDisconnect(const ZoneSessionContext& context) = 0;
    };
}
