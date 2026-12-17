#pragma once

#include <cstdint>
#include <span>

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

    constexpr bool same_view(const FrameStamp& other) const noexcept {
        return view == other.view && eye == other.eye && epoch == other.epoch;
    }

    constexpr bool follows(const FrameStamp& previous) const noexcept {
        return same_view(previous) && frame > previous.frame && frame - previous.frame == 1 &&
               step >= previous.step && generation == previous.generation &&
               width == previous.width && height == previous.height;
    }
};

template<class Compatible>
constexpr std::span<const FrameStamp> history_suffix(std::span<const FrameStamp> history,
                                                      const FrameStamp& next, Compatible&& compatible) {
    auto i = history.size();
    const auto* newer = &next;
    while (i && compatible(*newer, history[i - 1])) {
        newer = &history[--i];
    }
    return history.subspan(i);
}

}
