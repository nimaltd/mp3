/**
 * @file        mp3_quantizer.c
 * @brief       Chooses how exact each line of an MP3 is, and writes them: the heart of the encoder.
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
#include "main.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* Energies are kept as powers of 2, in steps of 1/256. This is the one of the loudest sine. */
#define MP3_LOUDEST             (48 * 256)

/* Noise is not heard when it is this far below the sound in its band: 28 dB in the lowest one, and
   1.1 dB less in each one above. In short blocks it is heard 12 dB further down, as some of it
   comes before the sound. */
#define MP3_RATIO               2381
#define MP3_RATIO_LESS          95
#define MP3_RATIO_SHORT         1024

/* A tone hides less than a hiss does. The square of the sum of its lines is less for the same
   energy, and by so much the noise goes down, up to 12 dB. This is what a hiss has: pi/2. */
#define MP3_HISS                167
#define MP3_TONE_MAX            1000

/* A sound hides noise in the next band above it as well, 15 dB less of it, and in the one below it
   30 dB less. */
#define MP3_SPREAD_UP           1275
#define MP3_SPREAD_DOWN         2551

/* What a sound may hide can only double from one granule to the next, or the noise would come
   before the sound. But it is never taken down by more than 20 dB. */
#define MP3_RISE                256
#define MP3_RISE_LEAST          1701

/* The noise of a line is 4/27 x its root x step^(3/2), with the 2^28 that line and root have on top
   of each other. Turned round, it says what step makes a noise. */
#define MP3_NOISE               (705 - (28 * 256))

/* A line takes half a bit for every power of 2 its energy is above the noise, and this much more:
   the sign and what is lost to whole numbers. In 1/256 bits. */
#define MP3_LINE_BITS           160

/* When there are bits to spare, all noise goes down by up to 15 dB more. */
#define MP3_FINER_MAX           1275

/* No step at all: the lines of this band are not heard, and are not written. */
#define MP3_MASKED              INT32_MAX

/* Scale factors go up to this, in the lower half of the bands and in the upper one. */
#define MP3_SCALE_MAX           15
#define MP3_SCALE_MAX_UPPER     7

/* The largest number a frame can say for the bits of a granule, and for a line. */
#define MP3_PART_MAX            4095U
#define MP3_VALUE_MAX           8206U

/* Put on a value that is below 0. */
#define MP3_MINUS               0x8000U

/* More bits than any granule has: the lines are too large for this gain. */
#define MP3_TOO_MANY            0xFFFFU

/* An old decoder has room for the largest frame there is at 48 kHz, 960 bytes, and no more. What a
   frame takes over from the one before it has to fit in there as well. It is one less here, as the
   next frame may be a byte longer than this one. */
#define MP3_DECODER_ROOM        959U

/* A gain of this is no gain. Middle and side were halved and not divided by the root of 2, and
   that is 2 steps of it. */
#define MP3_GAIN_ONE            210
#define MP3_GAIN_MS             2
#define MP3_GAIN_MAX            255

/* The gain may be this far below what the noise asks for. Nobody hears more than that. */
#define MP3_GAIN_BELOW          8

/* A value is rounded up from 0.5946 on: there are more small lines than large ones between two
   whole numbers. 0.4054 x 2^32. */
#define MP3_ROUND               1741180000U

/*
 * ****************************************************************************************************
 * Constants
 * ****************************************************************************************************
*/

/* Numbers in a row of each Huffman table. Those from 16 on have 16 as well. */
static const uint8_t mp3_rows[16] =
{
    0U, 2U, 3U, 3U, 0U, 4U, 4U, 6U, 6U, 6U, 8U, 8U, 8U, 16U, 0U, 16U,
};

/* Scale factors come in four parts with a size each: of a long block, and of three short ones. */
static const uint8_t mp3_scale_counts[2][4] = {{6U, 5U, 5U, 5U}, {9U, 9U, 9U, 9U}};

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static void     mp3_measure(mp3_encoder_t *encoder);
static void     mp3_mask(mp3_encoder_t *encoder, uint8_t channel);
static bool     mp3_middle_worth(const mp3_encoder_t *encoder, int16_t (*middles)[MP3_SCALES]);
static void     mp3_middle_take(mp3_encoder_t *encoder, int16_t (*middles)[MP3_SCALES]);
static void     mp3_powers_take(mp3_encoder_t *encoder, uint8_t channel);
static uint32_t mp3_need(const mp3_shape_t *shape);
static uint32_t mp3_share(mp3_encoder_t *encoder, uint32_t need);
static void     mp3_steps_choose(mp3_shape_t *shape, uint32_t limit, int32_t *steps);
static int32_t  mp3_gains_choose(mp3_side_t *side, const int32_t *steps, int32_t *tops);
static void     mp3_scales_choose(mp3_encoder_t *encoder, mp3_side_t *side, const int32_t *steps,
                                  const int32_t *tops);
static uint32_t mp3_scales_size(mp3_encoder_t *encoder, mp3_side_t *side);
static void     mp3_gain_search(mp3_encoder_t *encoder, uint8_t channel, uint32_t limit,
                                int32_t wanted);
static uint32_t mp3_quantize(mp3_encoder_t *encoder, uint8_t channel);
static uint32_t mp3_lines_size(mp3_encoder_t *encoder, mp3_side_t *side, uint32_t end);
static void     mp3_regions_choose(mp3_encoder_t *encoder, mp3_side_t *side);
static uint8_t  mp3_table_choose(const uint16_t *values, uint32_t count, uint32_t *bits);
static uint32_t mp3_table_size(const uint16_t *values, uint32_t count, uint8_t table);
static void     mp3_granule_write(mp3_encoder_t *encoder, uint8_t channel);
static void     mp3_pair_write(mp3_writer_t *writer, const uint16_t *values, uint8_t table);
static void     mp3_sign_write(mp3_writer_t *writer, uint16_t value);
static uint32_t mp3_log2(uint64_t value);
static uint32_t mp3_power_of_2(int32_t log);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Choose how exact the lines of a granule are, and write them.
 *
 * @param[in,out] encoder  The encoder, with the lines in its older bands.
 */
