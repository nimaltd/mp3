cmake_minimum_required(VERSION 3.16)

# For a CMake project that does not use libnima. In your CMakeLists.txt:
#
#   add_subdirectory(osal)
#   add_subdirectory(mp3)
#   target_link_libraries(${CMAKE_PROJECT_NAME} nimaltd::mp3)
#
# INTERFACE on purpose, the same kind of target libnima writes: the sources are
# compiled as part of your own target, so they find main.h and the HAL with your
# include paths and defines. The host tests are a project of their own, in test/.

add_library(mp3_lib INTERFACE)
add_library(nimaltd::mp3 ALIAS mp3_lib)

target_sources(mp3_lib INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_stream.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_decoder.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_tables.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_sound.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_output.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_encoder.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_analysis.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_quantizer.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_record.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_input.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/mp3_pdm.c)
target_include_directories(mp3_lib INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(mp3_lib INTERFACE c_std_11)

# mp3 waits through osal. Add it to the build as well, with
# add_subdirectory(osal), before or after this one.
target_link_libraries(mp3_lib INTERFACE nimaltd::osal)
