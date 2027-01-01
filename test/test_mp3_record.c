/**
 * @file        test_mp3_record.c
 * @brief       The recorder, with an input and an encoder that are not real.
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
#include <stdlib.h>
#include <string.h>

#include "fake_hal.h"
#include "main.h"
#include "unity.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* An ADC has one channel or two, and an I2S or SAI both always. A PDM microphone is one, and gives
   4 or 8 pieces of 16 bits for a sample. It is not heard until it has been awake for 150 ms. */
#if (MP3_INPUT == MP3_INPUT_PDM)
#define BOTH                    1U
#define SLOTS(rate, channels)   (((rate) <= 16000U) ? 8U : 4U)
#define WAKES(rate)             (1U + ((150U * (rate) * SLOTS(rate, 1U)) / \
                                       (1000U * MP3_INPUT_HALF)))
#else
#define BOTH                    2U
#define SLOTS(rate, channels)   ((MP3_INPUT == MP3_INPUT_ADC) ? (uint32_t)(channels) : 2U)
#define WAKES(rate)             0U
#endif

/* The first sample of each channel that is recorded, and how many come from a half. */
#define BEGIN(rate)             ((WAKES(rate) * MP3_INPUT_HALF) / SLOTS(rate, BOTH))
#define HALF_LEN(rate)          ((MP3_INPUT_HALF / SLOTS(rate, BOTH)) * BOTH)

/* The recorder takes 64 values at once. At 32 kHz so many samples of a channel are in them. */
#define PIECE                   (64U / SLOTS(32000U, BOTH))

/* How long the DMA takes for a half, in us. */
#define HALF_US(rate, channels) ((uint32_t)(((uint64_t)MP3_INPUT_HALF * 1000000U) / \
                                            ((uint64_t)(rate) * SLOTS(rate, channels))))

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

extern I2S_HandleTypeDef hi2s2;
extern SAI_HandleTypeDef hsai_BlockB1;
extern ADC_HandleTypeDef hadc1;

/* What got to the encoder. */
static int16_t   samples[2U * 48000U * 4U];
static size_t    samples_len;
static uint32_t  starts;
static uint32_t  ends;
static uint32_t  cancels;
static mp3_err_t start_result;
static uint32_t  encode_us;
static bool      encode_stops;

/* What comes in. */
static int32_t   offset;
static int32_t   loud;
static uint64_t  stop_at;

/* The input stays on after a recording, and had so many samples of each channel before it. */
static bool      stays;
static size_t    before;
#if (MP3_INPUT == MP3_INPUT_PDM)
static uint32_t  pieces;
static uint64_t  asleep;
#endif

/*
 * ****************************************************************************************************
 * Encoder
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief It begins, or not.
 */
mp3_err_t mp3_encode_start(uint32_t rate, uint8_t channels, uint16_t bitrate)
{
    (void)rate;
    (void)channels;
    (void)bitrate;
    
    /* One at a time, as the real one. */
    if (starts != (ends + cancels))
    {
        return MP3_ERR_BUSY;
    }
    starts += (start_result == MP3_ERR_NONE) ? 1U : 0U;

    return start_result;
}

/*****************************************************************************************************/
/**
 * @brief It takes samples, in its own time.
 */
mp3_err_t mp3_encode(const int16_t *data, size_t count)
{
    TEST_ASSERT_TRUE((samples_len + count) <= (sizeof(samples) / sizeof(samples[0])));
    memcpy(&samples[samples_len], data, count * sizeof(data[0]));
    samples_len += count;
    fake_run(encode_us);
    if (encode_stops)
    {
        mp3_record_stop_nb();
    }

    return MP3_ERR_NONE;
}

/*****************************************************************************************************/
/**
 * @brief It ends.
 */
mp3_err_t mp3_encode_end(void)
{
    /* The input is off before that, if it may be. */
    TEST_ASSERT_EQUAL(stays, fake_in.running);
    ends++;

    return MP3_ERR_NONE;
}

/*****************************************************************************************************/
/**
 * @brief It forgets.
 */
void mp3_encode_cancel(void)
{
    cancels++;
}

#if (MP3_INPUT == MP3_INPUT_PDM)
/*
 * ****************************************************************************************************
 * Filter of a PDM microphone, which has its own suite
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief It begins, and is told of how many pieces a sample is.
 */
void mp3_pdm_start(uint32_t slots)
{
    pieces = slots;
}

/*****************************************************************************************************/
/**
 * @brief The first piece of each sample is the sample here.
 */
void mp3_pdm_read(int32_t *data, const uint16_t *raw, size_t count)
{
    size_t i;

    TEST_ASSERT_EQUAL_size_t(0U, count % pieces);
    TEST_ASSERT_TRUE(count <= MP3_PART);
    for (i = 0U; i < count; i++)
    {
        /* Nobody may look at the others. */
        data[i] = ((i % pieces) == 0U) ? ((int16_t)raw[i] * 16) : INT32_MAX;
    }
}
#endif

/*
 * ****************************************************************************************************
 * Tests
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief A sample of noise, from its number alone: -1 to 1, x 2^19.
 */
static int32_t noise(uint64_t at, uint32_t slot)
{
    uint32_t value = ((uint32_t)at * 2654435761U) + (slot * 40503U) + 12345U;

    value ^= value >> 15U;
    value *= 2246822519U;
    value ^= value >> 13U;

    return (int32_t)(value >> 12U) - (1 << 19U);
}

