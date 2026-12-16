add_executable(us_core_tests
    test_main.cpp
)
target_link_libraries(us_core_tests PRIVATE us_core)
target_compile_options(us_core_tests PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive- /EHsc /utf-8 /Zc:__cplusplus /Zc:preprocessor>
)
add_test(NAME core COMMAND us_core_tests)
