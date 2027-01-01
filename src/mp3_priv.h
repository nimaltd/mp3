/**
 * @file        mp3_priv.h
 * @brief       What the files of mp3 share. Not for your code.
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

#ifndef MP3_PRIV_H
#define MP3_PRIV_H

/*
 * ****************************************************************************************************
 * Includes
 * ****************************************************************************************************
*/

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mp3.h"

/* A debug build is not optimized, and then the CPU is too slow for the decoder: the sound would
   stop again and again. So this library is optimized in any build where the compiler lets a file
   say so. Arm Compiler 5 comes first, as it may say that it is GCC. */
#if defined(__CC_ARM)
#pragma O3
#pragma Otime
#elif defined(__GNUC__) && !defined(__clang__) && !defined(__ICCARM__) && !defined(__OPTIMIZE__)
#pragma GCC optimize ("O2")
#elif defined(__ARMCC_VERSION) && !defined(__OPTIMIZE__)
#warning "mp3 is too slow without optimization. Set -O3 for its files in the project"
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

/* Before a function that takes much of the time, sums over tables. With its loops unrolled it takes
   half as long. IAR never goes above the level of the project, but at that of High this is speed
   and not size. */
#if defined(__ICCARM__)
#define MP3_FAST                _Pragma("optimize=speed")
#elif defined(__GNUC__) && !defined(__clang__) && !defined(__CC_ARM)
#define MP3_FAST                __attribute__((optimize("O3")))
#else
#define MP3_FAST
#endif

/* The bytes of a frame's header, and of the largest frame there is: 320 kbit/s at 32 kHz. */
#define MP3_HEADER_SIZE         4U
#define MP3_FRAME_MAX           1441U

/* The largest frame and the header behind it have to fit. */
#define MP3_STREAM_SIZE         2048U

/* The data of a frame may begin up to 511 bytes before it, and it is read 4 bytes at a time. */
#define MP3_BACK_MAX            511U
#define MP3_MAIN_SIZE           (MP3_BACK_MAX + MP3_FRAME_MAX + 16U)

/* A granule is half a frame of MPEG-1: 576 samples, from 32 bands of 18 lines. */
#define MP3_BANDS               32U
#define MP3_SLOTS               18U
#define MP3_LINES               576U

/* Scale factors of a granule: at most 13 bands of 3 short blocks. */
#define MP3_SCALES              39U

/* The filters of the encoder look at this many samples. */
#define MP3_PAST                512U

/* What the encoder hands out at once: the largest frame. A smaller one has the rest of the frame
   before it in front, and is no longer than this either. */
#define MP3_OUT_SIZE            (MP3_FRAME_MAX + 3U)

/* The largest sample, and the smallest is one below its negative. */
#define MP3_SAMPLE_MAX          ((int32_t)((1UL << (MP3_BITS - 1U)) - 1UL))

/* Half of the buffer the DMA goes round in, in samples of both channels. */
#define MP3_HALF                (MP3_BUFFER * MP3_LINES * 2U)

/* The same of a recording, and what the DMA writes there for each sample. An I2S gives both
   channels always, and the ADC one or two. A PDM microphone gives 64 single bits for a sample, 16
   of them at a time, and 128 up to 16 kHz. So its clock is from 1 to 3.1 MHz, and 2 at 16 kHz:
   some of them want 1.2 or more. */
#if (MP3_INPUT == MP3_INPUT_PDM)
#define MP3_INPUT_HALF          (MP3_INPUT_BUFFER * MP3_LINES * 4U)
#define MP3_INPUT_SLOTS(rate, channels) (((rate) <= 16000U) ? 8U : 4U)
#elif (MP3_INPUT == MP3_INPUT_ADC)
#define MP3_INPUT_HALF          (MP3_INPUT_BUFFER * MP3_LINES * 2U)
#define MP3_INPUT_SLOTS(rate, channels) (channels)
#else
#define MP3_INPUT_HALF          (MP3_INPUT_BUFFER * MP3_LINES * 2U)
#define MP3_INPUT_SLOTS(rate, channels) 2U
#endif

