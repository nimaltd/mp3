/**
 * @file        mp3_decoder.c
 * @brief       Turns the frames of an MP3 into sound, with no floating point.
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

/*
 * ****************************************************************************************************
 * Includes
 * ****************************************************************************************************
*/

#include "mp3_priv.h"
#include <string.h>

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* Sound inside is in units of 2^-24, so 32 bits go up to 128. A line or a band is held to 2,
   and then no sum of 18 or of 32 of them overflows. */
#define MP3_LINE_MAX            (2 << 24)

/* 1/sqrt(2) x 2^31. */
#define MP3_ROOT_HALF           1518500250

/* Added to a gain, so that none is below zero. The lowest there is is -342. */
#define MP3_GAIN_BASE           512

/*
 * ****************************************************************************************************
 * Types
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Bits to read, the highest of each byte first.
 */
typedef struct
{
    const uint8_t *data;    /**< The bytes.    */
    size_t        position; /**< The next bit. */

} mp3_bits_t;

/*****************************************************************************************************/
/**
 * @brief The lines of a granule, read two by two.
 */
typedef struct
{
    mp3_bits_t       bits;    /**< The data.                                     */
    size_t           end;     /**< The bit behind the last one of the granule.   */
    const mp3_side_t *side;   /**< How they are coded.                           */
    uint32_t         line;    /**< The next one.                                 */
    uint32_t         halves;  /**< 1 when two of four are left, in next.         */
    int32_t          next[2]; /**< Those two.                                    */

} mp3_pairs_t;

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static uint32_t mp3_bits_peek(const mp3_bits_t *bits);
static uint32_t mp3_bits_get(mp3_bits_t *bits, uint32_t count);
static size_t   mp3_side_read(mp3_decoder_t *decoder, mp3_bits_t *bits);
static uint32_t mp3_width(const uint8_t *widths, uint32_t count);
static bool     mp3_scales_read(mp3_decoder_t *decoder, uint8_t channel, mp3_bits_t *bits,
                                uint8_t *limits);
static uint32_t mp3_huffman_get(mp3_bits_t *bits, const mp3_huffman_t *table);
static bool     mp3_pair_read(mp3_pairs_t *pairs, int32_t *x, int32_t *y);
static int32_t  mp3_value_read(mp3_bits_t *bits, uint32_t value, uint32_t more);
static int32_t  mp3_line_scale(int32_t value, int32_t gain);
static size_t   mp3_lines_read(mp3_decoder_t *decoder, uint8_t channel, uint8_t *limits);
static void     mp3_stereo(mp3_decoder_t *decoder, size_t *ends, const uint8_t *limits);
static void     mp3_direction(mp3_decoder_t *decoder, const mp3_run_t *run, uint32_t direction);
static void     mp3_bands(int32_t *lines, int32_t *overlap, const mp3_side_t *side, size_t end);
static void     mp3_long_block(int32_t *lines, int32_t *overlap, const int32_t *window);
static void     mp3_short_block(int32_t *lines, int32_t *overlap);
static void     mp3_synthesis(mp3_decoder_t *decoder, uint8_t channel, mp3_sound_t *sound,
                              mp3_sample_t *samples);
static void     mp3_dct32(int32_t *sums, int32_t *values);
static void     mp3_window_step(int32_t (*history)[MP3_BANDS], uint32_t newest, int32_t *samples);
static int32_t  mp3_sample(int64_t sum);
static int32_t  mp3_add(int32_t one, int32_t other);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Take the next frame in.
 *
 * @param[in,out] decoder  The decoder. What was left of the frame before is dropped.
 * @param[in]     frame    What its header says.
 * @param[in]     data     Its bytes, the header first. Not needed any more afterwards.
 */
void mp3_decoder_frame(mp3_decoder_t *decoder, const mp3_frame_t *frame, const uint8_t *data)
{
    mp3_bits_t bits = {data, (MP3_HEADER_SIZE + (frame->crc ? 2U : 0U)) * 8U};
    size_t     size = (frame->channels == 1U) ? 17U : 32U;
    size_t     back;
    size_t     keep;
    size_t     start;

    if (frame->version != MP3_VERSION_1)
    {
        size = (frame->channels == 1U) ? 9U : 17U;
    }

    start            = (bits.position / 8U) + size;
    decoder->frame   = *frame;
    decoder->granule = 0U;
    back             = mp3_side_read(decoder, &bits);

    /* The data of a frame begins in what the frames before had to spare. After the first
       frames of a cut file, or a broken one, that is not here, and the frame is silent. */
    decoder->whole = (back <= decoder->main_len) && (start <= frame->size);
    if (start > frame->size)
    {
        start = frame->size;
    }

    keep = (decoder->main_len < MP3_BACK_MAX) ? decoder->main_len : MP3_BACK_MAX;
    memmove(decoder->main, &decoder->main[decoder->main_len - keep], keep);
    memcpy(&decoder->main[keep], &data[start], frame->size - start);
    decoder->main_len = keep + (frame->size - start);
    decoder->position = decoder->whole ? ((keep - back) * 8U) : 0U;
}

/*****************************************************************************************************/
/**
 * @brief Decode the next granule of the frame: 576 samples for each channel.
 *
 * @param[in,out] decoder  The decoder.
 * @param[in,out] sound    Volume and equalizer.
 * @param[out]    samples  Room for 576, or for 1152 of two channels, left first.
 * @return true, or false when the frame has no more.
 */
