// Usage snippet for a Conan consumer of paramreg.
//
// Consumed via `find_package(paramreg CONFIG REQUIRED)` +
// `target_link_libraries(app PRIVATE paramreg::paramreg)`.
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