/* So many of them are read at once. In a half there is a whole number of these, and each begins a
   line of the data cache. */
#define MP3_PART                64U

/* The filter behind the bits of a PDM microphone: as many of its factors are not the same. */
#define MP3_PDM_TAPS            48U

/* So much more than the sum itself is in one of mp3_pdm_bits. */
#define MP3_PDM_ZERO            27338

/* So far the timer counts in one pulse at 48 kHz. The loudest sample is that long at every rate:
   with 250 MHz these are 5208 steps, a little more than 12 bits. */
#if (MP3_OUTPUT == MP3_OUTPUT_PWM)
#define MP3_PWM_STEPS           ((MP3_TIMER_MHZ * 1000000U) / 48000U)
#endif

/* No sound. DAC and PWM have no sign, their middle is silence. */
#if (MP3_OUTPUT == MP3_OUTPUT_DAC)
#define MP3_SILENCE             ((mp3_sample_t)INT16_MIN)
#elif (MP3_OUTPUT == MP3_OUTPUT_PWM)
#define MP3_SILENCE             ((mp3_sample_t)(MP3_PWM_STEPS / 2U))
#else
#define MP3_SILENCE             ((mp3_sample_t)0)
#endif

/*
 * ****************************************************************************************************
 * Types
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief The version of the format. The later ones are for lower sample rates.
 */
typedef enum
{
    MP3_VERSION_1  = 1, /**< MPEG-1: 32, 44.1 and 48 kHz.       */
    MP3_VERSION_2  = 2, /**< MPEG-2: 16, 22.05 and 24 kHz.      */
    MP3_VERSION_25 = 3, /**< MPEG-2.5: 8, 11.025 and 12 kHz.    */

} mp3_version_t;

/*****************************************************************************************************/
/**
 * @brief What the header of a frame says.
 */
typedef struct
{
    uint16_t rate;     /**< Samples a second.                                */
    uint16_t bitrate;  /**< kbit/s.                                          */
    uint16_t size;     /**< Bytes, with the header.                          */
    uint16_t samples;  /**< For each channel: 1152, or 576 from MPEG-2 on.   */
    uint8_t  version;  /**< An mp3_version_t.                                */
    uint8_t  channels; /**< 1 or 2.                                          */
    uint8_t  row;      /**< Of the tables that go by the rate.               */
    bool     crc;      /**< Two bytes of a checksum follow the header.       */
    bool     ms;       /**< Joint stereo as middle and side.                 */
    bool     is;       /**< Joint stereo as one channel and its direction.   */

} mp3_frame_t;

/*****************************************************************************************************/
/**
 * @brief The bytes that came in and are not decoded yet.
 */
typedef struct
{
    uint8_t     data[MP3_STREAM_SIZE]; /**< What is here.                                 */
    size_t      start;                 /**< Where in it the next byte is.                 */
    size_t      len;                   /**< How many there are.                           */
    size_t      given;                 /**< The frame handed out last, still in data.     */
    uint32_t    skip;                  /**< Bytes of a tag that are still to come.        */
    mp3_frame_t last;                  /**< The frame before.                             */
    bool        locked;                /**< last is good, and the next one is behind it.  */
    bool        ended;                 /**< No more bytes come.                           */

} mp3_stream_t;

/*****************************************************************************************************/
/**
 * @brief A Huffman table: where its codes begin in mp3_codes, and how to look them up. The next
 *        bits of the stream are the place of an entry. Length << 8 | value is a code that ends
 *        here. 0x8000 | bits << 12 | place is a longer one: that many more bits, from place on.
 */
typedef struct
{
    uint16_t start; /**< Of mp3_codes.                                  */
    uint8_t  bits;  /**< To look up first. 0 is a table of zeros.       */
    uint8_t  more;  /**< Bits to add to a value of 15.                  */

} mp3_huffman_t;

