module;

export module Net.PerfCollector.IJitterCounter;

export namespace Net {
    class IJitterCounter {
    public:
        virtual ~IJitterCounter() = default;
        virtual void AddJitterCnt() = 0;
    };
}
