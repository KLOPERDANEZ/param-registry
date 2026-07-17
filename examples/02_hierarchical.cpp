// 02_hierarchical.cpp
//
// Nested Groups build dotted parameter names. A Group is a cheap value type
// that accumulates a prefix; group("a").group("b").declare("c", ...) declares
// the fully-qualified name "a.b.c".
//
// Build (CMake target: example_02_hierarchical), or standalone:
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude examples/02_hierarchical.cpp -o ex02
//   ./ex02

#include <iostream>
#include <paramreg/paramreg.hpp>
#include <string>

int main() {
    paramreg::Registry reg;

    // Top-level group "server".
    auto server = reg.group("server");

    // Nested groups: server -> server.http -> declares under "server.http.".
    auto http = server.group("http");
    auto port = http.declare<int>("port", 8080);
    auto keepalive = http.declare<bool>("keepalive", true);

    // A sibling nested group "server.tls".
    auto tls = server.group("tls");
    auto tls_enabled = tls.declare<bool>("enabled", false);
    auto tls_cert = tls.declare<std::string>("cert_path", "/etc/certs/server.pem");

    // Declaring directly on the registry (no prefix).
    auto app_name = reg.declare<std::string>("app_name", "demo");

    // The Parameter's name() reflects the fully-qualified dotted key.
    std::cout << port.name() << " = " << port.get() << "\n";
    std::cout << keepalive.name() << " = " << std::boolalpha << keepalive.get() << "\n";
    std::cout << tls_enabled.name() << " = " << tls_enabled.get() << "\n";
    std::cout << tls_cert.name() << " = " << tls_cert.get() << "\n";
    std::cout << app_name.name() << " = " << app_name.get() << "\n";

    // Verify the dotted names were built correctly.
    if (port.name() != "server.http.port") return 1;
    if (keepalive.name() != "server.http.keepalive") return 1;
    if (tls_enabled.name() != "server.tls.enabled") return 1;
    if (tls_cert.name() != "server.tls.cert_path") return 1;
    if (app_name.name() != "app_name") return 1;

    std::cout << "02_hierarchical: OK\n";
    return 0;
}