/*****************************************************************************************************/
/**
 * @brief Lines that share a scale factor.
 */
typedef struct
{
    uint16_t start;  /**< The first line.                                        */
    uint8_t  step;   /**< From one to the next: 1, or 3 of a short block.        */
    uint8_t  width;  /**< How many.                                              */
    uint8_t  window; /**< Which short block, 0 to 2.                             */
    uint8_t  index;  /**< Of their scale factor.                                 */

} mp3_run_t;

/*****************************************************************************************************/
/**
 * @brief What a frame says of one granule of one channel.
 */
typedef struct
{
    uint16_t bits;       /**< Of its scale factors and lines.                    */
    uint16_t pairs;      /**< Lines that come two by two, in pairs.              */
    uint16_t scale;      /**< How many bits the scale factors have.              */
    uint16_t regions[2]; /**< Lines at which the second and third table begin.   */
    uint8_t  tables[3];  /**< Huffman tables of the pairs.                       */
    uint8_t  gain;       /**< Of all lines.                                      */
    uint8_t  gains[3];   /**< Of each short block, on top.                       */
    uint8_t  block;      /**< 0 long, 1 before short ones, 2 short, 3 after.     */
    bool     mixed;      /**< The lowest two bands are long all the same.        */
    bool     raised;     /**< The highest lines are louder than they say.        */
    bool     coarse;     /**< Scale factors have twice the step.                 */
    bool     flat;       /**< The small values have no code but 4 bits.          */

} mp3_side_t;

/*****************************************************************************************************/
/**
 * @brief The decoder. Zeroed before the first frame of a file.
 */
typedef struct
{
    int32_t     lines[2][MP3_LINES];       /**< Of the granule, then its bands over time.  */
    int32_t     overlap[2][MP3_LINES];     /**< What goes on into the next granule.        */
    int32_t     history[2][16][MP3_BANDS]; /**< The last 16 steps of the synthesis.        */
    uint8_t     main[MP3_MAIN_SIZE];       /**< The data of this frame, and before it.     */
    size_t      main_len;                  /**< Bytes in main.                             */
    size_t      position;                  /**< The next bit of it.                        */
    mp3_frame_t frame;                     /**< The header.                                */
    mp3_side_t  side[2][2];                /**< By granule and channel.                    */
    uint8_t     scales[2][MP3_SCALES];     /**< Scale factors of each channel.             */
    uint8_t     same[2];                   /**< Which of them the second granule keeps.    */
    uint8_t     newest;                    /**< Of history.                                */
    uint8_t     granule;                   /**< The next one of the frame.                 */
    bool        whole;                     /**< All of its data is here.                   */

} mp3_decoder_t;

/*****************************************************************************************************/
/**
 * @brief A frame the encoder is writing. Its data begins in the one before and goes on behind its
 *        header, so the place of that is left open.
 */
typedef struct
{
    uint8_t  data[MP3_OUT_SIZE]; /**< The bytes.                                     */
    uint32_t len;                /**< Where the next one goes.                       */
    uint32_t gap;                /**< Where the header will be.                      */
    uint32_t gap_len;            /**< Its bytes, with the side information.          */
    uint32_t rest;               /**< Bits that are no whole byte yet.               */
    uint32_t count;              /**< How many those are.                            */
    uint32_t bits;               /**< Of data, written so far.                       */
    uint32_t room;               /**< That there is place for.                       */

} mp3_writer_t;

/*****************************************************************************************************/
/**
 * @brief What is known of the lines of one channel, for each scale factor. Powers of 2, x 256.
 */
typedef struct
{
    int16_t energy[MP3_SCALES]; /**< Sum of their squares.                           */
    int16_t mask[MP3_SCALES];   /**< Noise that is not heard beside them.            */
    int16_t roots[MP3_SCALES];  /**< Sum of their roots, which are x 256 as well.    */
    int16_t lines[MP3_SCALES];  /**< Not a power: how many are worth writing, x 16.  */

} mp3_shape_t;

