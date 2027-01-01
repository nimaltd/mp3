/**
 * @file        test_mp3_both.c
 * @brief       Tests of the whole library at once: it plays and records at the same time, and plays
 *              what it has recorded.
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

#include "mp3.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "fake_hal.h"
#include "unity.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

#define TWO_PI                  6.283185307179586

/* A tone for the left ear and one for the right, in parts of the rate. Both have whole waves in
   PERIOD samples. */
#define TONE_LEFT               (1000.0 / 44100.0)
#define TONE_RIGHT              (2500.0 / 44100.0)
#define PERIOD                  441U

/* Channels of the recording. */
#if (MP3_INPUT == MP3_INPUT_PDM)
#define CHANNELS                1U
#else
#define CHANNELS                2U
#endif

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static uint8_t      song[65536];
static size_t       song_len;
static uint8_t      made[65536];
static size_t       made_len;
static uint8_t      made_alone[65536];
static mp3_sample_t heard_alone[262144];
#if (MP3_INPUT == MP3_INPUT_PDM)
static double       first;
static double       second;
static double       out;
#endif

/*
 * ****************************************************************************************************
 * Tests
 * ****************************************************************************************************
*/

#if (MP3_INPUT == MP3_INPUT_PDM)
/*****************************************************************************************************/
/**
 * @brief The other side of the input: a microphone that hears a tone. Each time the next 16 bits.
 */
static int32_t tones(uint64_t at, uint32_t slot)
{
    uint64_t place = ((2U * at) + slot) * 16U;
    uint32_t bits  = 0U;
    uint32_t i;

    for (i = 0U; i < 16U; i++)
    {
        first  += (0.02 * sin((TWO_PI * TONE_LEFT * (double)(place + i)) / 64.0)) + 0.01 - out;
        second += first - (2.0 * out);
        out     = (second >= 0.0) ? 1.0 : -1.0;
        bits    = (bits << 1U) | ((out > 0.0) ? 1U : 0U);
    }

    return (int32_t)bits;
}
#else
/*****************************************************************************************************/
/**
 * @brief The other side of the input: two tones.
 */
static int32_t tones(uint64_t at, uint32_t slot)
{
    return (int32_t)lrint(12000.0 * sin(TWO_PI * (double)at * ((slot == 0U) ? TONE_LEFT :
                                                                              TONE_RIGHT)));
}
#endif

/*****************************************************************************************************/
/**
 * @brief Before each test.
 */
void setUp(void)
{
    fake_reset();
    fake_in_reset(2U);
    fake_in.source = tones;
    made_len       = 0U;
#if (MP3_INPUT == MP3_INPUT_PDM)
    first          = 0.0;
    second         = 0.0;
    out            = 1.0;
#endif
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_init());
}

/*****************************************************************************************************/
/**
 * @brief After each test: nothing is left running.
 */
void tearDown(void)
{
    (void)mp3_stop();
    (void)mp3_record_stop();
    TEST_ASSERT_FALSE(fake.running);
    TEST_ASSERT_FALSE(fake_in.running);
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
 * @brief Keep what is recorded.
 */
void mp3_encoded_cb(const uint8_t *data, size_t len)
{
    TEST_ASSERT_TRUE((made_len + len) <= sizeof(made));
    memcpy(&made[made_len], data, len);
    made_len += len;
}

/*****************************************************************************************************/
/**
 * @brief How clean a tone is in what was heard, in dB: itself to all that is not it.
 */
static double clean(uint32_t slot, double tone, size_t from, size_t count)
{
    double with_sine   = 0.0;
    double with_cosine = 0.0;
    double all         = 0.0;
    double signal;
    double value;
    size_t i;

    for (i = from; i < (from + count); i++)
    {
        value        = fake.heard[(2U * i) + slot];
        with_sine   += value * sin(TWO_PI * tone * (double)i);
        with_cosine += value * cos(TWO_PI * tone * (double)i);
        all         += value * value;
    }
    signal = (2.0 * ((with_sine * with_sine) + (with_cosine * with_cosine))) / (double)count;

    return 10.0 * log10(signal / ((all - signal) + 1.0));
}

/*****************************************************************************************************/
/**
 * @brief Playing and recording do not touch each other: both at once give the same bytes and the
 *        same sound as one after the other.
 */
static void test_at_once(void)
{
    mp3_record_info_t record;
    mp3_info_t        info;
    FILE              *from = fopen(MP3_TEST_FILES "/mpeg1_32000_directions.mp3", "rb");
    size_t            heard_len;
    size_t            alone_len;
    uint32_t          passes;
    bool              plays   = true;
    bool              records = true;

    TEST_ASSERT_NOT_NULL(from);
    song_len = fread(song, 1U, sizeof(song), from);
    (void)fclose(from);

    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(song, song_len));
    heard_len = fake.heard_len;
    TEST_ASSERT_TRUE((heard_len * sizeof(heard_alone[0])) <= sizeof(heard_alone));
    memcpy(heard_alone, fake.heard, heard_len * sizeof(heard_alone[0]));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(44100U, CHANNELS, 128U, 900U));
    alone_len = made_len;
    memcpy(made_alone, made, made_len);

    setUp();
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(44100U, CHANNELS, 128U, 900U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play_nb(song, song_len));
    for (passes = 0U; (plays || records) && (passes < 100000U); passes++)
    {
        fake_run(1000U);
        plays   = (mp3_process() == MP3_ERR_BUSY);
        records = (mp3_record_process() == MP3_ERR_BUSY);
    }
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_process());
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_process());

    TEST_ASSERT_EQUAL_size_t(alone_len, made_len);
    TEST_ASSERT_EQUAL_MEMORY(made_alone, made, made_len);
    TEST_ASSERT_EQUAL_size_t(heard_len, fake.heard_len);
    TEST_ASSERT_EQUAL_MEMORY(heard_alone, fake.heard, heard_len * sizeof(heard_alone[0]));

    mp3_info(&info);
    mp3_record_info(&record);
    TEST_ASSERT_EQUAL_UINT32(0U, info.gaps);
    TEST_ASSERT_EQUAL_UINT32(0U, record.gaps);
    TEST_ASSERT_EQUAL_UINT32(900U, record.time_ms);
}

/*****************************************************************************************************/
/**
 * @brief What was recorded is played: left is still left, and both are clean. One channel is in
 *        both ears.
 */
static void test_back(void)
{
    mp3_info_t info;

    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(44100U, CHANNELS, 192U, 1000U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(made, made_len));

    mp3_info(&info);
    TEST_ASSERT_EQUAL_UINT32(44100U, info.rate);
    TEST_ASSERT_EQUAL_UINT32(192U, info.bitrate);
    TEST_ASSERT_EQUAL_UINT32(0U, info.gaps);

    /* A second, and no more than a frame and its delay on top. */
    TEST_ASSERT_UINT32_WITHIN(40U, 1040U, info.time_ms);

    TEST_ASSERT_TRUE(clean(0U, TONE_LEFT, 8000U, 68U * PERIOD) > 40.0);
    TEST_ASSERT_TRUE(clean(1U, (CHANNELS == 1U) ? TONE_LEFT : TONE_RIGHT, 8000U, 68U * PERIOD) >
                     40.0);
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
    RUN_TEST(test_at_once);
    RUN_TEST(test_back);

    return UNITY_END();
}
