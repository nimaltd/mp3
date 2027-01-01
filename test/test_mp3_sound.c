/**
 * @file        test_mp3_sound.c
 * @brief       Host tests of volume and equalizer.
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
#include <math.h>
#include <string.h>
#include "unity.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

#define PI                      3.14159265358979

/* The size of the sound that fills all bits, and what the last bit of 16 is worth. */
#define FULL                    (1 << (MP3_BITS - 1U))
#define STEP                    (FULL >> 15U)

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static mp3_sound_t sound;
static uint8_t     row;

/*
 * ****************************************************************************************************
 * Tests
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Before each test: full volume, no equalizer, 44.1 kHz.
 */
void setUp(void)
{
    memset(&sound, 0, sizeof(sound));
    sound.volume = 100U;
    row          = 0U;
}

/*****************************************************************************************************/
/**
 * @brief After each test: nothing to clean.
 */
void tearDown(void)
{
}

/*****************************************************************************************************/
/**
 * @brief Send a sine through, and measure what comes out once it has settled.
 *
 * @param[in] hz    How high.
 * @param[in] size  How loud, 1 is all there is.
 * @return How much louder it came out, in decibels.
 */
static double play(double hz, double size)
{
    static const double rates[] = {44100, 48000, 32000, 22050, 24000, 16000, 11025, 12000, 8000};
    int32_t             samples[MP3_BANDS];
    mp3_sample_t             out[MP3_BANDS];
    double              turn  = 2.0 * PI * hz / rates[row];
    double              power = 0.0;
    double              count = 0.0;
    uint32_t            time  = 0U;
    uint32_t            granule;
    uint32_t            slot;
    uint32_t            i;

    for (granule = 0U; granule < 120U; granule++)
    {
        mp3_sound_next(&sound, row);
        for (slot = 0U; slot < MP3_SLOTS; slot++)
        {
            for (i = 0U; i < MP3_BANDS; i++)
            {
                samples[i] = (int32_t)lround(size * sin(turn * time) * 16777216.0);
                time++;
            }
            mp3_sound_apply(&sound, 0U, slot * MP3_BANDS, samples, out, 1U);
            for (i = 0U; (granule >= 60U) && (i < MP3_BANDS); i++)
            {
                power += (double)out[i] * out[i];
                count += 1.0;
            }
        }
    }

    return 10.0 * log10((power / count) / (size * size * FULL * FULL / 2.0));
}

/*****************************************************************************************************/
/**
 * @brief With nothing set, what goes in comes out, but for the first granule, which fades in.
 */
static void test_nothing_set(void)
{
    int32_t  samples[MP3_BANDS];
    mp3_sample_t  out[2U * MP3_BANDS] = {0};
    int32_t  wanted;
    uint32_t i;

    mp3_sound_next(&sound, row);
    mp3_sound_next(&sound, row);
    for (i = 0U; i < MP3_BANDS; i++)
    {
        /* A little below the step it belongs to: it is to be rounded, not cut. */
        samples[i] = (((int32_t)i - 16) * 2047 * 512) - ((1 << 24) / FULL / 2);
    }
    samples[5] = 2 << 24;
    samples[6] = -(2 << 24);
    mp3_sound_apply(&sound, 1U, 64U, samples, &out[1], 2U);

    for (i = 0U; i < MP3_BANDS; i++)
    {
        TEST_ASSERT_EQUAL_INT32(0, out[2U * i]);
        wanted = ((int32_t)i - 16) * 2047 * STEP;
        wanted = (i == 5U) ? MP3_SAMPLE_MAX : wanted;
        wanted = (i == 6U) ? -FULL : wanted;
        TEST_ASSERT_EQUAL_INT32(wanted, out[(2U * i) + 1U]);
    }
}

/*****************************************************************************************************/
/**
 * @brief A step of the volume is half a decibel, 0 is silence, and so is mute.
 */
