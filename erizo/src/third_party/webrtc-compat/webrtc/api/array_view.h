#pragma once

#include <span>

namespace rtc {
template <typename T>
using ArrayView = std::span<T>;
}  // namespace rtc
