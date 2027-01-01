/**
 * @file        test_mp3_pdm.c
 * @brief       Tests of the filter behind a PDM microphone.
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

#define TWO_PI                  6.283185307179586

/* A sample is so large when every bit is 1. */
#define FULL                    524288.0

/* The filter looks at less than 26 samples, of at most 128 bits. */
#define REACH                   26U
#define COUNT                   80U
#define ROUNDS                  8U

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static uint16_t raw[4096U * 8U];
static int32_t  samples[4096U * 8U];

/* What a single bit does to the samples behind it. */
static double   shape[REACH * 128U];

/*
 * ****************************************************************************************************
 * Tests
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Nothing to do before a test.
 */
void setUp(void)
{
}

/*****************************************************************************************************/
/**
 * @brief And nothing after it.
 */
void tearDown(void)
{
}

/*****************************************************************************************************/
/**
 * @brief A NULL where none may be.
 */
void assert_failed(uint8_t *where, uint32_t line)
{
    (void)where;
    (void)line;
    TEST_FAIL_MESSAGE("assert_param");
}

/*****************************************************************************************************/
/**
 * @brief Any bits.
 */
static void fill(uint32_t value)
{
    size_t i;

    for (i = 0U; i < (sizeof(raw) / sizeof(raw[0])); i++)
    {
        value  = (value * 1664525U) + 1013904223U;
        raw[i] = (uint16_t)(value >> 16U);
    }
}

/*****************************************************************************************************/
/**
 * @brief Filter so many samples from raw, from the beginning, with so many pieces in a call.
 */
static void run(uint32_t slots, size_t count, size_t pieces)
{
    size_t at;

    memset(samples, 0x55, sizeof(samples));
    mp3_pdm_start(slots);
    for (at = 0U; at < (count * slots); at += pieces)
    {
        mp3_pdm_read(&samples[at], &raw[at], pieces);
    }
}

/*****************************************************************************************************/
/**
 * @brief Find out what each bit does: turn one around among any others, and see what changes. What
 *        is rounded gets lost in the average of ROUNDS.
 */
static void find_shape(uint32_t slots)
{
    const uint32_t bits = 16U * slots;
    int32_t        before[COUNT];
    double         change;
    uint32_t       at;
    uint16_t       *place;
    uint16_t       mask;
    uint32_t       bit;
    uint32_t       i;

    for (bit = 0U; bit < (ROUNDS * bits); bit++)
    {
        if ((bit % bits) == 0U)
        {
            fill(bit + 1U);
            run(slots, COUNT, 2U * slots);
            for (i = 0U; i < COUNT; i++)
            {
                before[i] = samples[i * slots];
            }
        }

        /* The oldest bit of a piece is its highest one. */
        place   = &raw[(40U * slots) + ((bit % bits) / 16U)];
        mask    = (uint16_t)(0x8000U >> (bit % 16U));
        *place ^= mask;
        run(slots, COUNT, 2U * slots);
        for (i = 0U; i < REACH; i++)
        {
            /* From -1 to 1, or back. */
            change = (samples[(40U + i) * slots] - before[40U + i]) / (2.0 * ROUNDS);
            at     = ((i + 1U) * bits) - 1U - (bit % bits);
            change    = ((*place & mask) != 0U) ? change : -change;
            shape[at] = (bit < bits) ? change : (shape[at] + change);
        }
        *place ^= mask;
    }
}

/*****************************************************************************************************/
/**
 * @brief How much of a tone gets through, in dB. Its height is in parts of the rate of the samples.
 */
static double level(uint32_t slots, double tone)
{
    const uint32_t bits        = 16U * slots;
    double         with_sine   = 0.0;
    double         with_cosine = 0.0;
    uint32_t       i;

    for (i = 0U; i < (REACH * bits); i++)
    {
        with_sine   += shape[i] * sin((TWO_PI * tone * i) / bits);
        with_cosine += shape[i] * cos((TWO_PI * tone * i) / bits);
    }

    return 10.0 * log10((((with_sine * with_sine) + (with_cosine * with_cosine)) / (FULL * FULL)) +
                        1.0e-12);
}

/*****************************************************************************************************/
/**
 * @brief All tones up to 0.42 of the rate get through as loud as they are, and none from 0.58 on,
 *        up to the highest one there is in the bits.
 */