static void test_volume(void)
{
    uint8_t volume;

    for (volume = 20U; volume <= 100U; volume += 8U)
    {
        sound.volume = volume;
        TEST_ASSERT_DOUBLE_WITHIN(0.02, -6.0206 * (100 - volume) / 12.0, play(1000.0, 0.9));
    }

    /* More than there is, is all there is. */
    sound.volume = 255U;
    TEST_ASSERT_DOUBLE_WITHIN(0.02, 0.0, play(1000.0, 0.9));

    sound.volume = 0U;
    TEST_ASSERT_TRUE(play(1000.0, 0.9) < -300.0);
    sound.volume = 80U;
    sound.muted  = true;
    TEST_ASSERT_TRUE(play(1000.0, 0.9) < -300.0);
}

/*****************************************************************************************************/
/**
 * @brief A new volume comes without a click: only small steps from one sample to the next.
 */
static void test_no_click(void)
{
    int32_t  samples[MP3_BANDS];
    mp3_sample_t  out[MP3_BANDS];
    int32_t  last = 0;
    uint32_t granule;
    uint32_t slot;
    uint32_t i;

    for (granule = 0U; granule < 8U; granule++)
    {
        sound.volume = ((granule % 2U) == 0U) ? 100U : 0U;
        mp3_sound_next(&sound, row);
        for (slot = 0U; slot < MP3_SLOTS; slot++)
        {
            for (i = 0U; i < MP3_BANDS; i++)
            {
                samples[i] = 1 << 23;
            }
            mp3_sound_apply(&sound, 0U, slot * MP3_BANDS, samples, out, 1U);
            for (i = 0U; i < MP3_BANDS; i++)
            {
                TEST_ASSERT_INT32_WITHIN(30 * STEP, last, out[i]);
                last = out[i];
            }
        }
        TEST_ASSERT_INT32_WITHIN(STEP, ((granule % 2U) == 0U) ? (FULL / 2) : 0, last);
    }
}

/*****************************************************************************************************/
/**
 * @brief Each band, at each rate that reaches it: as many decibels as were set, and none far away.
 */
