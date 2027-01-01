/**
 * @file        test_mp3_player.c
 * @brief       Host tests of the player: whole files, sample by sample as the DMA plays them.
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
#include <stdio.h>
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

/* 576 samples of both channels: the player makes that many at a time. */
#define PIECE                   (2U * MP3_LINES)

/* As late as a loop may come: just less than a half plays. The bytes it sent have to last. */
#define LATE_US                 (13000U * ((MP3_BUFFER < 2U) ? MP3_BUFFER : 2U))

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

extern I2S_HandleTypeDef hi2s1;
extern SAI_HandleTypeDef hsai_BlockA1;
extern DAC_HandleTypeDef hdac1;
extern TIM_HandleTypeDef htim6;

static uint8_t      file[131072];
static size_t       file_len;
static uint8_t      piece[4096];
static mp3_sample_t wanted[2U * 48000U * 12U];
static size_t       wanted_len;
static mp3_info_t   started_info;
static uint32_t     started;
static uint32_t     ended;
static mp3_err_t    ended_reason;

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static mp3_sample_t shaped(int32_t sample);
static int32_t      plain(mp3_sample_t sample);
static size_t       without_silence(mp3_sample_t *samples, size_t len);

/*
 * ****************************************************************************************************
 * Tests
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Before each test: a player that was just started, and nothing heard.
 */
void setUp(void)
{
    fake_reset();
    started = 0U;
    ended   = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_init());
}

/*****************************************************************************************************/
/**
 * @brief After each test: nothing is left running, whatever happened.
 */
void tearDown(void)
{
    fake.lost = 0U;
    fake.deaf = false;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_stop());
    TEST_ASSERT_FALSE(fake.running);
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
 * @brief A song begins.
 */
void mp3_started_cb(const mp3_info_t *info)
{
    started++;
    started_info = *info;
}

/*****************************************************************************************************/
/**
 * @brief A song is over.
 */
void mp3_ended_cb(mp3_err_t reason)
{
    ended++;
    ended_reason = reason;
}

/*****************************************************************************************************/
/**
 * @brief Read a file of test/files behind what there is.
 */
static void load(const char *name, bool first)
{
    char path[512];
    FILE *from;

    file_len = first ? 0U : file_len;
    (void)snprintf(path, sizeof(path), "%s/%s", MP3_TEST_FILES, name);
    from = fopen(path, "rb");
    TEST_ASSERT_NOT_NULL_MESSAGE(from, path);
    file_len += fread(&file[file_len], 1U, sizeof(file) - file_len, from);
    (void)fclose(from);
}

/*****************************************************************************************************/
/**
 * @brief What the file has to sound like, made by the decoder alone.
 */
static void make_wanted(uint8_t volume)
{
    static mp3_stream_t  stream;
    static mp3_decoder_t decoder;
    static mp3_sound_t   sound;
    mp3_sample_t         samples[2U * MP3_LINES];
    mp3_frame_t          frame;
    const uint8_t        *data;
    size_t               at = 0U;
    size_t               i;

    memset(&stream, 0, sizeof(stream));
    memset(&decoder, 0, sizeof(decoder));
    memset(&sound, 0, sizeof(sound));
    sound.volume = volume;
    wanted_len   = 0U;

    while (!stream.ended)
    {
        stream.ended = (at == file_len);
        while (mp3_stream_next(&stream, &frame, &data))
        {
            mp3_decoder_frame(&decoder, &frame, data);
            while (mp3_decoder_granule(&decoder, &sound, samples))
            {
                for (i = 0U; i < (2U * MP3_LINES); i++)
                {
                    wanted[wanted_len] = shaped(samples[(frame.channels == 1U) ? (i / 2U) : i]);
                    wanted_len++;
                }
            }
        }
        at += mp3_stream_put(&stream, &file[at], file_len - at);
    }
}

/*****************************************************************************************************/
/**
 * @brief A sample as this output takes it.
 */
