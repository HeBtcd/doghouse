#pragma once

#include <cstdint>

namespace dog {

struct FrameStamp {
    uint64_t frame{};
    uint64_t step{};
    uint64_t view{};
    uint64_t epoch{};
    uint32_t width{};
    uint32_t height{};
    uint32_t generation{};
    uint32_t eye{};

    bool operator==(const FrameStamp&) const = default;

    constexpr bool follows(const FrameStamp& previous) const noexcept {
        return frame > previous.frame && frame - previous.frame == 1 &&
               step >= previous.step && view == previous.view && epoch == previous.epoch &&
               eye == previous.eye && generation == previous.generation &&
               width == previous.width && height == previous.height;
    }
};

}
