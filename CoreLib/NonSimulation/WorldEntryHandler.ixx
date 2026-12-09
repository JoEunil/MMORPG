module;
#include <cstdint>
#include <memory>

export module Core.NonSimulation.WorldEntryHandler;
import Core.Initializer.Declaration;

export import Core.Interface.IPacketView;
export import Core.LoggerGlobal;
import Core.Cache.CacheCommandSender;
import Core.Response.Interface.IServerResponseQueue;
import Core.Interface.ISessionAuth;
import Core.Packet.PacketWriter;
import Core.World.Session.SessionManager;

export namespace Core {
    class WorldEntryHandler {
        IServerResponseQueue* responses = nullptr;
        PacketWriter* writer = nullptr;
        ISessionAuth* auth = nullptr;
        const CacheCommandSender* cacheCommands = nullptr;
        SessionManager* sessionManager = nullptr;

        void Initialize(IServerResponseQueue* responsesValue, PacketWriter* writerValue, ISessionAuth* authValue, const CacheCommandSender* cacheCommandsValue, SessionManager* sessionManagerValue) {
            responses = responsesValue;
            writer = writerValue;
            auth = authValue;
            cacheCommands = cacheCommandsValue;
            sessionManager = sessionManagerValue;
        }
        bool IsReady() const {
            if (responses == nullptr) {
                sysLogger->LogError("WorldEntryHandler", "responses not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("WorldEntryHandler", "writer not initialized", {{"func", __func__}});
                return false;
            }
            if (auth == nullptr) {
                sysLogger->LogError("WorldEntryHandler", "auth not initialized", {{"func", __func__}});
                return false;
            }
            if (cacheCommands == nullptr) {
                sysLogger->LogError("WorldEntryHandler", "cacheCommands not initialized", {{"func", __func__}});
                return false;
            }
            if (sessionManager == nullptr) {
                sysLogger->LogError("WorldEntryHandler", "sessionManager not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
        void ResponseSession(uint64_t sessionID, uint8_t resStatus, uint64_t userID);
    public:
        void CheckSession(IPacketView* p);
        void GetCharacterList(IPacketView* p);
        void GetCharacterState(IPacketView* p);
    };
}
