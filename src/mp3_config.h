/**
 * @file        mp3_config.h
 * @brief       Settings of mp3.
 *
 * @author      Nima Askari (NimaLTD)
 * @website     https://nimaltd.com
 * @email       nima.askari@gmail.com
 * @github      https://www.github.com/nimaltd
 * @linkedin    https://www.linkedin.com/in/nimaltd
 * @youtube     https://www.youtube.com/@nimaltd
 * @instagram   https://instagram.com/github.nimaltd
 *
 * @copyright   (c) 2026 Nima Askari (NimaLTD)
 *              SPDX-License-Identifier: Apache-2.0
 *              See LICENSE.md in the project root for the full license text.
 *
 * @note        Your settings go between the USER CODE markers. The installer
 *              replaces the rest of this file on every update and keeps what
 *              is between them, so a setting you changed is never lost.
 */

#ifndef MP3_CONFIG_H
#define MP3_CONFIG_H

/*
 * ****************************************************************************************************
 * Configuration
 * ****************************************************************************************************
*/

/* USER CODE BEGIN MP3_CONFIGURATION */

/* ---- Where the sound goes ------------------------------------------------------------------- */

/* One of the five. Only the code for that one is compiled:

       MP3_OUTPUT_I2S      an I2S module: PCM5102, MAX98357, UDA1334, CS4344 and the like
       MP3_OUTPUT_SAI      the same modules, on the SAI of the microcontroller
       MP3_OUTPUT_DAC      its two DAC channels, left on 1, right on 2
       MP3_OUTPUT_PWM      two PWM channels of a timer, left on 1, right on 2, with a filter of a
                           resistor and a capacitor on each: for the ones that have no DAC
       MP3_OUTPUT_NONE     no player, for a project that only records */
#define MP3_OUTPUT              MP3_OUTPUT_I2S

/* What it is on, by the names of the handles in CubeMX. Only the one that is chosen has to be
   there: hi2s1 is I2S1, and hsai_BlockA1 is block A of SAI1. */
#define MP3_I2S                 hi2s1
#define MP3_SAI                 hsai_BlockA1
#define MP3_DAC                 hdac1

/* MP3_OUTPUT_DAC: the timer that triggers both channels. MP3_OUTPUT_PWM: the timer that makes the
   pulses, TIM1 or TIM8 if you can. For both, the clock of that timer in MHz. */
#define MP3_TIMER               htim6
#define MP3_TIMER_MHZ           250U

/* ---- The samples ---------------------------------------------------------------------------- */

/* Bits of a sample on its way out: 16U or 24U.

   16 is what a song has, and what most modules take. 24 is for I2S and SAI only. It needs a module
   that takes 24, and twice the memory for the samples that wait. It pays at a low volume: at 50 of
   100 the loudest sound has 12 bits left of 16, and 20 of 24. */
#define MP3_BITS                16U

/* How long your loop may stay away, in steps of 13 ms (at 44.1 kHz): 1U to 7U. Past that the sound
   has a gap. Each step takes 4608 bytes of memory, or 9216 with 24 bits. */
#define MP3_BUFFER              1U

/* ---- Where a recording comes from ----------------------------------------------------------- */

/* One of these, and again only the code for that one is compiled:

       MP3_INPUT_NONE      the library records nothing. mp3_encode() is there all the same, for
                           samples you have from somewhere else
       MP3_INPUT_I2S       an I2S microphone or module: INMP441, ICS-43434, PCM1808 and the like
       MP3_INPUT_SAI       the same ones, on the SAI of the microcontroller
       MP3_INPUT_ADC       its own ADC, for a microphone with an amplifier, such as the MAX9814.
                           One channel of it is mono, and two are left and right
       MP3_INPUT_PDM       a PDM microphone, such as the MP45DT02, on an I2S. Mono only */
#define MP3_INPUT               MP3_INPUT_NONE

/* What it is on, by the names of the handles in CubeMX. Only the one that is chosen has to be
   there, and it is not the one the player has. MP3_I2S_IN is for PDM too. */
#define MP3_I2S_IN              hi2s2
#define MP3_SAI_IN              hsai_BlockB1
#define MP3_ADC                 hadc1

/* MP3_INPUT_ADC: the timer that triggers it, and the clock of that timer in MHz. */
#define MP3_ADC_TIMER           htim3
#define MP3_ADC_TIMER_MHZ       250U

/* Bits of a sample on its way in. I2S and SAI: 16U, 24U or 32U, as in CubeMX. ADC: those of its
   resolution, 12U for most, from 8U to 16U. PDM: 16U. */
#define MP3_INPUT_BITS          16U

/* So many times louder: 1U to 64U. The voice of somebody near an I2S or PDM microphone wants about
   16U, and the I2S then 24 bits or more, or the soft sounds are lost. mp3_record_info() has the
   loudest sample: it should stay below 32767. */
#define MP3_INPUT_GAIN          1U

/* How long your loop may stay away while it records, in steps of 13 ms at 44.1 kHz and of 36 ms at
   16 kHz: 1U to 7U. Past that a piece is missing. One channel of the ADC has twice that time, and
   PDM half of it up to 16 kHz. Each step takes 4608 bytes of memory, or 9216 with 24 and 32 bits
   and with PDM. */
#define MP3_INPUT_BUFFER        1U

/* USER CODE END MP3_CONFIGURATION */

#endif /* MP3_CONFIG_H */
