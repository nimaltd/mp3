# 🎵 mp3

[![CI](https://github.com/nimaltd/mp3/actions/workflows/ci.yml/badge.svg)](https://github.com/nimaltd/mp3/actions/workflows/ci.yml)
[![Stars](https://img.shields.io/github/stars/nimaltd/mp3?style=social)](https://github.com/nimaltd/mp3)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue)](LICENSE.md)

An MP3 player and recorder for STM32, written in C for the HAL. Send it the bytes of a file, and it plays them. Give it a microphone, and it makes an MP3 of what it hears.

The bytes may come from an SD card, a flash chip, a USB stick or the network, cut anywhere. The library finds the start of the music by itself, sets the output to the rate of the song, and begins to play as soon as there is enough of it. The way back is as short: one call records from an I2S microphone, a PDM one or the ADC, and your callback gets the bytes of the MP3.

---

## ✨ What you get

**Playing**

- Two calls play a song: `mp3_write()` with each piece of the file, and `mp3_end()`
- Every usual MP3 file: 8 to 320 kbit/s, fixed or variable, 8 to 48 kHz, mono or stereo. Tags and pictures in the file are skipped
- Four outputs: an I2S module, on the I2S or the SAI, the DAC of the microcontroller, or two PWM pins
- 16 or 24 bits
- Volume from 0 to 100, mute, and an equalizer of five bands with ready made settings
- Pause, stop, volume and songs that follow each other, without clicks

**Recording**

- One call records: `mp3_record()`, for a time or until you stop it
- Four inputs: I2S and SAI, as master or as slave, a PDM microphone on an I2S, and the ADC of the microcontroller with a timer
- 8 to 320 kbit/s, 8 to 48 kHz, mono or stereo, and the file has the exact length the bitrate says
- The level in the middle that a microphone has is taken away, and a quiet one is made up to 64 times louder
- Samples from anywhere else become an MP3 too, with `mp3_encode()`

**Both**

- Nothing to write for the DMA: no callback and no interrupt handler of yours
- No `malloc()`, and no code of anybody else inside
- Bare metal, FreeRTOS or ThreadX
- Unit tested on every commit, and tried on a board: see [what was tried](#what-was-tried)

### What it needs

| | Flash | RAM | Stack |
|---|---|---|---|
| Player, 16 bits | 24 KB | 22.6 KB | 1.3 KB |
| Player, 24 bits | 24 KB | 27.2 KB | 1.3 KB |
| Recorder, 16 bits or the ADC | 25 KB | 19.5 KB | 1.5 KB |
| Recorder, 24 or 32 bits | 25 KB | 24.1 KB | 1.5 KB |
| Recorder, PDM | 30 KB | 24.6 KB | 1.5 KB |
| `mp3_encode()` alone | 24 KB | 15 KB | 1 KB |
| Player and recorder, 16 bits | 44 KB | 42.2 KB | 1.5 KB |

That is without the HAL, and with `MP3_BUFFER` and `MP3_INPUT_BUFFER` at 1. What you do not call takes nothing. The CPU was measured on two boards: a NUCLEO-H503RB, a Cortex-M33 at 250 MHz, and an STM32F407G-DISC1, a Cortex-M4 at 168 MHz. Playing:

| Song | Board | CPU | With the equalizer |
|---|---|---|---|
| 320 kbit/s, stereo, 44.1 kHz | H503 | 21 % (52 MHz) | 27 % (68 MHz) |
| 128 kbit/s, stereo, 44.1 kHz | H503 | 18 % (44 MHz) | 24 % (61 MHz) |
| 24 kbit/s, mono, 16 kHz | H503 | 3 % | 4 % |
| 224 to 320 kbit/s, stereo, 44.1 kHz | F407 | 42 % (71 MHz) | 53 % (89 MHz) |
| 128 kbit/s, stereo, 44.1 kHz | F407 | 39 % (65 MHz) | 49 % (83 MHz) |

Encoding a piece of music. Recording from I2S or the ADC takes 1 to 2 % more, measured on the H503:

| MP3 | H503 | F407 |
|---|---|---|
| 320 kbit/s, stereo, 44.1 kHz | 30 % (75 MHz) | 60 % (100 MHz) |
| 128 kbit/s, stereo, 44.1 kHz | 28 % (71 MHz) | 56 % (94 MHz) |
| 64 kbit/s, mono, 44.1 kHz | 14 % (35 MHz) | 27 % (46 MHz) |
| 32 kbit/s, mono, 16 kHz | 6 % (14 MHz) | 11 % (19 MHz) |
| The worst there is: a hiss as loud as it can be, 320 kbit/s, stereo, 48 kHz | 33 % (83 MHz) | 66 % (110 MHz) |

The bits of a PDM microphone have to be filtered first. Both together, recording in mono:

| MP3 | F407 |
|---|---|
| 128 kbit/s, 48 kHz | 54 % (91 MHz) |
| 64 kbit/s, 44.1 kHz | 47 % (79 MHz) |
| 64 kbit/s, 32 kHz | 36 % (61 MHz) |
| 32 kbit/s, 16 kHz | 23 % (38 MHz) |

Playing a song of 128 kbit/s with the equalizer, and recording the PDM microphone at 16 kHz at the same time, took 69 % of the F407, without a gap in either.

One call of `mp3_record_process()` took 4 ms in stereo on the H503, and the last one, which ends the MP3, up to 12 ms, or 16 ms on the F407.

A Cortex-M4 wants up to 90 MHz for playing and 100 MHz for recording in stereo, so at 100 MHz little is left for the rest of your program. A Cortex-M0 or M0+ has no instruction for the long multiplications in here, so do not expect it to keep up.

### What was tried

| Output or input | On a board |
|---|---|
| I2S out, 16 and 24 bits | NUCLEO-H503RB: every sample sent was the same as on the PC, without a gap |
| I2S out, 16 bits, with a CS43L22 | STM32F407G-DISC1, by headphones: it plays and sounds good, from song to song without a gap in any of them |
| DAC, PWM | NUCLEO-H503RB: every sample as on the PC, and the pins followed the samples |
| SAI out | Not yet. It compiles for the HAL of the H5, H7 and G4, and passes the tests on a PC |
| Recording from the ADC | NUCLEO-H503RB, mono and stereo at 44.1 kHz, up to 20 seconds without a gap. The DAC made two tones, and each was in its channel of the MP3, as loud as it should be |
| Recording from I2S as master | The same board, 16 and 24 bits: the rate was right and there was no gap. Nothing was connected, so it was silence |
| Recording from a PDM microphone | STM32F407G-DISC1, with the microphone of the board, at six rates from 8 to 48 kHz, 4 and 5 seconds each, without a gap. Also while a song played. That microphone is noisy by itself, so how good it can sound is not known yet |
| Recording from I2S as slave, and from SAI | Not yet. It compiles for the HAL of the G4, H5 and H7, and passes the tests on a PC |

The encoder was checked on a PC against another decoder, the one of Windows. It reads all 252 kinds of file there are, 9 rates with 14 bitrates in mono and stereo, and hears the same as the decoder in here. On both boards it makes the same bytes as on the PC.

All but the one with headphones were made by a program, not by ear. The "Sound" column further down is what each output can do on paper.

---

## 📁 Layout

| Path | What is in it |
|---|---|
| `src/mp3.h` | All you call |
| `src/mp3_config.h` | Your settings: output, input, bits and buffers |
| `src/mp3.c` | The player |
| `src/mp3_output.c` | I2S, SAI, DAC and PWM. The only file that calls the HAL to play |
| `src/mp3_stream.c`, `src/mp3_decoder.c`, `src/mp3_tables.c` | From bytes to samples |
| `src/mp3_sound.c` | Volume and equalizer |
| `src/mp3_record.c` | The recorder |
| `src/mp3_input.c` | I2S, SAI, PDM and the ADC with its timer. The only file that calls the HAL to record |
| `src/mp3_pdm.c` | The filter that makes samples of the bits of a PDM microphone |
| `src/mp3_encoder.c`, `src/mp3_analysis.c`, `src/mp3_quantizer.c` | From samples to bytes |
| `test/` | The tests, which run on a PC. Not needed in your project |

---

## ⚙️ Installing it

[libNIMA](https://github.com/nimaltd/libNIMA) copies the library into your project, `mp3_config.h` included, and adds it to your CMake, STM32CubeIDE, Keil, IAR or Makefile project for you. Your project file is backed up first.

Get it once per machine from [its releases page](https://github.com/nimaltd/libNIMA/releases/latest): the installer for Windows, macOS or Linux, which puts the `libnima` command on your PATH as well.

Then, from the root of your STM32 project:

```bash
libnima nimaltd/mp3
```

mp3 waits through [osal](https://github.com/nimaltd/osal), so libNIMA puts that in first, and asks for its folder like any library. If it is in your project already, it is kept, and nothing is asked.

### From a downloaded zip

Downloaded this repository with **Code**, **Download ZIP**? Give libNIMA the zip in place of `nimaltd/mp3`, with no need to unpack it:

```bash
libnima D:/Downloads/mp3-main.zip
```

Only the files the library needs are copied into your project, and the zip is left alone. An unpacked folder works the same way. On a machine with no internet, give it osal's as well, so it does not try to fetch it: `libnima D:/Downloads/mp3-main.zip D:/Downloads/osal-main.zip`. [libNIMA's README](https://github.com/nimaltd/libNIMA#using-it) has every option, and how to install on a machine with no internet at all.

### Updating, and pinning a version

Run the same command again. Every file is replaced, and your settings in `mp3_config.h` are kept: whatever is between `USER CODE BEGIN MP3_CONFIGURATION` and `USER CODE END MP3_CONFIGURATION`. Anything you changed outside those lines is saved to a `.bak` file first. osal is updated only when mp3 needs a newer one, and your setting in `osal_config.h` is kept.

By default you get the newest code on `main`. To hold a project on one version, add `--ref` with a commit:

```bash
libnima nimaltd/mp3 --ref 140d1b2
```

### Or copy the files in by hand

1. Copy the four headers in `src` into your project's `Core/Inc`
2. Copy the eleven `.c` files in `src` into your project's `Core/Src`
3. Copy every header in the `src` folder of [osal](https://github.com/nimaltd/osal) into `Core/Inc`

### Or add the whole repository to a CMake build

If you keep this repository as a submodule rather than installing it:

```cmake
add_subdirectory(osal)     # mp3 needs it, and links it for you
add_subdirectory(mp3)
target_link_libraries(${CMAKE_PROJECT_NAME} nimaltd::mp3)
```

`target_link_libraries` has no `PRIVATE` on purpose. CubeMX links your application without one, and CMake refuses to mix the two forms on one target. Your settings are in `mp3/src/mp3_config.h`, and the RTOS setting in `osal/src/osal_config.h`, beside `osal.h`.

The target is INTERFACE, the same kind `libnima` writes: the sources compile as part of your own target, so they find `main.h` and the HAL with your include paths and defines.

---

## 🔌 Wiring and CubeMX

This is for playing. [Recording](#-recording) has its own, further down.

### 1. Choose an output

| `MP3_OUTPUT` | What to connect | Sound |
|---|---|---|
| `MP3_OUTPUT_I2S` | A module such as PCM5102, UDA1334 or CS4344 for headphones and amplifiers, or MAX98357 for a speaker | Best |
| `MP3_OUTPUT_SAI` | The same modules, on microcontrollers with a SAI | Best |
| `MP3_OUTPUT_DAC` | The two DAC pins, each through 10 uF to an amplifier or PC speakers | Good, 12 bits |
| `MP3_OUTPUT_PWM` | Two timer pins, each through 1 kOhm, with 10 nF from there to GND, then as the DAC | Fair |
| `MP3_OUTPUT_NONE` | Nothing: the project only records | |

Left is channel 1, right is channel 2. The pins of a DAC or a timer cannot drive headphones or a speaker: there has to be an amplifier.

An I2S module has three wires besides its supply: CK to `BCK` or `BCLK`, WS to `LRCK`, `LRC` or `WSEL`, and SD to `DIN`. On a PCM5102, `SCK` goes to GND.

### 2. Set it up in CubeMX

| Output | Settings |
|---|---|
| I2S | Master Transmit, I2S Philips, 16 Bits Data on 16 Bits Frame. With `MP3_BITS` 24U: 24 Bits Data on 32 Bits Frame |
| SAI | Block A, Master Transmit, I2S/PCM protocol, I2S Standard, 2 slots, 16 bits. With `MP3_BITS` 24U: 24 bits |
| DAC | OUT1 and OUT2 to external pins, output buffer on, trigger of both: Timer 6 Trigger Out event. TIM6: activated, Trigger Event Selection: Update Event |
| PWM | TIM1 or TIM8: Internal Clock, PWM Generation CH1 and CH2, auto-reload preload on |

Leave the sample rate, the period and the prescaler as they are. The library sets them for each song.

### 3. Give it a DMA channel

One channel, memory to peripheral, with the address of the memory incremented, and in **Circular** mode. Its **interrupt has to be on**, in the NVIC settings.

| Output | Request | Data width, both sides |
|---|---|---|
| I2S, 16 bits | SPIx_TX | Half Word |
| I2S, 24 bits | SPIx_TX | Word. Half Word where the SPI has a 16 bit data register, such as F1, F4, G4 |
| SAI | SAIx_A | Half Word. Word with 24 bits |
| DAC | DAC_CH1, for channel 1 only | Word |
| PWM | TIMx_UP | Half Word |

On a family with a GPDMA, such as the H5 or U5, choose a channel in Standard Request Mode. CubeMX begins with settings that do not fit, so change these:

- **Circular Mode**: Enable. CubeMX makes the linked list for it
- **Direction**: Memory to Peripheral
- **Source Address Increment After Transfer**: Enabled. The one of the destination stays Disabled
- **Data Width** of the source and of the destination: both start at Byte, and have to be as in the table

`mp3_init()` looks at all four, and at the same settings of the older kind, and returns `MP3_ERR_OUTPUT` when one of them is wrong.

### 4. The clock

For I2S and SAI, the HAL divides the clock of the peripheral down to the rate of the song. Most music has 44.1 kHz, so give it a multiple of that. On the H503, PLL2 with 64 MHz / 32 x 225.792 / 5 makes 90.3168 MHz, which is 2048 x 44.1 kHz. On an F4 with 1 MHz into its PLLI2S, N 294 and R 2 make 147 MHz, which is at most 0.3 % off for 32, 44.1 and 48 kHz. A few tenths of a percent off cannot be heard.

A module or codec with an MCK or MCLK input needs Master Clock Output on. That pin has 256 times the rate, 12 MHz at 48 kHz, so set its Maximum output speed to Medium or higher: CubeMX begins with Low.

For the DAC and PWM, write the clock of the timer in `MP3_TIMER_MHZ`.

---

## 🚀 Getting started

Say in `mp3_config.h` where the sound goes:

```c
#define MP3_OUTPUT              MP3_OUTPUT_I2S
#define MP3_I2S                 hi2s1
```

A song from an SD card, with FatFs:

```c
#include "mp3.h"
#include "fatfs.h"

void play(const char *path)
{
    static FIL     file;
    static uint8_t data[512];
    UINT           len = 0U;

    if (f_open(&file, path, FA_READ) == FR_OK)
    {
        while ((f_read(&file, data, sizeof(data), &len) == FR_OK) && (len > 0U))
        {
            if (mp3_write(data, len) != MP3_ERR_NONE)
            {
                break;
            }
        }
        (void)mp3_end();
        (void)f_close(&file);
    }
}
```

And in `main()`, after CubeMX's own setup:

```c
if (mp3_init() != MP3_ERR_NONE)
{
    Error_Handler();
}
mp3_volume(60U);
play("song.mp3");
```

`mp3_write()` returns once it has taken the bytes, and `mp3_end()` once the last sound is out. A song that is in the flash of the microcontroller needs one call: `mp3_play(song, sizeof(song))`.

### Without waiting

The calls that end in `_nb` return at once, and `mp3_process()` does the work in your main loop. It says `MP3_ERR_BUSY` until the bytes are taken, and they have to stay where they are until then:

```c
static FIL     file;
static uint8_t data[512];
static bool    open;

static bool next(void)
{
    UINT len = 0U;

    return (f_read(&file, data, sizeof(data), &len) == FR_OK) && (len > 0U) &&
           (mp3_write_nb(data, len) == MP3_ERR_NONE);
}

void song_start(const char *path)
{
    (void)mp3_stop();
    open = (f_open(&file, path, FA_READ) == FR_OK) && next();
}

/* In every pass of the main loop. */
void song_loop(void)
{
    mp3_err_t err = mp3_process();

    if (open && (err != MP3_ERR_BUSY) && ((err != MP3_ERR_NONE) || !next()))
    {
        open = false;
        (void)f_close(&file);
        (void)mp3_end_nb();
    }
}
```

`mp3_process()` has to be called at least every 13 ms for each step of `MP3_BUFFER`. If your loop or your SD card is slower now and then, make that 4U or more. `gaps` in `mp3_info_t` counts how often it came too late.

---

## 🎚️ Volume and equalizer

```c
mp3_volume(35U);                /* 0 to 100, in steps of half a decibel */
mp3_mute(true);                 /* silent, while the song goes on */

mp3_equalizer(mp3_eq_rock);     /* or _flat, _bass, _treble, _pop, _jazz, _voice */

static const int8_t mine[MP3_EQ_BANDS] = {6, 3, 0, 0, 4};
mp3_equalizer(mine);
```

The five bands are at 60, 230, 910, 3600 and 14000 Hz, each from -12 to 12 decibels. All of it moves smoothly, so it may change in the middle of a song. When a raised band would be too loud at the volume you chose, the whole sound goes down a little instead of being cut.

24 bits pay at a low volume: at 50 of 100, the loudest sound has 12 bits left of 16, and 20 of 24.

---

## 🎤 Recording

### 1. Choose an input

| `MP3_INPUT` | What to connect |
|---|---|
| `MP3_INPUT_I2S` | An I2S microphone such as INMP441 or ICS-43434, or a module with a line input such as PCM1808 |
| `MP3_INPUT_SAI` | The same ones, on microcontrollers with a SAI |
| `MP3_INPUT_ADC` | A microphone with an amplifier, such as the MAX9814, or any other signal inside 0 to 3.3 V |
| `MP3_INPUT_PDM` | A PDM microphone, such as the MP45DT02 on ST's Discovery boards, or the MP34DT05. It goes on an I2S, and there is one of them: mono |

An INMP441 has SCK to CK, WS to WS, and SD to SD, with `L/R` on GND. That makes it the left one, and a recording in mono takes the left one.

A PDM microphone has CLK to CK and DOUT to SD, with `L/R` on GND. CubeMX wants a pin for WS too: leave it open. The clock is 64 times the rate, and 128 times up to 16 kHz:

| Rate | 8 kHz | 16 kHz | 22.05 kHz | 24 kHz | 32 kHz | 44.1 kHz | 48 kHz |
|---|---|---|---|---|---|---|---|
| Clock | 1.02 MHz | 2.05 MHz | 1.41 MHz | 1.54 MHz | 2.05 MHz | 2.82 MHz | 3.07 MHz |

Look up what your microphone takes. The MP34DT05 wants 1.2 to 3.25 MHz, so 8 kHz is too low for it, and an SPH0641LU4H ends at 2.475 MHz. Both take the 2.05 MHz of 16 and 32 kHz.

### 2. Set it up in CubeMX

| Input | Settings |
|---|---|
| I2S | Master Receive or Slave Receive, I2S Philips. 16 Bits Data on 16 Bits Frame, 24 on 32, or 32 on 32, and the same number in `MP3_INPUT_BITS`. The microphones above want 24 on 32. 24 bits are aligned to the right |
| PDM | An I2S as Half-Duplex Master, Master Receive, I2S Philips, 16 Bits Data on 16 Bits Frame, Clock Polarity Low. The library sets the frequency. `MP3_INPUT_BITS` is `16U` |
| SAI | Block B, Master or Slave Receive, I2S/PCM protocol, I2S Standard, 2 slots, 16, 24 or 32 bits |
| ADC | One channel for mono, two for stereo, left first. Trigger: Timer 3 Trigger Out event, rising edge. Continuous Conversion: Disabled. **DMA Continuous Requests: Enabled**, or on newer families Conversion Data Management Mode: DMA Circular Mode. Align to the right. `MP3_INPUT_BITS` is the resolution |
| The timer of the ADC | TIM3, or another one that can trigger it: Internal Clock. Its clock goes into `MP3_ADC_TIMER_MHZ` |

**Master or slave.** A microphone has no clock of its own, so there the microcontroller is the master, and the library sets the rate. If the other side has the clock, such as a codec or a Bluetooth module, choose Slave Receive. Then the library leaves the clock alone, and the rate you give to `mp3_record()` has to be the one the other side sends.

Call `HAL_ADCEx_Calibration_Start()` once before the first recording, on a family whose ADC has that.

The DMA channel is like [the one of the player](#3-give-it-a-dma-channel), only the other way: peripheral to memory, the address of the memory incremented, **Circular**, and its **interrupt on**.

| Input | Request | Data width, both sides |
|---|---|---|
| I2S, 16 bits, and PDM | SPIx_RX | Half Word |
| I2S, 24 and 32 bits | SPIx_RX | Word. Half Word where the SPI has a 16 bit data register, such as F1, F4, G4 |
| SAI | SAIx_B | Half Word. Word with 24 and 32 bits |
| ADC | ADCx | Half Word |

On a GPDMA, such as in the H5 or U5: Circular Mode, Peripheral to Memory, **Destination** Address Increment After Transfer, and the two data widths.

### 3. Record

Ten seconds to an SD card, in mono with 64 kbit/s:

```c
#include "mp3.h"
#include "fatfs.h"

static FIL file;

/* The library calls this with the bytes of the MP3, as they are made. */
void mp3_encoded_cb(const uint8_t *data, size_t len)
{
    UINT written = 0U;

    if ((f_write(&file, data, (UINT)len, &written) != FR_OK) || (written != len))
    {
        mp3_record_stop_nb();
    }
}

mp3_err_t record(const char *path)
{
    mp3_err_t err = MP3_ERR_STOPPED;

    if (f_open(&file, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK)
    {
        err = mp3_record(44100U, 1U, 64U, 10000U);
        (void)f_close(&file);
    }

    return err;
}
```

With 0 in place of 10000 it goes on until `mp3_record_stop_nb()`, which a button's interrupt or another thread may call. The recorder needs no `mp3_init()`. A PDM microphone wakes up with its clock, and with a thump, so the recording begins 150 ms after the call.

The same without waiting. `mp3_record_process()` belongs into every pass of your loop, and says `MP3_ERR_BUSY` until the recording is over:

```c
(void)mp3_record_nb(44100U, 1U, 64U, 0U);

while (mp3_record_process() == MP3_ERR_BUSY)
{
    if (HAL_GPIO_ReadPin(STOP_GPIO_Port, STOP_Pin) == GPIO_PIN_RESET)
    {
        mp3_record_stop_nb();
    }
}
```

An SD card takes 100 ms or more for a write now and then. What comes in meanwhile has to wait in memory, so set `MP3_INPUT_BUFFER` higher for that, or write to the card from another thread. `mp3_record_info()` tells how many pieces are missing in `gaps`, how long the recording is, and in `peak` the loudest sample since you asked last. That one should stay below 32767. If it is a few hundred, raise `MP3_INPUT_GAIN`.

### Have the microphone ready

A PDM microphone needs 150 ms to wake up, and for somebody who pushes a button and speaks that is the first syllable. So switch the input on well before, best at the start of your program:

```c
(void)mp3_input_on(44100U, 1U);
```

It then stays on, also between two recordings. Each one with the same rate and number of channels begins at once, with what is heard at the moment of the call, and not 150 ms later. That costs next to no CPU, one short interrupt every 13 ms. `mp3_input_off()` switches it off. It works the same with I2S, SAI and the ADC.

### How many kbit/s

| kbit/s | Mono | Stereo | A minute |
|---|---|---|---|
| 32 | Speech, at 16 to 24 kHz | | 240 KB |
| 64 | Speech, and music that is not too important | Speech, at 24 kHz | 480 KB |
| 128 | As good as it needs to be | Music | 960 KB |
| 192 | | Music, and hard to tell from the original | 1.4 MB |
| 320 | | The most there is | 2.4 MB |

Low bitrates leave out the highest pitches, so that the rest is clean: 64 kbit/s in mono goes up to 14 kHz, 128 in stereo up to 16 kHz.

### Samples from somewhere else

`mp3_encode()` takes signed samples of 16 bits, left and right in turn when there are two channels, and as many at a time as you have. It works with `MP3_INPUT_NONE` too:

```c
(void)mp3_encode_start(16000U, 1U, 32U);
(void)mp3_encode(samples, count);       /* as often as you like */
(void)mp3_encode_end();
```

There is one encoder, so this and a recording cannot run at the same time. Playing and recording can.

---

## 🎛️ Settings

All in `mp3_config.h`. There is one player and one recorder in a project, so there is no handle to carry around.

| Setting | Default | What it does |
|---|---|---|
| `MP3_OUTPUT` | `MP3_OUTPUT_I2S` | One of the four outputs, or `MP3_OUTPUT_NONE`. Only the code for that one is compiled |
| `MP3_I2S`, `MP3_SAI`, `MP3_DAC` | `hi2s1`, `hsai_BlockA1`, `hdac1` | CubeMX's name for it. Only the one you use has to exist |
| `MP3_TIMER` | `htim6` | The timer of the DAC, or of the PWM |
| `MP3_TIMER_MHZ` | `250U` | The clock of that timer |
| `MP3_BITS` | `16U` | `16U`, or `24U` with I2S and SAI |
| `MP3_BUFFER` | `1U` | How long your loop may stay away, in steps of 13 ms, up to `7U`, or `3U` with 24 bits. Each step takes 4.6 KB, or 9.2 KB with 24 bits |
| `MP3_INPUT` | `MP3_INPUT_NONE` | One of the four inputs, or none. Only the code for that one is compiled |
| `MP3_I2S_IN`, `MP3_SAI_IN`, `MP3_ADC` | `hi2s2`, `hsai_BlockB1`, `hadc1` | CubeMX's name for it. `MP3_I2S_IN` is for PDM too |
| `MP3_ADC_TIMER`, `MP3_ADC_TIMER_MHZ` | `htim3`, `250U` | The timer that triggers the ADC, and its clock |
| `MP3_INPUT_BITS` | `16U` | `16U`, `24U` or `32U` for I2S and SAI, the resolution for the ADC, `16U` for PDM |
| `MP3_INPUT_GAIN` | `1U` | So many times louder, up to `64U`. About `16U` for a voice near an I2S or PDM microphone |
| `MP3_INPUT_BUFFER` | `1U` | How long your loop may stay away while it records, in steps of 13 ms at 44.1 kHz, or 26 ms with one channel of the ADC, up to `7U`. Each step takes 4.6 KB, or 9.2 KB with 24 and 32 bits and with PDM |

---

## 🧵 With an RTOS

Set `OSAL_RTOS` in `osal_config.h`. While `mp3_write()` waits it sleeps, and other threads run. Give the player a thread of its own with 2 KB of stack or more, and a priority above those that calculate for a long time.

Songs belong to one thread: the one that calls `mp3_write()`, `mp3_end()`, `mp3_play()`, `mp3_stop()` or `mp3_process()`. Any other thread, and any interrupt, may call `mp3_volume()`, `mp3_pause()`, `mp3_resume()` and `mp3_stop_nb()`.

A recording belongs to one thread as well, which may be another one than that of the songs. `mp3_input_on()` and `mp3_input_off()` are for that one too. `mp3_encoded_cb()` is called from it, so it needs the stack for your callback on top: with FatFs, 3 KB or more. Any other thread, and any interrupt, may call `mp3_record_stop_nb()` and `mp3_record_info()`.

A song that is paused takes no more bytes, so `mp3_write()` waits until someone calls `mp3_resume()` or `mp3_stop_nb()`.

---

## 🧰 API

| Call | What it does |
|---|---|
| `mp3_init()` | Get the player ready, at volume 50 |
| `mp3_write(data, len)` | Send the next bytes of a file. Returns once they are taken |
| `mp3_end()` | The file has ended. Returns once its last sound is out |
| `mp3_play(data, size)` | Play a whole file that is in memory |
| `mp3_write_nb()`, `mp3_end_nb()`, `mp3_play_nb()` | The same, and return at once |
| `mp3_process()` | Move the player on. Only for the `_nb` calls: how the last one stands |
| `mp3_stop()`, `mp3_stop_nb()` | End the song |
| `mp3_pause()`, `mp3_resume()` | Stop for a while, and go on |
| `mp3_volume(volume)`, `mp3_mute(muted)`, `mp3_equalizer(decibels)` | The sound |
| `mp3_info(&info)` | Rate, bitrate, channels, time played, gaps, playing, paused |
| `mp3_input_on(rate, channels)`, `mp3_input_off()` | Keep the microphone awake between recordings, or let it sleep |
| `mp3_record(rate, channels, bitrate, time_ms)` | Record. Returns once it is done |
| `mp3_record_nb()` | The same, and returns at once |
| `mp3_record_process()` | Move the recording on. Only for `mp3_record_nb()`: how it stands |
| `mp3_record_stop()`, `mp3_record_stop_nb()` | End the recording. What there is stays a whole file |
| `mp3_record_info(&info)` | Time recorded, gaps, loudest sample, recording |
| `mp3_encode_start(rate, channels, bitrate)`, `mp3_encode(samples, count)`, `mp3_encode_end()` | Make an MP3 of samples you have |

Three functions you may write yourself. The library calls them from the thread that plays or records:

| Callback | When |
|---|---|
| `mp3_started_cb(const mp3_info_t *info)` | A song begins, and its rate, bitrate and channels are known |
| `mp3_ended_cb(mp3_err_t reason)` | It is over, and why |
| `mp3_encoded_cb(const uint8_t *data, size_t len)` | Here are the next bytes of the MP3. Without this one a recording goes nowhere |

| Error | Meaning |
|---|---|
| `MP3_ERR_NONE` | Done, or with `_nb`: started |
| `MP3_ERR_BUSY` | The last `_nb` call is still at work |
| `MP3_ERR_STOPPED` | `mp3_stop()` ended the song. Or samples came with no `mp3_encode_start()` before them |
| `MP3_ERR_FORMAT` | There was no MP3 in what was sent. Or there is none with the rate, channels or bitrate you asked for |
| `MP3_ERR_OUTPUT` | The output, its timer or its DMA are not set up right, or the interrupt of the DMA channel is not on |
| `MP3_ERR_INPUT` | The same of the input. Or it is a slave, and no clock comes from the other side |

A `NULL` argument is a mistake in the code that calls. It is caught by `assert_param()`, so switch on Enable Full Assert in CubeMX while you develop.

---

## ⚡ Speed and your compiler

Decoder and encoder are only fast enough when the compiler optimizes them. The library asks for that itself where it can, so both work in a debug build too:

| Compiler | What you do |
|---|---|
| GCC: CubeIDE, CubeMX with CMake or Makefile | Nothing |
| Keil with Arm Compiler 5 | Nothing |
| Keil with Arm Compiler 6, and any other clang | Set `-O3` for the `mp3` files: this compiler does not let a file choose. In Keil, right click the file or its group, Options, C/C++. At `-O0` it warns you |
| IAR | Set High for the `mp3` files: a file cannot go above the level of the project |

Only GCC is tested. If you use one of the others, I would like to hear how it went.

---

## 🧪 Running the tests

They run on a PC, with CMake, a C compiler and Python 3:

```bash
python test/run_tests.py
```

They decode files of every kind and compare the sums of all samples, encode every kind of file and decode it again, and play and record through a made up DMA that is as strict as the real one. To hear what the decoder makes of a song of yours, on Windows:

```bash
python test/listen.py
```

And to make an MP3 of a WAV file of yours, here with 128 kbit/s, with a program that the tests have built:

```bash
test/build/wav_to_mp3 song.wav song.mp3 128
```

---

## 🛠️ Troubleshooting

**`mp3_init()` returns `MP3_ERR_OUTPUT`.** The output has no DMA channel, or one that is not set up as in [the table](#3-give-it-a-dma-channel): not Circular, the wrong direction, another data width, or an address that is not incremented. Call it after the `MX_..._Init()` of the output. Or `MP3_BITS` is not what CubeMX has for the I2S or the SAI. For PWM, the timer must be one of 16 bits, so not TIM2 or TIM5 on most families.

**`MP3_ERR_OUTPUT` a second after the song began.** The interrupt of the DMA channel is off. On an H7, the DMA1 and DMA2 do not reach the memory at 0x20000000 (DTCM): let the linker script put `.bss` in RAM_D1.

**Short breaks in the sound.** Look at `gaps` from `mp3_info()`. If it counts, your loop or the SD card takes too long now and then: raise `MP3_BUFFER`. If it counts all the time, the CPU is too slow: see [Speed and your compiler](#-speed-and-your-compiler).

**Too fast or too slow, or the wrong pitch.** `MP3_TIMER_MHZ` is not the clock of the timer, or the clock of the I2S cannot make 44.1 kHz: see [The clock](#4-the-clock).

**Noise instead of music.** The module expects another format than I2S Philips.

**A HardFault in `HAL_DAC_ConfigChannel()` on an H5.** The instruction cache is on and the MPU is not set up. Let CubeMX make `MPU_Config()`, as it does in a new project.

**`MP3_ERR_INPUT` at once.** The DMA channel of the input is not set up as in [Recording](#-recording), or `MP3_INPUT_BITS` is not what CubeMX has. For the ADC: it is triggered by software and not by the timer, or it has another number of channels than the recording. For PDM: the I2S is not Master Receive with 16 bits on 16, or you asked for two channels.

**`MP3_ERR_INPUT` after some tenths of a second.** Nothing came in: the interrupt of the DMA channel is off, or the I2S is a slave and the other side sends no clock. If a little was recorded and then it ends, the ADC's DMA Continuous Requests are off. What is said above about the memory of an H7 holds here too.

**A recording plays too fast or too slow.** `MP3_ADC_TIMER_MHZ` is not the clock of the timer, or the other side of a slave has another rate than you gave.

**A recording is almost silent.** I2S and PDM microphones are: raise `MP3_INPUT_GAIN`, and use 24 bits with I2S. All silent in mono with I2S: the microphone is the right one, so put `L/R` on GND.

**A recording hisses.** Close the hole of the microphone with a finger and record again. What is left is the noise of the microphone itself. If it is as loud as before, the microphone is bad.

**`MP3_ERR_FORMAT` while playing.** The file is something else with the name `.mp3`, such as AAC or WMA, or MPEG Layer 1 or 2.

## 🤝 Contributing

Bug reports and pull requests are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md) for the style rules and how to run the tests. Nothing to sign, just open a pull request.

---

## 💖 Support

I write these libraries in my own time and give them away, because good tools should be easy to get. If this one saved you an afternoon, there are two things that genuinely help:

**⭐ Star the repo.** It costs you one click, it helps other engineers find the library, and it is the main reason I keep going.

**☕ [Buy me a coffee on Ko-fi](https://ko-fi.com/nimaltd).** Any amount is a real motivation to keep writing, documenting and maintaining this work.

[![GitHub](https://img.shields.io/badge/GitHub-Follow-black?style=for-the-badge&logo=github)](https://github.com/NimaLTD)
[![YouTube](https://img.shields.io/badge/YouTube-Subscribe-red?style=for-the-badge&logo=youtube)](https://youtube.com/@nimaltd)
[![Instagram](https://img.shields.io/badge/Instagram-Follow-purple?style=for-the-badge&logo=instagram)](https://instagram.com/github.nimaltd)
[![LinkedIn](https://img.shields.io/badge/LinkedIn-Connect-blue?style=for-the-badge&logo=linkedin)](https://linkedin.com/in/nimaltd)
[![Email](https://img.shields.io/badge/Email-Contact-red?style=for-the-badge&logo=gmail)](mailto:nima.askari@gmail.com)
[![Ko-fi](https://img.shields.io/badge/Ko--fi-Support-orange?style=for-the-badge&logo=ko-fi)](https://ko-fi.com/nimaltd)

---

## 📜 License

Apache License 2.0. See [LICENSE.md](LICENSE.md).

You are free to use this in commercial and closed source products. What the license asks in return is that you keep the copyright notice and pass along the [NOTICE](NOTICE) file, so the credit travels with the code.

The test folder vendors [Unity](https://github.com/ThrowTheSwitch/Unity) under its own MIT license, kept in [test/unity/LICENSE.txt](test/unity/LICENSE.txt). It is only used for testing and is not part of what you flash to a device.