static mp3_sample_t shaped(int32_t sample)
{
#if (MP3_OUTPUT == MP3_OUTPUT_DAC)
    return (mp3_sample_t)(sample - 32768);
#elif (MP3_OUTPUT == MP3_OUTPUT_PWM)
    /* 250 MHz / 48 kHz = 5208 steps. */
    return (mp3_sample_t)(((sample + 32768) * 5208) / 65536);
#elif (MP3_OUTPUT == MP3_OUTPUT_I2S) && (MP3_BITS == 24U) && defined(SPI_DR_DR)
    return (int32_t)((((uint32_t)sample >> 8U) & 0xFFFFU) | (((uint32_t)sample & 0xFFU) << 24U));
#else
    return (mp3_sample_t)sample;
#endif
}

/*****************************************************************************************************/
/**
 * @brief All of the file was heard, once and in order, and nothing but silence behind it.
 */
static void check_heard(void)
{
    size_t i;

    TEST_ASSERT_TRUE(fake.heard_len >= wanted_len);
    TEST_ASSERT_TRUE(fake.heard_len < (wanted_len + (3U * MP3_HALF)));
    TEST_ASSERT_EQUAL_MEMORY(wanted, fake.heard, wanted_len * sizeof(wanted[0]));
    for (i = wanted_len; i < fake.heard_len; i++)
    {
        TEST_ASSERT_EQUAL_INT32(MP3_SILENCE, fake.heard[i]);
    }
    TEST_ASSERT_EQUAL_UINT32(0U, fake.torn);
    TEST_ASSERT_FALSE(fake.running);

    /* And no click: the DMA is a little into the next half when it is stopped, and then the pins
       stay where they are. */
    TEST_ASSERT_EQUAL_INT32(MP3_SILENCE, fake.last);
#if (MP3_OUTPUT == MP3_OUTPUT_DAC) || (MP3_OUTPUT == MP3_OUTPUT_PWM)
    TEST_ASSERT_EQUAL_HEX32(3U, fake.on);
#endif
}

/*****************************************************************************************************/
/**
 * @brief Take each piece of 576 samples that is all silence out of what was heard, and out of what
 *        was wanted. How many there were in what was heard.
 */
static size_t take_silence_out(void)
{
    size_t taken = fake.heard_len;

    fake.heard_len = without_silence(fake.heard, fake.heard_len);
    wanted_len     = without_silence(wanted, wanted_len);

    return (taken - fake.heard_len) / PIECE;
}

/*****************************************************************************************************/
/**
 * @brief Take each silent piece out of these samples. How many samples are left.
 */
static size_t without_silence(mp3_sample_t *samples, size_t len)
{
    size_t from;
    size_t to = 0U;
    size_t i;

    for (from = 0U; from < len; from += PIECE)
    {
        /* The first two may be out before the interrupt makes the rest silent. */
        for (i = 2U; (i < PIECE) && (samples[from + i] == MP3_SILENCE); i++)
        {
            /* Go on. */
        }
        if (i != PIECE)
        {
            memmove(&samples[to], &samples[from], PIECE * sizeof(samples[0]));
            to += PIECE;
        }
    }

    return to;
}

/*****************************************************************************************************/
/**
 * @brief Each kind of file in one call: rate, sound and end are right.
 */
static void test_play(void)
{
    static const struct
    {
        const char *name;
        uint32_t   rate;
        uint16_t   bitrate;
        uint8_t    channels;

    } files[] =
    {
        {"mpeg1_44100_stereo.mp3", 44100U, 128U, 2U},
        {"mpeg1_32000_directions.mp3", 32000U, 96U, 2U},
        {"mpeg2_22050_directions.mp3", 22050U, 64U, 2U},
        {"mpeg2_16000_mono.mp3", 16000U, 24U, 1U},
        {NULL, 0U, 0U, 0U},
    };
    mp3_info_t info;
    size_t     i;

    for (i = 0U; files[i].name != NULL; i++)
    {
        setUp();
        load(files[i].name, true);
        make_wanted(50U);
        TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, file_len));
        check_heard();

        TEST_ASSERT_UINT32_WITHIN(2U, files[i].rate, fake.rate);