/*****************************************************************************************************/
/**
 * @brief What the input has, in 20 bits: noise around a middle.
 */
static int32_t wanted_in(uint64_t at, uint32_t slot)
{
    int32_t value = (noise(at, slot) / loud) + offset;

    /* As exact as the input is. */
#if (MP3_INPUT_BITS < 20U)
    value = (value >> (20U - MP3_INPUT_BITS)) * (1 << (20U - MP3_INPUT_BITS));
#endif

    return value;
}

/*****************************************************************************************************/
/**
 * @brief The same as the input gives it. An ADC has no sign.
 */
static int32_t source(uint64_t at, uint32_t slot)
{
#if (MP3_INPUT == MP3_INPUT_PDM)
    const uint64_t piece = (2U * at) + slot;
    int32_t        value = wanted_in(piece / pieces, (uint32_t)(piece % pieces));

    /* A thump, before it is awake. */
    value = ((piece / pieces) < asleep) ? 500000 : value;
    at    = piece / pieces;
#else
    int32_t value = wanted_in(at, slot);
#endif

    if ((stop_at != 0U) && (at == stop_at))
    {
        mp3_record_stop_nb();
    }

#if (MP3_INPUT_BITS < 20U)
    return value >> (20U - MP3_INPUT_BITS);
#else
    return value * (1 << (MP3_INPUT_BITS - 20U));
#endif
}

#if (MP3_INPUT == MP3_INPUT_ADC)
/*****************************************************************************************************/
/**
 * @brief A tone of 48 samples around the middle, from its top on. Both channels have it.
 */
static int32_t tone(uint64_t at, uint32_t slot)
{
    (void)slot;

    return (int32_t)lrint((0.5 + ((0.25 / (double)MP3_INPUT_GAIN) *
                                  cos(6.283185307179586 * (double)(at % 48U) / 48.0))) *
                          (double)(1U << MP3_INPUT_BITS));
}
#endif

/*****************************************************************************************************/
/**
 * @brief Before each test: nothing was recorded, and everything is set up right.
 */
void setUp(void)
{
    fake_reset();
    fake_in_reset(BOTH);
    fake_in.source = source;
    samples_len    = 0U;
    starts         = 0U;
    ends           = 0U;
    cancels        = 0U;
    start_result   = MP3_ERR_NONE;
    encode_us      = 0U;
    encode_stops   = false;
    stop_at        = 0U;
    stays          = false;
    before         = 0U;
    loud           = 4 * (int32_t)MP3_INPUT_GAIN;
    offset         = (MP3_INPUT == MP3_INPUT_ADC) ? 400000 :
                     (MP3_INPUT == MP3_INPUT_PDM) ? 100000 : 0;
#if (MP3_INPUT == MP3_INPUT_PDM)
    asleep         = 0U;
#endif
}

/*****************************************************************************************************/
/**
 * @brief After each test: nothing is left running, whatever happened.
 */
void tearDown(void)
{
    fake_in.lost = 0U;
    fake_in.deaf = false;
    stays        = false;
    mp3_input_off();
    (void)mp3_record_stop();
    TEST_ASSERT_FALSE(fake_in.running);
    TEST_ASSERT_EQUAL_UINT32(starts, ends + cancels);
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
 * @brief Let a PDM microphone wake up. Any other one is awake.
 */
static void wake(uint32_t rate)
{
    uint32_t halves = WAKES(rate);

    for (; halves > 0U; halves--)
    {
        fake_run(HALF_US(rate, BOTH) + 1U);
        TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_record_process());
        TEST_ASSERT_EQUAL_size_t(0U, samples_len);
    }
}

/*****************************************************************************************************/
/**
 * @brief Where the recorder begins: the average of the last 1152 values of the first half for an
 *        ADC, and of the half before the recording for a PDM microphone.
 */
static double first_middle(uint32_t rate, uint8_t channels, uint32_t slot)
{
    const size_t end   = (MP3_INPUT == MP3_INPUT_ADC) ? (MP3_INPUT_HALF / channels) : BEGIN(rate);
    const size_t count = 1152U / SLOTS(rate, channels);
    double       sum   = 0.0;
    size_t       i;

    (void)rate;
    for (i = end - count; i < end; i++)
    {
        sum += wanted_in(before + i, slot);
    }

    return floor(sum / (double)count);
}

/*****************************************************************************************************/
/**
 * @brief All that was recorded is what came in, once and in order: around 0, and louder.
 */
static void check_samples(uint32_t rate, uint8_t channels, uint32_t time_ms)
{
    size_t   count = (size_t)((((uint64_t)rate * time_ms) + 999U) / 1000U);
    double   middle[2];
    double   sample;
    double   rest = 0.0;
    size_t   at;
    uint32_t slot;

    TEST_ASSERT_EQUAL_size_t(count * channels, samples_len);
    for (at = 0U; at < count; at++)
    {
        for (slot = 0U; slot < channels; slot++)
        {
            if (at == 0U)
            {
                middle[slot] = ((MP3_INPUT == MP3_INPUT_ADC) || (MP3_INPUT == MP3_INPUT_PDM))
                                   ? first_middle(rate, channels, slot) : 0.0;
            }
            sample        = wanted_in(before + at + BEGIN(rate), slot);
            sample       -= floor(middle[slot]);
            middle[slot] += sample / ((MP3_INPUT == MP3_INPUT_PDM) ? 256.0 : 1024.0);
            sample        = (sample * (double)MP3_INPUT_GAIN) / 16.0;
            TEST_ASSERT_INT32_WITHIN(1, (int32_t)sample, samples[(at * channels) + slot]);
            rest += samples[(at * channels) + slot] - sample;
        }
    }

    /* What is rounded goes up as often as down. */
    TEST_ASSERT_TRUE((samples_len < 5000U) || (fabs(rest / (double)samples_len) < 0.2));
}