void mp3_quantizer_granule(mp3_encoder_t *encoder)
{
    mp3_side_t *side = encoder->side[encoder->granule];
    uint32_t   all   = 0U;
    uint32_t   needs[2];
    int32_t    steps[MP3_SCALES];
    int32_t    tops[3];
    uint32_t   bits;
    uint32_t   limit;
    int32_t    gain;
    uint8_t    channel;

    mp3_measure(encoder);
    for (channel = 0U; channel < encoder->frame.channels; channel++)
    {
        mp3_powers_take(encoder, channel);
        needs[channel] = mp3_need(&encoder->shapes[channel]);
        all           += needs[channel];
    }

    /* The second channel gets what the first one leaves. */
    bits = mp3_share(encoder, all);
    for (channel = 0U; channel < encoder->frame.channels; channel++)
    {
        limit = bits;
        if ((channel + 1U) < encoder->frame.channels)
        {
            limit = (all == 0U) ? 0U : (uint32_t)(((uint64_t)bits * needs[channel]) / all);
        }
        limit = (limit < MP3_PART_MAX) ? limit : MP3_PART_MAX;

        mp3_steps_choose(&encoder->shapes[channel], limit, steps);
        gain = mp3_gains_choose(&side[channel], steps, tops);
        mp3_scales_choose(encoder, &side[channel], steps, tops);
        mp3_gain_search(encoder, channel, limit, gain);
        mp3_granule_write(encoder, channel);

        bits -= (bits < side[channel].bits) ? bits : side[channel].bits;
    }
}

/*****************************************************************************************************/
/**
 * @brief Say how many bytes this frame may leave to the next one.
 *
 * @param[in] encoder  The encoder.
 * @return The bytes.
 */
