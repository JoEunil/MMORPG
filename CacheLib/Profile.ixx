module;

#include <cstdint>

export module Cache.Profile;
import <string>;
import <functional>;
import <unordered_map>;
import <shared_mutex>;
import <mutex>;
import Cache.DB.IWorker;
import Cache.DB.Config;
import Cache.DB.Connection;
import Core.Interface.IProfileCache;
import Core.LoggerGlobal;
import Core.Config;
import Core.Interface.ProfileEntry;

export namespace Cache {
    struct ProfileData {
        uint32_t version;
        std::string name;
        bool renaming = false;
    };

    // 정책: 캐릭터 상태 조회 시 프로필을 적재하고 접속 종료 시 제거한다.
    //       이름 조회는 캐시에서만 수행하고, 이름 변경은 DB 성공 후 반영한다(write-through).
    // 동기화: 읽기 비중이 높아 shared_mutex을 사용한다.
    class ProfileCache : public Core::IProfileCache {
        IDBWorker<DBConnectionGame>& dbWorker;

        std::unordered_map<uint32_t, ProfileData> m_profiles;
        std::shared_mutex m_mutex;

    public:
        explicit ProfileCache(IDBWorker<DBConnectionGame>& worker) : dbWorker(worker) {
            m_profiles.reserve(Core::MAX_USER_CAPACITY);
        }
        uint16_t GetBatch(const uint32_t* profileIds, uint16_t count, Core::ProfileEntry* out) override;
        void Load(uint32_t profileId, uint32_t version, const std::string& name);
        void Unload(uint32_t profileId);
        void Rename(uint32_t profileId, const std::string& name, std::function<void(bool, uint32_t)> onDone);
    };
}