/*****************************************************************************************************/
/**
 * @brief The loudest sample that was recorded, as mp3_record_info() tells it.
 */
static uint32_t loudest(void)
{
    int32_t size = 0;
    int32_t sample;
    size_t  i;

    for (i = 0U; i < samples_len; i++)
    {
        sample = (samples[i] < 0) ? -(samples[i] + 1) : samples[i];
        size   = (sample > size) ? sample : size;
    }

    return (uint32_t)size;
}

/*****************************************************************************************************/
/**
 * @brief Each rate and both channels: every sample, and no more than was asked for.
 */
static void test_samples(void)
{
    static const uint32_t rates[] = {8000U, 11025U, 12000U, 16000U, 22050U, 24000U, 32000U, 44100U,
                                     48000U, 0U};
    mp3_record_info_t     info;
    uint8_t               channels;
    size_t                i;

    for (i = 0U; rates[i] != 0U; i++)
    {
        for (channels = 1U; channels <= BOTH; channels++)
        {
            setUp();
            fake_in_reset(channels);
            fake_in.source = source;
            TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(rates[i], channels, 64U, 777U));
            check_samples(rates[i], channels, 777U);

            /* An I2S makes 32 clocks for a sample of its own, and PDM wants 64 or 128. */
            TEST_ASSERT_UINT32_WITHIN(rates[i] / 10000U, (MP3_INPUT == MP3_INPUT_PDM) ?
                                      ((rates[i] * SLOTS(rates[i], 1U)) / 2U) : rates[i],
                                      fake_in.rate);
            TEST_ASSERT_EQUAL_UINT32(1U, fake_in.starts);
            TEST_ASSERT_EQUAL_UINT32((MP3_INPUT == MP3_INPUT_ADC) ? 0U : 1U, fake_in.inits);
            TEST_ASSERT_EQUAL_UINT32(1U, ends);
            TEST_ASSERT_EQUAL_UINT32(0U, cancels);

            mp3_record_info(&info);
            TEST_ASSERT_EQUAL_UINT32(777U, info.time_ms);
            TEST_ASSERT_EQUAL_UINT32(loudest(), info.peak);
            TEST_ASSERT_EQUAL_UINT32(0U, info.gaps);
            TEST_ASSERT_FALSE(info.recording);
        }
    }

    /* A time with more samples x 1000 than 32 bits have. They would leave 24 of them. */
    setUp();
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(48000U, BOTH, 64U, 89479U));
    for (i = 0U; i < 200U; i++)
    {
        fake_run(1000U);
        TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_record_process());
    }

    /* One millisecond is 44.1 samples. */
    tearDown();
    setUp();
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(44100U, BOTH, 64U, 1U));
    check_samples(44100U, BOTH, 1U);
    TEST_ASSERT_EQUAL_size_t(BOTH * 45U, samples_len);
}

/*****************************************************************************************************/
/**
 * @brief A slave has the clock of the other side, and its own is left alone. Without one it fails.
 */
static void test_slave(void)
{
#if (MP3_INPUT != MP3_INPUT_ADC) && (MP3_INPUT != MP3_INPUT_PDM)
    uint64_t begin;

    hi2s2.Init.Mode             = I2S_MODE_SLAVE_RX;
    hsai_BlockB1.Init.AudioMode = SAI_MODESLAVE_RX;
    hi2s2.Init.AudioFreq        = 1U;

    fake_in.clock = 24000U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(24000U, BOTH, 64U, 500U));
    check_samples(24000U, BOTH, 500U);
    TEST_ASSERT_EQUAL_UINT32(24000U, fake_in.rate);
    TEST_ASSERT_EQUAL_UINT32(0U, fake_in.inits);
    TEST_ASSERT_EQUAL_UINT32(1U, hi2s2.Init.AudioFreq);

    fake_in.clock = 0U;
    samples_len   = 0U;
    begin         = fake_now();
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record(24000U, BOTH, 64U, 500U));
    TEST_ASSERT_EQUAL_size_t(0U, samples_len);
    TEST_ASSERT_UINT32_WITHIN(2000U, 101000U + (2U * HALF_US(24000U, BOTH)),
                              (uint32_t)(fake_now() - begin));
    TEST_ASSERT_EQUAL_UINT32(2U, ends);
#endif
}

/*****************************************************************************************************/
/**
 * @brief The interrupt stops coming: what there was is an MP3 all the same, and the next one works.
 */