bool mp3_decoder_granule(mp3_decoder_t *decoder, mp3_sound_t *sound, mp3_sample_t *samples)
{
    const mp3_frame_t *frame = &decoder->frame;
    const mp3_side_t  *side  = decoder->side[decoder->granule & 1U];
    size_t            ends[2] = {0U, 0U};
    uint8_t           limits[MP3_SCALES] = {0U};
    uint8_t           channel;
    bool              more = (((uint32_t)decoder->granule * MP3_LINES) < frame->samples);

    if (more)
    {
        for (channel = 0U; channel < frame->channels; channel++)
        {
            ends[channel] = mp3_lines_read(decoder, channel, limits);
        }

        if (frame->ms || frame->is)
        {
            mp3_stereo(decoder, ends, limits);
        }

        mp3_sound_next(sound, frame->row);
        for (channel = 0U; channel < frame->channels; channel++)
        {
            mp3_bands(decoder->lines[channel], decoder->overlap[channel], &side[channel],
                      ends[channel]);
            mp3_synthesis(decoder, channel, sound, samples);
        }

        decoder->newest = (uint8_t)((decoder->newest - MP3_SLOTS) & 15U);
        decoder->granule++;
    }

    return more;
}

/*****************************************************************************************************/
/**
 * @brief Go on to the next lines that have one scale factor: a band, or a band of one short block.
 *
 * @param[in,out] run   The one before. Zeroed for the first.
 * @param[in]     side  What the granule is.
 * @param[in]     row   Of the band tables.
 * @return true, or false when there are no more.
 */