uint32_t mp3_spare_max(const mp3_encoder_t *encoder)
{
    const mp3_frame_t *frame = &encoder->frame;
    uint32_t          most   = (frame->version == MP3_VERSION_1) ? MP3_BACK_MAX : 255U;
    uint32_t          own    = frame->size - encoder->writer.gap_len;
    uint32_t          left   = (frame->size < MP3_DECODER_ROOM) ? (MP3_DECODER_ROOM - frame->size)
                                                                : 0U;

    /* The header says how far back the data begins, in 9 or 8 bits. And it begins in the frame
       before at most, so that no more than one is kept here. */
    most = (most < own) ? most : own;

    return (most < left) ? most : left;
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Find out how loud each band is, what noise it hides, and whether left and right are
 *        written as middle and side.
 *
 * @param[in,out] encoder  The encoder.
 */
static void mp3_measure(mp3_encoder_t *encoder)
{
    const mp3_side_t *side  = encoder->side[encoder->granule];
    const int32_t    *left  = encoder->bands[encoder->newer ^ 1U][0];
    const int32_t    *right = encoder->bands[encoder->newer ^ 1U][encoder->frame.channels - 1U];
    mp3_shape_t      *shapes = encoder->shapes;
    mp3_run_t        run    = {0};
    int16_t          middles[2][MP3_SCALES] = {{0}};
    uint64_t         sums[2];
    uint64_t         sizes[2];
    int64_t          cross;
    int32_t          tone;
    uint32_t         at;
    uint32_t         i;
    uint8_t          channel;

    /* A long block has fewer scale factors than short ones. The rest stays at 0, and wants
       nothing. */
    (void)memset(shapes, 0, sizeof(encoder->shapes));

    while (mp3_run_next(&run, side, encoder->frame.row))
    {
        sums[0]  = 0U;
        sums[1]  = 0U;
        sizes[0] = 0U;
        sizes[1] = 0U;
        cross    = 0;
        at       = run.start;
        for (i = 0U; i < run.width; i++)
        {
            sums[0]  += (uint64_t)((int64_t)left[at] * left[at]);
            sums[1]  += (uint64_t)((int64_t)right[at] * right[at]);
            sizes[0] += (uint32_t)((left[at] < 0) ? -left[at] : left[at]);
            sizes[1] += (uint32_t)((right[at] < 0) ? -right[at] : right[at]);
            cross    += (int64_t)left[at] * right[at];
            at       += run.step;
        }

        for (channel = 0U; channel < 2U; channel++)
        {
            /* The mask begins as what a tone in this band takes off it. */
            tone = (int32_t)(mp3_log2(sums[channel]) + mp3_log2(run.width)) -
                   (int32_t)(2U * mp3_log2(sizes[channel])) - MP3_HISS;
            tone = (tone > 0) ? tone : 0;
            tone = (tone < MP3_TONE_MAX) ? tone : MP3_TONE_MAX;

            shapes[channel].mask[run.index]   = (int16_t)-tone;
            shapes[channel].energy[run.index] = (int16_t)mp3_log2(sums[channel]);
        }

        /* (l + r)^2 is l^2 + r^2 + 2lr, so the energies of middle and side need no second look at
           the lines. */
        sums[0]               = (sums[0] + sums[1]) / 2U;
        middles[0][run.index] = (int16_t)mp3_log2((uint64_t)((int64_t)sums[0] + cross));
        middles[1][run.index] = (int16_t)mp3_log2((uint64_t)((int64_t)sums[0] - cross));
    }

    mp3_mask(encoder, 0U);
    if (encoder->frame.channels == 2U)
    {
        mp3_mask(encoder, 1U);

        /* A frame has one or the other, and its first granule decides. */
        if (encoder->granule == 0U)
        {
            encoder->frame.ms = mp3_middle_worth(encoder, middles);
        }
        if (encoder->frame.ms)
        {
            mp3_middle_take(encoder, middles);
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief Find out what noise is not heard in each band of a channel.
 *
 * @param[in,out] encoder  The encoder, with energies and tones of the channel.
 * @param[in]     channel  The channel.
 */
static void mp3_mask(mp3_encoder_t *encoder, uint8_t channel)
{
    const int16_t *energy = encoder->shapes[channel].energy;
    int16_t       *mask   = encoder->shapes[channel].mask;
    int16_t       *before = encoder->masks[channel];
    bool          is_long = (encoder->block != 2U);
    const uint8_t *quiet  = is_long ? mp3_long_quiet[encoder->frame.row]
                                    : mp3_short_quiet[encoder->frame.row];
    uint32_t      step    = is_long ? 1U : 3U;
    uint32_t      count   = is_long ? 22U : 39U;
    int32_t       noise;
    int32_t       limit;
    uint32_t      i;

    /* What the band hides itself, and what the louder ones beside it hide in it. The three short
       blocks are each on their own. */
    for (i = 0U; i < count; i++)
    {
        /* 13 short bands are as wide as 22 long ones. */
        noise = energy[i] + mask[i] - MP3_RATIO +
                (is_long ? (MP3_RATIO_LESS * (int32_t)i)
                         : (((MP3_RATIO_LESS * 5 * (int32_t)i) / 9) - MP3_RATIO_SHORT));
        if (i >= step)
        {
            limit = mask[i - step] - MP3_SPREAD_UP;
            noise = (noise > limit) ? noise : limit;
        }
        mask[i] = (int16_t)noise;
    }
    for (i = count - step; i > 0U; i--)
    {
        limit = mask[i - 1U + step] - MP3_SPREAD_DOWN;
        if (mask[i - 1U] < limit)
        {
            mask[i - 1U] = (int16_t)limit;
        }
    }

    for (i = 0U; i < count; i++)
    {
        /* And what is too soft for any ear. */
        noise = mask[i];
        limit = MP3_LOUDEST - (64 * (int32_t)quiet[i / step]);
        noise = (noise > limit) ? noise : limit;

        if (is_long)
        {
            limit     = before[i] + MP3_RISE;
            before[i] = (int16_t)noise;
            limit     = (limit > (noise - MP3_RISE_LEAST)) ? limit : (noise - MP3_RISE_LEAST);
            noise     = (noise < limit) ? noise : limit;
        }
        else if (i < 22U)
        {
            /* Short blocks say nothing of the long ones behind them. */
            before[i] = INT16_MAX;
        }
        else
        {
            /* There are 22 long bands. */
        }
        mask[i] = (int16_t)noise;
    }
}

/*****************************************************************************************************/
/**
 * @brief Say whether middle and side take fewer bits than left and right.
 *
 * @param[in] encoder  The encoder, with energies and masks of left and right.
 * @param[in] middles  The energies of middle and side.
 * @return true when they do.
 */
static bool mp3_middle_worth(const mp3_encoder_t *encoder, int16_t (*middles)[MP3_SCALES])
{
    const mp3_shape_t *shapes = encoder->shapes;
    mp3_run_t         run     = {0};
    int32_t           less    = 0;
    int32_t           mask;
    int32_t           ratio;
    uint8_t           channel;

    while (mp3_run_next(&run, encoder->side[encoder->granule], encoder->frame.row))
    {
        /* Noise in the middle or in the side is heard left and right, so neither may have more than
           the more sensitive of the two hides. */
        mask = (shapes[0].mask[run.index] < shapes[1].mask[run.index]) ? shapes[0].mask[run.index]
                                                                      : shapes[1].mask[run.index];
        for (channel = 0U; channel < 2U; channel++)
        {
            ratio = shapes[channel].energy[run.index] - shapes[channel].mask[run.index];
            less += (ratio > 0) ? (ratio * run.width) : 0;
            ratio = middles[channel][run.index] - mask;
            less -= (ratio > 0) ? (ratio * run.width) : 0;
        }
    }

    return less > 0;
}

/*****************************************************************************************************/
/**
 * @brief Turn left and right into the halves of middle and side.
 *
 * @param[in,out] encoder  The encoder, with energies and masks of left and right.
 * @param[in]     middles  The energies of middle and side.
 */
static void mp3_middle_take(mp3_encoder_t *encoder, int16_t (*middles)[MP3_SCALES])
{
    mp3_shape_t *shapes = encoder->shapes;
    int32_t     *left   = encoder->bands[encoder->newer ^ 1U][0];
    int32_t     *right  = encoder->bands[encoder->newer ^ 1U][1];
    int32_t     sum;
    int16_t     mask;
    uint32_t    i;

    for (i = 0U; i < encoder->top; i++)
    {
        sum      = left[i] + right[i];
        right[i] = (left[i] - right[i]) / 2;
        left[i]  = sum / 2;
    }

    /* A half in place of 1/sqrt(2) is half the energy, for the noise as well. */
    for (i = 0U; i < MP3_SCALES; i++)
    {
        mask = (shapes[0].mask[i] < shapes[1].mask[i]) ? shapes[0].mask[i] : shapes[1].mask[i];

        shapes[0].mask[i]   = (int16_t)(mask - 256);
        shapes[1].mask[i]   = (int16_t)(mask - 256);
        shapes[0].energy[i] = (int16_t)(middles[0][i] - 256);
        shapes[1].energy[i] = (int16_t)(middles[1][i] - 256);
    }
}

/*****************************************************************************************************/
/**
 * @brief Take every line to the power 3/4, as an MP3 stores them, and add up their roots.
 *
 * @param[in,out] encoder  The encoder. Its lines are in units of 2^-30 then, with the sign in the
 *                         highest bit.
 * @param[in]     channel  The channel.
 */
MP3_FAST
static void mp3_powers_take(mp3_encoder_t *encoder, uint8_t channel)
{
    const mp3_side_t *side  = &encoder->side[encoder->granule][channel];
    int32_t          *lines = encoder->bands[encoder->newer ^ 1U][channel];
    mp3_shape_t      *shape = &encoder->shapes[channel];
    mp3_run_t        run    = {0};
    uint32_t         roots;
    uint32_t         size;
    uint32_t         power;
    uint32_t         place;
    uint32_t         part;
    uint32_t         at;
    uint32_t         i;

    while (mp3_run_next(&run, side, encoder->frame.row))
    {
        roots = 0U;
        at    = run.start;
        for (i = 0U; i < run.width; i++)
        {
            size = (uint32_t)((lines[at] < 0) ? -lines[at] : lines[at]);
            if (size != 0U)
            {
                /* 2^place x a part from 1 to 2. The table has 64 steps for that, and between two of
                   them it is a straight line. */
                place = 31U - __CLZ(size);
                size  = (size << (31U - place)) & 0x7FFFFFFFU;
                part  = size >> 25U;
                power = mp3_three_quarters[part];
                power += ((mp3_three_quarters[part + 1U] - power) * ((size >> 17U) & 255U)) >> 8U;
                roots += (uint32_t)mp3_roots[((place & 1U) * 64U) + part] << (place / 2U) >> 6U;

                /* And 2^(3/4 x place), x 2^12. */
                size  = 3U * place;
                power = (uint32_t)(((uint64_t)power * (uint32_t)mp3_quarters[size & 3U]) >> 30U);
                power = power >> (18U - (size / 4U));
                power |= (lines[at] < 0) ? 0x80000000U : 0U;
                lines[at] = (int32_t)power;
            }
            at += run.step;
        }

        /* The roots of many lines alike are a large sum, those of a single one a small sum, for the
           same energy. So they tell how many lines there are to write. */
        shape->roots[run.index] = (int16_t)mp3_log2(roots);
        shape->lines[run.index] = (roots == 0U) ? 0 : (int16_t)mp3_power_of_2(
            shape->roots[run.index] - (4 * 256) -
            ((shape->energy[run.index] - (int32_t)mp3_log2(run.width)) / 4));
    }
}

/*****************************************************************************************************/
/**
 * @brief Say how many bits a channel wants, to have its noise where nobody hears it.
 *
 * @param[in] shape  What is known of its lines.
 * @return The bits.
 */
static uint32_t mp3_need(const mp3_shape_t *shape)
{
    uint32_t bits = 0U;
    int32_t  ratio;
    uint32_t i;

    for (i = 0U; i < MP3_SCALES; i++)
    {
        ratio = shape->energy[i] - shape->mask[i];
        if (ratio > 0)
        {
            bits += (uint32_t)(shape->lines[i] * ((ratio / 2) + MP3_LINE_BITS));
        }
    }

    return bits >> 12U;
}

/*****************************************************************************************************/
/**
 * @brief Say how many bits this granule gets.
 *
 * @param[in,out] encoder  The encoder.
 * @param[in]     need     Bits both channels want.
 * @return The bits for both.
 */
static uint32_t mp3_share(mp3_encoder_t *encoder, uint32_t need)
{
    const mp3_frame_t *frame = &encoder->frame;
    uint32_t          after  = (frame->samples / MP3_LINES) - 1U - encoder->granule;
    uint32_t          mean   = ((frame->size - encoder->writer.gap_len) * 8U) /
                               (frame->samples / MP3_LINES);
    uint32_t          spare  = mp3_spare_max(encoder) * 8U;
    uint32_t          free   = encoder->writer.room - encoder->writer.bits - (mean * after);
    uint32_t          least  = (free > spare) ? (free - spare) : 0U;
    uint32_t          some;
    uint32_t          bits;
    int32_t           more;

    /* Sounds want more than there is most of the time. Then one that wants twice as much as the
       ones before it gets twice what they got, out of what those left. */
    encoder->need += (((int32_t)need * 256) - encoder->need) / 32;
    if (encoder->need < (int32_t)(mean * 256U))
    {
        encoder->need = (int32_t)(mean * 256U);
    }
    bits = (uint32_t)(((uint64_t)need * mean * 256U) / (uint32_t)encoder->need);

    /* And all of them a little more or less, to have some left and room for more. A sudden sound is
       what they are saved for. */
    more  = (int32_t)free - (int32_t)mean - (int32_t)(spare / 2U);
    more /= ((encoder->block == 2U) && (more > 0)) ? 1 : 8;
    bits  = (uint32_t)((((int32_t)bits + more) > 0) ? ((int32_t)bits + more) : 0);

    /* A plain tone wants next to nothing and is heard the best. It gets three quarters of what
       there is for a granule all the same, and a sudden sound all of it. */
    some = (mean * ((encoder->block == 2U) ? 4U : 3U)) / 4U;
    bits = (bits > some) ? bits : some;

    /* More than what is free cannot be had, and what no frame may leave to the next is used. */
    bits = (bits > least) ? bits : least;

    return (bits < free) ? bits : free;
}

/*****************************************************************************************************/
/**
 * @brief Give each band its noise, and by that the step between its values.
 *
 * @param[in,out] shape  What is known of the lines. Bands that are not heard have none any more.
 * @param[in]     limit  Bits there are for them.
 * @param[out]    steps  The step of each, in quarters of a power of 2, x 256. Or MP3_MASKED.
 */
static void mp3_steps_choose(mp3_shape_t *shape, uint32_t limit, int32_t *steps)
{
    int32_t  lines  = 0;
    int32_t  ratios = 0;
    int32_t  more   = 0;
    int32_t  ratio;
    uint32_t i;

    for (i = 0U; i < MP3_SCALES; i++)
    {
        ratio = shape->energy[i] - shape->mask[i];
        if (ratio > 0)
        {
            lines  += shape->lines[i];
            ratios += (shape->lines[i] * ratio) / 32;
        }
    }

    /* Half a bit for each line is a power of 2 in its noise. What there is too much of, or too
       little, goes to all of them alike. */
    if (lines > 0)
    {
        more = ((((int32_t)limit * 256) - ((lines * MP3_LINE_BITS) / 16) - ratios) * 32) / lines;
        more = (more < MP3_FINER_MAX) ? more : MP3_FINER_MAX;
    }

    for (i = 0U; i < MP3_SCALES; i++)
    {
        /* But a sound that should be heard is not given up: it keeps a quarter of its ratio. */
        ratio    = shape->energy[i] - shape->mask[i];
        ratio    = ((ratio > 0) && ((ratio + more) < (ratio / 4))) ? (ratio / 4) : (ratio + more);
        steps[i] = MP3_MASKED;
        if ((ratio > 0) && (shape->lines[i] != 0))
        {
            steps[i] = ((shape->energy[i] - ratio - shape->roots[i] + MP3_NOISE) * 8) / 3;
        }
        else
        {
            shape->lines[i] = 0;
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief Choose the gain of a channel, and that of its short blocks.
 *
 * @param[in,out] side   Of the granule.
 * @param[in]     steps  The step of each band.
 * @param[out]    tops   The largest one of each block: what scale factors of 0 make.
 * @return The gain, in quarters of a power of 2. It makes lines of 1 when it is 0.
 */
static int32_t mp3_gains_choose(mp3_side_t *side, const int32_t *steps, int32_t *tops)
{
    uint32_t windows = (side->block == 2U) ? 3U : 1U;
    uint32_t last    = (side->block == 2U) ? 36U : 21U;
    int32_t  top     = INT32_MIN;
    int32_t  gain;
    uint32_t i;

    /* Scale factors only make a step smaller, so the largest one is the gain. */
    for (i = 0U; i < 3U; i++)
    {
        tops[i]        = INT32_MIN;
        side->gains[i] = 0U;
    }
    for (i = 0U; i < last; i++)
    {
        if ((steps[i] != MP3_MASKED) && (steps[i] > tops[i % windows]))
        {
            tops[i % windows] = steps[i];
        }
    }

    /* The highest band has no scale factor. It gets its step from the gain or not at all. */
    for (i = 0U; i < windows; i++)
    {
        if ((steps[last + i] != MP3_MASKED) &&
            ((tops[i] == INT32_MIN) || (steps[last + i] < tops[i])))
        {
            tops[i] = steps[last + i];
        }
        top = (tops[i] > top) ? tops[i] : top;
    }

    /* Each short block may have a smaller one, by up to 7 times 8. */
    for (i = 0U; (windows == 3U) && (i < 3U); i++)
    {
        if (tops[i] != INT32_MIN)
        {
            gain           = (top - tops[i]) / (8 * 256);
            gain           = (gain < 7) ? gain : 7;
            side->gains[i] = (uint8_t)gain;
            tops[i]        = top - (gain * 8 * 256);
        }
    }

    /* Silence has any gain, as it writes nothing. */
    return (top == INT32_MIN) ? 0 : ((top + (512 * 256)) / 256) - 512;
}

/*****************************************************************************************************/
/**
 * @brief Choose the scale factors that bring each band to its step.
 *
 * @param[in,out] encoder  The encoder.
 * @param[in,out] side     Of the granule.
 * @param[in]     steps    The step of each band.
 * @param[in]     tops     What a scale factor of 0 makes, for each block.
 */
static void mp3_scales_choose(mp3_encoder_t *encoder, mp3_side_t *side, const int32_t *steps,
                              const int32_t *tops)
{
    uint8_t  *scales = encoder->scales;
    bool     is_long = (side->block != 2U);
    uint32_t windows = is_long ? 1U : 3U;
    uint32_t last    = is_long ? 21U : 36U;
    uint32_t upper   = is_long ? 11U : 18U;
    bool     fits    = false;
    int32_t  unit;
    int32_t  scale;
    int32_t  most;
    uint32_t i;

    (void)memset(scales, 0, MP3_SCALES);

    /* One is half a power of 2. Only when that does not reach all of them, it is a whole one. */
    side->coarse = true;
    while (!fits)
    {
        side->coarse = !side->coarse;
        side->raised = is_long && (encoder->frame.version == MP3_VERSION_1);
        unit         = side->coarse ? (4 * 256) : (2 * 256);
        fits         = true;

        /* The highest bands mostly want a little more, and there is one bit that says so. */
        for (i = upper; side->raised && (i < last); i++)
        {
            side->raised = (steps[i] == MP3_MASKED) ||
                           (((tops[0] - steps[i] + (unit / 2)) / unit) >= (int32_t)mp3_raise[i]);
        }

        for (i = 0U; i < last; i++)
        {
            most  = (i < upper) ? MP3_SCALE_MAX : MP3_SCALE_MAX_UPPER;
            scale = 0;
            if (steps[i] != MP3_MASKED)
            {
                scale  = (tops[i % windows] - steps[i] + (unit / 2)) / unit;
                scale -= side->raised ? (int32_t)mp3_raise[i] : 0;
                scale  = (scale > 0) ? scale : 0;
                fits   = fits && ((scale <= most) || side->coarse);
            }
            scales[i] = (uint8_t)((scale < most) ? scale : most);
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief Choose how many bits the scale factors have.
 *
 * @param[in,out] encoder  The encoder, with the scale factors.
 * @param[in,out] side     Of the granule.
 * @return The bits of all.
 */
static uint32_t mp3_scales_size(mp3_encoder_t *encoder, mp3_side_t *side)
{
    const uint8_t *count = mp3_scale_counts[(side->block == 2U) ? 1U : 0U];
    const uint8_t *scale = encoder->scales;
    uint8_t       *sizes = encoder->sizes;
    uint32_t      bits   = UINT32_MAX;
    uint32_t      lower;
    uint32_t      size;
    uint32_t      part;
    uint8_t       i;

    for (part = 0U; part < 4U; part++)
    {
        size = 0U;
        for (i = 0U; i < count[part]; i++)
        {
            size |= *scale;
            scale++;
        }
        sizes[part] = (uint8_t)(32U - __CLZ(size));
    }

    if (encoder->frame.version == MP3_VERSION_1)
    {
        /* The first two parts share a size and the last two, and not every pair of sizes has a
           number. */
        lower = (sizes[0] > sizes[1]) ? sizes[0] : sizes[1];
        part  = (sizes[2] > sizes[3]) ? sizes[2] : sizes[3];
        for (i = 0U; i < 16U; i++)
        {
            size = (mp3_scale_bits[0][i] * ((uint32_t)count[0] + count[1])) +
                   (mp3_scale_bits[1][i] * ((uint32_t)count[2] + count[3]));
            if ((mp3_scale_bits[0][i] >= lower) && (mp3_scale_bits[1][i] >= part) && (size < bits))
            {
                bits        = size;
                side->scale = i;
            }
        }
        sizes[0] = mp3_scale_bits[0][side->scale];
        sizes[1] = sizes[0];
        sizes[2] = mp3_scale_bits[1][side->scale];
        sizes[3] = sizes[2];
    }
    else
    {
        bits = 0U;
        for (part = 0U; part < 4U; part++)
        {
            bits += (uint32_t)sizes[part] * count[part];
        }
        side->scale = (uint16_t)((((sizes[0] * 5U) + sizes[1]) << 4U) | (sizes[2] << 2U) |
                                 sizes[3]);
    }

    return bits;
}

/*****************************************************************************************************/
/**
 * @brief Find the smallest gain whose lines fit, and turn them into the values to write.
 *
 * @param[in,out] encoder  The encoder, with the scale factors.
 * @param[in]     channel  The channel.
 * @param[in]     limit    Bits there are.
 * @param[in]     wanted   The gain that belongs to the scale factors.
 */
static void mp3_gain_search(mp3_encoder_t *encoder, uint8_t channel, uint32_t limit,
                            int32_t wanted)
{
    mp3_side_t  *side  = &encoder->side[encoder->granule][channel];
    mp3_shape_t *shape = &encoder->shapes[channel];
    int32_t     gain   = wanted + MP3_GAIN_ONE + (encoder->frame.ms ? MP3_GAIN_MS : 0);
    int32_t     low;
    int32_t     high   = MP3_GAIN_MAX;
    int32_t     step;
    uint32_t    room   = limit;
    uint32_t    bits;
    bool        done   = false;

    bits = mp3_scales_size(encoder, side);
    if (bits >= limit)
    {
        /* No room for scale factors, let alone for lines. */
        (void)memset(encoder->scales, 0, MP3_SCALES);
        side->raised = false;
        bits         = mp3_scales_size(encoder, side);
    }
    room -= bits;

    gain = (gain > 0) ? gain : 0;
    gain = (gain < high) ? gain : high;
    low  = gain - MP3_GAIN_BELOW - 1;
    low  = (low > -1) ? low : -1;

    /* low is too small and high is not. A step takes the 13th part of the bits away, more or less,
       and that is good enough to come near in a few rounds. */
    while (!done)
    {
        side->gain = (uint8_t)gain;
        bits       = mp3_quantize(encoder, channel);
        if (bits > room)
        {
            low  = gain;
            step = (bits == MP3_TOO_MANY) ? 8 : (1 + (int32_t)(((bits - room) * 13U) / bits));
            if (gain == MP3_GAIN_MAX)
            {
                /* There is no larger one. Silence fits anywhere. */
                (void)memset(shape->lines, 0, sizeof(shape->lines));
                low = gain - 1;
            }
        }
        else
        {
            high = gain;
            step = -1 - (int32_t)(((room - bits) * 13U) / (room + 1U));
            done = ((room - bits) <= (room / 32U)) || ((high - low) <= 1);
        }

        if (!done)
        {
            gain += step;
            gain  = (gain < high) ? gain : (high - 1);
            gain  = (gain > low) ? gain : (low + 1);
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief Turn the lines into whole numbers, and choose the tables for them.
 *
 * @param[in,out] encoder  The encoder, with gain and scale factors. Gets the values.
 * @param[in]     channel  The channel.
 * @return The bits they have, or MP3_TOO_MANY when one is larger than a frame can say.
 */
MP3_FAST
static uint32_t mp3_quantize(mp3_encoder_t *encoder, uint8_t channel)
{
    mp3_side_t        *side   = &encoder->side[encoder->granule][channel];
    const mp3_shape_t *shape  = &encoder->shapes[channel];
    const int32_t     *lines  = encoder->bands[encoder->newer ^ 1U][channel];
    uint16_t          *values = encoder->values;
    mp3_run_t         run     = {0};
    uint32_t          end     = 0U;
    uint32_t          most    = 0U;
    uint32_t          count   = 0U;
    uint32_t          value;
    uint32_t          factor;
    uint32_t          round;
    uint32_t          shift;
    uint32_t          at;
    uint32_t          i;
    int32_t           gain;

    while (mp3_run_next(&run, side, encoder->frame.row))
    {
        /* As the decoder puts the gain together. */
        gain  = (int32_t)side->gain - MP3_GAIN_ONE - (encoder->frame.ms ? MP3_GAIN_MS : 0);
        gain -= (int32_t)((encoder->scales[run.index] +
                           ((side->raised && (run.step == 1U)) ? mp3_raise[run.index] : 0U))
                          << (side->coarse ? 2U : 1U));
        gain -= (run.step == 3U) ? (8 * (int32_t)side->gains[run.window]) : 0;

        /* The value is line^(3/4) / 2^(3/16 x gain). The 512 keep this above 0. The lines have 30
           bits behind the point and the factor 31, and the upper half of the product is taken. */
        gain   = 3 * (gain + 512);
        factor = mp3_sixteenths[(uint32_t)gain % 16U];
        gain   = (gain / 16) - 96 + 29;
        shift  = (gain > 0) ? (uint32_t)gain : 0U;

        if ((shape->lines[run.index] == 0) || (shift > 30U))
        {
            for (i = 0U; i < run.width; i++)
            {
                values[count] = 0U;
                count++;
            }
        }
        else if (shift == 0U)
        {
            /* No line is so soft that it would need this. */
            most = UINT32_MAX;
        }
        else
        {
            round = MP3_ROUND >> (32U - shift);
            at    = run.start;
            for (i = 0U; i < run.width; i++)
            {
                value  = (uint32_t)lines[at] & 0x7FFFFFFFU;
                value  = (uint32_t)(((uint64_t)value * factor) >> 32U);
                value  = (value + round) >> shift;
                most   = (value > most) ? value : most;
                at    += run.step;

                values[count] = (uint16_t)value;
                count++;
            }
            end = count;
        }
    }

    value = MP3_TOO_MANY;
    if (most <= MP3_VALUE_MAX)
    {
        /* Zeros at the end are not written. */
        while ((end > 0U) && (values[end - 1U] == 0U))
        {
            end--;
        }
        value = mp3_lines_size(encoder, side, end + (end % 2U));
    }

    return value;
}

/*****************************************************************************************************/
/**
 * @brief Choose how the values are coded.
 *
 * @param[in,out] encoder  The encoder, with the values. Gets where each way of coding ends.
 * @param[in,out] side     Of the granule.
 * @param[in]     end      The value behind the last one that is not 0, or one more to be even.
 * @return The bits they have.
 */
static uint32_t mp3_lines_size(mp3_encoder_t *encoder, mp3_side_t *side, uint32_t end)
{
    const uint16_t *values = encoder->values;
    uint32_t       pairs   = end;
    uint32_t       fours   = 0U;
    uint32_t       flat    = 0U;
    uint32_t       bits    = 0U;
    uint32_t       size;
    uint32_t       four;
    uint32_t       i;

    /* From the highest one down, as long as there are only 0 and 1, four lines have one code. There
       are two tables for that, and one of them has 4 bits for all. */
    while ((pairs >= 4U) &&
           ((values[pairs - 1U] | values[pairs - 2U] | values[pairs - 3U] | values[pairs - 4U]) <=
            1U))
    {
        pairs -= 4U;
        four   = ((uint32_t)values[pairs] << 3U) | ((uint32_t)values[pairs + 1U] << 2U) |
                 ((uint32_t)values[pairs + 2U] << 1U) | values[pairs + 3U];
        fours += mp3_lengths[mp3_starts[32] + four];
        flat  += 4U + values[pairs] + values[pairs + 1U] + values[pairs + 2U] + values[pairs + 3U];
    }
    side->flat = (flat < fours);

    /* Below that two lines have one, in three regions with a table each. */
    side->pairs      = (uint16_t)(pairs / 2U);
    encoder->ends[2] = (uint16_t)pairs;
    encoder->ends[3] = (uint16_t)end;
    mp3_regions_choose(encoder, side);

    pairs = 0U;
    for (i = 0U; i < 3U; i++)
    {
        side->tables[i] = mp3_table_choose(&values[pairs], encoder->ends[i] - pairs, &size);
        pairs           = encoder->ends[i];
        bits           += size;
    }

    return bits + ((flat < fours) ? flat : fours);
}

/*****************************************************************************************************/
/**
 * @brief Choose where the three tables of the pairs begin.
 *
 * @param[in,out] encoder  The encoder, with the end of the pairs. Gets the ends of the regions.
 * @param[in,out] side     Of the granule.
 */
static void mp3_regions_choose(mp3_encoder_t *encoder, mp3_side_t *side)
{
    const uint8_t *widths = mp3_long_bands[encoder->frame.row];
    uint32_t      end     = encoder->ends[2];
    uint32_t      line    = 0U;
    uint32_t      bands   = 0U;
    uint32_t      first;
    uint32_t      second;
    uint32_t      i;

    if (side->block == 0U)
    {
        while (line < end)
        {
            line += widths[bands];
            bands++;
        }
        first  = (bands < 3U) ? 1U : (bands / 3U);
        second = (bands < 3U) ? 1U : (bands / 3U);

        side->regions[0] = (uint16_t)(first - 1U);
        side->regions[1] = (uint16_t)(second - 1U);
    }
    else
    {
        /* These have no choice: there are two, and the second begins at the ninth long band, or at
           the fourth short one. */
        first  = (side->block == 2U) ? 3U : 8U;
        second = 22U;
        widths = (side->block == 2U) ? mp3_short_bands[encoder->frame.row] : widths;
    }

    line = 0U;
    for (i = 0U; i < first; i++)
    {
        line += (side->block == 2U) ? (3U * (uint32_t)widths[i]) : widths[i];
    }
    encoder->ends[0] = (uint16_t)((line < end) ? line : end);
    if (side->block == 0U)
    {
        for (i = first; i < (first + second); i++)
        {
            line += widths[i];
        }
    }
    else
    {
        line = MP3_LINES;
    }
    encoder->ends[1] = (uint16_t)((line < end) ? line : end);
}

/*****************************************************************************************************/
/**
 * @brief Find the table that writes values in the fewest bits.
 *
 * @param[in]  values  The values.
 * @param[in]  count   How many. Even.
 * @param[out] bits    The bits.
 * @return The table.
 */
static uint8_t mp3_table_choose(const uint16_t *values, uint32_t count, uint32_t *bits)
{
    /* The first table for a largest value, and the one behind the last. */
    static const uint8_t firsts[16] = {0U, 1U, 2U, 5U, 7U, 7U, 10U, 10U,
                                       13U, 13U, 13U, 13U, 13U, 13U, 13U, 13U};
    static const uint8_t lasts[16]  = {1U, 2U, 4U, 7U, 10U, 10U, 13U, 13U,
                                       16U, 16U, 16U, 16U, 16U, 16U, 16U, 16U};

    uint32_t most  = 0U;
    uint32_t best  = UINT32_MAX;
    uint8_t  table = 0U;
    uint32_t size;
    uint32_t i;

    for (i = 0U; i < count; i++)
    {
        most = (values[i] > most) ? values[i] : most;
    }

    if (most < 16U)
    {
        for (i = firsts[most]; i < lasts[most]; i++)
        {
            /* There is no table 14. */
            size = (i == 14U) ? UINT32_MAX : mp3_table_size(values, count, (uint8_t)i);
            if (size < best)
            {
                best  = size;
                table = (uint8_t)i;
            }
        }
    }
    else
    {
        /* Two sets of codes, each with eight sizes of what is added to a value of 15. The smallest
           one that is large enough, of both. */
        for (i = 16U; i < 32U; i++)
        {
            if ((((most - 15U) >> mp3_huffman[i].more) == 0U) &&
                ((i == 16U) || (i == 24U) || (((most - 15U) >> mp3_huffman[i - 1U].more) != 0U)))
            {
                size = mp3_table_size(values, count, (uint8_t)i);
                if (size < best)
                {
                    best  = size;
                    table = (uint8_t)i;
                }
            }
        }
    }
    *bits = best;

    return table;
}

/*****************************************************************************************************/
/**
 * @brief Count the bits of values in a table.
 *
 * @param[in] values  The values. None is too large for the table.
 * @param[in] count   How many. Even.
 * @param[in] table   The table.
 * @return The bits, with the signs.
 */
MP3_FAST
static uint32_t mp3_table_size(const uint16_t *values, uint32_t count, uint8_t table)
{
    const uint8_t *lengths = &mp3_lengths[mp3_starts[table]];
    uint32_t      row      = (table < 16U) ? mp3_rows[table] : 16U;
    uint32_t      more     = mp3_huffman[table].more;
    uint32_t      bits     = 0U;
    uint32_t      x;
    uint32_t      y;
    uint32_t      i;

    if (table == 0U)
    {
        /* Nothing but zeros, and not a bit for them. */
    }
    else if (more == 0U)
    {
        for (i = 0U; i < count; i += 2U)
        {
            bits += lengths[(values[i] * row) + values[i + 1U]];
        }
    }
    else
    {
        for (i = 0U; i < count; i += 2U)
        {
            x     = values[i];
            y     = values[i + 1U];
            bits += (x >= 15U) ? more : 0U;
            bits += (y >= 15U) ? more : 0U;
            x     = (x < 15U) ? x : 15U;
            y     = (y < 15U) ? y : 15U;
            bits += lengths[(x * row) + y];
        }
    }

    return bits;
}

/*****************************************************************************************************/
/**
 * @brief Write scale factors and values of a channel.
 *
 * @param[in,out] encoder  The encoder.
 * @param[in]     channel  The channel.
 */
static void mp3_granule_write(mp3_encoder_t *encoder, uint8_t channel)
{
    mp3_side_t    *side   = &encoder->side[encoder->granule][channel];
    const int32_t *lines  = encoder->bands[encoder->newer ^ 1U][channel];
    mp3_writer_t  *writer = &encoder->writer;
    uint16_t      *values = encoder->values;
    const uint8_t *count  = mp3_scale_counts[(side->block == 2U) ? 1U : 0U];
    const uint8_t *scale  = encoder->scales;
    uint32_t      start   = writer->bits;
    mp3_run_t     run     = {0};
    uint32_t      at      = 0U;
    uint32_t      four;
    uint32_t      signs;
    uint32_t      part;
    uint32_t      i;

    for (part = 0U; part < 4U; part++)
    {
        for (i = 0U; i < count[part]; i++)
        {
            mp3_bits_put(writer, *scale, encoder->sizes[part]);
            scale++;
        }
    }

    /* The signs are in the lines still. */
    while (mp3_run_next(&run, side, encoder->frame.row))
    {
        for (i = 0U; i < run.width; i++)
        {
            if ((values[at] != 0U) && (lines[run.start + (i * run.step)] < 0))
            {
                values[at] |= MP3_MINUS;
            }
            at++;
        }
    }

    at = 0U;
    for (part = 0U; part < 3U; part++)
    {
        while (at < encoder->ends[part])
        {
            mp3_pair_write(writer, &values[at], side->tables[part]);
            at += 2U;
        }
    }

    while (at < encoder->ends[3])
    {
        four  = 0U;
        signs = 0U;
        for (i = 0U; i < 4U; i++)
        {
            four  = (four << 1U) | ((values[at + i] != 0U) ? 1U : 0U);
            signs += (values[at + i] != 0U) ? 1U : 0U;
        }
        if (side->flat)
        {
            mp3_bits_put(writer, 15U - four, 4U);
        }
        else
        {
            i = mp3_starts[32] + four;
            mp3_bits_put(writer, mp3_values[i], mp3_lengths[i] - signs);
        }
        for (i = 0U; i < 4U; i++)
        {
            mp3_sign_write(writer, values[at + i]);
        }
        at += 4U;
    }

    side->bits = (uint16_t)(writer->bits - start);
}

/*****************************************************************************************************/
/**
 * @brief Write two values.
 *
 * @param[in,out] writer  The frame.
 * @param[in]     values  The two, with their signs.
 * @param[in]     table   The table.
 */
static void mp3_pair_write(mp3_writer_t *writer, const uint16_t *values, uint8_t table)
{
    uint32_t more = mp3_huffman[table].more;
    uint32_t row  = (table < 16U) ? mp3_rows[table] : 16U;
    uint32_t x    = values[0] & (MP3_MINUS - 1U);
    uint32_t y    = values[1] & (MP3_MINUS - 1U);
    uint32_t at;

    if (table != 0U)
    {
        at = mp3_starts[table] + (((x < 15U) ? x : 15U) * row) + ((y < 15U) ? y : 15U);
        mp3_bits_put(writer, mp3_values[at],
                     mp3_lengths[at] - ((x != 0U) ? 1U : 0U) - ((y != 0U) ? 1U : 0U));

        /* What is above 15, then the sign, of each. */
        mp3_bits_put(writer, (x < 15U) ? 0U : (x - 15U), (x < 15U) ? 0U : more);
        mp3_sign_write(writer, values[0]);
        mp3_bits_put(writer, (y < 15U) ? 0U : (y - 15U), (y < 15U) ? 0U : more);
        mp3_sign_write(writer, values[1]);
    }
}

/*****************************************************************************************************/
/**
 * @brief Write the sign of a value. 0 has none.
 *
 * @param[in,out] writer  The frame.
 * @param[in]     value   The value.
 */
static void mp3_sign_write(mp3_writer_t *writer, uint16_t value)
{
    mp3_bits_put(writer, (value >= MP3_MINUS) ? 1U : 0U, (value != 0U) ? 1U : 0U);
}

/*****************************************************************************************************/
/**
 * @brief Say what power of 2 a number is.
 *
 * @param[in] value  The number.
 * @return The power, x 256. It is less than 1/256 off. 0 for 0 as well.
 */
static uint32_t mp3_log2(uint64_t value)
{
    uint32_t high  = (uint32_t)(value >> 32U);
    uint32_t place = (high != 0U) ? (63U - __CLZ(high)) : (31U - __CLZ((uint32_t)value | 1U));
    uint32_t part  = (uint32_t)((place > 8U) ? (value >> (place - 8U)) : (value << (8U - place)));

    /* Between two powers it is nearly a straight line. What is missing looks like a bow. */
    part  = part & 255U;
    part += (part * (256U - part) * 11U) >> 13U;

    return (value == 0U) ? 0U : ((place * 256U) + part);
}

/*****************************************************************************************************/
/**
 * @brief Say what number a power of 2 is.
 *
 * @param[in] log  The power, x 256. Below 0 is taken as 0.
 * @return The number, 4 % too small at most.
 */
static uint32_t mp3_power_of_2(int32_t log)
{
    uint32_t whole = (log > 0) ? ((uint32_t)log / 256U) : 0U;
    uint32_t part  = (log > 0) ? (((uint32_t)log / 16U) % 16U) : 0U;

    return (part == 0U) ? (1UL << whole) : (mp3_sixteenths[16U - part] >> (30U - whole));
}