static void test_deaf(void)
{
    uint32_t i;

    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(16000U, BOTH, 32U, 0U));
    for (i = 0U; (ends == 0U) && (i < 100000U); i++)
    {
        fake_in.deaf = (samples_len >= (BOTH * 3200U));
        (void)mp3_record_process();
        fake_run(1000U);
    }
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record_process());
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record_stop());
    check_samples(16000U, BOTH, (uint32_t)((samples_len * 1000U) / (BOTH * 16000U)));
    TEST_ASSERT_TRUE(samples_len >= (BOTH * 3200U));

    fake_in.deaf = false;
    samples_len  = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(16000U, BOTH, 32U, 300U));
    check_samples(16000U, BOTH, 300U);
}

/*****************************************************************************************************/
/**
 * @brief Where in the input a recorded piece of one channel comes from.
 */
static uint64_t find(size_t from, uint8_t channels, uint64_t first)
{
    /* The middle has moved a little, and faster for a PDM microphone. */
    const int32_t near   = (MP3_INPUT == MP3_INPUT_PDM) ? 1500 : 600;
    int32_t       middle = offset;
    int32_t       size;
    uint64_t      at;
    size_t        i;

#if (MP3_INPUT_BITS < 20U)
    /* What is cut off makes the samples half a step lower on average. */
    middle -= 1 << (19U - MP3_INPUT_BITS);
#endif

    for (at = first; at < (first + (64U * MP3_INPUT_HALF)); at++)
    {
        size = 0;
        for (i = 0U; (i < PIECE) && (size < near); i++)
        {
            size = wanted_in(at + i, 0U) - middle;
            size = abs(samples[from + (i * channels)] - ((size * (int32_t)MP3_INPUT_GAIN) / 16));
        }
        if (size < near)
        {
            return at;
        }
    }

    TEST_FAIL_MESSAGE("these samples never came in");

    return 0U;
}

/*****************************************************************************************************/
/**
 * @brief Every piece is from one place, each later than the one before. How often it jumps.
 */
static uint32_t check_pieces(uint8_t channels)
{
    uint32_t jumps = 0U;
    uint64_t due   = before + BEGIN(32000U);
    uint64_t at;
    size_t   from;

    for (from = 0U; from < samples_len; from += (size_t)PIECE * channels)
    {
        at = find(from, channels, due);
        if (at != due)
        {
            /* It goes on with a whole half, and does not lose more than it has to. */
            jumps++;
            TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)((at * SLOTS(32000U, channels)) %
                                                    MP3_INPUT_HALF));
        }
        due = at + PIECE;
    }

    return jumps;
}

/*****************************************************************************************************/
/**
 * @brief The loop comes too late: a piece is missing, and that is counted.
 */
static void test_late(void)
{
    const uint32_t    half = HALF_US(32000U, BOTH);
    mp3_record_info_t info;
    uint32_t          i;

    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(32000U, BOTH, 64U, 0U));
    wake(32000U);

    /* As late as it may be. */
    for (i = 0U; i < 10U; i++)
    {
        fake_run(half - 2U);
        TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_record_process());
    }
    mp3_record_info(&info);
    TEST_ASSERT_EQUAL_UINT32(0U, info.gaps);
    TEST_ASSERT_TRUE(info.recording);
    TEST_ASSERT_EQUAL_UINT32(0U, check_pieces(BOTH));

    /* And later, by more than one half and by more than the whole buffer. */
    fake_run((2U * half) + (half / 2U));
    (void)mp3_record_process();
    (void)mp3_record_process();
    mp3_record_info(&info);
    TEST_ASSERT_EQUAL_UINT32(1U, info.gaps);
    TEST_ASSERT_EQUAL_UINT32(1U, check_pieces(BOTH));
    fake_run((5U * half) + (half / 2U));
    (void)mp3_record_process();
    (void)mp3_record_process();
    mp3_record_info(&info);
    TEST_ASSERT_EQUAL_UINT32(2U, info.gaps);
    TEST_ASSERT_EQUAL_UINT32(2U, check_pieces(BOTH));
}

/*****************************************************************************************************/
/**
 * @brief An encoder that is slower than the input: pieces are missing, no piece is a mix of two.
 */
static void test_slow(void)
{
    mp3_record_info_t info;

    /* It takes one and a half times as long as the sound. */
    encode_us = (HALF_US(32000U, BOTH) * 3U) / (2U * (MP3_INPUT_HALF / 64U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(32000U, BOTH, 64U, 0U));
    while (samples_len < (12U * HALF_LEN(32000U)))
    {
        fake_run(100U);
        TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_record_process());
    }
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_stop());
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_process());
    mp3_record_info(&info);
    TEST_ASSERT_GREATER_THAN_UINT32(5U, info.gaps);
    TEST_ASSERT_EQUAL_UINT32(info.gaps, check_pieces(BOTH));
}

/*****************************************************************************************************/
/**
 * @brief One call encodes one half at most, whatever there is.
 */
static void test_one_half(void)
{
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(32000U, BOTH, 64U, 0U));
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_record_process());
    TEST_ASSERT_EQUAL_size_t(0U, samples_len);
    wake(32000U);
    fake_run(HALF_US(32000U, BOTH) + 20U);

    /* The next one is full at the moment this one is encoded. */
    encode_us = (HALF_US(32000U, BOTH) / (MP3_INPUT_HALF / 64U)) + 1U;
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_record_process());
    TEST_ASSERT_EQUAL_size_t(HALF_LEN(32000U), samples_len);
}

/*****************************************************************************************************/
/**
 * @brief An interrupt is lost: the other half is not taken for this one.
 */
