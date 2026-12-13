#include "common/kernel_parser.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace gstcv {

namespace {

[[nodiscard]] bool is_delimiter(char ch) noexcept {
    return ch == ',' || ch == ';' || ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

} // namespace

std::optional<cv::Mat> parse_kernel_matrix(std::string_view spec) {
    if (spec.empty()) {
        return std::nullopt;
    }

    std::array<float, 25> values{};
    std::size_t count = 0;

    std::size_t pos = 0;
    while (pos < spec.size()) {
        while (pos < spec.size() && is_delimiter(spec[pos])) {
            ++pos;
        }
        if (pos >= spec.size()) {
            break;
        }
        const std::size_t start = pos;
        while (pos < spec.size() && !is_delimiter(spec[pos])) {
            ++pos;
        }
        const std::string_view token = spec.substr(start, pos - start);

        float val = 0.0F;
        const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), val);
        if (ec != std::errc{} || ptr != token.data() + token.size() || !std::isfinite(val)) {
            return std::nullopt;
        }
        if (count >= values.size()) {
            return std::nullopt;
        }
        values[count++] = val;
    }

    int dim = 0;
    if (count == 9) {
        dim = 3;
    } else if (count == 25) {
        dim = 5;
    } else {
        return std::nullopt;
    }

    cv::Mat kernel(dim, dim, CV_32F);
    std::memcpy(kernel.ptr<float>(), values.data(), count * sizeof(float));
    return kernel;
}

} // namespace gstcv
