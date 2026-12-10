export module Net.Session.ISessionSocketCloser;

export namespace Net {
    class ISessionSocketCloser {
        // 종료 시 IOCP가 남은 세션 소켓을 모두 닫아 대기 중인 I/O를 취소하기 위한 인터페이스
    public:
        virtual ~ISessionSocketCloser() = default;
        virtual void CloseSockets() = 0;
    };
}
