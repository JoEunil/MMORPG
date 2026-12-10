module;
#include <cstddef>
#include <cstdint>

export module Core.Interface.IMessage;

export namespace Core {
    class IMessage {
    public:
        virtual ~IMessage() = default;
        virtual std::byte* GetBuffer() = 0;
        virtual const std::byte* GetBuffer() const = 0;
        virtual uint16_t GetLength() const = 0;
        virtual uint16_t GetCapacity() const = 0;
        virtual void SetLength(uint16_t length) = 0;
    };
}
