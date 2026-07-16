# -----------------------------------------------------------------------------
# tests/CMakeLists.txt
#
# One executable per test file, each a standalone binary (its own main via
# PARAMREG_TEST_MAIN()). Every binary is registered with CTest via add_test.
# The zero-dependency built-in harness in tests/framework/paramreg_test.hpp is
# the default; no external test dependency is required.
# -----------------------------------------------------------------------------

set(PARAMREG_TEST_SOURCES
    test_types.cpp
    test_update.cpp
    test_callbacks.cpp
    test_group.cpp
    test_provider.cpp
    test_concurrency.cpp
    test_ext_types.cpp)

foreach(_src IN LISTS PARAMREG_TEST_SOURCES)
    get_filename_component(_name "${_src}" NAME_WE)
    add_executable(${_name} "${_src}")
    target_link_libraries(${_name} PRIVATE paramreg::paramreg paramreg::providers)
    # The tiny built-in harness header lives in tests/framework/.
    target_include_directories(${_name} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/framework")
    target_link_libraries(${_name} PRIVATE paramreg::dev_warnings)
    add_test(NAME ${_name} COMMAND ${_name})
endforeach()
