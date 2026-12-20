module;
#include <cstdint>

export module Core.Chat.ISessionLifecycleListener;

export namespace Core {
    // 제약: 세션 샤드 락을 잡은 채 동기로 호출된다. 후속 작업은 큐에 넘기고 바로 반환하며, SessionManager를 다시 호출하지 않는다.
    class ISessionLifecycleListener {
    public:
        virtual ~ISessionLifecycleListener() = default;
        // 첫 월드 진입 응답에 chat ID가 바로 필요해서, 여기서 발급해 반환한다.
        virtual uint64_t OnSessionEnteredWorld(uint64_t sessionID, uint16_t zoneID, uint32_t profileID) = 0;
        virtual void OnSessionZoneChanged(uint64_t sessionID, uint16_t previousZoneID, uint16_t currentZoneID) = 0;
        virtual void OnSessionClosed(uint64_t sessionID, uint16_t zoneID) = 0;
    };
}
