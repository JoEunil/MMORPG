#pragma once

#include <cstddef>
#include <cstdint>

namespace Core {
    class IPacket {
        uint16_t m_zoneID = 0;
        size_t m_count = 0;
    public:
        virtual ~IPacket() = default;
        virtual std::byte* GetBuffer() = 0;
        virtual uint32_t GetLength() const = 0;
        virtual uint32_t GetCapacity() const = 0;
        virtual void SetLength(uint32_t len) = 0;
        virtual void Release() = 0;

        // Core 에서만 사용
        void SetZone(uint16_t z) {
            m_zoneID = z;
        }
        uint16_t GetZone() const {
            return m_zoneID;
         }
        void Count() {
            m_count++;
        }
        size_t GetCount() const {
            return m_count;
        }
        void Clear() {
            m_zoneID = 0;
            m_count = 0;
        }
    };
    struct PacketDeleter {
        void operator()(IPacket* p) const {
            p->Release();
        }
    };
}
