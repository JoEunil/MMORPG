export module Net.Session.ISessionSocketCloser;

export namespace Net {
    // 정책: IOCP가 종료할 때 소켓 풀 전체가 아니라 남은 세션 소켓을 일괄로 닫는 기능만 참조하도록 분리한다.
    class ISessionSocketCloser {
    public:
        virtual ~ISessionSocketCloser() = default;
        virtual void CloseSockets() = 0;
    };
}
