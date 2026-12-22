module;
#include <cstddef>
#include <cstdint>

export module Net.PacketPool:Packet;
import <string>;
import Core.Interface.IPacket;
import Core.Interface.IPacketPool;
namespace Net {
    class Packet : public Core::IPacket {
    public:
        Packet(const Packet&) = delete;
        Packet& operator=(const Packet&) = delete;

        Packet(Packet&&) = delete;
        Packet& operator=(Packet&&) = delete;

        Packet(uint32_t size, Core::IPacketPool& o) : owner(o) {
            m_buffer = new std::byte[size];
            m_length = 0;
            m_capacity = size;
        };
        ~Packet() {
            delete[] m_buffer;
        }

        void Release() override;
        std::byte* GetBuffer() override { return m_buffer; }
        uint32_t GetLength() const override { return m_length; }
        uint32_t GetCapacity() const override { return m_capacity; }
        void SetLength(uint32_t len) override { m_length = len; }

    private:
        std::byte* m_buffer;
        uint32_t m_length; 
        uint32_t m_capacity;
        Core::IPacketPool& owner;
    };
}
