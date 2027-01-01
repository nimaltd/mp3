/**
 * @file        mp3_sound.c
 * @brief       Volume and equalizer of the sound of an MP3.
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

/* The loudest a sample between two filters may be, 16. Sound never gets there: this keeps a
   broken file from going over the 64 bits of a sum. */
#define MP3_FILTER_MAX          (16 << 24)

/* 1 in the units of the filters. */
#define MP3_FILTER_ONE          (1 << 29)

/* From a sample in units of 2^-24, times the gain, to one on its way out. */
#define MP3_SAMPLE_SHIFT        (55U - MP3_BITS)
#define MP3_SAMPLE_HALF         ((int64_t)1 << (MP3_SAMPLE_SHIFT - 1U))

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static int32_t mp3_gain(const mp3_sound_t *sound);
static void    mp3_filter_set(int32_t *factors, const int32_t *shape, int32_t decibels);
static void    mp3_filter_run(mp3_filter_t *filter, const int32_t *factors, int32_t *samples);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Get volume and equalizer ready for the next granule.
 *
 * @param[in,out] sound  Zeroed before its first use, and then with a volume.
 * @param[in]     row    Of the tables that go by the rate.
 */
void mp3_sound_next(mp3_sound_t *sound, uint8_t row)
{
    bool     other = (sound->row != row);
    uint32_t band;

    sound->row = row;

    /* A jump of a filter can be heard. So a band goes a decibel in each granule: all the way
       from -12 to 12 takes a third of a second. */
    for (band = 0U; band < MP3_EQ_BANDS; band++)
    {
        if (other || (sound->now[band] != sound->wanted[band]))
        {
            if (sound->now[band] < sound->wanted[band])
            {
                sound->now[band]++;
            }
            else if (sound->now[band] > sound->wanted[band])
            {
                sound->now[band]--;
            }
            else
            {
                /* Only the rate is another. */
            }

            mp3_filter_set(sound->factors[band], &mp3_filters[((row * MP3_EQ_BANDS) + band) * 2U],
                           sound->now[band]);
        }
    }

    /* The volume goes there in a straight line, over the whole granule. */
    sound->gain   = sound->target;
    sound->target = mp3_gain(sound);
    sound->step   = (sound->target - sound->gain) / (int32_t)MP3_LINES;
}

/*****************************************************************************************************/
/**
 * @brief Send 32 samples of one channel through equalizer and volume.
 *
 * @param[in,out] sound    Volume and equalizer.
 * @param[in]     channel  Which one.
 * @param[in]     first    Which sample of the granule is the first.
 * @param[in,out] samples  In units of 2^-24. They do not stay.
 * @param[out]    out      The first sample.
 * @param[in]     stride   From one sample to the next.
 */