static void test_lost_interrupt(void)
{
    mp3_record_info_t info;
    uint32_t          i;

    for (i = 0U; i < 2U; i++)
    {
        setUp();
        TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(32000U, BOTH, 64U, 0U));
        while (samples_len < ((2U + i) * HALF_LEN(32000U)))
        {
            fake_run(1000U);
            (void)mp3_record_process();
        }
        fake_in.lost = 1U;
        while (samples_len < (8U * HALF_LEN(32000U)))
        {
            fake_run(1000U);
            (void)mp3_record_process();
        }
        mp3_record_info(&info);
        TEST_ASSERT_EQUAL_UINT32(1U, info.gaps);
        TEST_ASSERT_EQUAL_UINT32(1U, check_pieces(BOTH));
        (void)mp3_record_stop();
    }
}

/*****************************************************************************************************/
/**
 * @brief It is stopped: by an interrupt, by what stores it, and by the one that records.
 */
static void test_stop(void)
{
    mp3_record_info_t info;
    size_t            len;

    /* A call that waits ends too. What was full by then is in it. */
    stop_at = 20000U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(32000U, BOTH, 64U, 0U));
    check_samples(32000U, BOTH, (uint32_t)((samples_len * 1000U) / (BOTH * 32000U)));
    TEST_ASSERT_TRUE(samples_len <= (BOTH * (20000U - BEGIN(32000U))));
    TEST_ASSERT_TRUE(samples_len > ((BOTH * (20000U - BEGIN(32000U))) - HALF_LEN(32000U)));
    TEST_ASSERT_EQUAL_UINT32(1U, ends);

    stop_at      = 0U;
    encode_stops = true;
    samples_len  = 0U;
    fake_in_reset(1U);
    fake_in.source = source;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(32000U, 1U, 64U, 0U));
    TEST_ASSERT_TRUE(samples_len <= MP3_INPUT_HALF);
    TEST_ASSERT_EQUAL_UINT32(2U, ends);

    encode_stops = false;
    samples_len  = 0U;
    fake_in_reset(BOTH);
    fake_in.source = source;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(32000U, BOTH, 64U, 0U));
    wake(32000U);
    fake_run(HALF_US(32000U, BOTH) + 100U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_stop());
    TEST_ASSERT_EQUAL_size_t(HALF_LEN(32000U), samples_len);
    TEST_ASSERT_EQUAL_UINT32(3U, ends);
    mp3_record_info(&info);
    TEST_ASSERT_FALSE(info.recording);

    /* There is nothing to stop any more, and nothing comes. */
    len = samples_len;
    fake_run(100000U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_stop());
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_process());
    TEST_ASSERT_EQUAL_size_t(len, samples_len);
    TEST_ASSERT_EQUAL_UINT32(3U, ends);
}

/*****************************************************************************************************/
/**
 * @brief mp3_record_process() tells of what nobody waited for, and of nothing else.
 */
static void test_process(void)
{
    uint32_t calls = 0U;

    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(44100U, BOTH, 128U, 250U));
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_record_nb(44100U, BOTH, 128U, 250U));
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_record(44100U, BOTH, 128U, 250U));
    while (mp3_record_process() == MP3_ERR_BUSY)
    {
        fake_run(1000U);
        calls++;
        TEST_ASSERT_TRUE(calls < 1000U);
    }
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_process());
    check_samples(44100U, BOTH, 250U);
    TEST_ASSERT_EQUAL_UINT32(1U, fake_in.starts);

    /* This one failed, and whoever waited for it knows. */
    fake_in.deaf = true;
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record(44100U, BOTH, 128U, 250U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_process());

    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(44100U, BOTH, 128U, 250U));
    fake_run(2000000U);
    (void)mp3_record_process();
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record_process());
    fake_in.deaf = false;
    samples_len  = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(44100U, BOTH, 128U, 250U));
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record_process());
}

/*****************************************************************************************************/
/**
 * @brief Too loud is as loud as it can be, and never turns around. The loudest sample is told once.
 */
static void test_loud(void)
{
    mp3_record_info_t info;
    uint32_t          full = 0U;
    size_t            i;
    int32_t           sample;

    /* All an input can have. An ADC ends at 0 and at 2^20. */
    loud   = 1;
    offset = (MP3_INPUT == MP3_INPUT_ADC) ? (1 << 19U) : 0;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(16000U, BOTH, 32U, 500U));
    for (i = 0U; i < samples_len; i++)
    {
        /* The middle moves with noise this loud: only near 0 the sign may be another. */
        sample = wanted_in((i / BOTH) + BEGIN(16000U), (uint32_t)(i % BOTH)) - offset;
        full  += ((samples[i] == INT16_MAX) || (samples[i] == INT16_MIN)) ? 1U : 0U;
        if (abs(sample) > 100000)
        {
            TEST_ASSERT_TRUE((sample > 0) == (samples[i] > 0));
        }
    }
    TEST_ASSERT_TRUE((MP3_INPUT_GAIN == 1U) || (full > (samples_len / 2U)));
    mp3_record_info(&info);
    TEST_ASSERT_TRUE(info.peak > 32000U);
    TEST_ASSERT_EQUAL_UINT32(loudest(), info.peak);
    TEST_ASSERT_TRUE((MP3_INPUT_GAIN == 1U) || (info.peak == 32767U));
    mp3_record_info(&info);
    TEST_ASSERT_EQUAL_UINT32(0U, info.peak);
}