#if (MP3_OUTPUT == MP3_OUTPUT_PWM)
        /* The pulses are too fast to be heard, whatever the rate of the song is. */
        TEST_ASSERT_UINT32_WITHIN(8010U, 40000U, fake.pulses);
#endif
        TEST_ASSERT_EQUAL_UINT32(1U, fake.starts);
        TEST_ASSERT_EQUAL_UINT32(1U, started);
        TEST_ASSERT_EQUAL_UINT32(files[i].rate, started_info.rate);
        TEST_ASSERT_EQUAL_UINT32(files[i].bitrate, started_info.bitrate);
        TEST_ASSERT_EQUAL_UINT32(files[i].channels, started_info.channels);
        TEST_ASSERT_TRUE(started_info.playing);
        TEST_ASSERT_EQUAL_UINT32(1U, ended);
        TEST_ASSERT_EQUAL(MP3_ERR_NONE, ended_reason);

        mp3_info(&info);
        TEST_ASSERT_FALSE(info.playing);
        TEST_ASSERT_EQUAL_UINT32(0U, info.gaps);
        TEST_ASSERT_EQUAL_UINT32(((wanted_len / 2U) * 1000U) / files[i].rate, info.time_ms);
    }
}

/*****************************************************************************************************/
/**
 * @brief From a card, in pieces of any size, and two songs one after the other.
 */
static void test_write(void)
{
    static const size_t pieces[] = {1U, 7U, 512U, 4096U, 0U, 333U, 1024U};
    size_t              at;
    size_t              len;
    size_t              i;
    uint32_t            song;
    mp3_info_t          info;

    load("mpeg1_44100_stereo.mp3", true);
    make_wanted(50U);
    for (song = 0U; song < 2U; song++)
    {
        i              = 0U;
        fake.heard_len = 0U;
        for (at = 0U; at < file_len; at += len)
        {
            len = pieces[i % 7U];
            len = (len > (file_len - at)) ? (file_len - at) : len;
            i++;
            memcpy(piece, &file[at], len);
            TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_write(piece, len));
            memset(piece, 0xFF, sizeof(piece));

            /* The next read of the card takes its time. What mp3_write() left is enough for it:
               a whole half, and the bytes it has not decoded. */
            fake_run((len >= 512U) ? LATE_US : 1000U);
        }
        TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_end());
        check_heard();
        mp3_info(&info);
        TEST_ASSERT_EQUAL_UINT32(0U, info.gaps);
        TEST_ASSERT_EQUAL_UINT32(((wanted_len / 2U) * 1000U) / 44100U, info.time_ms);
    }
    TEST_ASSERT_EQUAL_UINT32(2U, ended);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_end());
}

/*****************************************************************************************************/
/**
 * @brief The loop of a program that does other things too, for nearly as long as a half plays.
 */
static void test_nb(void)
{
    size_t     at  = 0U;
    size_t     len = 0U;
    bool       end = false;
    mp3_err_t  err;
    mp3_info_t info;

    load("mpeg1_44100_stereo.mp3", true);
    make_wanted(50U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_process());

    do
    {
        err = mp3_process();
        if (!end && (err != MP3_ERR_BUSY))
        {
            TEST_ASSERT_EQUAL(MP3_ERR_NONE, err);
            at += len;
            len = ((file_len - at) > sizeof(piece)) ? sizeof(piece) : (file_len - at);
            memcpy(piece, &file[at], len);
            end = (len == 0U);
            err = end ? mp3_end_nb() : mp3_write_nb(piece, len);
            TEST_ASSERT_EQUAL(MP3_ERR_NONE, err);
            TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_write_nb(file, 1U));
            TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_write(file, 1U));
            err = MP3_ERR_BUSY;
        }
        fake_run(LATE_US);
    }
    while (err == MP3_ERR_BUSY);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, err);
    check_heard();
    mp3_info(&info);
    TEST_ASSERT_EQUAL_UINT32(0U, info.gaps);

    /* It tells of the last _nb call only, whatever the ones that wait return. */
    TEST_ASSERT_EQUAL(MP3_ERR_FORMAT, mp3_play(piece, 0U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_process());
}

