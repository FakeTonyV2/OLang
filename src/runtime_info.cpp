#include "engine/runtime_info.hpp"

namespace olang {

std::string_view runtime_name() noexcept {
    return "OLang";
}

long cpp_standard() noexcept {
    return __cplusplus;
}

}  // namespace olang
