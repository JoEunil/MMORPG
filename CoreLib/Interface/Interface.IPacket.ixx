module;
#include <cstddef>
#include <cstdint>

export module Core.Interface.IPacket;

export namespace Core {
    class IPacket {
    public:
        virtual ~IPacket() = default;
        virtual std::byte* GetBuffer() = 0;
        virtual uint32_t GetLength() const = 0;
        virtual uint32_t GetCapacity() const = 0;
        virtual void SetLength(uint32_t len) = 0;
        virtual void Release() = 0;

        // 배치 패킷에 담은 항목 수. PacketWriter가 항목을 추가할 때 센다.
        void Count() {
            m_count++;
        }
        size_t GetCount() const {
            return m_count;
        }
        void Clear() {
            m_count = 0;
        }

    private:
        size_t m_count = 0;
    };
    struct PacketDeleter {
        void operator()(IPacket* p) const {
            p->Release();
        }
    };
}
