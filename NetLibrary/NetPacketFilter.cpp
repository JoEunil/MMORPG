module;

#include <cstddef>
#include <cstring>

module Net.PacketFilter;
import <algorithm>;
import <memory>;
import <optional>;
import <utility>;
import Net.Config;
import Net.ClientContext.Jitter;
import Net.ClientContext.AccumulatedBuffer;
import Net.PerfCollector;
import Core.Interface.IPacketView;

namespace Net {
    PacketHeader NetPacketFilter::ParseHeader(const AccumulatedBuffer& accumulatedBuf) {
        PacketHeader header;
        const size_t firstPart = std::min(sizeof(header), static_cast<size_t>(RING_BUFFER_SIZE - accumulatedBuf.GetFront()));
        std::memcpy(&header, accumulatedBuf.GetFrontPtr(), firstPart);
        if (firstPart < sizeof(header))
            std::memcpy(reinterpret_cast<std::byte*>(&header) + firstPart, accumulatedBuf.GetStartPtr(), sizeof(header) - firstPart);
        return header;
    }

    bool NetPacketFilter::CheckPacketValid(const AccumulatedBuffer& accumulatedBuf, const PacketHeader& header, uint64_t sessionID) {
        const auto magic = header.magic;
        const uint32_t packetLen = header.length;
        const auto opcode = header.opcode;

        uint16_t front = accumulatedBuf.GetFront();
        uint16_t rear = accumulatedBuf.GetRear();
        uint16_t len = accumulatedBuf.GetLen();
        if (magic != MAGIC) {
            Core::gameLogger->LogWarn("NetPacketFilter", "packet Magic invalid", {{"func", __func__}, {"session", sessionID}, {"magic", magic}, {"packetLen", packetLen}, {"opcode", opcode}, {"m_front", front}, {"m_rear", rear}, {"GetLen()", len}});
            return false;
        }

        if (opcode == 0 || opcode > MAX_DEFINED_OPCODE) {
            Core::gameLogger->LogWarn("NetPacketFilter", "undefined opcode", {{"func", __func__}, {"session", sessionID}, {"magic", magic}, {"packetLen", packetLen}, {"opcode", opcode}, {"m_front", front}, {"GetLen()", len}});
            return false;
        }

        if (packetLen < sizeof(PacketHeader) || packetLen > MAX_PACKET_LEN) {
            Core::gameLogger->LogWarn("NetPacketFilter", "invalid packet length", {{"func", __func__}, {"session", sessionID}, {"packetLen", packetLen}, {"opcode", opcode}});
            return false;
        }
        const auto requiredLen = GetReqPacketLen(opcode);
        if (!requiredLen)
            return false;
        if (IsElasticReqPacket(opcode) ? packetLen < *requiredLen : packetLen != *requiredLen)
            return false;

        if (IsSimulationFlag(header.flags) != IsSimulationOpcode(opcode))
            return false;
        return true;
    }

    PacketValidation NetPacketFilter::HasCompletePacket(const AccumulatedBuffer& accumulatedBuf,  PacketHeader& header, uint64_t sessionID) {
        if (accumulatedBuf.GetLen() < sizeof(PacketHeader))
            return PacketValidation::Incomplete;
        header = ParseHeader(accumulatedBuf);
        
        if (!CheckPacketValid(accumulatedBuf, header, sessionID)) {
            return PacketValidation::Invalid;
        }
        if (accumulatedBuf.GetLen() < header.length)
            return PacketValidation::Incomplete;
        return PacketValidation::Complete;
	}

    bool NetPacketFilter::TryDispatch(std::unique_ptr<Core::IPacketView, Core::PacketViewDeleter> pv, Jitter& jitter, std::optional<uint64_t>& pongRTT) {
        auto session = pv->GetSessionID();
        auto op = pv->GetOpcode();
        if (op == PONG_OPCODE) {
            Pong body;
            std::memcpy(&body, pv->GetPtr() + PACKET_HEADER_SIZE, sizeof(body));
            uint64_t now = clock->GetTimeMS();
            uint64_t rtt = body.serverTimeMs <= now ? now - body.serverTimeMs : 0;
            if (rtt > jitter.RTO(rtt))
                perfCollector->AddJitterCnt();
            pongRTT = rtt;
            return true;
        }

        uint8_t health = packetDispatcher->HealthCheck(session);

        if (!(health & MASK_EXIST)) {
            if (op == AUTH_OPCODE) {
                packetDispatcher->Process(std::move(pv));
                return true;
            }
            Core::gameLogger->LogWarn("NetPacketFilter", "session not exist", {{"func", __func__}, {"session", session}});
            return false;
        }

        if (op == AUTH_OPCODE) {
            Core::gameLogger->LogWarn("NetPacketFilter", "duplicate auth", {{"func", __func__}, {"session", session}});
            return false;
        }
        if (!(health & MASK_NOT_CHEAT)) {
            Core::gameLogger->LogWarn("NetPacketFilter", "cheat detect", {{"func", __func__}, {"session", session}});
            return false;
        }
        if (!(health & MASK_AUTHENTICATED)) {
            Core::gameLogger->LogWarn("NetPacketFilter", "session not authenticated", {{"func", __func__}, {"session", session}});
            return false;
        }

        packetDispatcher->Process(std::move(pv));

        return true;
        
    }

}
