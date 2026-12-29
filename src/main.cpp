#include "engine/runtime_info.hpp"

#include <iostream>

int main() {
    std::cout << olang::runtime_name()
              << " runtime initialized (C++ standard: "
              << olang::cpp_standard() << ")\n";
    return 0;
}
