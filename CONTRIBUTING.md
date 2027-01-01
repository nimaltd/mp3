# Contributing

Thanks for wanting to help. Bug reports, fixes and new features are all welcome.
There is no contributor agreement to sign: under section 5 of the Apache Licence
2.0, anything you submit for inclusion is covered by the project's own licence.

## Reporting a bug

Open an issue and include the STM32 you are using, the module if there is one, your
`mp3_config.h`, the settings of the output and of its DMA channel in CubeMX, the error
value you got back, and what `mp3_info()` says: `gaps` above all. If one song sounds
wrong and others do not, the bitrate, the rate and the program that made it help more
than anything else. Please do not attach music that is not yours.

## Making a change

1. Add or update a test in `test/` that fails before your change and passes after it.
   The tests of the player have a HAL of their own, whose DMA goes round in the buffer
   by a clock and writes down every sample that would have been heard. So they see a
   gap, a click, an interrupt that was lost and a call that never returns. The tests of
   the decoder compare the sum of all samples of a file with the right one. Those of the
   encoder decode what it made and measure how clean it is, and compare the sum of the
   bytes as well: when a change is meant to alter the sound, listen first, and then put
   the new sums in. If a change cannot be covered by a test, say why in the pull request.
2. Run the tests:

   ```bash
   python test/run_tests.py
   ```

   The suite is built once for each output and input, and for the settings that change what it
   does, listed in `test/CMakeLists.txt`.

3. Match the existing code style. The short version: 4 spaces and no tabs, Allman
   braces, `snake_case`, every file scope name prefixed with `mp3_`, a Doxygen
   block on every public function, section banners at 103 columns, and comments
   in plain 7-bit ASCII with no em dashes. A `.clang-format` in the project root
   handles the mechanical parts:

   ```bash
   clang-format -i src/*.c src/*.h
   ```

4. Keep the layers apart. `mp3_stream.c` finds frames, `mp3_decoder.c` makes samples of
   them, and `mp3_sound.c` sees to volume and equalizer: these three know nothing of an
   STM32. `mp3.c` knows when a piece of the buffer is free. Only `mp3_output.c` calls the
   HAL for the sound. On the way back `mp3_analysis.c` makes lines of samples,
   `mp3_quantizer.c` decides how exact each one is and writes it, and `mp3_encoder.c` puts
   the frames together. `mp3_record.c` knows when a piece has come in, `mp3_pdm.c`
   makes samples of the bits of a PDM microphone, and only `mp3_input.c` calls the HAL for
   it. They all meet in `mp3_priv.h`.
5. `mp3_tables.c` is made by `test/make_tables.py`. Change the script, never the file.
6. Measure on a board before you say that something is faster.

## What CI checks

Every pull request runs two jobs, and both must be green:

- the full test suite on Ubuntu, with `-Wall -Wextra -Wpedantic -Werror -Wundef`
- a cross compile for Cortex-M3, M4, M7 and M33, for every RTOS osal knows, for every
  output, and at every level of optimization, with the same settings

Warnings are errors, so a build that warns will not merge.

## Questions

Open an issue, or reach me at nima.askari@gmail.com.