/*****************************************************************************************************/
/**
 * @brief A loop that comes too late: silence, never the sound of before again, and it goes on.
 */
static void test_gaps(void)
{
    mp3_info_t info;

    load("mpeg1_44100_stereo.mp3", true);
    make_wanted(50U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play_nb(file, file_len));
    while (mp3_process() == MP3_ERR_BUSY)
    {
        fake_run(((fake.heard_len / MP3_HALF) == 10U) ? (13100U * MP3_BUFFER * 5U) : 1000U);
    }
    mp3_info(&info);
    TEST_ASSERT_TRUE(info.gaps >= 3U);
    TEST_ASSERT_TRUE(info.gaps <= 5U);
    TEST_ASSERT_EQUAL_UINT32(0U, fake.torn);
    TEST_ASSERT_TRUE(take_silence_out() >= (info.gaps * MP3_BUFFER));
    TEST_ASSERT_EQUAL_size_t(wanted_len, fake.heard_len);
    TEST_ASSERT_EQUAL_MEMORY(wanted, fake.heard, wanted_len * sizeof(wanted[0]));

    TEST_ASSERT_EQUAL(MP3_ERR_FORMAT, mp3_play(file, 0U));
    mp3_info(&info);
    TEST_ASSERT_EQUAL_UINT32(0U, info.gaps);
}

/*****************************************************************************************************/
/**
 * @brief The interrupt takes a half in the very moment it is full. That half is lost, no more.
 */
static void test_taken_when_full(void)
{
    mp3_info_t info;
    size_t     lost;
    size_t     halves;
    uint32_t   late;

    for (late = 1U; late <= 2U; late++)
    {
        setUp();
        load("mpeg1_44100_stereo.mp3", true);
        make_wanted(50U);
        TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play_nb(file, file_len));
        while ((fake.heard_len / MP3_HALF) < 5U)
        {
            (void)mp3_process();
            fake_run(1000U);
        }
        fake.critical_us = 13100U * MP3_BUFFER * late;
        while (mp3_process() == MP3_ERR_BUSY)
        {
            fake_run(1000U);
        }
        TEST_ASSERT_EQUAL_UINT32(0U, fake.critical_us);
        TEST_ASSERT_EQUAL_UINT32(0U, fake.torn);
        mp3_info(&info);
        TEST_ASSERT_TRUE(info.gaps >= 1U);

        /* Silence for the half that is lost, and for each one after it that had no time. */
        halves = ((wanted_len + MP3_HALF) - 1U) / MP3_HALF;
        TEST_ASSERT_EQUAL_size_t(halves + (late - 1U), fake.heard_len / MP3_HALF);
        (void)take_silence_out();
        TEST_ASSERT_TRUE(fake.heard_len <= wanted_len);
        lost = (wanted_len - fake.heard_len) / PIECE;
        TEST_ASSERT_EQUAL_size_t(MP3_BUFFER, lost);

        /* The end is where it was: the count of the halves is right again. */
        TEST_ASSERT_EQUAL_MEMORY(&wanted[wanted_len - (100U * PIECE)],
                                 &fake.heard[fake.heard_len - (100U * PIECE)],
                                 100U * PIECE * sizeof(wanted[0]));
    }
}

/*****************************************************************************************************/
/**
 * @brief Interrupts that never came, as while the flash is erased: it finds its place again.
 */
