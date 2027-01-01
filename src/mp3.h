/**
 * @file        mp3.h
 * @brief       MP3 player: send it the bytes of a file, and it plays them.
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
 */

#ifndef MP3_H
#define MP3_H

/*
 * ****************************************************************************************************
 * Includes
 * ****************************************************************************************************
*/

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mp3_config.h"
#include "mp3_version.h"

/*
 * ****************************************************************************************************
 * Configuration checks
 * ****************************************************************************************************
*/

/* The names for MP3_OUTPUT. */
#define MP3_OUTPUT_I2S          1
#define MP3_OUTPUT_SAI          2
#define MP3_OUTPUT_DAC          3
#define MP3_OUTPUT_PWM          4
#define MP3_OUTPUT_NONE         5

/* And those for MP3_INPUT. */
#define MP3_INPUT_NONE          1
#define MP3_INPUT_I2S           2
#define MP3_INPUT_SAI           3
#define MP3_INPUT_ADC           4
#define MP3_INPUT_PDM           5

#ifndef MP3_OUTPUT
#error "MP3_OUTPUT is not defined. Add it to mp3_config.h"
#elif (MP3_OUTPUT != MP3_OUTPUT_I2S) && (MP3_OUTPUT != MP3_OUTPUT_SAI) && \
      (MP3_OUTPUT != MP3_OUTPUT_DAC) && (MP3_OUTPUT != MP3_OUTPUT_PWM) && \
      (MP3_OUTPUT != MP3_OUTPUT_NONE)
#error "MP3_OUTPUT must be one of the MP3_OUTPUT_ values listed in mp3_config.h"
#endif

#ifndef MP3_BITS
#error "MP3_BITS is not defined. Add it to mp3_config.h"
#elif (MP3_BITS != 16U) && (MP3_BITS != 24U)
#error "MP3_BITS must be 16U or 24U"
#elif (MP3_BITS == 24U) && ((MP3_OUTPUT == MP3_OUTPUT_DAC) || (MP3_OUTPUT == MP3_OUTPUT_PWM))
#error "MP3_BITS must be 16U for DAC and PWM: they have 12 or so"
#endif

/* The DMA counts to 65535 bytes, and the buffer has two halves. */
#ifndef MP3_BUFFER
#error "MP3_BUFFER is not defined. Add it to mp3_config.h"
#elif (MP3_BUFFER < 1U) || (MP3_BUFFER > 7U) || ((MP3_BITS == 24U) && (MP3_BUFFER > 3U))
#error "MP3_BUFFER must be 1U to 7U, or 1U to 3U with 24 bits"
#endif

#ifndef MP3_INPUT
#error "MP3_INPUT is not defined. Add it to mp3_config.h"
#elif (MP3_INPUT != MP3_INPUT_NONE) && (MP3_INPUT != MP3_INPUT_I2S) && \
      (MP3_INPUT != MP3_INPUT_SAI) && (MP3_INPUT != MP3_INPUT_ADC) && \
      (MP3_INPUT != MP3_INPUT_PDM)
#error "MP3_INPUT must be one of the MP3_INPUT_ values listed in mp3_config.h"
#elif (MP3_INPUT != MP3_INPUT_NONE)

#ifndef MP3_INPUT_BITS
#error "MP3_INPUT_BITS is not defined. Add it to mp3_config.h"
#elif (MP3_INPUT == MP3_INPUT_ADC) && ((MP3_INPUT_BITS < 8U) || (MP3_INPUT_BITS > 16U))
#error "MP3_INPUT_BITS must be 8U to 16U for the ADC"
#elif (MP3_INPUT == MP3_INPUT_PDM) && (MP3_INPUT_BITS != 16U)
#error "MP3_INPUT_BITS must be 16U for PDM"
#elif (MP3_INPUT != MP3_INPUT_ADC) && (MP3_INPUT_BITS != 16U) && (MP3_INPUT_BITS != 24U) && \
      (MP3_INPUT_BITS != 32U)
#error "MP3_INPUT_BITS must be 16U, 24U or 32U for I2S and SAI"
#endif

#ifndef MP3_INPUT_GAIN
#error "MP3_INPUT_GAIN is not defined. Add it to mp3_config.h"
#elif (MP3_INPUT_GAIN < 1U) || (MP3_INPUT_GAIN > 64U)
#error "MP3_INPUT_GAIN must be 1U to 64U"
#endif

