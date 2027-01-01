# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.0.0] - 2027-01-01

The first version.

### Added

- A decoder for MPEG-1, MPEG-2 and MPEG-2.5 Layer 3, in fixed point, with 24 bits.
- A player that takes a file in pieces, finds the music in it, and sets the output to its
  rate: `mp3_write()` and `mp3_end()`, or `mp3_play()` for a file in memory. Each has a form
  that returns at once, with `mp3_process()`.
- I2S, SAI, the DAC and PWM, chosen by one line in `mp3_config.h`, with 16 or 24 bits.
- Volume, mute, and an equalizer of five bands with seven ready made settings.
- Pause, stop, and callbacks for the beginning and the end of a song.
- An encoder for the same three kinds of MP3, 8 to 320 kbit/s, in fixed point:
  `mp3_encode_start()`, `mp3_encode()` and `mp3_encode_end()`. It hides its noise where the
  ear does not notice it, uses short blocks for sudden sounds, and middle and side for stereo.
- A recorder: `mp3_record()`, or `mp3_record_nb()` with `mp3_record_process()`. It takes I2S
  and SAI as master or slave, a PDM microphone on an I2S, or the ADC with a timer, chosen by
  one line in `mp3_config.h`. `mp3_input_on()` keeps the microphone awake between
  recordings, so that they begin at once.
- FreeRTOS and ThreadX, through osal.
- Optimization of the heavy parts whatever the project is built with, where the compiler lets
  a file choose.
