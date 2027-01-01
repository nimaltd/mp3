# The host tests, a CMake project of their own: python test/run_tests.py builds
# and runs them. The CMakeLists.txt at the top of the repository is the one for
# your application, and has nothing of the tests.
cmake_minimum_required(VERSION 3.16)
project(mp3_tests LANGUAGES C)
enable_testing()

# Unity is vendored in test/unity. It is third party code, so it is built as its
# own target and is deliberately left out of this project's -Werror.
add_library(unity STATIC unity/unity.c)
target_include_directories(unity PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/unity)
target_compile_definitions(unity PUBLIC UNITY_INCLUDE_DOUBLE)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    set(MP3_WARNINGS -Wall -Wextra -Wpedantic -Werror -Wundef -Wformat -Wformat-security)
endif()

# The library under one group of settings, and a suite for each of its files. With no
# settings given it is built with mp3_config.h as it ships.
function(mp3_suites name)
    add_library(${name} STATIC
        ../src/mp3_stream.c
        ../src/mp3_decoder.c
        ../src/mp3_sound.c
        ../src/mp3_encoder.c
        ../src/mp3_analysis.c
        ../src/mp3_quantizer.c
        ../src/mp3_tables.c)
    target_include_directories(${name} PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/../src
        ${CMAKE_CURRENT_SOURCE_DIR}/stub)
    target_compile_features(${name} PUBLIC c_std_11)
    target_compile_definitions(${name} PUBLIC ${ARGN})
    target_compile_options(${name} PRIVATE ${MP3_WARNINGS})

    foreach(file stream decoder sound encoder)
        add_executable(test_${name}_${file} test_mp3_${file}.c)
        target_link_libraries(test_${name}_${file} PRIVATE ${name} unity)
        target_compile_options(test_${name}_${file} PRIVATE ${MP3_WARNINGS})
        target_compile_definitions(test_${name}_${file} PRIVATE
            MP3_TEST_FILES="${CMAKE_CURRENT_SOURCE_DIR}/files")
        if(NOT WIN32)
            target_link_libraries(test_${name}_${file} PRIVATE m)
        endif()
        add_test(NAME ${name}_${file} COMMAND test_${name}_${file})
    endforeach()
endfunction()