/*****************************************************************************************************/
/**
 * @brief Silence around another middle: no click at the beginning, and around 0 soon.
 */
static void test_middle(void)
{
    size_t i;

    loud   = 1 << 20U;
    offset = ((MP3_INPUT == MP3_INPUT_ADC) || (MP3_INPUT == MP3_INPUT_PDM)) ? 300000 :
                                                    (160 / (int32_t)MP3_INPUT_GAIN) * 16;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(44100U, BOTH, 128U, 600U));
    for (i = 0U; i < samples_len; i++)
    {
        TEST_ASSERT_INT32_WITHIN((offset == 300000) ? 1 : 161, 0, samples[i]);
        if (i > (BOTH * 15000U))
        {
            TEST_ASSERT_INT32_WITHIN(1, 0, samples[i]);
        }
    }
}

#if (MP3_INPUT == MP3_INPUT_ADC)
/*****************************************************************************************************/
/**
 * @brief Begun while a tone is on, at its top: not louder than the tone.
 */
static void test_middle_in_sound(void)
{
    mp3_record_info_t info;

    /* 1 kHz, as loud as half of what 16 bits hold. The first sample alone as the middle would make
       it twice as loud. */
    fake_in.source = tone;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(48000U, BOTH, 128U, 100U));
    mp3_record_info(&info);
    TEST_ASSERT_UINT32_WITHIN(200U, 16384U, info.peak);
}
#endif

/*****************************************************************************************************/
/**
 * @brief Let it go on for so many halves, and come by often.
 */
static void run_halves(uint32_t halves)
{
    uint32_t i;

    for (i = 0U; i < (8U * halves); i++)
    {
        fake_run(HALF_US(32000U, BOTH) / 8U);
        (void)mp3_record_process();
    }
}

/*****************************************************************************************************/
/**
 * @brief A recording begins now, in the half that comes after so many. A microphone that is not
 *        awake yet makes it wait.
 */
static void begins_after(uint32_t halves)
{
    samples_len = 0U;
    before      = ((halves > WAKES(32000U)) ? (halves - WAKES(32000U)) : 0U) *
                  (HALF_LEN(32000U) / BOTH);
}

/*****************************************************************************************************/
/**
 * @brief An input that was on before: it begins at once, and stays on between two recordings.
 */
static void test_on(void)
{
    const uint32_t    half   = HALF_US(32000U, BOTH);
    const uint32_t    halves = 3U + WAKES(32000U);
    const uint64_t    begin  = fake_now();
    mp3_record_info_t info;

    stays = true;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_input_on(32000U, BOTH));
    TEST_ASSERT_TRUE(fake_in.running);
    fake_run((halves * half) + (half / 2U));
    (void)mp3_record_process();
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_input_on(32000U, BOTH));
    TEST_ASSERT_EQUAL_size_t(0U, samples_len);

    /* The half that is filled just now is the first one. */
    begins_after(halves);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(32000U, BOTH, 64U, 0U));
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_input_on(32000U, BOTH));
    run_halves(5U);

    /* It ends with what there is at the stop, and not with what comes while that is encoded. */
    encode_us = (2U * half) / (3U * (MP3_INPUT_HALF / 64U));
    fake_run((half / 2U) + 200U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_stop());
    TEST_ASSERT_EQUAL_size_t(6U * HALF_LEN(32000U), samples_len);
    check_samples(32000U, BOTH, 6U * (half / 1000U));
    mp3_record_info(&info);
    TEST_ASSERT_EQUAL_UINT32(0U, info.gaps);
    encode_us = 0U;

    /* The next one, a while later. */
    fake_run(20U * half);
    begins_after((uint32_t)((fake_now() - begin) / half));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(32000U, BOTH, 64U, 250U));
    check_samples(32000U, BOTH, 250U);
    TEST_ASSERT_TRUE(fake_in.running);
    TEST_ASSERT_EQUAL_UINT32(1U, fake_in.starts);

    /* A CPU that is much too slow does not run after the input for ever. */
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(32000U, BOTH, 64U, 0U));
    run_halves(3U);
    fake_run(half);
    encode_us = 3U * half;
    mp3_record_stop_nb();
    (void)mp3_record_process();
    (void)mp3_record_process();
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_process());
    encode_us = 0U;

    mp3_input_off();
    TEST_ASSERT_FALSE(fake_in.running);
    mp3_input_off();
}

/*****************************************************************************************************/
/**
 * @brief Switched off in a recording: that goes on to its end. Recorded while it wakes up: that
 *        waits for it.
 */
static void test_off(void)
{
    stays = true;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_input_on(32000U, BOTH));
    fake_run(HALF_US(32000U, BOTH) + 100U);
    begins_after(1U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(32000U, BOTH, 64U, 300U));
    run_halves(2U);
    stays = false;
    mp3_input_off();
    TEST_ASSERT_TRUE(fake_in.running);
    run_halves(30U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_process());
    check_samples(32000U, BOTH, 300U);
    TEST_ASSERT_FALSE(fake_in.running);
    TEST_ASSERT_EQUAL_UINT32(1U, fake_in.starts);
}

/*****************************************************************************************************/
/**
 * @brief On for another rate, or dead: it begins anew, and stays on after that as well.
 */