bool mp3_run_next(mp3_run_t *run, const mp3_side_t *side, uint8_t row)
{
    bool     begins = (run->step == 0U);
    uint32_t start  = run->start;
    uint32_t longs  = 22U;
    uint32_t band;

    if (side->block == 2U)
    {
        /* Long up to line 36, where the fourth short band begins. */
        longs = side->mixed ? ((row < 3U) ? 8U : 6U) : 0U;
    }

    if (!begins)
    {
        run->index++;
        if (run->step == 1U)
        {
            start += run->width;
        }
        else
        {
            /* Lines of three short blocks take turns: the band of the next block begins one
               line on, and the next band behind all three. */
            start += (run->window < 2U) ? 1U : ((3U * run->width) - 2U);
        }
    }

    if (run->index < longs)
    {
        run->step  = 1U;
        run->width = mp3_long_bands[row][run->index];
    }
    else if (start < MP3_LINES)
    {
        band        = (run->index - longs) + (side->mixed ? 9U : 0U);
        run->step   = 3U;
        run->window = (uint8_t)(band % 3U);
        run->width  = mp3_short_bands[row][band / 3U];
    }
    else
    {
        /* No more. */
    }

    run->start = (uint16_t)start;

    return start < MP3_LINES;
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Look at the next bits.
 *
 * @param[in] bits  Where they are. Three bytes behind them are read too.
 * @return The next 25 at least, the first one highest.
 */
static uint32_t mp3_bits_peek(const mp3_bits_t *bits)
{
    const uint8_t *at = &bits->data[bits->position / 8U];

    return (((uint32_t)at[0] << 24U) | ((uint32_t)at[1] << 16U) | ((uint32_t)at[2] << 8U) | at[3])
           << (bits->position % 8U);
}

/*****************************************************************************************************/
/**
 * @brief Take the next bits.
 *
 * @param[in,out] bits   Where they are.
 * @param[in]     count  How many, up to 25.
 * @return Their number.
 */
static uint32_t mp3_bits_get(mp3_bits_t *bits, uint32_t count)
{
    uint32_t value = (count == 0U) ? 0U : (mp3_bits_peek(bits) >> (32U - count));

    bits->position += count;

    return value;
}

/*****************************************************************************************************/
/**
 * @brief Read the side information, which says how the data of the frame is to be read.
 *
 * @param[in,out] decoder  The decoder, with the frame.
 * @param[in,out] bits     The bits behind the header.
 * @return How many bytes before the frame its data begins.
 */
static size_t mp3_side_read(mp3_decoder_t *decoder, mp3_bits_t *bits)
{
    const mp3_frame_t *frame = &decoder->frame;
    const uint8_t     *widths = mp3_long_bands[frame->row];
    bool              first   = (frame->version == MP3_VERSION_1);
    size_t            back    = mp3_bits_get(bits, first ? 9U : 8U);
    mp3_side_t        *side;
    uint32_t          regions[2];
    uint8_t           granule;
    uint8_t           channel;
    uint8_t           i;

    /* Private bits, then which scale factors the second granule has from the first. */
    (void)mp3_bits_get(bits, first ? ((frame->channels == 1U) ? 5U : 3U) : frame->channels);
    decoder->same[0] = (uint8_t)(first ? mp3_bits_get(bits, 4U) : 0U);
    decoder->same[1] = (uint8_t)((first && (frame->channels == 2U)) ? mp3_bits_get(bits, 4U) : 0U);

    for (granule = 0U; granule < (frame->samples / MP3_LINES); granule++)
    {
        for (channel = 0U; channel < frame->channels; channel++)
        {
            side        = &decoder->side[granule][channel];
            side->bits  = (uint16_t)mp3_bits_get(bits, 12U);
            side->pairs = (uint16_t)mp3_bits_get(bits, 9U);
            side->gain  = (uint8_t)mp3_bits_get(bits, 8U);
            side->scale = (uint16_t)mp3_bits_get(bits, first ? 4U : 9U);
            side->block = 0U;
            side->mixed = false;

            if (mp3_bits_get(bits, 1U) != 0U)
            {
                side->block     = (uint8_t)mp3_bits_get(bits, 2U);
                side->mixed     = (mp3_bits_get(bits, 1U) != 0U) && (side->block == 2U);
                side->tables[0] = (uint8_t)mp3_bits_get(bits, 5U);
                side->tables[1] = (uint8_t)mp3_bits_get(bits, 5U);
                side->tables[2] = 0U;
                for (i = 0U; i < 3U; i++)
                {
                    side->gains[i] = (uint8_t)mp3_bits_get(bits, 3U);
                }

                /* The second table begins at the ninth long band, or the fourth short one. */
                regions[0] = (side->block == 2U) ? (3U * mp3_width(mp3_short_bands[frame->row], 3U))
                                                 : mp3_width(widths, 8U);
                regions[1] = MP3_LINES;
            }
            else
            {
                for (i = 0U; i < 3U; i++)
                {
                    side->tables[i] = (uint8_t)mp3_bits_get(bits, 5U);
                    side->gains[i]  = 0U;
                }

                regions[0] = mp3_bits_get(bits, 4U) + 1U;
                regions[1] = mp3_width(widths, regions[0] + mp3_bits_get(bits, 3U) + 1U);
                regions[0] = mp3_width(widths, regions[0]);
            }

            side->regions[0] = (uint16_t)regions[0];
            side->regions[1] = (uint16_t)regions[1];
            side->raised     = first && (mp3_bits_get(bits, 1U) != 0U);
            side->coarse     = (mp3_bits_get(bits, 1U) != 0U);
            side->flat       = (mp3_bits_get(bits, 1U) != 0U);
        }
    }

    return back;
}

/*****************************************************************************************************/
/**
 * @brief How many lines the first bands of a long block have.
 *
 * @param[in] widths  Lines in each of its 22 bands, or of the 13 of a short one.
 * @param[in] count   Bands. More than 22 are 22.
 * @return Their lines.
 */
static uint32_t mp3_width(const uint8_t *widths, uint32_t count)
{
    uint32_t lines = 0U;
    uint32_t i;

    for (i = 0U; (i < count) && (i < 22U); i++)
    {
        lines += widths[i];
    }

    return lines;
}

/*****************************************************************************************************/
/**
 * @brief Read the scale factors of one granule of one channel, in the order of its bands.
 *
 * @param[in,out] decoder  The decoder, with the scale factors of the granule before.
 * @param[in]     channel  Which one.
 * @param[in,out] bits     The data.
 * @param[out]    limits   For each one the value that is no direction. See mp3_stereo().
 * @return true when the highest bands are raised.
 */
static bool mp3_scales_read(mp3_decoder_t *decoder, uint8_t channel, mp3_bits_t *bits,
                            uint8_t *limits)
{
    /* MPEG-2: how many scale factors have each of the four sizes. By the number in the
       frame, then for a long, a short and a mixed block. */
    static const uint8_t counts[6][3][4] =
    {
        {{ 6U,  5U, 5U, 5U}, { 9U,  9U,  9U, 9U}, { 6U,  9U,  9U, 9U}},
        {{ 6U,  5U, 7U, 3U}, { 9U,  9U, 12U, 6U}, { 6U,  9U, 12U, 6U}},
        {{11U, 10U, 0U, 0U}, {18U, 18U,  0U, 0U}, {15U, 18U,  0U, 0U}},
        {{ 7U,  7U, 7U, 0U}, {12U, 12U, 12U, 0U}, { 6U, 15U, 12U, 0U}},
        {{ 6U,  6U, 6U, 3U}, {12U,  9U,  9U, 6U}, { 6U, 12U,  9U, 6U}},
        {{ 8U,  8U, 5U, 0U}, {15U, 12U,  9U, 0U}, { 6U, 18U,  9U, 0U}},
    };
    static const uint8_t firsts[3][4] = {{6U, 5U, 5U, 5U}, {18U, 18U, 0U, 0U}, {17U, 18U, 0U, 0U}};

    const mp3_side_t *side   = &decoder->side[decoder->granule][channel];
    const uint8_t    *count;
    uint8_t          *scales = decoder->scales[channel];
    uint8_t          kind    = (side->block != 2U) ? 0U : (side->mixed ? 2U : 1U);
    uint8_t          sizes[4];
    uint8_t          same    = 0U;
    uint32_t         number  = side->scale;
    bool             raised  = side->raised;
    uint8_t          part;
    uint8_t          i;
    uint8_t          at      = 0U;

    if (decoder->frame.version == MP3_VERSION_1)
    {
        count    = firsts[kind];
        sizes[0] = mp3_scale_bits[0][number];
        sizes[1] = mp3_scale_bits[(kind == 0U) ? 0U : 1U][number];
        sizes[2] = mp3_scale_bits[1][number];
        sizes[3] = mp3_scale_bits[1][number];
        same     = (decoder->granule == 1U) ? decoder->same[channel] : 0U;
    }
    else if (!decoder->frame.is || (channel == 0U))
    {
        raised = (number >= 500U);
        if (number < 400U)
        {
            count    = counts[0][kind];
            sizes[0] = (uint8_t)((number >> 4U) / 5U);
            sizes[1] = (uint8_t)((number >> 4U) % 5U);
            sizes[2] = (uint8_t)((number >> 2U) & 3U);
            sizes[3] = (uint8_t)(number & 3U);
        }
        else if (number < 500U)
        {
            count    = counts[1][kind];
            sizes[0] = (uint8_t)(((number - 400U) >> 2U) / 5U);
            sizes[1] = (uint8_t)(((number - 400U) >> 2U) % 5U);
            sizes[2] = (uint8_t)(number & 3U);
            sizes[3] = 0U;
        }
        else
        {
            count    = counts[2][kind];
            sizes[0] = (uint8_t)((number - 500U) / 3U);
            sizes[1] = (uint8_t)((number - 500U) % 3U);
            sizes[2] = 0U;
            sizes[3] = 0U;
        }
    }
    else
    {
        /* The right channel of a frame with directions. The lowest bit is for those. */
        number >>= 1U;
        if (number < 180U)
        {
            count    = counts[3][kind];
            sizes[0] = (uint8_t)(number / 36U);
            sizes[1] = (uint8_t)((number % 36U) / 6U);
            sizes[2] = (uint8_t)(number % 6U);
            sizes[3] = 0U;
        }
        else if (number < 244U)
        {
            count    = counts[4][kind];
            sizes[0] = (uint8_t)((number - 180U) >> 4U);
            sizes[1] = (uint8_t)(((number - 180U) >> 2U) & 3U);
            sizes[2] = (uint8_t)((number - 180U) & 3U);
            sizes[3] = 0U;
        }
        else
        {
            count    = counts[5][kind];
            sizes[0] = (uint8_t)((number - 244U) / 3U);
            sizes[1] = (uint8_t)((number - 244U) % 3U);
            sizes[2] = 0U;
            sizes[3] = 0U;
        }
    }

    for (part = 0U; part < 4U; part++)
    {
        for (i = 0U; i < count[part]; i++)
        {
            /* The highest of the four bits is for the lowest bands. */
            if ((same & (8U >> part)) == 0U)
            {
                scales[at] = (uint8_t)mp3_bits_get(bits, sizes[part]);
            }

            limits[at] = 7U;
            if (decoder->frame.version != MP3_VERSION_1)
            {
                limits[at] = (sizes[part] == 0U) ? 255U : (uint8_t)((1U << sizes[part]) - 1U);
            }
            at++;
        }
    }

    /* The highest band has none. */
    memset(&scales[at], 0, MP3_SCALES - at);

    return raised;
}

/*****************************************************************************************************/
/**
 * @brief Take one Huffman code.
 *
 * @param[in,out] bits   The data.
 * @param[in]     table  Which table it is of.
 * @return Its value.
 */
static uint32_t mp3_huffman_get(mp3_bits_t *bits, const mp3_huffman_t *table)
{
    const uint16_t *codes = &mp3_codes[table->start];
    uint32_t       count  = table->bits;
    uint32_t       entry  = codes[mp3_bits_peek(bits) >> (32U - count)];

    while ((entry & 0x8000U) != 0U)
    {
        bits->position += count;
        count           = (entry >> 12U) & 7U;
        entry           = codes[(entry & 0xFFFU) + (mp3_bits_peek(bits) >> (32U - count))];
    }

    bits->position += entry >> 8U;

    return entry & 0xFFU;
}

/*****************************************************************************************************/
/**
 * @brief Read the next two lines.
 *
 * @param[in,out] pairs  Where in the granule they are.
 * @param[out]    x      The first one.
 * @param[out]    y      The second one.
 * @return true, or false when all others are zero.
 */
static bool mp3_pair_read(mp3_pairs_t *pairs, int32_t *x, int32_t *y)
{
    const mp3_side_t    *side = pairs->side;
    const mp3_huffman_t *table;
    uint32_t            value;
    bool                more  = true;

    *x = 0;
    *y = 0;

    if (pairs->line < (2U * (uint32_t)side->pairs))
    {
        table = &mp3_huffman[side->tables[(pairs->line < side->regions[0]) ? 0U :
                                          ((pairs->line < side->regions[1]) ? 1U : 2U)]];
        more  = (pairs->bits.position < pairs->end);
        if (more && (table->bits != 0U))
        {
            value = mp3_huffman_get(&pairs->bits, table);
            *x    = mp3_value_read(&pairs->bits, value >> 4U, table->more);
            *y    = mp3_value_read(&pairs->bits, value & 15U, table->more);
        }
    }
    else if (pairs->halves != 0U)
    {
        pairs->halves = 0U;
        *x            = pairs->next[0];
        *y            = pairs->next[1];
    }
    else
    {
        /* Above the pairs come four lines at a time, of 0 and 1 only. They have no count:
           they end with the data. One that ends behind it was only what filled it up. */
        more = (pairs->bits.position < pairs->end);
        if (more)
        {
            value = side->flat ? (15U - mp3_bits_get(&pairs->bits, 4U))
                               : mp3_huffman_get(&pairs->bits, &mp3_huffman[32]);
            *x             = mp3_value_read(&pairs->bits, (value >> 3U) & 1U, 0U);
            *y             = mp3_value_read(&pairs->bits, (value >> 2U) & 1U, 0U);
            pairs->next[0] = mp3_value_read(&pairs->bits, (value >> 1U) & 1U, 0U);
            pairs->next[1] = mp3_value_read(&pairs->bits, value & 1U, 0U);
            pairs->halves  = 1U;
            more           = (pairs->bits.position <= pairs->end);
        }
    }

    pairs->line += 2U;

    return more;
}

/*****************************************************************************************************/
/**
 * @brief Read what follows the code of a value: more bits of a large one, and the sign.
 *
 * @param[in,out] bits   The data.
 * @param[in]     value  What the code says, 0 to 15.
 * @param[in]     more   How many bits are added to 15. 0 when 15 is just 15.
 * @return The value with its sign.
 */
static int32_t mp3_value_read(mp3_bits_t *bits, uint32_t value, uint32_t more)
{
    uint32_t size = value;
    int32_t  line = 0;

    if (value != 0U)
    {
        if (value == 15U)
        {
            size += mp3_bits_get(bits, more);
        }
        line = (mp3_bits_get(bits, 1U) != 0U) ? -(int32_t)size : (int32_t)size;
    }

    return line;
}

/*****************************************************************************************************/
/**
 * @brief Turn a value into a line: value^(4/3) x 2^(gain/4).
 *
 * @param[in] value  Up to 8206, with its sign.
 * @param[in] gain   In quarters of a power of 2.
 * @return The line in units of 2^-24, at most 2.
 */
static int32_t mp3_line_scale(int32_t value, int32_t gain)
{
    uint32_t size  = (uint32_t)((value < 0) ? -value : value);
    uint32_t steps = (uint32_t)(gain + MP3_GAIN_BASE);
    uint32_t shift = (27U + (MP3_GAIN_BASE / 4U)) - (steps / 4U);
    int32_t  power;
    int32_t  part;
    int32_t  bend;
    int64_t  line;

    if (size < 128U)
    {
        power = mp3_powers[size];
    }
    else
    {
        /* n^(4/3) is 16 x (n/8)^(4/3). So bring it down to where the table is, and draw a
           curve through three of its points. These are rare. */
        if (size >= 1024U)
        {
            shift -= 8U;
        }
        else
        {
            shift -= 4U;
            size <<= 3U;
        }
        part  = (int32_t)(size % 64U);
        size /= 64U;
        power = mp3_powers[size + 1U] - mp3_powers[size];
        bend  = (mp3_powers[size + 2U] - mp3_powers[size + 1U]) - power;
        power = mp3_powers[size] + ((power * part) / 64) +
                ((bend * ((part * (part - 64)) / 2)) / 4096);
    }

    line = 0;
    if (shift < 63U)
    {
        line = ((int64_t)power * mp3_quarters[steps % 4U]) + ((int64_t)1 << (shift - 1U));
        line = line >> shift;
        line = (line < MP3_LINE_MAX) ? line : MP3_LINE_MAX;
    }

    return (value < 0) ? -(int32_t)line : (int32_t)line;
}

/*****************************************************************************************************/
/**
 * @brief Read the lines of one granule of one channel.
 *
 * @param[in,out] decoder  The decoder.
 * @param[in]     channel  Which one.
 * @param[out]    limits   Those of the scale factors.
 * @return How many lines there are. The others are zero.
 */
static size_t mp3_lines_read(mp3_decoder_t *decoder, uint8_t channel, uint8_t *limits)
{
    const mp3_side_t *side   = &decoder->side[decoder->granule][channel];
    int32_t          *lines  = decoder->lines[channel];
    size_t           last    = decoder->position + side->bits;
    mp3_pairs_t      pairs   = {{decoder->main, decoder->position}, last, side, 0U, 0U, {0, 0}};
    mp3_run_t        run     = {0};
    size_t           end     = 0U;
    size_t           at;
    int32_t          gain;
    int32_t          x;
    int32_t          y;
    uint32_t         i;
    bool             raised;
    bool             more;

    memset(lines, 0, sizeof(decoder->lines[channel]));

    /* What says to read on behind the data is broken. */
    more = decoder->whole && (last <= (decoder->main_len * 8U));
    if (more)
    {
        raised = mp3_scales_read(decoder, channel, &pairs.bits, limits);

        while (more && mp3_run_next(&run, side, decoder->frame.row))
        {
            /* Middle and side are both 1/sqrt(2) of what they add up to. */
            gain = (int32_t)side->gain - 210 - ((decoder->frame.ms && !decoder->frame.is) ? 2 : 0);
            gain -= (int32_t)((decoder->scales[channel][run.index] +
                               ((raised && (run.step == 1U)) ? mp3_raise[run.index] : 0U))
                              << (side->coarse ? 2U : 1U));
            gain -= (run.step == 3U) ? (8 * (int32_t)side->gains[run.window]) : 0;

            for (i = 0U; more && (i < run.width); i += 2U)
            {
                more = mp3_pair_read(&pairs, &x, &y);
                if (more && ((x != 0) || (y != 0)))
                {
                    at        = run.start + (i * run.step);
                    lines[at] = mp3_line_scale(x, gain);
                    at       += run.step;
                    lines[at] = mp3_line_scale(y, gain);
                    end       = (at < end) ? end : (at + 1U);
                }
            }
        }
    }

    decoder->position = last;

    return end;
}

/*****************************************************************************************************/
/**
 * @brief Make left and right of joint stereo: middle and side, or one channel and its directions.
 *
 * @param[in,out] decoder  The decoder, with the lines of both channels.
 * @param[in,out] ends     How many lines each one has.
 * @param[in]     limits   Of the scale factors of the right one.
 */
static void mp3_stereo(mp3_decoder_t *decoder, size_t *ends, const uint8_t *limits)
{
    const mp3_frame_t *frame    = &decoder->frame;
    const mp3_side_t  *side     = &decoder->side[decoder->granule][1];
    const uint8_t     *scales   = decoder->scales[1];
    int32_t           *left     = decoder->lines[0];
    int32_t           *right    = decoder->lines[1];
    mp3_run_t         run      = {0};
    size_t            tops[3]  = {0U, 0U, 0U};
    size_t            below[3] = {0U, 0U, 0U};
    size_t            end      = (ends[0] > ends[1]) ? ends[0] : ends[1];
    size_t            at;
    uint32_t          i;
    uint32_t          index;
    uint32_t          window;
    uint32_t          direction;
    bool              known;

    if (!frame->is)
    {
        for (i = 0U; i < end; i++)
        {
            int32_t middle = left[i];

            left[i]  = middle + right[i];
            right[i] = middle - right[i];
        }
    }
    else
    {
        /* The right channel has directions where it has no lines, from its last one up. For
           each of three short blocks that is another place. */
        for (i = 0U; i < ends[1]; i++)
        {
            if (right[i] != 0)
            {
                tops[(side->block == 2U) ? (i % 3U) : 0U] = i + 1U;
            }
        }

        while (mp3_run_next(&run, side, frame->row))
        {
            index     = run.index;
            window    = (run.step == 1U) ? 0U : run.window;
            direction = scales[index];
            known     = (direction != limits[index]);

            /* The highest band has no scale factor, and goes where the one below it goes. When
               that one has lines on the right, it goes nowhere, and this one is in the middle. */
            if (((uint32_t)run.start + ((uint32_t)run.step * run.width)) >= MP3_LINES)
            {
                index    -= run.step;
                direction = scales[index];
                known     = (direction != limits[index]);
                if (tops[window] > below[window])
                {
                    direction = (frame->version == MP3_VERSION_1) ? 3U : 0U;
                    known     = true;
                }
            }
            below[window] = run.start;

            if (known && (run.start >= tops[window]))
            {
                mp3_direction(decoder, &run, direction);
            }
            else if (frame->ms)
            {
                for (i = 0U; i < run.width; i++)
                {
                    at        = run.start + (i * run.step);
                    left[at]  = mp3_multiply(left[at], MP3_ROOT_HALF);
                    right[at] = mp3_multiply(right[at], MP3_ROOT_HALF);
                    left[at]  = left[at] + right[at];
                    right[at] = left[at] - (2 * right[at]);
                }
            }
            else
            {
                /* Left and right as they are. */
            }
        }
    }

    ends[0] = end;
    ends[1] = end;
}

/*****************************************************************************************************/
/**
 * @brief Share the lines of a band between left and right.
 *
 * @param[in,out] decoder    The decoder. The left channel has the lines.
 * @param[in]     run        Which lines.
 * @param[in]     direction  0 to 6 from right to left, or 0 to 30 in MPEG-2, odd ones to the right.
 */
static void mp3_direction(mp3_decoder_t *decoder, const mp3_run_t *run, uint32_t direction)
{
    int32_t  shares[2] = {INT32_MAX, INT32_MAX};
    uint32_t steps;
    uint32_t i;
    size_t   at;

    if (decoder->frame.version == MP3_VERSION_1)
    {
        shares[0] = mp3_directions[direction % 7U];
        shares[1] = mp3_directions[6U - (direction % 7U)];
    }
    else if (direction != 0U)
    {
        /* One side is as it is, and the other lower, by quarters of a power of 2. */
        steps = ((direction + 1U) / 2U) << (decoder->side[decoder->granule][1].scale & 1U);
        shares[((direction % 2U) != 0U) ? 0U : 1U] =
            mp3_quarters[(4U - (steps % 4U)) % 4U] >> (((steps + 3U) / 4U) - 1U);
    }
    else
    {
        /* Both the same. */
    }

    for (i = 0U; i < run->width; i++)
    {
        at                    = run->start + (i * run->step);
        decoder->lines[1][at] = mp3_multiply(decoder->lines[0][at], shares[1]);
        decoder->lines[0][at] = mp3_multiply(decoder->lines[0][at], shares[0]);
    }
}

/*****************************************************************************************************/
/**
 * @brief Turn the lines of a channel into its 32 bands over time.
 *
 * @param[in,out] lines    18 lines of each band, and then 18 samples of it.
 * @param[in,out] overlap  The second half of the granule before, and then of this one.
 * @param[in]     side     What the granule is.
 * @param[in]     end      How many lines there are.
 */
static void mp3_bands(int32_t *lines, int32_t *overlap, const mp3_side_t *side, size_t end)
{
    size_t  crossings = (side->block != 2U) ? (MP3_BANDS - 1U) : (side->mixed ? 1U : 0U);
    size_t  count     = (end + (MP3_SLOTS - 1U)) / MP3_SLOTS;
    size_t  band;
    size_t  i;
    int32_t low;
    int32_t high;

    /* The filters of two neighbours overlap, and what is of both was split between them. */
    for (band = 1U; (band <= crossings) && (band <= count); band++)
    {
        for (i = 0U; i < 8U; i++)
        {
            low  = lines[(band * MP3_SLOTS) - 1U - i];
            high = lines[(band * MP3_SLOTS) + i];

            lines[(band * MP3_SLOTS) - 1U - i] = mp3_multiply(low, mp3_alias[i]) +
                                                 mp3_multiply(high, mp3_alias[8U + i]);
            lines[(band * MP3_SLOTS) + i]      = mp3_multiply(high, mp3_alias[i]) -
                                                 mp3_multiply(low, mp3_alias[8U + i]);
        }
    }

    /* That may have put something in one band more. */
    for (band = 0U; band < MP3_BANDS; band++)
    {
        if (band > count)
        {
            memcpy(&lines[band * MP3_SLOTS], &overlap[band * MP3_SLOTS],
                   MP3_SLOTS * sizeof(*lines));
            memset(&overlap[band * MP3_SLOTS], 0, MP3_SLOTS * sizeof(*overlap));
        }
        else if ((side->block == 2U) && (!side->mixed || (band >= 2U)))
        {
            mp3_short_block(&lines[band * MP3_SLOTS], &overlap[band * MP3_SLOTS]);
        }
        else
        {
            mp3_long_block(&lines[band * MP3_SLOTS], &overlap[band * MP3_SLOTS],
                           &mp3_blocks[36U * (side->mixed ? 0U : side->block)]);
        }

        /* Every other band comes out of its filter upside down. */
        for (i = 1U; ((band % 2U) != 0U) && (i < MP3_SLOTS); i += 2U)
        {
            lines[(band * MP3_SLOTS) + i] = -lines[(band * MP3_SLOTS) + i];
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief Turn 18 lines into 36 samples, and add the first half to what the granule before left.
 *
 * @param[in,out] lines    The lines, and then the samples.
 * @param[in,out] overlap  What the granule before left, and then the second half.
 * @param[in]     window   Of the kind of block.
 */
MP3_FAST
static void mp3_long_block(int32_t *lines, int32_t *overlap, const int32_t *window)
{
    const int32_t *cosine = mp3_cos36;
    int32_t       wave[2U * MP3_SLOTS];
    int64_t       sum;
    uint32_t      i;
    uint32_t      k;

    /* Each half mirrors itself, the first one with the sign turned. */
    for (i = 0U; i < MP3_SLOTS; i++)
    {
        sum = 0;
        for (k = 0U; k < MP3_SLOTS; k++)
        {
            sum += (int64_t)lines[k] * *cosine;
            cosine++;
        }

        if (i < 9U)
        {
            wave[i]       = (int32_t)(sum >> 31U);
            wave[17U - i] = -wave[i];
        }
        else
        {
            wave[9U + i]  = (int32_t)(sum >> 31U);
            wave[44U - i] = wave[9U + i];
        }
    }

    for (i = 0U; i < MP3_SLOTS; i++)
    {
        lines[i]   = mp3_add(mp3_multiply(wave[i], window[i]), overlap[i]);
        overlap[i] = mp3_multiply(wave[MP3_SLOTS + i], window[MP3_SLOTS + i]);
    }
}

/*****************************************************************************************************/
/**
 * @brief The same for three short blocks of 6 lines, which take turns, and of 12 samples each.
 *
 * @param[in,out] lines    The lines, and then the samples.
 * @param[in,out] overlap  What the granule before left, and then the second half.
 */
MP3_FAST
static void mp3_short_block(int32_t *lines, int32_t *overlap)
{
    const int32_t *window = &mp3_blocks[36U * 2U];
    const int32_t *cosine;
    int32_t       wave[2U * MP3_SLOTS] = {0};
    int32_t       *at;
    int32_t       value;
    int64_t       sum;
    uint32_t      block;
    uint32_t      i;
    uint32_t      k;

    /* They begin 6 samples apart, in the middle of the 36, and overlap each other. */
    for (block = 0U; block < 3U; block++)
    {
        cosine = mp3_cos12;
        at     = &wave[6U + (6U * block)];
        for (i = 0U; i < 6U; i++)
        {
            sum = 0;
            for (k = 0U; k < 6U; k++)
            {
                sum += (int64_t)lines[block + (3U * k)] * *cosine;
                cosine++;
            }
            value = (int32_t)(sum >> 31U);

            if (i < 3U)
            {
                at[i]      += mp3_multiply(value, window[i]);
                at[5U - i] -= mp3_multiply(value, window[5U - i]);
            }
            else
            {
                at[3U + i]  += mp3_multiply(value, window[3U + i]);
                at[14U - i] += mp3_multiply(value, window[14U - i]);
            }
        }
    }

    for (i = 0U; i < MP3_SLOTS; i++)
    {
        lines[i]   = mp3_add(wave[i], overlap[i]);
        overlap[i] = wave[MP3_SLOTS + i];
    }
}

/*****************************************************************************************************/
/**
 * @brief Put the 32 bands of a channel together: 18 times 32 samples.
 *
 * @param[in,out] decoder  The decoder, with 18 samples of each band.
 * @param[in]     channel  Which one.
 * @param[in,out] sound    Volume and equalizer.
 * @param[out]    samples  Of all channels, by turns.
 */
static void mp3_synthesis(mp3_decoder_t *decoder, uint8_t channel, mp3_sound_t *sound,
                          mp3_sample_t *samples)
{
    int32_t  (*history)[MP3_BANDS] = decoder->history[channel];
    size_t   stride                = decoder->frame.channels;
    uint32_t newest                = decoder->newest;
    int32_t  step[MP3_BANDS];
    uint32_t slot;
    uint32_t band;

    for (slot = 0U; slot < MP3_SLOTS; slot++)
    {
        for (band = 0U; band < MP3_BANDS; band++)
        {
            step[band] = decoder->lines[channel][(band * MP3_SLOTS) + slot];
        }

        newest = (newest - 1U) & 15U;
        mp3_dct32(history[newest], step);
        mp3_window_step(history, newest, step);
        mp3_sound_apply(sound, channel, slot * MP3_BANDS, step,
                        &samples[(slot * MP3_BANDS * stride) + channel], stride);
    }
}

/*****************************************************************************************************/
/**
 * @brief 32 cosine sums over 32 values.
 *
 * @param[out]    sums    Sum k is that of value n x cos((2n + 1) k pi / 64).
 * @param[in,out] values  The values. They do not stay.
 */
MP3_FAST
static void mp3_dct32(int32_t *sums, int32_t *values)
{
    const int32_t *cosine = mp3_cos32;
    int32_t       differences[MP3_BANDS / 2U];
    int64_t       sum;
    uint32_t      half;
    uint32_t      i;
    uint32_t      k;

    /* The odd sums need only the differences of first and last, second and last but one.
       The even ones need what those add up to, and are a sum half as long: the same again. */
    for (half = MP3_BANDS / 2U; half > 0U; half /= 2U)
    {
        for (i = 0U; i < half; i++)
        {
            differences[i] = values[i] - values[(2U * half) - 1U - i];
            values[i]      = values[i] + values[(2U * half) - 1U - i];
        }

        for (k = 0U; k < half; k++)
        {
            sum = 0;
            for (i = 0U; i < half; i++)
            {
                sum += (int64_t)differences[i] * *cosine;
                cosine++;
            }
            sums[((2U * k) + 1U) * (MP3_BANDS / (2U * half))] = (int32_t)(sum >> 31U);
        }
    }

    sums[0] = values[0];
}

/*****************************************************************************************************/
/**
 * @brief Make 32 samples of the last 16 steps.
 *
 * @param[in]  history  The steps.
 * @param[in]  newest   The last one.
 * @param[out] samples  The samples, in units of 2^-24.
 */
MP3_FAST
static void mp3_window_step(int32_t (*history)[MP3_BANDS], uint32_t newest, int32_t *samples)
{
    const int32_t *window = mp3_window;
    int64_t       up;
    int64_t       down;
    int32_t       even;
    int32_t       odd;
    uint32_t      i;
    uint32_t      n;

    /* Sample i and sample 32 - i are of the same 16 numbers, and of the same part of the
       window, once forwards and once backwards. The steps take turns: one gives the number
       above the middle, the next the one below. */
    for (i = 0U; i <= (MP3_BANDS / 2U); i++)
    {
        up   = 0;
        down = 0;
        for (n = 0U; n < 16U; n += 2U)
        {
            even  = (i < 16U) ? history[(newest + n) & 15U][16U + i] : 0;
            odd   = history[(newest + n + 1U) & 15U][16U - i];
            up   += (int64_t)even * window[n];
            up   += (int64_t)odd * window[n + 1U];
            down += (int64_t)odd * window[14U - n];
            down += (int64_t)even * -window[15U - n];
        }
        window += 16;

        samples[i] = mp3_sample(up);
        if ((i != 0U) && (i < 16U))
        {
            samples[MP3_BANDS - i] = mp3_sample(down);
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief Round a sum of the synthesis to a sample. Sound stays below 2: only a broken file is cut.
 *
 * @param[in] sum  In units of 2^-40.
 * @return The sample in units of 2^-24, from -4 to 4.
 */
static int32_t mp3_sample(int64_t sum)
{
    int64_t sample = (sum + ((int64_t)1 << 15U)) >> 16U;

    sample = (sample > (2 * MP3_LINE_MAX)) ? (2 * MP3_LINE_MAX) : sample;
    sample = (sample < (-2 * MP3_LINE_MAX)) ? (-2 * MP3_LINE_MAX) : sample;

    return (int32_t)sample;
}

/*****************************************************************************************************/
/**
 * @brief Add the two halves of a sample of a band. Sound never comes near 2, but a broken file may,
 *        and nothing behind this may overflow.
 *
 * @param[in] one    In units of 2^-24.
 * @param[in] other  The other one.
 * @return The sum, from -2 to 2.
 */
static int32_t mp3_add(int32_t one, int32_t other)
{
    int64_t sum = (int64_t)one + other;

    sum = (sum > MP3_LINE_MAX) ? MP3_LINE_MAX : sum;
    sum = (sum < -MP3_LINE_MAX) ? -MP3_LINE_MAX : sum;

    return (int32_t)sum;
}