void mp3_sound_apply(mp3_sound_t *sound, uint8_t channel, uint32_t first, int32_t *samples,
                     mp3_sample_t *out, size_t stride)
{
    int32_t  gain = sound->gain + (sound->step * (int32_t)first);
    int32_t  sample;
    uint32_t band;
    uint32_t i;

    for (band = 0U; band < MP3_EQ_BANDS; band++)
    {
        mp3_filter_run(&sound->filters[channel][band], sound->factors[band], samples);
    }

    for (i = 0U; i < MP3_BANDS; i++)
    {
        gain  += sound->step;
        sample = (int32_t)((((int64_t)samples[i] * gain) + MP3_SAMPLE_HALF) >> MP3_SAMPLE_SHIFT);
        sample = (sample > MP3_SAMPLE_MAX) ? MP3_SAMPLE_MAX : sample;
        sample = (sample < (-MP3_SAMPLE_MAX - 1)) ? (-MP3_SAMPLE_MAX - 1) : sample;

        out[i * stride] = (mp3_sample_t)sample;
    }
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief How loud it is to be.
 *
 * @param[in] sound  Volume and equalizer.
 * @return The gain, x 2^30.
 */
static int32_t mp3_gain(const mp3_sound_t *sound)
{
    uint32_t down = (sound->volume < 100U) ? (100U - (uint32_t)sound->volume) : 0U;
    int32_t  gain = 0;
    uint32_t band;

    /* Music fills all 16 bits, and a band that is raised would go over. Where the volume does
       not leave the room for it, the whole sound makes it. */
    for (band = 0U; band < MP3_EQ_BANDS; band++)
    {
        if ((sound->now[band] > 0) && (sound->factors[band][0] != 0) &&
            (down < (2U * (uint32_t)sound->now[band])))
        {
            down = 2U * (uint32_t)sound->now[band];
        }
    }

    /* The ear hears in decibels: each step of the volume is half of one. */
    if (!sound->muted && !sound->quiet && (sound->volume != 0U))
    {
        gain = mp3_halves[down % 12U] >> (down / 12U);
    }

    return gain;
}

/*****************************************************************************************************/
/**
 * @brief Work out the factors of a filter that raises or lowers one band.
 *
 * @param[out] factors   Of the sample, the two that went in before it, and the two that came out.
 * @param[in]  shape     Cosine and width of the band, x 2^29.
 * @param[in]  decibels  -12 to 12.
 */
static void mp3_filter_set(int32_t *factors, const int32_t *shape, int32_t decibels)
{
    int64_t up   = ((int64_t)shape[1] * mp3_decibels[MP3_EQ_MAX + decibels]) / MP3_FILTER_ONE;
    int64_t down = ((int64_t)shape[1] * mp3_decibels[MP3_EQ_MAX - decibels]) / MP3_FILTER_ONE;
    int64_t all  = MP3_FILTER_ONE + down;

    if (up == down)
    {
        /* Flat, or a band this rate does not reach. mp3_filter_run() goes by the 0. */
        factors[0] = 0;
    }
    else
    {
        factors[0] = (int32_t)(((MP3_FILTER_ONE + up) * MP3_FILTER_ONE) / all);
        factors[1] = (int32_t)((-2 * (int64_t)shape[0] * MP3_FILTER_ONE) / all);
        factors[2] = (int32_t)(((MP3_FILTER_ONE - up) * MP3_FILTER_ONE) / all);
        factors[3] = -factors[1];
        factors[4] = (int32_t)(((down - MP3_FILTER_ONE) * MP3_FILTER_ONE) / all);
    }
}

/*****************************************************************************************************/
/**
 * @brief Send 32 samples through one filter.
 *
 * @param[in,out] filter   What it remembers.
 * @param[in]     factors  From mp3_filter_set().
 * @param[in,out] samples  The samples.
 */
MP3_FAST
static void mp3_filter_run(mp3_filter_t *filter, const int32_t *factors, int32_t *samples)
{
    int64_t  sum;
    int32_t  in;
    int32_t  out;
    uint32_t i;

    if (factors[0] == 0)
    {
        /* Nothing to do but to remember, for when the band is raised. */
        filter->in[0]  = samples[MP3_BANDS - 1U];
        filter->in[1]  = samples[MP3_BANDS - 2U];
        filter->out[0] = filter->in[0];
        filter->out[1] = filter->in[1];
        filter->rest   = 0;
    }
    else
    {
        for (i = 0U; i < MP3_BANDS; i++)
        {
            in   = samples[i];
            sum  = filter->rest;
            sum += (int64_t)in * factors[0];
            sum += (int64_t)filter->in[0] * factors[1];
            sum += (int64_t)filter->in[1] * factors[2];
            sum += (int64_t)filter->out[0] * factors[3];
            sum += (int64_t)filter->out[1] * factors[4];

            /* A filter this low turns the smallest error into a rumble. What is cut off goes
               into the next sample, and then it does not add up. */
            out          = (int32_t)(sum >> 29U);
            filter->rest = (int32_t)(sum & (MP3_FILTER_ONE - 1));
            out          = (out > MP3_FILTER_MAX) ? MP3_FILTER_MAX : out;
            out          = (out < -MP3_FILTER_MAX) ? -MP3_FILTER_MAX : out;

            filter->in[1]  = filter->in[0];
            filter->in[0]  = in;
            filter->out[1] = filter->out[0];
            filter->out[0] = out;
            samples[i]     = out;
        }
    }
}