/*****************************************************************************************************/
/**
 * @brief The encoder. Zeroed before the first sample of a file.
 */
typedef struct
{
    int32_t      bands[2][2][MP3_LINES]; /**< Two granules. The older one becomes lines.     */
    int16_t      past[2][MP3_PAST];      /**< The last samples of each channel, in a ring.   */
    uint16_t     values[MP3_LINES];      /**< The lines as they are written.                 */
    mp3_writer_t writer;                 /**< The frame.                                     */
    mp3_frame_t  frame;                  /**< Its header.                                    */
    mp3_side_t   side[2][2];             /**< By granule and channel.                        */
    mp3_shape_t  shapes[2];              /**< Of this granule.                               */
    int16_t      masks[2][22];           /**< Of the one before.                             */
    uint8_t      scales[MP3_SCALES];     /**< Scale factors.                                 */
    uint8_t      sizes[4];               /**< Bits in each quarter of them.                  */
    uint16_t     ends[4];                /**< Of the values in each table, and in fours.     */
    uint64_t     loudness[2];            /**< Of the last steps, for sudden sounds.          */
    uint64_t     loudest[2];             /**< Of those before.                               */
    int32_t      need;                   /**< Bits a granule wants, on average.              */
    uint32_t     rest;                   /**< Of a byte that no frame has had yet.           */
    uint16_t     at;                     /**< Where the next 32 samples go in past.          */
    uint16_t     top;                    /**< Lines that are kept.                           */
    uint16_t     spare;                  /**< Bytes the last frame did not need.             */
    uint8_t      count;                  /**< Of the 32 samples.                             */
    uint8_t      channel;                /**< Of the next sample.                            */
    uint8_t      slot;                   /**< Of 18 in a granule.                            */
    uint8_t      granule;                /**< Of the frame.                                  */
    uint8_t      newer;                  /**< Which of bands is the newer granule.           */
    uint8_t      block;                  /**< The kind the last granule had.                 */
    uint8_t      index;                  /**< Of the bitrate.                                */
    bool         longer;                 /**< This frame has one more byte.                  */
    bool         sudden;                 /**< A sound began in the newest samples.           */
    bool         sharp;                  /**< And in those before.                           */
    bool         running;                /**< Between start and end.                         */

} mp3_encoder_t;

/*****************************************************************************************************/
/**
 * @brief A sample on its way out. One of 24 bits is in the lower 24 of its 32.
 */
#if (MP3_BITS == 24U)
typedef int32_t mp3_sample_t;
#else
typedef int16_t mp3_sample_t;
#endif

/*****************************************************************************************************/
/**
 * @brief A sample on its way in, as the DMA writes it.
 */
#if (MP3_INPUT != MP3_INPUT_NONE) && (MP3_INPUT_BITS > 16U)
typedef uint32_t mp3_raw_t;
#else
typedef uint16_t mp3_raw_t;
#endif

/*****************************************************************************************************/
/**
 * @brief What a filter of the equalizer remembers of one channel.
 */
typedef struct
{
    int32_t in[2];  /**< The last two samples that went in, the later one first.  */
    int32_t out[2]; /**< And that came out.                                       */
    int32_t rest;   /**< What was cut off the last one.                           */

} mp3_filter_t;

/*****************************************************************************************************/
/**
 * @brief Volume and equalizer. They stay from one file to the next.
 */
