from conan import ConanFile
from conan.tools.cmake import CMake, CMakeToolchain, cmake_layout
from conan.tools.files import copy
import os


class ParamregConan(ConanFile):
    name = "paramreg"
    version = "1.0.0"
    license = "MIT"
    url = "https://github.com/KLOPERDANEZ/param-registry"
    homepage = "https://github.com/KLOPERDANEZ/param-registry"
    description = (
        "Header-only C++17/20 library for declarative, typed, "
        "runtime-updatable service parameters, decoupled from source and wire format."
    )
    topics = ("config", "parameters", "header-only", "cpp17", "cpp20", "runtime-config")

    # Header-only: no settings that affect the binary, but keep the compiler
    # settings so the CMake helpers can honor the consumer's C++ standard.
    settings = "os", "arch", "compiler", "build_type"
    package_type = "header-library"
    no_copy_source = True

    def export_sources(self):
        # The recipe lives in packaging/conan/, but the sources it needs
        # (CMakeLists.txt, cmake/, include/, providers/, LICENSE) live at the
        # repository root, two levels up. In Conan 2.x, `exports_sources` globs
        # resolve relative to THIS recipe's directory, so we cannot list
        # repo-root paths there. Instead copy them explicitly from the repo root
        # into the export folder so `conan create packaging/conan/conanfile.py`
        # works regardless of the current working directory.
        repo_root = os.path.abspath(os.path.join(self.recipe_folder, "..", ".."))
        # VERSION is read by the root CMakeLists (single-source version), so it
        # must be exported too or a clean `conan create` FATAL_ERRORs at configure.
        for pattern in ("CMakeLists.txt", "VERSION", "LICENSE*"):
            copy(self, pattern, src=repo_root, dst=self.export_sources_folder)
        for subdir in ("cmake", "include", "providers"):
            copy(self, "*", src=os.path.join(repo_root, subdir),
                 dst=os.path.join(self.export_sources_folder, subdir))

    def layout(self):
        cmake_layout(self)

    def package_id(self):
        # Header-only: the binary package is identical across settings.
        self.info.clear()

    def generate(self):
        tc = CMakeToolchain(self)
        # Only the install rules + header tree are needed for packaging.
        tc.cache_variables["PARAMREG_INSTALL"] = True
        tc.cache_variables["PARAMREG_BUILD_TESTS"] = False
        tc.cache_variables["PARAMREG_BUILD_EXAMPLES"] = False
        tc.cache_variables["PARAMREG_BUILD_ADAPTERS"] = False
        tc.cache_variables["PARAMREG_BUILD_BENCHMARKS"] = False
        tc.generate()

    def build(self):
        # Nothing to compile for a header-only library; configure only so the
        # install step has generated build files.
        cmake = CMake(self)
        cmake.configure()

    def package(self):
        cmake = CMake(self)
        cmake.install()
        copy(self, "LICENSE*", src=self.source_folder,
             dst=os.path.join(self.package_folder, "licenses"))

    def package_info(self):
        # Consumers do `find_package(paramreg CONFIG REQUIRED)` and link
        # `paramreg::paramreg`. Point Conan at the installed CMake config so
        # both CMakeDeps and the raw config path work.
        self.cpp_info.set_property("cmake_file_name", "paramreg")
        self.cpp_info.set_property("cmake_target_name", "paramreg::paramreg")
        self.cpp_info.bindirs = []
        self.cpp_info.libdirs = []

        # Header-only core component.
        self.cpp_info.components["paramreg"].set_property(
            "cmake_target_name", "paramreg::paramreg")
        self.cpp_info.components["paramreg"].includedirs = ["include"]
        if self.settings.os in ("Linux", "FreeBSD"):
            self.cpp_info.components["paramreg"].system_libs = ["pthread"]

        # Bundled in-memory provider component.
        self.cpp_info.components["providers"].set_property(
            "cmake_target_name", "paramreg::providers")
        self.cpp_info.components["providers"].includedirs = ["include/paramreg_providers"]
        self.cpp_info.components["providers"].requires = ["paramreg"]
