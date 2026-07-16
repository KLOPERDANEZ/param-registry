# -----------------------------------------------------------------------------
# examples/CMakeLists.txt
#
# One executable per example. When tests are also enabled (CTest active) each
# example is registered as a test so `ctest` exercises them end to end.
# -----------------------------------------------------------------------------

set(PARAMREG_EXAMPLE_SOURCES
    01_basic.cpp
    02_hierarchical.cpp
    03_runtime_update.cpp
    04_subscriptions.cpp
    05_custom_type.cpp
    06_provider.cpp
    07_extra_types.cpp)

foreach(_src IN LISTS PARAMREG_EXAMPLE_SOURCES)
    get_filename_component(_name "${_src}" NAME_WE)
    set(_tgt "example_${_name}")
    add_executable(${_tgt} "${_src}")
    target_link_libraries(${_tgt} PRIVATE paramreg::paramreg paramreg::providers paramreg::dev_warnings)
    set_target_properties(${_tgt} PROPERTIES OUTPUT_NAME "${_name}")
    # Run examples under CTest when testing is enabled at the top level.
    if(PARAMREG_BUILD_TESTS)
        add_test(NAME ${_tgt} COMMAND ${_tgt})
    endif()
endforeach()
