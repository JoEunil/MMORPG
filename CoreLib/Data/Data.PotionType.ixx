module;
#include <cstdint>

export module Core.Data.PotionType;

export namespace Data {
    enum class PotionType : uint8_t {
        HP = 0,
        MP = 1,
        Count = 2
    };
}