static void test_on_again(void)
{
    stays = true;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_input_on(48000U, BOTH));
    fake_run(500000U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(32000U, BOTH, 64U, 250U));
    check_samples(32000U, BOTH, 250U);
    TEST_ASSERT_EQUAL_UINT32(2U, fake_in.starts);
    TEST_ASSERT_TRUE(fake_in.running);

    /* Its interrupts stopped while nobody recorded. */
    fake_in.deaf = true;
    fake_run(1000000U);
    fake_in.deaf = false;
    samples_len  = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(32000U, BOTH, 64U, 250U));
    check_samples(32000U, BOTH, 250U);
    TEST_ASSERT_EQUAL_UINT32(3U, fake_in.starts);

    /* And while somebody did. */
    fake_in.deaf = true;
    stays        = false;
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record(32000U, BOTH, 64U, 250U));
    TEST_ASSERT_FALSE(fake_in.running);
    fake_in.deaf = false;
    stays        = true;
    samples_len  = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(32000U, BOTH, 64U, 250U));
    check_samples(32000U, BOTH, 250U);
    TEST_ASSERT_TRUE(fake_in.running);

#if (MP3_INPUT == MP3_INPUT_I2S) || (MP3_INPUT == MP3_INPUT_SAI)
    /* One channel is not two. */
    samples_len = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(32000U, 1U, 64U, 250U));
    check_samples(32000U, 1U, 250U);
    TEST_ASSERT_EQUAL_UINT32(5U, fake_in.starts);
#endif
}

#if (MP3_INPUT == MP3_INPUT_PDM)
/*****************************************************************************************************/
/**
 * @brief The microphone wakes up with a thump of 150 ms, and nothing of it is heard.
 */
static void test_thump(void)
{
    static const uint32_t rates[] = {8000U, 16000U, 22050U, 48000U, 0U};
    size_t                i;

    for (i = 0U; rates[i] != 0U; i++)
    {
        setUp();

        /* The middle is found in the last 1152 of the half behind it. */
        asleep = BEGIN(rates[i]) - (1152U / SLOTS(rates[i], 1U));
        TEST_ASSERT_TRUE(BEGIN(rates[i]) >= ((rates[i] * 150U) / 1000U));
        TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(rates[i], 1U, 64U, 300U));
        check_samples(rates[i], 1U, 300U);
    }

    /* A loop that stays away meanwhile loses nothing that was wanted. */
    setUp();
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record_nb(32000U, 1U, 64U, 0U));
    fake_run((2U * WAKES(32000U) * HALF_US(32000U, 1U)) + 10U);
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_record_process());
    TEST_ASSERT_EQUAL_size_t(0U, samples_len);
    fake_run(HALF_US(32000U, 1U));
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_record_process());
    TEST_ASSERT_EQUAL_size_t(HALF_LEN(32000U), samples_len);
    TEST_ASSERT_TRUE(find(0U, 1U, BEGIN(32000U)) == (2U * BEGIN(32000U)));
}
#endif

/*****************************************************************************************************/
/**
 * @brief It cannot start: nothing is left of it, and the next one can.
 */
static void test_refused(void)
{
    start_result = MP3_ERR_FORMAT;
    TEST_ASSERT_EQUAL(MP3_ERR_FORMAT, mp3_record(44101U, BOTH, 128U, 250U));
    TEST_ASSERT_EQUAL(MP3_ERR_FORMAT, mp3_record_nb(44101U, BOTH, 128U, 250U));
    TEST_ASSERT_EQUAL(MP3_ERR_FORMAT, mp3_input_on(44101U, BOTH));
    TEST_ASSERT_EQUAL_UINT32(0U, fake_in.starts);
    TEST_ASSERT_EQUAL_UINT32(0U, cancels);

    start_result    = MP3_ERR_NONE;
    fake_in.refuses = true;
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record(44100U, BOTH, 128U, 250U));
    TEST_ASSERT_EQUAL_UINT32(1U, cancels);
    fake_in.refuses = false;

#if (MP3_INPUT == MP3_INPUT_ADC)
    fake_in.no_timer = true;
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record_nb(44100U, BOTH, 128U, 250U));
    TEST_ASSERT_EQUAL_UINT32(2U, cancels);
    fake_in.no_timer = false;
#endif
    fake_run(500000U);
    TEST_ASSERT_EQUAL_UINT32(0U, ends);

    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(44100U, BOTH, 128U, 250U));
    check_samples(44100U, BOTH, 250U);
}

/*****************************************************************************************************/
/**
 * @brief It says so, and nothing was started.
 */
static void check_wrong(void)
{
    uint32_t old = fake_in.starts;

    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record(44100U, BOTH, 128U, 250U));
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_input_on(44100U, BOTH));
    TEST_ASSERT_EQUAL_UINT32(old, fake_in.starts);
    TEST_ASSERT_FALSE(fake_in.running);
    fake_in_reset(BOTH);
    fake_in.source = source;
}

/*****************************************************************************************************/
/**
 * @brief Each thing CubeMX can have set up wrong.
 */
