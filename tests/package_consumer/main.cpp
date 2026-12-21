#include <vibra/sliding_mean.hpp>

#include <cstdint>
#include <iostream>

int main() {
    std::int32_t values[] = {-3, 6, -3, 9};
    if (!vibra::portable::centered_nonnegative_mean_i32(values, 4)) {
        std::cerr << "PACKAGE_CONSUMER_FAIL call\n";
        return 1;
    }
    for (std::int32_t value : values) {
        if (value != 7) {
            std::cerr << "PACKAGE_CONSUMER_FAIL value\n";
            return 2;
        }
    }
    std::cout << "PACKAGE_CONSUMER_OK vibra::portable\n";
    return 0;
}