typedef struct
{
    int8_t       wanted[MP3_EQ_BANDS];     /**< Decibels of each band, -12 to 12.            */
    uint8_t      volume;                   /**< 0 to 100.                                    */
    bool         muted;                    /**< Silent, whatever the volume is.              */
    bool         quiet;                    /**< Silent for a pause, or for the end.          */
    uint8_t      row;                      /**< Of the tables that go by the rate.           */
    int8_t       now[MP3_EQ_BANDS];        /**< Decibels the filters have.                   */
    int32_t      gain;                     /**< Of the first sample of the granule, x 2^30.  */
    int32_t      step;                     /**< Added to it for every sample.                */
    int32_t      target;                   /**< What it comes to at the end.                 */
    int32_t      factors[MP3_EQ_BANDS][5]; /**< Of the filters, x 2^29.                      */
    mp3_filter_t filters[2][MP3_EQ_BANDS]; /**< Of each channel.                             */

} mp3_sound_t;

/*
 * ****************************************************************************************************
 * Constants, of mp3_tables.c
 * ****************************************************************************************************
*/

extern const uint16_t      mp3_codes[];
extern const mp3_huffman_t mp3_huffman[33];
extern const uint8_t       mp3_lengths[];
extern const uint16_t      mp3_values[];
extern const uint16_t      mp3_starts[33];
extern const int32_t       mp3_window[17 * 16];
extern const int32_t       mp3_cos32[341];
extern const int32_t       mp3_cos36[18 * 18];
extern const int32_t       mp3_cos12[6 * 6];
extern const int32_t       mp3_blocks[4 * 36];
extern const int32_t       mp3_alias[16];
extern const int32_t       mp3_powers[131];
extern const int32_t       mp3_quarters[4];
extern const int32_t       mp3_directions[7];
extern const uint32_t      mp3_three_quarters[65];
extern const uint16_t      mp3_roots[128];
extern const uint32_t      mp3_sixteenths[16];
extern const int32_t       mp3_halves[12];
extern const int32_t       mp3_decibels[25];
extern const int32_t       mp3_filters[9 * MP3_EQ_BANDS * 2];
extern const uint8_t       mp3_long_bands[9][22];
extern const uint8_t       mp3_long_quiet[9][22];
extern const uint8_t       mp3_short_bands[9][13];
extern const uint8_t       mp3_short_quiet[9][13];
extern const uint8_t       mp3_scale_bits[2][16];
extern const uint8_t       mp3_raise[22];
#if (MP3_INPUT == MP3_INPUT_PDM)
extern const uint64_t      mp3_pdm_bits[2 * 256];
extern const int16_t       mp3_pdm_taps[MP3_PDM_TAPS];
#endif

/*
 * ****************************************************************************************************
 * Constants, of mp3_stream.c
 * ****************************************************************************************************
*/

extern const uint16_t      mp3_bitrates[2][16];
extern const uint16_t      mp3_rates[4];

/*
 * ****************************************************************************************************
 * Private functions, of all files
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Multiply by a number below 1.
 *
 * @param[in] value   Of any unit.
 * @param[in] factor  In units of 2^-31.
 * @return The product, in the unit of the value.
 */
static inline int32_t mp3_multiply(int32_t value, int32_t factor)
{
    return (int32_t)(((int64_t)value * factor) >> 31U);
}

/*****************************************************************************************************/
/**
 * @brief Read the header of a frame.
 */
bool mp3_frame_read(mp3_frame_t *frame, const uint8_t *header);

/*****************************************************************************************************/
/**
 * @brief Take bytes in, as many as there is room for.
 */
size_t mp3_stream_put(mp3_stream_t *stream, const uint8_t *data, size_t len);

/*****************************************************************************************************/
/**
 * @brief Get the next whole frame.
 */
bool mp3_stream_next(mp3_stream_t *stream, mp3_frame_t *frame, const uint8_t **data);

/*****************************************************************************************************/
/**
 * @brief Take the next frame in.
 */
void mp3_decoder_frame(mp3_decoder_t *decoder, const mp3_frame_t *frame, const uint8_t *data);

/*****************************************************************************************************/
/**
 * @brief Decode the next granule of the frame: 576 samples for each channel.
 */
bool mp3_decoder_granule(mp3_decoder_t *decoder, mp3_sound_t *sound, mp3_sample_t *samples);