static void test_each_band(void)
{
    static const double hz[]   = {60.0, 230.0, 910.0, 3600.0, 14000.0};
    static const double tops[] = {44100, 48000, 32000, 22050, 24000, 16000, 11025, 12000, 8000};
    static const int8_t sets[] = {-12, -5, 1, 12, 0};
    uint32_t            band;
    uint32_t            i;
    double              wanted;

    for (row = 0U; row < 9U; row++)
    {
        for (band = 0U; band < MP3_EQ_BANDS; band++)
        {
            for (i = 0U; sets[i] != 0; i++)
            {
                memset(&sound, 0, sizeof(sound));
                sound.volume       = 60U;
                sound.wanted[band] = sets[i];
                if (hz[band] < (0.45 * tops[row]))
                {
                    wanted = sets[i] - (6.0206 * 40.0 / 12.0);
                    TEST_ASSERT_DOUBLE_WITHIN(0.1, wanted, play(hz[band], 0.2));
                    wanted = -6.0206 * 40.0 / 12.0;
                    TEST_ASSERT_DOUBLE_WITHIN(0.8, wanted, play((band < 2U) ? 3000.0 : 60.0, 0.2));
                }
                else
                {
                    /* Not there at this rate: it takes no room from the others either. */
                    sound.volume = 100U;
                    TEST_ASSERT_DOUBLE_WITHIN(0.02, 0.0, play(1000.0, 0.9));
                }
            }
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief At full volume a raised band does not go over: the others go down instead.
 */
static void test_room_for_a_raised_band(void)
{
    sound.wanted[0] = 12;
    TEST_ASSERT_DOUBLE_WITHIN(0.1, 0.0, play(60.0, 0.99));
    TEST_ASSERT_DOUBLE_WITHIN(0.2, -12.0, play(6000.0, 0.99));

    /* Where the volume leaves the room, the band is just louder. */
    sound.volume = 50U;
    TEST_ASSERT_DOUBLE_WITHIN(0.1, 12.0 - 25.09, play(60.0, 0.99));
    TEST_ASSERT_DOUBLE_WITHIN(0.2, -25.09, play(6000.0, 0.99));
}

/*****************************************************************************************************/
/**
 * @brief The lowest filter leaves nothing behind: after the loudest sound, silence is silence.
 */
static void test_silence_after_sound(void)
{
    int32_t  samples[MP3_BANDS] = {0};
    mp3_sample_t  out[MP3_BANDS];
    uint32_t i;

    sound.wanted[0] = 12;
    row             = 1U;
    (void)play(60.0, 0.99);
    for (i = 0U; i < 3000U; i++)
    {
        memset(samples, 0, sizeof(samples));
        mp3_sound_apply(&sound, 0U, 0U, samples, out, 1U);
    }
    TEST_ASSERT_EACH_EQUAL_HEX8(0, out, sizeof(out));
}

/*****************************************************************************************************/
/**
 * @brief The next song has another rate: the bands stay where they are.
 */
static void test_another_rate(void)
{
    sound.volume    = 50U;
    sound.wanted[2] = 12;
    TEST_ASSERT_DOUBLE_WITHIN(0.1, 12.0 - 25.09, play(910.0, 0.9));
    row = 5U;
    TEST_ASSERT_DOUBLE_WITHIN(0.1, 12.0 - 25.09, play(910.0, 0.9));
}

/*****************************************************************************************************/
/**
 * @brief One channel is loud and the other silent. Nothing goes over.
 */
static void test_channels_apart(void)
{
    int32_t  samples[MP3_BANDS];
    mp3_sample_t  out[2U * MP3_BANDS];
    uint32_t granule;
    uint32_t i;

    sound.wanted[1] = 12;
    for (granule = 0U; granule < 20U; granule++)
    {
        mp3_sound_next(&sound, row);
        for (i = 0U; i < MP3_BANDS; i++)
        {
            samples[i] = (i < 16U) ? (1 << 24) : -(1 << 24);
        }
        mp3_sound_apply(&sound, 0U, 0U, samples, &out[0], 2U);
        memset(samples, 0, sizeof(samples));
        mp3_sound_apply(&sound, 1U, 0U, samples, &out[1], 2U);
        for (i = 0U; i < MP3_BANDS; i++)
        {
            TEST_ASSERT_EQUAL_INT32(0, out[(2U * i) + 1U]);
        }
    }
    TEST_ASSERT_NOT_EQUAL_INT32(0, out[0]);
}

/*****************************************************************************************************/
/**
 * @brief A band goes up a decibel at a time, and without a click: a level that is none of its
 *        business stays where it is.
 */
static void test_band_goes_up_softly(void)
{
    int32_t  samples[MP3_BANDS];
    mp3_sample_t  out[MP3_BANDS];
    uint32_t granule;
    uint32_t i;

    sound.volume = 40U;
    for (granule = 0U; granule < 20U; granule++)
    {
        sound.wanted[0] = (granule < 2U) ? 0 : 12;
        mp3_sound_next(&sound, row);
        TEST_ASSERT_EQUAL_INT8((granule < 2U) ? 0 : ((granule < 14U) ? (granule - 1U) : 12),
                               sound.now[0]);
        for (i = 0U; i < MP3_BANDS; i++)
        {
            samples[i] = 1 << 24;
        }
        mp3_sound_apply(&sound, 0U, 0U, samples, out, 1U);
        for (i = 0U; (granule > 0U) && (i < MP3_BANDS); i++)
        {
            TEST_ASSERT_INT32_WITHIN(STEP, FULL / 32, out[i]);
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief Run them all.
 */
int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_nothing_set);
    RUN_TEST(test_volume);
    RUN_TEST(test_no_click);
    RUN_TEST(test_each_band);
    RUN_TEST(test_room_for_a_raised_band);
    RUN_TEST(test_silence_after_sound);
    RUN_TEST(test_another_rate);
    RUN_TEST(test_channels_apart);
    RUN_TEST(test_band_goes_up_softly);

    return UNITY_END();
}