static void test_lost_interrupts(void)
{
    uint32_t lost;
    uint32_t i;
    size_t   len;

    for (i = 0U; i < 6U; i++)
    {
        lost = (i / 2U) + 1U;
        setUp();
        load("mpeg1_44100_stereo.mp3", true);
        make_wanted(50U);
        TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play_nb(file, file_len));
        while ((fake.heard_len / MP3_HALF) < 10U)
        {
            (void)mp3_process();
            fake_run(1000U);
        }
        /* Every other time the loop sleeps too, from the interrupt before them to the one after. */
        len = fake.heard_len + MP3_HALF;
        while (((i % 2U) == 1U) && (fake.heard_len < len))
        {
            fake_run(1000U);
        }
        fake.lost = lost;
        len       = fake.heard_len + ((lost + (i % 2U)) * MP3_HALF);
        while (fake.heard_len < len)
        {
            fake_run(1000U);
        }
        len = fake.heard_len + (((i % 2U) == 0U) ? MP3_HALF : 0U);
        while (mp3_process() == MP3_ERR_BUSY)
        {
            /* It knows with the first interrupt that comes again, and not before. */
            fake.torn = (fake.heard_len <= len) ? 0U : fake.torn;
            fake_run(1000U);
        }
        TEST_ASSERT_EQUAL_UINT32(0U, fake.torn);
        (void)take_silence_out();
        TEST_ASSERT_EQUAL_MEMORY(&wanted[wanted_len - (60U * PIECE)],
                                 &fake.heard[fake.heard_len - (60U * PIECE)],
                                 60U * PIECE * sizeof(wanted[0]));
    }
}

/*****************************************************************************************************/
/**
 * @brief A pause goes down softly and comes back softly, and nothing of the song is lost.
 */
static void test_pause(void)
{
    mp3_info_t info;
    uint32_t   time;
    uint32_t   i;
    size_t     len;

    load("mpeg1_44100_stereo.mp3", true);
    make_wanted(50U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play_nb(file, file_len));
    while ((fake.heard_len / MP3_HALF) < 10U)
    {
        (void)mp3_process();
        fake_run(1000U);
    }

    mp3_pause();
    for (i = 0U; i < (100U * MP3_BUFFER); i++)
    {
        TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_process());
        fake_run(1000U);
    }
    mp3_info(&info);
    TEST_ASSERT_TRUE(info.paused);
    TEST_ASSERT_TRUE(info.playing);
    time = info.time_ms;
    len  = fake.heard_len;
    for (i = 0U; i < 500U; i++)
    {
        TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_process());
        fake_run(1000U);
    }
    for (; len < fake.heard_len; len++)
    {
        TEST_ASSERT_EQUAL_INT32(MP3_SILENCE, fake.heard[len]);
    }
    mp3_info(&info);
    TEST_ASSERT_EQUAL_UINT32(time, info.time_ms);

    mp3_resume();
    while (mp3_process() == MP3_ERR_BUSY)
    {
        fake_run(1000U);
    }
    mp3_info(&info);
    TEST_ASSERT_EQUAL_UINT32(0U, info.gaps);
    TEST_ASSERT_EQUAL_UINT32(0U, fake.torn);
    TEST_ASSERT_EQUAL_UINT32(((wanted_len / 2U) * 1000U) / 44100U, info.time_ms);
    TEST_ASSERT_TRUE(take_silence_out() >= 40U);
    TEST_ASSERT_EQUAL_size_t(wanted_len, fake.heard_len);
}

/*****************************************************************************************************/
/**
 * @brief Stopped, by the loop itself and from an interrupt. The next song has nothing of it.
 */
