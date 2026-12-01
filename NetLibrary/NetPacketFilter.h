#pragma once
#include <cstdint>
#include <memory>
#include <optional>

#include <CoreLib/Interface/IPacketDispatcher.h>
#include <CoreLib/Interface/ICachedClock.h>
#include <CoreLib/LoggerGlobal.h>
#include "Config.h"
#include "Jitter.h"

class ClientContextTest;

namespace Net {
    class NetPerfCollector;
    class AccumulatedBuffer;
    enum class PacketValidation {
        Invalid, 
		Incomplete,
        Complete
    };
    class NetPacketFilter {
        static void Initialize(Core::IPacketDispatcher* p, NetPerfCollector* pc, Core::ICachedClock* c) {
            packetDispatcher = p;
            perfCollector = pc;
            clock = c;
        };
        static bool IsReady() {
            if (packetDispatcher == nullptr) {
                Core::sysLogger->LogError("NetPacketFilter", "packetDispatcher not initialized", {{"func", __func__}});
                return false;
            }
            if (perfCollector == nullptr) {
                Core::sysLogger->LogError("NetPacketFilter", "perfCollector not initialized", {{"func", __func__}});
                return false;
            }
            if (clock == nullptr) {
                Core::sysLogger->LogError("NetPacketFilter", "clock not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }

        static PacketHeader ParseHeader(AccumulatedBuffer& accBuf);
        static bool CheckPacketValid(AccumulatedBuffer& accBuf, const PacketHeader& header, uint64_t sessionID);

        inline static Core::IPacketDispatcher* packetDispatcher;
        inline static NetPerfCollector* perfCollector;
        inline static Core::ICachedClock* clock = nullptr;
        friend class Initializer;
        friend class ::ClientContextTest;

    public:
        static PacketValidation HasCompletePacket(AccumulatedBuffer& accBuf, PacketHeader& header, uint64_t sessionId);
        static bool TryDispatch(std::unique_ptr<Core::IPacketView, Core::PacketViewDeleter> pv, Jitter& jitter, std::optional<uint64_t>& pongRTT);
        static void Disconnect(uint64_t sessionID) {
            packetDispatcher->Disconnect(sessionID);
        }

    };

}
