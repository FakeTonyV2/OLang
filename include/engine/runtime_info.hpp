#pragma once

#include <string_view>

namespace olang {

std::string_view runtime_name() noexcept;
long cpp_standard() noexcept;

}  // namespace olang
