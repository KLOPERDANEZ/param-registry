// Usage snippet for a Conan consumer of paramreg.
//
// Pair this with consumer_conanfile.py in this directory and a CMakeLists.txt
// that does `find_package(paramreg CONFIG REQUIRED)` +
// `target_link_libraries(app PRIVATE paramreg::paramreg)`, then build with:
//   conan install . --build=missing -s compiler.cppstd=17
//   cmake --preset conan-release
//   cmake --build --preset conan-release
//   ./build/Release/app
#include <iostream>
#include <paramreg/paramreg.hpp>
#include <string>

int main() {
    paramreg::Registry reg;

    auto retries = reg.declare<int>("net.retries", 3, [](const int& v) { return v >= 0; });
    auto name = reg.declare<std::string>("service.name", "svc");

    // Hot-path reads.
    std::cout << "retries=" << retries.get() << " name=" << name.get() << "\n";

    // Runtime update via applyRaw (no provider needed for a one-shot batch).
    reg.applyRaw(paramreg::RawUpdate{{{"net.retries", "5"}}, /*full=*/false});
    std::cout << "retries=" << retries.get() << "\n";

    return retries.get() == 5 ? 0 : 1;
}