static void test_stop(void)
{
    size_t at;

    load("mpeg1_44100_stereo.mp3", true);
    make_wanted(50U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_write(file, 20000U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_stop());
    TEST_ASSERT_FALSE(fake.running);
    TEST_ASSERT_EQUAL_UINT32(1U, ended);
    TEST_ASSERT_EQUAL(MP3_ERR_STOPPED, ended_reason);
    TEST_ASSERT_EQUAL_INT32(MP3_SILENCE, fake.last);

    /* What was heard last before the end is quiet: it went down softly. */
    (void)take_silence_out();
    at = fake.heard_len - 1U;
    while (fake.heard[at] == MP3_SILENCE)
    {
        at--;
    }
    TEST_ASSERT_INT32_WITHIN(2 * (MP3_SAMPLE_MAX / 1000), 0, plain(fake.heard[at]));

    /* The loop that sends hears of a stop from elsewhere, and once. */
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_write(file, 20000U));
    mp3_stop_nb();
    TEST_ASSERT_EQUAL(MP3_ERR_STOPPED, mp3_write(&file[20000], 10000U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_end());
    mp3_stop_nb();

    /* All it had is played, and more would have come: that ends as well. */
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_write(file, file_len));
    for (at = 0U; at < 100U; at++)
    {
        (void)mp3_process();
        fake_run(10000U);
    }
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_stop());

    /* The loop that sends with _nb hears of it too, between two of its calls. */
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_write_nb(file, 100U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_process());
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_stop());
    TEST_ASSERT_EQUAL(MP3_ERR_STOPPED, mp3_process());

    /* So does one that is paused. */
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play_nb(file, file_len));
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_process());
    mp3_pause();
    fake_run(50000U);
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_process());
    mp3_stop_nb();
    while (mp3_process() == MP3_ERR_BUSY)
    {
        fake_run(1000U);
    }
    TEST_ASSERT_EQUAL(MP3_ERR_STOPPED, mp3_process());

    fake.heard_len = 0U;
    fake.torn      = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, file_len));
    check_heard();
}

/*****************************************************************************************************/
/**
 * @brief Two songs of different rates in one file: each is played at its own.
 */
static void test_another_rate(void)
{
    load("mpeg2_16000_mono.mp3", true);
    load("mpeg1_44100_stereo.mp3", false);
    make_wanted(50U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, file_len));
    TEST_ASSERT_EQUAL_UINT32(2U, fake.starts);
    TEST_ASSERT_UINT32_WITHIN(2U, 44100U, fake.rate);
    TEST_ASSERT_EQUAL_UINT32(1U, ended);
    TEST_ASSERT_EQUAL_UINT32(0U, fake.torn);

    (void)take_silence_out();
    TEST_ASSERT_EQUAL_size_t(wanted_len, fake.heard_len);
    TEST_ASSERT_EQUAL_MEMORY(wanted, fake.heard, wanted_len * sizeof(wanted[0]));
}

/*****************************************************************************************************/
/**
 * @brief Bytes that are no MP3, and none at all.
 */
static void test_no_mp3(void)
{
    load("mpeg2_16000_mono.mp3", true);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, file_len));
    memset(file, 0x55, 5000U);
    TEST_ASSERT_EQUAL(MP3_ERR_FORMAT, mp3_play(file, 5000U));
    TEST_ASSERT_EQUAL(MP3_ERR_FORMAT, ended_reason);
    TEST_ASSERT_EQUAL(MP3_ERR_FORMAT, mp3_play(file, 0U));
    TEST_ASSERT_EQUAL_UINT32(1U, started);
    TEST_ASSERT_EQUAL_UINT32(1U, fake.starts);
}

/*****************************************************************************************************/
/**
 * @brief Files of one to three frames, less than the buffer: all of each is heard.
 */
static void test_short(void)
{
    size_t   before;
    uint32_t frames;

    for (before = 30000U; before < 36000U; before += 418U)
    {
        for (frames = 1U; frames <= 3U; frames++)
        {
            /* A longer one is first, so that its end is still in one half or the other. */
            load("mpeg1_44100_stereo.mp3", true);
            TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, before));

            /* The tag of the file, and frames of 417 bytes. */
            file_len       = 431U + (frames * 417U);
            fake.heard_len = 0U;
            make_wanted(50U);
            TEST_ASSERT_TRUE(wanted_len != 0U);
            TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, file_len));
            check_heard();
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief What is not set up right is an error, and never a wait for ever.
 */
