#pragma once

#include <algorithm>

namespace wowee {
namespace rendering {

/// Main-thread time for streaming terrain, one amount a frame for loading and
/// unloading together. With one each they added up on the frames that cross a
/// tile border, which are the ones that have both to do.
class StreamBudget {
public:
    static constexpr float kOnFootMs = 3.0f;
    static constexpr float kSlowFrameMs = 1.0f;
    static constexpr float kTaxiMs = 16.0f;

    /// This frame's amount, given how long the last one took. A frame well over
    /// the recent average leaves the next one little to add to it. Measured
    /// against the average and not a fixed time, so that a machine that is
    /// always slow still loads its ground at full speed.
    float next(float deltaTime, bool taxi) {
        const bool slow = average_ > 0.0f && deltaTime > average_ * 1.5f;
        // Held to twice the average, or one long stall hides the next few.
        average_ = average_ > 0.0f
            ? average_ + (std::min(deltaTime, average_ * 2.0f) - average_) * 0.05f
            : deltaTime;
        if (taxi) return kTaxiMs;
        return slow ? kSlowFrameMs : kOnFootMs;
    }

    /// The part loading may use. Unloading gets whatever loading leaves of the
    /// whole, so some is held back only while there is something to unload.
    static float loadShare(float budgetMs, bool unloading) {
        return unloading ? budgetMs * 0.6f : budgetMs;
    }

private:
    float average_ = 0.0f;
};

} // namespace rendering
} // namespace wowee