static void test_tones(void)
{
    uint32_t slots;
    uint32_t i;

    for (slots = 4U; slots <= 8U; slots += 4U)
    {
        find_shape(slots);
        for (i = 0U; i <= 42U; i++)
        {
            TEST_ASSERT_DOUBLE_WITHIN((slots == 4U) ? 0.1 : 0.35, 0.0, level(slots, i / 100.0));
        }
        for (i = 0U; (0.58 + (i / 50.0)) <= (8.0 * slots); i++)
        {
            TEST_ASSERT_TRUE(level(slots, 0.58 + (i / 50.0)) < -70.0);
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief The loudest bits there are fit, and so do those that are the worst for the sums.
 */
static void test_loud(void)
{
    uint32_t slots;
    uint32_t i;
    uint32_t bits;
    double   worst;

    for (slots = 4U; slots <= 8U; slots += 4U)
    {
        memset(raw, 0xFF, sizeof(raw));
        run(slots, COUNT, 8U);
        TEST_ASSERT_INT32_WITHIN(20, (int32_t)FULL, samples[(COUNT - 1U) * slots]);
        memset(raw, 0x00, sizeof(raw));
        run(slots, COUNT, 8U);
        TEST_ASSERT_INT32_WITHIN(20, -(int32_t)FULL, samples[(COUNT - 1U) * slots]);

        /* Each bit as it adds to the last sample. */
        find_shape(slots);
        worst = 0.0;
        bits  = COUNT * 16U * slots;
        memset(raw, 0x00, sizeof(raw));
        for (i = 0U; i < (REACH * 16U * slots); i++)
        {
            worst += fabs(shape[i]);
            if (shape[i] > 0.0)
            {
                raw[((bits - 1U) - i) / 16U] |= (uint16_t)(1U << (i % 16U));
            }
        }
        run(slots, COUNT, 8U);
        TEST_ASSERT_TRUE(worst > (1.5 * FULL));
        TEST_ASSERT_DOUBLE_WITHIN(1500.0, worst, samples[(COUNT - 1U) * slots]);
    }
}

/*****************************************************************************************************/
/**
 * @brief It makes no difference how many pieces come at once, and only each slots-th place is
 *        written.
 */
static void test_pieces(void)
{
    static int32_t whole[256U * 8U];
    uint32_t       slots;
    size_t         pieces;
    size_t         i;

    fill(1U);
    for (slots = 4U; slots <= 8U; slots += 4U)
    {
        run(slots, 256U, MP3_PART);
        memcpy(whole, samples, 256U * slots * sizeof(whole[0]));
        for (i = 0U; i < (256U * slots); i++)
        {
            TEST_ASSERT_TRUE(((i % slots) == 0U) || (samples[i] == 0x55555555));
        }
        for (pieces = slots; pieces < MP3_PART; pieces *= 2U)
        {
            /* What was there before is forgotten: this begins from nothing again. */
            run(slots, 256U, pieces);
            TEST_ASSERT_EQUAL_INT32_ARRAY(whole, samples, 256U * slots);
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief A tone as a microphone gives it: bits that are right on average, and much noise above it.
 */
static void test_microphone(void)
{
    const double tone = 100.0 / 1024.0;
    double       first;
    double       second;
    double       out;
    double       with_sine;
    double       with_cosine;
    double       all;
    double       value;
    uint32_t     slots;
    uint32_t     i;
    uint32_t     bit;

    for (slots = 4U; slots <= 8U; slots += 4U)
    {
        first  = 0.0;
        second = 0.0;
        out    = 1.0;
        memset(raw, 0, sizeof(raw));
        for (i = 0U; i < (2048U * slots); i++)
        {
            for (bit = 0U; bit < 16U; bit++)
            {
                first  += (0.5 * sin((TWO_PI * tone * ((i * 16U) + bit)) / (16.0 * slots))) - out;
                second += first - (2.0 * out);
                out     = (second >= 0.0) ? 1.0 : -1.0;
                raw[i]  = (uint16_t)((raw[i] << 1U) | ((out > 0.0) ? 1U : 0U));
            }
        }
        run(slots, 2048U, MP3_PART);

        with_sine   = 0.0;
        with_cosine = 0.0;
        all         = 0.0;
        for (i = 1024U; i < 2048U; i++)
        {
            value        = samples[i * slots] / FULL;
            with_sine   += value * sin(TWO_PI * tone * i);
            with_cosine += value * cos(TWO_PI * tone * i);
            all         += value * value;
        }
        value = (2.0 * ((with_sine * with_sine) + (with_cosine * with_cosine))) / 1024.0;
        TEST_ASSERT_DOUBLE_WITHIN(0.005, 0.5, sqrt((2.0 * value) / 1024.0));
        TEST_ASSERT_TRUE((10.0 * log10(value / (all - value))) > 60.0);
    }
}

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Run the suite.
 */
int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_tones);
    RUN_TEST(test_loud);
    RUN_TEST(test_pieces);
    RUN_TEST(test_microphone);

    return UNITY_END();
}
