module;
#include <cstddef>

export module Core.Cache.Message.Pool;
import <memory>;
import Base.FixedObjectPool;

import Core.Cache.Config;
import Core.Cache.Message;
import Core.Interface.IMessagePool;
import Core.Interface.IMessage;

export namespace Core {
    template<std::size_t PoolSize, uint16_t MessageLength>
    class MessagePool : public IMessagePool {
    public:
        using ScopedMessage = Core::ScopedMessage;

        ScopedMessage AcquireScoped() override {
            return ScopedMessage{ m_fixedPool.Allocate(), MessageDeleter{ this } };
        }
        void Return(IMessage* message) noexcept override {
            m_fixedPool.Deallocate(static_cast<Message*>(message));
        }

    private:
        Base::FixedObjectPool<Message, PoolSize> m_fixedPool{ MessageLength };
    };

    using CoreMessagePool = MessagePool<MSGPOOL_SIZE, MESSAGE_LEN>;
}