static void test_output_errors(void)
{
    load("mpeg1_44100_stereo.mp3", true);

    fake.refuses = true;
    TEST_ASSERT_EQUAL(MP3_ERR_OUTPUT, mp3_play(file, file_len));
    TEST_ASSERT_EQUAL_UINT32(1U, ended);
    TEST_ASSERT_EQUAL(MP3_ERR_OUTPUT, ended_reason);
    fake.refuses = false;

    /* The interrupts do not reach the player. */
    fake.deaf = true;
    TEST_ASSERT_EQUAL(MP3_ERR_OUTPUT, mp3_play(file, file_len));
    TEST_ASSERT_FALSE(fake.running);
    fake.deaf = false;

    /* A short song after it has nothing of what was left in the buffer. */
    file_len = 431U + 417U;
    make_wanted(50U);
    fake.heard_len = 0U;
    fake.torn      = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, file_len));
    check_heard();

#if (MP3_OUTPUT == MP3_OUTPUT_DAC)
    hdac1.DMA_Handle1 = NULL;
#elif (MP3_OUTPUT == MP3_OUTPUT_PWM)
    /* A timer that cannot repeat will do, but for a song of a low rate it can be heard. */
    htim6.Instance->repeats = false;
    htim6.Instance->RCR     = 0U;
    load("mpeg2_22050_directions.mp3", true);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, file_len));
    TEST_ASSERT_UINT32_WITHIN(2U, 22050U, fake.pulses);

    htim6.Instance->is_wide = true;
    TEST_ASSERT_EQUAL(MP3_ERR_OUTPUT, mp3_init());
    htim6.Instance->is_wide       = false;
    htim6.hdma[TIM_DMA_ID_UPDATE] = NULL;
#elif (MP3_OUTPUT == MP3_OUTPUT_SAI)
    hsai_BlockA1.Init.DataSize = (MP3_BITS == 24U) ? SAI_DATASIZE_16 : SAI_DATASIZE_24;
    TEST_ASSERT_EQUAL(MP3_ERR_OUTPUT, mp3_init());
    hsai_BlockA1.Init.DataSize = (MP3_BITS == 24U) ? SAI_DATASIZE_24 : SAI_DATASIZE_16;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_init());
    hsai_BlockA1.hdmatx = NULL;
#else
    hi2s1.Init.DataFormat = I2S_DATAFORMAT_16B_EXTENDED;
    TEST_ASSERT_EQUAL((MP3_BITS == 16U) ? MP3_ERR_NONE : MP3_ERR_OUTPUT, mp3_init());
    hi2s1.Init.DataFormat = I2S_DATAFORMAT_24B;
    TEST_ASSERT_EQUAL((MP3_BITS == 24U) ? MP3_ERR_NONE : MP3_ERR_OUTPUT, mp3_init());
    hi2s1.hdmatx = NULL;
#endif
    TEST_ASSERT_EQUAL(MP3_ERR_OUTPUT, mp3_init());
    TEST_ASSERT_EQUAL(MP3_ERR_OUTPUT, mp3_play(file, file_len));
    TEST_ASSERT_EQUAL(MP3_ERR_OUTPUT, mp3_write_nb(file, file_len));
}

/*****************************************************************************************************/
/**
 * @brief Only the one setup of the DMA that plays what is in the buffer will do.
 */
