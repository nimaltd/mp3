/**
 * @file        mp3_analysis.c
 * @brief       Turns samples into the lines of an MP3: the filters in front of the encoder.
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

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* The two transforms make a line 9 and 3 times as large. This is 1/9 and 1/3 x 2^31, and 1/4 for
   the two bits the sums keep. */
#define MP3_LONG_SCALE          59652324
#define MP3_SHORT_SCALE         178956971

/* A sound is sudden when it is this many times as loud as the last one was. */
#define MP3_SUDDEN              10U

/* And no softer than this, or a hiss would be. Differences of 32 steps of 65536, for 96 samples. */
#define MP3_SUDDEN_LEAST        (32U * 32U * 96U)

/* Steps of 32 samples that are heard as one. */
#define MP3_SUDDEN_SLOTS        3U

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static void mp3_filter_step(const int16_t *past, uint32_t newest, int32_t *sums);
static void mp3_dct32_back(int32_t *values, const int32_t *sums);
static void mp3_listen(mp3_encoder_t *encoder, uint8_t channel);
static void mp3_long_lines(int32_t *older, const int32_t *newer, const int32_t *window);
static void mp3_short_lines(int32_t *older, const int32_t *newer);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Take the 32 samples of each channel that came last through the 32 filters.
 *
 * @param[in,out] encoder  The encoder, with the samples in its past.
 */