/*****************************************************************************************************/
/**
 * @brief Go to the next lines that share a scale factor.
 */
bool mp3_run_next(mp3_run_t *run, const mp3_side_t *side, uint8_t row);

/*****************************************************************************************************/
/**
 * @brief Take the 32 samples of each channel that came last through the filters.
 */
void mp3_analysis_slot(mp3_encoder_t *encoder);

/*****************************************************************************************************/
/**
 * @brief Turn two granules of the bands into the lines of the older one.
 */
void mp3_analysis_granule(mp3_encoder_t *encoder, uint8_t channel);

/*****************************************************************************************************/
/**
 * @brief Choose how exact the lines of a granule are, and write them.
 */
void mp3_quantizer_granule(mp3_encoder_t *encoder);

/*****************************************************************************************************/
/**
 * @brief Say how many bytes this frame may leave to the next one.
 */
uint32_t mp3_spare_max(const mp3_encoder_t *encoder);

/*****************************************************************************************************/
/**
 * @brief Forget an MP3 that has no samples yet.
 */
void mp3_encode_cancel(void);

/*****************************************************************************************************/
/**
 * @brief Write bits into the frame.
 */
void mp3_bits_put(mp3_writer_t *writer, uint32_t value, uint32_t count);

/*****************************************************************************************************/
/**
 * @brief Get volume and equalizer ready for the next granule.
 */
void mp3_sound_next(mp3_sound_t *sound, uint8_t row);

/*****************************************************************************************************/
/**
 * @brief Send 32 samples of one channel through equalizer and volume.
 */
void mp3_sound_apply(mp3_sound_t *sound, uint8_t channel, uint32_t first, int32_t *samples,
                     mp3_sample_t *out, size_t stride);

/*****************************************************************************************************/
/**
 * @brief The DMA has played a half. From its interrupt.
 */
void mp3_played_irq(uint32_t half);

/*****************************************************************************************************/
/**
 * @brief Say whether the output is set up as the player needs it.
 */
bool mp3_output_ready(void);

/*****************************************************************************************************/
/**
 * @brief Set the rate, and let the DMA go round in the buffer.
 */
bool mp3_output_start(uint32_t rate, const mp3_sample_t *buffer);

/*****************************************************************************************************/
/**
 * @brief Stop the DMA.
 */
void mp3_output_stop(void);

/*****************************************************************************************************/
/**
 * @brief Put samples in the shape the output takes.
 */
void mp3_output_shape(mp3_sample_t *samples, size_t count);

/*****************************************************************************************************/
/**
 * @brief Let the DMA see what is in the buffer.
 */
void mp3_output_flush(const mp3_sample_t *samples, size_t count);

/*****************************************************************************************************/
/**
 * @brief The DMA has filled a half of a recording, and is in the other one. From its interrupt.
 */
void mp3_recorded_irq(uint32_t half);

/*****************************************************************************************************/
/**
 * @brief Say whether the input is set up as the recorder needs it.
 */
bool mp3_input_ready(uint8_t channels);

/*****************************************************************************************************/
/**
 * @brief Set the rate, and let the DMA go round in the buffer.
 */
bool mp3_input_start(uint32_t rate, mp3_raw_t *buffer);

/*****************************************************************************************************/
/**
 * @brief Stop the DMA.
 */
void mp3_input_stop(void);

/*****************************************************************************************************/
/**
 * @brief Read samples the DMA has written.
 */
void mp3_input_read(int32_t *samples, const mp3_raw_t *raw, size_t count);

/*****************************************************************************************************/
/**
 * @brief Begin with a PDM microphone: nothing was heard yet.
 */
void mp3_pdm_start(uint32_t slots);

/*****************************************************************************************************/
/**
 * @brief Make samples of its bits.
 */
void mp3_pdm_read(int32_t *samples, const uint16_t *raw, size_t count);

#ifdef __cplusplus
}
#endif

#endif /* MP3_PRIV_H */
