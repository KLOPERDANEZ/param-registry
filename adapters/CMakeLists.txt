# -----------------------------------------------------------------------------
# adapters/CMakeLists.txt
#
# The format adapters (flat / json) are header-only and live OUTSIDE the core
# include tree. This builds the demonstration usage program and, when testing is
# enabled, registers it with CTest (its built-in checks print PASS / return 0).
# -----------------------------------------------------------------------------

add_executable(example_adapter_usage example_adapter_usage.cpp)
target_link_libraries(example_adapter_usage PRIVATE paramreg::paramreg paramreg::providers paramreg::dev_warnings)
# Adapter headers are included as <flat/...> and <json/...> relative to here.
target_include_directories(example_adapter_usage PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

if(PARAMREG_BUILD_TESTS)
    add_test(NAME example_adapter_usage COMMAND example_adapter_usage)
endif()