static void test_setup(void)
{
    const size_t step = (MP3_INPUT_BITS <= 16U) ? 2U :
#if (MP3_INPUT == MP3_INPUT_I2S) && defined(SPI_DR_DR)
                                                  2U;
#else
                                                  4U;
#endif

    fake_in_dma_setup(1U, step, true, true, DMA_PERIPH_TO_MEMORY);
    check_wrong();
    fake_in_dma_setup(step, 1U, true, true, DMA_PERIPH_TO_MEMORY);
    check_wrong();
    fake_in_dma_setup(6U - step, step, true, true, DMA_PERIPH_TO_MEMORY);
    check_wrong();
    fake_in_dma_setup(step, 6U - step, true, true, DMA_PERIPH_TO_MEMORY);
    check_wrong();
    fake_in_dma_setup(step, step, false, true, DMA_PERIPH_TO_MEMORY);
    check_wrong();
    fake_in_dma_setup(step, step, true, false, DMA_PERIPH_TO_MEMORY);
    check_wrong();
    fake_in_dma_setup(step, step, true, true, DMA_MEMORY_TO_PERIPH);
    check_wrong();
    fake_in_dma_setup(step, step, true, true, DMA_MEMORY_TO_MEMORY);
    check_wrong();
#if defined(DMA_LINKEDLIST)
    fake_in_dma_unlink(false);
    check_wrong();
    fake_in_dma_unlink(true);
    check_wrong();
#endif

#if (MP3_INPUT == MP3_INPUT_PDM)
    hi2s2.hdmarx = NULL;
    check_wrong();
    hi2s2.Init.Mode = I2S_MODE_MASTER_TX;
    check_wrong();

    /* Nobody would give the microphone a clock. */
    hi2s2.Init.Mode = I2S_MODE_SLAVE_RX;
    check_wrong();

    /* 16 zeros between 16 bits. */
    hi2s2.Init.DataFormat = I2S_DATAFORMAT_16B_EXTENDED;
    check_wrong();
    hi2s2.Init.DataFormat = I2S_DATAFORMAT_32B;
    check_wrong();

    /* There is one microphone. */
    TEST_ASSERT_EQUAL(MP3_ERR_INPUT, mp3_record(44100U, 2U, 128U, 250U));
    TEST_ASSERT_EQUAL_UINT32(0U, fake_in.starts);
#elif (MP3_INPUT == MP3_INPUT_I2S)
    hi2s2.hdmarx = NULL;
    check_wrong();
    hi2s2.Init.Mode = I2S_MODE_MASTER_TX;
    check_wrong();
    hi2s2.Init.Mode = I2S_MODE_SLAVE_TX;
    check_wrong();
    hi2s2.Init.DataFormat = (MP3_INPUT_BITS == 24U) ? I2S_DATAFORMAT_32B : I2S_DATAFORMAT_24B;
    check_wrong();
    hi2s2.Init.DataFormat = (MP3_INPUT_BITS == 16U) ? I2S_DATAFORMAT_32B : I2S_DATAFORMAT_16B;
    check_wrong();
#if (MP3_INPUT_BITS == 24U) && !defined(SPI_DR_DR)
    hi2s2.Init.Data24BitAlignment = I2S_DATA_24BIT_ALIGNMENT_LEFT;
    check_wrong();
#endif
#if (MP3_INPUT_BITS == 16U)
    /* 16 bits in a slot of 32 are 16 bits. */
    hi2s2.Init.DataFormat = I2S_DATAFORMAT_16B_EXTENDED;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_record(44100U, BOTH, 128U, 250U));
    check_samples(44100U, BOTH, 250U);
#endif
#elif (MP3_INPUT == MP3_INPUT_SAI)
    hsai_BlockB1.hdmarx = NULL;
    check_wrong();
    hsai_BlockB1.Init.AudioMode = SAI_MODEMASTER_TX;
    check_wrong();
    hsai_BlockB1.Init.AudioMode = SAI_MODESLAVE_TX;
    check_wrong();
    hsai_BlockB1.Init.DataSize = (MP3_INPUT_BITS == 24U) ? SAI_DATASIZE_32 : SAI_DATASIZE_24;
    check_wrong();
    hsai_BlockB1.Init.DataSize = (MP3_INPUT_BITS == 16U) ? SAI_DATASIZE_32 : SAI_DATASIZE_16;
    check_wrong();
#else
    hadc1.DMA_Handle = NULL;
    check_wrong();
    hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    check_wrong();
    htim3.Instance = NULL;
    check_wrong();
#if defined(ADC_SQR1_L)
    hadc1.Init.NbrOfConversion = 1U;
    check_wrong();
    hadc1.Init.NbrOfConversion = 3U;
    check_wrong();
#endif
#endif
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
    RUN_TEST(test_samples);
    RUN_TEST(test_slave);
    RUN_TEST(test_deaf);
    RUN_TEST(test_late);
    RUN_TEST(test_slow);
    RUN_TEST(test_one_half);
    RUN_TEST(test_lost_interrupt);
    RUN_TEST(test_stop);
    RUN_TEST(test_process);
    RUN_TEST(test_loud);
    RUN_TEST(test_middle);
#if (MP3_INPUT == MP3_INPUT_ADC)
    RUN_TEST(test_middle_in_sound);
#endif
    RUN_TEST(test_on);
    RUN_TEST(test_off);
    RUN_TEST(test_on_again);
#if (MP3_INPUT == MP3_INPUT_PDM)
    RUN_TEST(test_thump);
#endif
    RUN_TEST(test_refused);
    RUN_TEST(test_setup);

    return UNITY_END();
}
