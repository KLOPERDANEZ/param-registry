# Consumer recipe for an application that depends on paramreg.
#
# This is NOT the paramreg package recipe (that is conanfile.py in this
# directory). It is the modern Conan 2 way for a downstream project to pull in
# paramreg. Pair it with example_consumer.cpp and a CMakeLists.txt that does
# `find_package(paramreg CONFIG REQUIRED)`, then:
#
#   conan install . --build=missing -s compiler.cppstd=17
#   cmake --preset conan-release
#   cmake --build --preset conan-release
#   ./build/Release/app
from conan import ConanFile
from conan.tools.cmake import cmake_layout


class AppConan(ConanFile):
    settings = "os", "compiler", "build_type", "arch"
    generators = "CMakeToolchain", "CMakeDeps"

    def requirements(self):
        self.requires("paramreg/1.0.0")

    def layout(self):
        cmake_layout(self)
