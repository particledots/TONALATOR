# The Tonalator audio engine. Plain C++17, no JUCE, no plugin code.
# Later plugins can reuse this folder (sawtooth core with hard sync, wavefolder, band-limiting, decimator, voices).

add_library(tonalator_engine STATIC
    src/Engine.cpp
    src/Core.cpp
    src/Decimator.cpp
)

target_include_directories(tonalator_engine PUBLIC include)
target_compile_features(tonalator_engine PUBLIC cxx_std_17)

if(TONALATOR_BUILD_TESTS)
    add_executable(tonalator_engine_test tests/engine_test.cpp)
    target_link_libraries(tonalator_engine_test PRIVATE tonalator_engine)
    add_test(NAME engine COMMAND tonalator_engine_test)
endif()