static void test_the_setup_of_the_dma(void)
{
    static const uint32_t direction[] = {DMA_MEMORY_TO_PERIPH, DMA_PERIPH_TO_MEMORY,
                                         DMA_MEMORY_TO_MEMORY};
    uint32_t              i;

    for (i = 0U; i < 108U; i++)
    {
        size_t reads    = (size_t)1U << (i % 3U);
        size_t writes   = (size_t)1U << ((i / 3U) % 3U);
        bool   moves    = ((i / 9U) % 2U) == 0U;
        bool   circular = ((i / 18U) % 2U) == 0U;
        bool   ok       = (reads == FAKE_STEP) && (writes == FAKE_STEP) && moves && circular &&
                          (i < 36U);

        fake_dma_setup(reads, writes, moves, circular, direction[i / 36U]);
        TEST_ASSERT_EQUAL(ok ? MP3_ERR_NONE : MP3_ERR_OUTPUT, mp3_init());
    }

#if defined(DMA_LINKEDLIST)
    /* A list that is not there, or has nothing in it. */
    fake_dma_setup(FAKE_STEP, FAKE_STEP, true, true, DMA_MEMORY_TO_PERIPH);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_init());
    fake_dma_unlink(false);
    TEST_ASSERT_EQUAL(MP3_ERR_OUTPUT, mp3_init());
    fake_dma_unlink(true);
    TEST_ASSERT_EQUAL(MP3_ERR_OUTPUT, mp3_init());
#endif
}

/*****************************************************************************************************/
/**
 * @brief Volume, mute and equalizer reach the sound, and what is too much is held.
 */
static void test_controls(void)
{
    static const int8_t much[MP3_EQ_BANDS] = {100, -100, 0, 0, 0};
    size_t              i;
    int32_t             flat = 0;
    int32_t             low  = 0;

    load("mpeg1_44100_stereo.mp3", true);
    mp3_volume(200U);
    make_wanted(100U);
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, file_len));
    check_heard();
    for (i = 0U; i < fake.heard_len; i++)
    {
        flat = (abs(plain(fake.heard[i])) > flat) ? abs(plain(fake.heard[i])) : flat;
    }

    /* At full volume the bands that are not raised go down by the 12 decibels. */
    mp3_equalizer(much);
    fake.heard_len = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, file_len));
    for (i = fake.heard_len / 2U; i < fake.heard_len; i++)
    {
        low = (abs(plain(fake.heard[i])) > low) ? abs(plain(fake.heard[i])) : low;
    }
    TEST_ASSERT_TRUE(low < flat);
    TEST_ASSERT_TRUE(low > (flat / 8));

    mp3_equalizer(mp3_eq_flat);
    mp3_mute(true);
    fake.heard_len = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_play(file, file_len));
    TEST_ASSERT_TRUE(fake.heard_len != 0U);
    (void)take_silence_out();
    TEST_ASSERT_EQUAL_size_t(0U, fake.heard_len);
}

/*****************************************************************************************************/
/**
 * @brief A sample of this output as a number again.
 */
static int32_t plain(mp3_sample_t sample)
{
#if (MP3_OUTPUT == MP3_OUTPUT_DAC)
    return (int32_t)(uint16_t)sample - 32768;
#elif (MP3_OUTPUT == MP3_OUTPUT_PWM)
    return (((int32_t)sample * 65536) / 5208) - 32768;
#elif (MP3_OUTPUT == MP3_OUTPUT_I2S) && (MP3_BITS == 24U) && defined(SPI_DR_DR)
    return (int32_t)(((uint32_t)sample << 16U) | ((uint32_t)sample >> 16U)) / 256;
#else
    return (int32_t)sample;
#endif
}

/*****************************************************************************************************/
/**
 * @brief Run them all.
 */
int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_play);
    RUN_TEST(test_write);
    RUN_TEST(test_nb);
    RUN_TEST(test_gaps);
    RUN_TEST(test_taken_when_full);
    RUN_TEST(test_lost_interrupts);
    RUN_TEST(test_pause);
    RUN_TEST(test_stop);
    RUN_TEST(test_another_rate);
    RUN_TEST(test_no_mp3);
    RUN_TEST(test_short);
    RUN_TEST(test_output_errors);
    RUN_TEST(test_the_setup_of_the_dma);
    RUN_TEST(test_controls);

    return UNITY_END();
}