void mp3_analysis_slot(mp3_encoder_t *encoder)
{
    int32_t  sums[MP3_BANDS];
    int32_t  values[MP3_BANDS];
    int32_t  *bands;
    uint32_t slot = encoder->slot;
    uint32_t band;
    uint8_t  channel;

    for (channel = 0U; channel < encoder->frame.channels; channel++)
    {
        mp3_listen(encoder, channel);
        mp3_filter_step(encoder->past[channel], encoder->at + (MP3_BANDS - 1U), sums);
        mp3_dct32_back(values, sums);

        /* Every other band comes out upside down: its lowest tone is its highest. */
        bands = encoder->bands[encoder->newer][channel];
        for (band = 0U; band < MP3_BANDS; band++)
        {
            bands[(band * MP3_SLOTS) + slot] = ((band & slot & 1U) != 0U) ? -values[band]
                                                                          : values[band];
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief Turn two granules of the bands into the lines of the older one.
 *
 * @param[in,out] encoder  The encoder. The lines take the place of the older granule.
 * @param[in]     channel  Of which channel.
 */
void mp3_analysis_granule(mp3_encoder_t *encoder, uint8_t channel)
{
    const int32_t *newer = encoder->bands[encoder->newer][channel];
    int32_t       *older = encoder->bands[encoder->newer ^ 1U][channel];
    uint8_t       block  = encoder->side[encoder->granule][channel].block;
    uint32_t      count  = (encoder->top + (MP3_SLOTS - 1U)) / MP3_SLOTS;
    uint32_t      band;
    uint32_t      i;
    int32_t       low;
    int32_t       high;

    for (band = 0U; band < count; band++)
    {
        if (block == 2U)
        {
            mp3_short_lines(&older[band * MP3_SLOTS], &newer[band * MP3_SLOTS]);
        }
        else
        {
            mp3_long_lines(&older[band * MP3_SLOTS], &newer[band * MP3_SLOTS],
                           &mp3_blocks[36U * block]);
        }
    }

    /* The filters of two neighbours overlap, and a tone between them is in both. Most of that goes
       out again here. */
    for (band = 1U; (band < count) && (block != 2U); band++)
    {
        for (i = 0U; i < 8U; i++)
        {
            low  = older[(band * MP3_SLOTS) - 1U - i];
            high = older[(band * MP3_SLOTS) + i];

            older[(band * MP3_SLOTS) - 1U - i] = mp3_multiply(low, mp3_alias[i]) -
                                                 mp3_multiply(high, mp3_alias[8U + i]);
            older[(band * MP3_SLOTS) + i]      = mp3_multiply(high, mp3_alias[i]) +
                                                 mp3_multiply(low, mp3_alias[8U + i]);
        }
    }

    /* The highest ones are left out: at this bitrate the bits are better spent below. */
    for (i = encoder->top; i < MP3_LINES; i++)
    {
        older[i] = 0;
    }
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Weigh the last 512 samples with the window, and fold them to 32 sums.
 *
 * @param[in]  past    The samples, in a ring.
 * @param[in]  newest  Where the last one is.
 * @param[out] sums    The sums, in units of 2^-28.
 */
MP3_FAST
static void mp3_filter_step(const int16_t *past, uint32_t newest, int32_t *sums)
{
    const int32_t *window;
    int32_t       folds[2U * MP3_BANDS];
    int64_t       early;
    int64_t       late;
    int32_t       step;
    uint32_t      i;
    uint32_t      j;
    uint32_t      at;

    /* The window is the one of the decoder, of 16 numbers for each of 17 places. The other places
       are the first ones backwards. */
    for (i = 0U; i < MP3_BANDS; i++)
    {
        window = (i <= 16U) ? &mp3_window[16U * i] : &mp3_window[(16U * (MP3_BANDS - i)) + 15U];
        step   = (i <= 16U) ? 1 : -1;
        early  = 0;
        late   = 0;
        at     = newest - i;
        for (j = 0U; j < 8U; j++)
        {
            early  += (int64_t)*window * past[at % MP3_PAST];
            window += step;
            late   += (int64_t)*window * past[(at - MP3_BANDS) % MP3_PAST];
            window += step;
            at     -= 2U * MP3_BANDS;
        }
        folds[i]             = (int32_t)(early >> 8U);
        folds[MP3_BANDS + i] = (int32_t)(-late >> 8U);
    }

    /* The cosines behind this mirror themselves around the sixteenth of the 64. */
    sums[0] = folds[16];
    for (i = 1U; i <= 16U; i++)
    {
        sums[i] = folds[16U + i] + folds[16U - i];
    }
    for (i = 17U; i < MP3_BANDS; i++)
    {
        sums[i] = folds[16U + i] - folds[80U - i];
    }
}

/*****************************************************************************************************/
/**
 * @brief 32 cosine sums over 32 values: mp3_dct32() of the decoder, the other way round.
 *
 * @param[out] values  Value n is the sum of all sum k x cos((2n + 1) k pi / 64), in units of 2^-24.
 * @param[in]  sums    The sums, in units of 2^-28.
 */
MP3_FAST
static void mp3_dct32_back(int32_t *values, const int32_t *sums)
{
    const int32_t *cosine;
    int64_t       sum;
    int32_t       odd;
    uint32_t      half;
    uint32_t      i;
    uint32_t      k;

    /* From a single one up, each time twice as many: the even sums are there already, the odd ones
       are added to the first half, and taken from the second, which is the first backwards. */
    values[0] = sums[0];
    for (half = 1U; half < MP3_BANDS; half *= 2U)
    {
        /* The steps of 16, 8, 4 and 2 are before the one of 1: 256, 64, 16 and 4 numbers. */
        cosine = &mp3_cos32[(4U * (256U - (half * half))) / 3U];
        for (i = 0U; i < half; i++)
        {
            sum = 0;
            for (k = 0U; k < half; k++)
            {
                sum += (int64_t)sums[((2U * k) + 1U) * (16U / half)] * cosine[k];
            }
            cosine += half;

            odd                           = (int32_t)(sum >> 31U);
            values[(2U * half) - 1U - i] = values[i] - odd;
            values[i]                    = values[i] + odd;
        }
    }

    for (i = 0U; i < MP3_BANDS; i++)
    {
        values[i] = (values[i] + 8) >> 4U;
    }
}

/*****************************************************************************************************/
/**
 * @brief Listen for a sudden sound in the 32 samples that came last.
 *
 * @param[in,out] encoder  The encoder. Its sudden is set when there is one.
 * @param[in]     channel  The channel.
 */
static void mp3_listen(mp3_encoder_t *encoder, uint8_t channel)
{
    const int16_t *past    = encoder->past[channel];
    uint32_t      at       = encoder->at;
    uint64_t      loudness = encoder->loudness[channel];
    int32_t       before   = past[(at - 1U) % MP3_PAST];
    int64_t       step;
    uint32_t      i;

    /* Of the steps from one sample to the next: a bass is soft in these, however loud it is, and
       hides nothing of what begins above it. */
    for (i = 0U; i < MP3_BANDS; i++)
    {
        step      = (int64_t)past[at + i] - before;
        before    = past[at + i];
        loudness += (uint64_t)(step * step);
    }

    if (((encoder->slot + 1U) % MP3_SUDDEN_SLOTS) == 0U)
    {
        if ((loudness > MP3_SUDDEN_LEAST) &&
            (loudness > (MP3_SUDDEN * encoder->loudest[channel])))
        {
            encoder->sudden = true;
        }

        /* A loud sound hides the next ones for a while. The pulses of a voice are no sudden
           sounds. */
        encoder->loudest[channel] -= encoder->loudest[channel] / 4U;
        if (loudness > encoder->loudest[channel])
        {
            encoder->loudest[channel] = loudness;
        }
        loudness = 0U;
    }

    encoder->loudness[channel] = loudness;
}

/*****************************************************************************************************/
/**
 * @brief Turn 36 samples of a band into 18 lines.
 *
 * @param[in,out] older   The first 18, and then the lines.
 * @param[in]     newer   The other 18. They are the first ones of the next granule.
 * @param[in]     window  Of the kind of block.
 */
MP3_FAST
static void mp3_long_lines(int32_t *older, const int32_t *newer, const int32_t *window)
{
    const int32_t *cosine;
    int32_t       folds[MP3_SLOTS];
    int64_t       sum;
    uint32_t      i;
    uint32_t      k;

    /* Each half of the cosines mirrors itself, the first one with the sign turned. */
    for (i = 0U; i < 9U; i++)
    {
        folds[i]      = mp3_multiply(older[i], window[i]) -
                        mp3_multiply(older[17U - i], window[17U - i]);
        folds[9U + i] = mp3_multiply(newer[i], window[18U + i]) +
                        mp3_multiply(newer[17U - i], window[35U - i]);
    }

    for (k = 0U; k < MP3_SLOTS; k++)
    {
        cosine = &mp3_cos36[k];
        sum    = 0;
        for (i = 0U; i < MP3_SLOTS; i++)
        {
            sum    += (int64_t)folds[i] * *cosine;
            cosine += MP3_SLOTS;
        }
        older[k] = mp3_multiply((int32_t)(sum >> 29U), MP3_LONG_SCALE);
    }
}

/*****************************************************************************************************/
/**
 * @brief Turn the middle 24 of 36 samples of a band into three short blocks of 6 lines.
 *
 * @param[in,out] older  The first 18, and then the lines. The blocks take turns in them.
 * @param[in]     newer  The other 18.
 */
MP3_FAST
static void mp3_short_lines(int32_t *older, const int32_t *newer)
{
    const int32_t *window = &mp3_blocks[36U * 2U];
    const int32_t *cosine;
    const int32_t *at;
    int32_t       wave[2U * MP3_SLOTS];
    int32_t       folds[6];
    int64_t       sum;
    uint32_t      block;
    uint32_t      i;
    uint32_t      k;

    for (i = 0U; i < MP3_SLOTS; i++)
    {
        wave[i]             = older[i];
        wave[MP3_SLOTS + i] = newer[i];
    }

    for (block = 0U; block < 3U; block++)
    {
        at = &wave[6U + (6U * block)];
        for (i = 0U; i < 3U; i++)
        {
            folds[i]      = mp3_multiply(at[i], window[i]) -
                            mp3_multiply(at[5U - i], window[5U - i]);
            folds[3U + i] = mp3_multiply(at[6U + i], window[6U + i]) +
                            mp3_multiply(at[11U - i], window[11U - i]);
        }

        for (k = 0U; k < 6U; k++)
        {
            cosine = &mp3_cos12[k];
            sum    = 0;
            for (i = 0U; i < 6U; i++)
            {
                sum    += (int64_t)folds[i] * *cosine;
                cosine += 6U;
            }
            older[block + (3U * k)] = mp3_multiply((int32_t)(sum >> 29U), MP3_SHORT_SCALE);
        }
    }
}