# The player under one group of settings: with the osal of fake/, its outputs and its clock.
function(mp3_player name)
    add_executable(test_${name} test_mp3_player.c fake/fake_hal.c fake/fake_input.c
        ../src/mp3.c
        ../src/mp3_output.c
        ../src/mp3_stream.c
        ../src/mp3_decoder.c
        ../src/mp3_sound.c
        ../src/mp3_tables.c)
    target_include_directories(test_${name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../src
        ${CMAKE_CURRENT_SOURCE_DIR}/stub
        ${CMAKE_CURRENT_SOURCE_DIR}/fake)
    target_compile_features(test_${name} PRIVATE c_std_11)
    target_compile_definitions(test_${name} PRIVATE ${ARGN}
        MP3_TEST_FILES="${CMAKE_CURRENT_SOURCE_DIR}/files")
    target_compile_options(test_${name} PRIVATE -O2 ${MP3_WARNINGS})
    target_link_libraries(test_${name} PRIVATE unity)
    add_test(NAME ${name} COMMAND test_${name})

    # A fault that never lets a loop end fails here, not hangs.
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()

# The recorder with one input: its samples come from a fake one, and the encoder only keeps them.
function(mp3_recorder name input bits gain buffer)
    add_executable(test_${name} test_mp3_record.c fake/fake_hal.c fake/fake_input.c
        ../src/mp3_record.c
        ../src/mp3_input.c)
    target_include_directories(test_${name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../src
        ${CMAKE_CURRENT_SOURCE_DIR}/stub
        ${CMAKE_CURRENT_SOURCE_DIR}/fake)
    target_compile_features(test_${name} PRIVATE c_std_11)
    target_compile_definitions(test_${name} PRIVATE ${MP3_OUTPUTS} ${ARGN}
        MP3_OUTPUT=MP3_OUTPUT_I2S MP3_BUFFER=1U MP3_BITS=16U
        MP3_I2S_IN=hi2s2 MP3_SAI_IN=hsai_BlockB1 MP3_ADC=hadc1 MP3_ADC_TIMER=htim3
        MP3_ADC_TIMER_MHZ=250U MP3_INPUT=MP3_INPUT_${input} MP3_INPUT_BITS=${bits}U
        MP3_INPUT_GAIN=${gain}U MP3_INPUT_BUFFER=${buffer}U)
    target_compile_options(test_${name} PRIVATE -O2 ${MP3_WARNINGS})
    target_link_libraries(test_${name} PRIVATE unity)
    if(NOT WIN32)
        target_link_libraries(test_${name} PRIVATE m)
    endif()
    add_test(NAME ${name} COMMAND test_${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()

# MP3_CONFIG_H is the guard of mp3_config.h: with it defined, that file is skipped.
set(MP3_OUTPUTS MP3_CONFIG_H MP3_I2S=hi2s1 MP3_SAI=hsai_BlockA1 MP3_DAC=hdac1 MP3_TIMER=htim6
    MP3_TIMER_MHZ=250U)
set(MP3_SETTINGS ${MP3_OUTPUTS} MP3_INPUT=MP3_INPUT_NONE MP3_INPUT_BITS=16U MP3_INPUT_BUFFER=1U
    MP3_ADC_TIMER_MHZ=250U)
mp3_suites(mp3)
mp3_suites(mp3_24 ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_I2S MP3_BUFFER=1U MP3_BITS=24U)

# As it ships, with 24 bits on an I2S of the new and of the old kind, and with a longer buffer.
# Then the other outputs. DMA_LINKEDLIST is there with the DMA of the newer families.
mp3_player(mp3_player)
mp3_player(mp3_player_24 ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_I2S MP3_BUFFER=2U MP3_BITS=24U
    DMA_LINKEDLIST=0x80U)
mp3_player(mp3_player_24_old ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_I2S MP3_BUFFER=1U MP3_BITS=24U
    SPI_DR_DR=1)
mp3_player(mp3_player_long ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_I2S MP3_BUFFER=7U MP3_BITS=16U)
mp3_player(mp3_player_sai ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_SAI MP3_BUFFER=1U MP3_BITS=16U
    DMA_LINKEDLIST=0x80U)
mp3_player(mp3_player_sai_24 ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_SAI MP3_BUFFER=3U MP3_BITS=24U
    SPI_DR_DR=1)
mp3_player(mp3_player_dac ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_DAC MP3_BUFFER=1U MP3_BITS=16U
    DMA_LINKEDLIST=0x80U)
mp3_player(mp3_player_dac_old ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_DAC MP3_BUFFER=1U
    MP3_BITS=16U)
mp3_player(mp3_player_pwm ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_PWM MP3_BUFFER=1U MP3_BITS=16U
    DMA_LINKEDLIST=0x80U)
mp3_player(mp3_player_pwm_old ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_PWM MP3_BUFFER=7U
    MP3_BITS=16U)

# With a data cache, that hides from the DMA what was not cleaned out of it.
mp3_player(mp3_player_cache ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_I2S MP3_BUFFER=1U MP3_BITS=16U
    __DCACHE_PRESENT=1U)
mp3_player(mp3_player_dac_cache ${MP3_SETTINGS} MP3_OUTPUT=MP3_OUTPUT_DAC MP3_BUFFER=2U
    MP3_BITS=16U __DCACHE_PRESENT=1U)

# Each input with each kind of sample, DMA and cache. With SPI_DR_DR the I2S is one of the old kind,
# and with ADC_SQR1_L the ADC one that says how many channels it reads.
mp3_recorder(mp3_record_i2s I2S 16 1 1)
mp3_recorder(mp3_record_i2s_24 I2S 24 16 1 DMA_LINKEDLIST=0x80U)
mp3_recorder(mp3_record_i2s_24_old I2S 24 16 3 SPI_DR_DR=1)
mp3_recorder(mp3_record_i2s_32 I2S 32 4 7 __DCACHE_PRESENT=1U)
mp3_recorder(mp3_record_i2s_32_old I2S 32 16 1 SPI_DR_DR=1)
mp3_recorder(mp3_record_sai SAI 16 2 2 __DCACHE_PRESENT=1U)
mp3_recorder(mp3_record_sai_24 SAI 24 16 1 DMA_LINKEDLIST=0x80U)
mp3_recorder(mp3_record_sai_32 SAI 32 64 1)
mp3_recorder(mp3_record_adc ADC 12 1 1 ADC_SQR1_L=1)
mp3_recorder(mp3_record_adc_8 ADC 8 4 2)
mp3_recorder(mp3_record_adc_16 ADC 16 64 7 DMA_LINKEDLIST=0x80U)
mp3_recorder(mp3_record_pdm PDM 16 16 1)
mp3_recorder(mp3_record_pdm_list PDM 16 64 3 DMA_LINKEDLIST=0x80U)
mp3_recorder(mp3_record_pdm_cache PDM 16 1 7 SPI_DR_DR=1 __DCACHE_PRESENT=1U)

# The filter of the last ones, which they leave out.
add_executable(test_mp3_pdm test_mp3_pdm.c ../src/mp3_pdm.c ../src/mp3_tables.c)
target_include_directories(test_mp3_pdm PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
    ${CMAKE_CURRENT_SOURCE_DIR}/stub)
target_compile_features(test_mp3_pdm PRIVATE c_std_11)
target_compile_definitions(test_mp3_pdm PRIVATE ${MP3_OUTPUTS}
    MP3_OUTPUT=MP3_OUTPUT_NONE MP3_BUFFER=1U MP3_BITS=16U
    MP3_INPUT=MP3_INPUT_PDM MP3_INPUT_BITS=16U MP3_INPUT_GAIN=1U MP3_INPUT_BUFFER=1U)
target_compile_options(test_mp3_pdm PRIVATE -O2 ${MP3_WARNINGS})
target_link_libraries(test_mp3_pdm PRIVATE unity)
if(NOT WIN32)
    target_link_libraries(test_mp3_pdm PRIVATE m)
endif()
add_test(NAME mp3_pdm COMMAND test_mp3_pdm)
set_tests_properties(mp3_pdm PROPERTIES TIMEOUT 60)

# Everything there is, with nothing made up but the HAL: from an I2S, and from a PDM microphone.
function(mp3_whole name input gain)
    add_executable(test_${name} test_mp3_both.c fake/fake_hal.c fake/fake_input.c
        ../src/mp3.c
        ../src/mp3_output.c
        ../src/mp3_record.c
        ../src/mp3_input.c
        ../src/mp3_pdm.c
        ../src/mp3_tables.c)
    target_include_directories(test_${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/fake)
    target_compile_definitions(test_${name} PRIVATE ${MP3_OUTPUTS}
        MP3_OUTPUT=MP3_OUTPUT_I2S MP3_BUFFER=1U MP3_BITS=16U
        MP3_I2S_IN=hi2s2 MP3_INPUT=MP3_INPUT_${input} MP3_INPUT_BITS=16U MP3_INPUT_GAIN=${gain}U
        MP3_INPUT_BUFFER=1U MP3_ADC_TIMER_MHZ=250U
        MP3_TEST_FILES="${CMAKE_CURRENT_SOURCE_DIR}/files")
    target_compile_options(test_${name} PRIVATE -O2 ${MP3_WARNINGS})
    target_link_libraries(test_${name} PRIVATE mp3 unity)
    if(NOT WIN32)
        target_link_libraries(test_${name} PRIVATE m)
    endif()
    add_test(NAME ${name} COMMAND test_${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()
mp3_whole(mp3_both I2S 1)
mp3_whole(mp3_both_pdm PDM 16)

# Not tests. test/listen.py uses the first one, to let you hear what the decoder makes of a song, and
# the other one makes an MP3 of a WAV.
foreach(tool mp3_to_wav wav_to_mp3)
    add_executable(${tool} ${tool}.c)
    target_link_libraries(${tool} PRIVATE mp3)
    target_compile_options(${tool} PRIVATE ${MP3_WARNINGS})
endforeach()
