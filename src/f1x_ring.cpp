#include "vibra/f1x_ring.hpp"

namespace vibra::portable {

void reset_f1x_ratio_ring(F1xRatioRing128& ring) noexcept {
    ring.samples.fill(0.0f);
    ring.rotation = 0;
    ring.primed = false;
}

void push_f1x_ratio(F1xRatioRing128& ring, float ratio) noexcept {
    constexpr std::size_t kSize = F1xRatioRing128{}.samples.size();
    if (!ring.primed) {
        ring.samples.fill(ratio);
        ring.rotation = 1;
        ring.primed = true;
        return;
    }
    ring.samples[ring.rotation % kSize] = ratio;
    ring.rotation = (ring.rotation + 1) % kSize;
}

}  // namespace vibra::portable