#ifndef MP3_INPUT_BUFFER
#error "MP3_INPUT_BUFFER is not defined. Add it to mp3_config.h"
#elif (MP3_INPUT_BUFFER < 1U) || (MP3_INPUT_BUFFER > 7U)
#error "MP3_INPUT_BUFFER must be 1U to 7U"
#endif

#endif

#ifdef __cplusplus
extern "C"
{
#endif

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* The equalizer: 60, 230, 910, 3600 and 14000 Hz, each up to 12 decibels up or down. */
#define MP3_EQ_BANDS            5U
#define MP3_EQ_MAX              12

/*
 * ****************************************************************************************************
 * Types
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Error values returned by every function.
 */
typedef enum
{
    MP3_ERR_NONE    = 0, /**< Done, or with _nb: started.                                       */
    MP3_ERR_BUSY    = 1, /**< The last _nb call is still at work.                               */
    MP3_ERR_STOPPED = 2, /**< mp3_stop() ended the song.                                        */
    MP3_ERR_FORMAT  = 3, /**< There was no MP3 in what was sent.                                */
    MP3_ERR_OUTPUT  = 4, /**< The output, its timer or its DMA are not set up right, or the
                              interrupt of the DMA channel is not on.                           */
    MP3_ERR_INPUT   = 5, /**< The same of the input of a recording. Or it is a slave, and no
                              clock comes from the other side.                                  */

} mp3_err_t;

/*****************************************************************************************************/
/**
 * @brief What is playing.
 */
typedef struct
{
    uint32_t rate;     /**< Samples a second. 0 before the first song.          */
    uint32_t time_ms;  /**< How much of the song has been played.               */
    uint32_t gaps;     /**< Times the sound ran out: your loop came too late.   */
    uint16_t bitrate;  /**< kbit/s.                                             */
    uint8_t  channels; /**< 1 or 2.                                             */
    bool     playing;  /**< A song is on, paused or not.                        */
    bool     paused;   /**< It is paused.                                       */

} mp3_info_t;

/*****************************************************************************************************/
/**
 * @brief What is recorded.
 */
typedef struct
{
    uint32_t time_ms;   /**< How much there is.                                        */
    uint32_t gaps;      /**< Times a piece is missing: your loop came too late.        */
    uint16_t peak;      /**< Loudest sample since you asked last, 32767 at most.       */
    bool     recording; /**< It is on.                                                 */

} mp3_record_info_t;

/*
 * ****************************************************************************************************
 * Constants
 * ****************************************************************************************************
*/

/* For mp3_equalizer(). */
extern const int8_t mp3_eq_flat[MP3_EQ_BANDS];
extern const int8_t mp3_eq_bass[MP3_EQ_BANDS];
extern const int8_t mp3_eq_treble[MP3_EQ_BANDS];
extern const int8_t mp3_eq_rock[MP3_EQ_BANDS];
extern const int8_t mp3_eq_pop[MP3_EQ_BANDS];
extern const int8_t mp3_eq_jazz[MP3_EQ_BANDS];
extern const int8_t mp3_eq_voice[MP3_EQ_BANDS];

/*
 * ****************************************************************************************************
 * Public function prototypes
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Get the player ready, at volume 50.
 */
mp3_err_t mp3_init(void);

/*****************************************************************************************************/
/**
 * @brief Send the next bytes of a file, cut anywhere. Returns once they are taken.
 */
mp3_err_t mp3_write(const void *data, size_t len);

/*****************************************************************************************************/
/**
 * @brief The file has ended. Returns once its last sound is out.
 */
mp3_err_t mp3_end(void);

/*****************************************************************************************************/
/**
 * @brief Play a whole file that is in memory. Returns once its last sound is out.
 */
mp3_err_t mp3_play(const void *data, size_t size);

/*****************************************************************************************************/
/**
 * @brief Start sending the next bytes of a file. They stay yours until mp3_process() is not busy.
 */
mp3_err_t mp3_write_nb(const void *data, size_t len);

/*****************************************************************************************************/
/**
 * @brief The file has ended. mp3_process() is busy until its last sound is out.
 */
mp3_err_t mp3_end_nb(void);

/*****************************************************************************************************/
/**
 * @brief Start playing a whole file that is in memory.
 */
mp3_err_t mp3_play_nb(const void *data, size_t size);

/*****************************************************************************************************/
/**
 * @brief Move the player on, in every pass of your loop: at least every 13 ms.
 */
mp3_err_t mp3_process(void);

/*****************************************************************************************************/
/**
 * @brief End the song. Returns once it is silent.
 */
mp3_err_t mp3_stop(void);

/*****************************************************************************************************/
/**
 * @brief End the song, from any thread or interrupt.
 */
void mp3_stop_nb(void);

/*****************************************************************************************************/
/**
 * @brief Pause, from any thread or interrupt.
 */
void mp3_pause(void);

/*****************************************************************************************************/
/**
 * @brief Go on where it was paused, from any thread or interrupt.
 */
void mp3_resume(void);

/*****************************************************************************************************/
/**
 * @brief Set the volume, 0 to 100, from any thread or interrupt.
 */
void mp3_volume(uint8_t volume);

/*****************************************************************************************************/
/**
 * @brief Silence it, or not, while the song goes on.
 */
void mp3_mute(bool muted);

/*****************************************************************************************************/
/**
 * @brief Set the five bands of the equalizer, -12 to 12 decibels each.
 */
void mp3_equalizer(const int8_t *decibels);

/*****************************************************************************************************/
/**
 * @brief Ask what is playing.
 */
void mp3_info(mp3_info_t *info);

/*****************************************************************************************************/
/**
 * @brief A song begins: its rate and the rest are known. Write your own if you want it.
 */
void mp3_started_cb(const mp3_info_t *info);

/*****************************************************************************************************/
/**
 * @brief A song is over, and why. Write your own if you want it.
 */
void mp3_ended_cb(mp3_err_t reason);

/*****************************************************************************************************/
/**
 * @brief Begin an MP3 of samples: 8 to 48 kHz, 1 or 2 channels, 8 to 320 kbit/s.
 */
mp3_err_t mp3_encode_start(uint32_t rate, uint8_t channels, uint16_t bitrate);

/*****************************************************************************************************/
/**
 * @brief Encode the next samples, as many as you have. mp3_encoded_cb() gets the bytes.
 */
mp3_err_t mp3_encode(const int16_t *samples, size_t count);

/*****************************************************************************************************/
/**
 * @brief End the MP3. mp3_encoded_cb() gets its last bytes before this returns.
 */
mp3_err_t mp3_encode_end(void);

/*****************************************************************************************************/
/**
 * @brief The next bytes of the MP3. Write your own, and store them or send them on.
 */
void mp3_encoded_cb(const uint8_t *data, size_t len);

/*****************************************************************************************************/
/**
 * @brief Switch the input on before it is needed, and let it stay on between recordings.
 */
mp3_err_t mp3_input_on(uint32_t rate, uint8_t channels);

/*****************************************************************************************************/
/**
 * @brief Switch the input off, or let the recording that is on do that at its end.
 */
void mp3_input_off(void);

/*****************************************************************************************************/
/**
 * @brief Record from the input of mp3_config.h. Returns once it is done.
 */
mp3_err_t mp3_record(uint32_t rate, uint8_t channels, uint16_t bitrate, uint32_t time_ms);

/*****************************************************************************************************/
/**
 * @brief Start recording. mp3_record_process() is busy until it is done.
 */
mp3_err_t mp3_record_nb(uint32_t rate, uint8_t channels, uint16_t bitrate, uint32_t time_ms);

/*****************************************************************************************************/
/**
 * @brief Move the recording on, in every pass of your loop: at least every 13 ms.
 */
mp3_err_t mp3_record_process(void);

/*****************************************************************************************************/
/**
 * @brief End the recording. mp3_encoded_cb() gets its last bytes before this returns.
 */
mp3_err_t mp3_record_stop(void);

/*****************************************************************************************************/
/**
 * @brief End the recording, from any thread or interrupt, and from mp3_encoded_cb().
 */
void mp3_record_stop_nb(void);

/*****************************************************************************************************/
/**
 * @brief Ask how long it is, and how loud.
 */
void mp3_record_info(mp3_record_info_t *info);

#ifdef __cplusplus
}
#endif

#endif /* MP3_H */
