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
import Core.Interface.IProfileCache;
import Core.LoggerGlobal;
import Core.Config;
import Core.Interface.ProfileEntry;

export namespace Cache {
    // 이름 조회용 write-through 캐시.

    struct ProfileData {
        uint32_t version;
        std::string name;
        bool renaming = false;
    };

    class ProfileCache : public Core::IProfileCache {
        IDBWorker<DBConnectionGame>& dbWorker;

        // 읽기가 대부분이라 shared_mutex. 샤딩은 프로필 쓰기 빈도를 보고 나중에 판단.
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
