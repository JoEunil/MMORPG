module;
#include <cstddef>
#include <cstdint>

export module Core.Cache.Message;
import <array>;
import <limits>;

import Core.Interface.IMessage;

export namespace Core {
    class Message : public IMessage {
    public:
        Message() = delete;
        Message(const Message&) = delete;
        Message& operator=(const Message&) = delete;
        Message(Message&&) = delete;
        Message& operator=(Message&&) = delete;

        explicit Message(uint16_t size) {
            m_buffer = new std::byte[size];
            m_capacity = size;
            m_length = 0;
        };
        
        ~Message() override {
            delete[] m_buffer;
        }

        std::byte* GetBuffer() override { return m_buffer; }
        const std::byte* GetBuffer() const override { return m_buffer; }
        uint16_t GetLength() const override { return m_length; }
        uint16_t GetCapacity() const override { return m_capacity; }
        void SetLength(uint16_t len) override { m_length = len; };

    private:
        std::byte* m_buffer;
        uint16_t m_length;
        uint16_t m_capacity;
    };

    // 큐에 넣을 때까지만 쓰는 송신용 메시지. 큐가 내용을 자기 메시지로 복사한다.
    template<std::size_t Size>
        requires (Size <= std::numeric_limits<uint16_t>::max())
    class StackMessage : public IMessage {
    public:
        std::byte* GetBuffer() override { return m_buffer.data(); }
        const std::byte* GetBuffer() const override { return m_buffer.data(); }
        uint16_t GetLength() const override { return m_length; }
        uint16_t GetCapacity() const override { return static_cast<uint16_t>(Size); }
        void SetLength(uint16_t len) override { m_length = len; }

    private:
        std::array<std::byte, Size> m_buffer;
        uint16_t m_length = 0;
    };
}
