/**
 * @file        test_mp3_decoder.c
 * @brief       Host tests of the decoder: whole files, checked by a sum over every sample.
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
#include <string.h>
#include "unity.h"

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static mp3_stream_t  stream;
static mp3_decoder_t decoder;
static mp3_sound_t   sound;
static uint8_t       file[65536];
static size_t        file_len;
static size_t        granules;
static size_t        loud;

/*
 * ****************************************************************************************************
 * Tests
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Before each test: a decoder that has seen nothing.
 */
void setUp(void)
{
    memset(&stream, 0, sizeof(stream));
    memset(&decoder, 0, sizeof(decoder));
    memset(&sound, 0, sizeof(sound));
    sound.volume = 100U;
    sound.target = 1 << 30; /* Loud from the first sample on, with no fade in. */
    granules     = 0U;
    loud         = 0U;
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
 * @brief Read a file of test/files.
 */
static void load(const char *name)
{
    char path[512];
    FILE *from;

    (void)snprintf(path, sizeof(path), "%s/%s", MP3_TEST_FILES, name);
    from = fopen(path, "rb");
    TEST_ASSERT_NOT_NULL_MESSAGE(from, path);
    file_len = fread(file, 1U, sizeof(file), from);
    (void)fclose(from);
    TEST_ASSERT_LESS_THAN_size_t(sizeof(file), file_len);
}

/*****************************************************************************************************/
/**
 * @brief Decode the file from a byte of it on.
 *
 * @param[in] at  The first byte.
 * @return A CRC-32 of all samples.
 */
static uint32_t decode(size_t at)
{
    mp3_frame_t   frame;
    const uint8_t *data;
    mp3_sample_t  samples[2U * MP3_LINES];
    uint32_t      sum = 0xFFFFFFFFU;
    size_t        i;
    uint32_t      bit;

    while (!stream.ended)
    {
        stream.ended = (at == file_len);
        while (mp3_stream_next(&stream, &frame, &data))
        {
            mp3_decoder_frame(&decoder, &frame, data);
            while (mp3_decoder_granule(&decoder, &sound, samples))
            {
                granules++;
                for (i = 0U; i < ((size_t)frame.channels * MP3_LINES); i++)
                {
                    loud += (samples[i] != 0) ? 1U : 0U;

                    /* Bit by bit into the sum. GCC 15 puts code of its own in place of a loop that
                       takes the whole sample first, and with 24 bits that made another sum. */
                    for (bit = 0U; bit < MP3_BITS; bit++)
                    {
                        sum ^= ((uint32_t)samples[i] >> bit) & 1U;
                        sum  = (sum >> 1U) ^ (((sum & 1U) != 0U) ? 0xEDB88320U : 0U);
                    }
                }
            }
        }
        at += mp3_stream_put(&stream, &file[at], file_len - at);
    }

    return ~sum;
}

/*****************************************************************************************************/
/**
 * @brief Each kind of file. Between them they have every kind of block, every Huffman table, middle
 *        and side, and directions. Windows' own decoder made the same samples of them, no more than
 *        one step of 65536 apart, when these sums were taken.
 */
static void test_files(void)
{
    static const struct
    {
        const char *name;
        size_t     granules;
        uint32_t   sums[2]; /* Of 16 bits, and of 24. */

    } files[] =
    {
        {"mpeg1_44100_stereo.mp3", 234U, {0x72E77959U, 0x0AD548AFU}},
        {"mpeg1_32000_directions.mp3", 170U, {0x1D7CD5E9U, 0x3669B6A8U}},
        {"mpeg2_22050_directions.mp3", 118U, {0x6B0EC1DAU, 0x10DA3B8EU}},
        {"mpeg2_16000_mono.mp3", 87U, {0x2860903AU, 0x5E911596U}},
        {NULL, 0U, {0U, 0U}},
    };
    size_t i;

    for (i = 0U; files[i].name != NULL; i++)
    {
        setUp();
        load(files[i].name);
        TEST_ASSERT_EQUAL_HEX32_MESSAGE(files[i].sums[(MP3_BITS == 24U) ? 1U : 0U], decode(0U),
                                        files[i].name);
        TEST_ASSERT_EQUAL_size_t(files[i].granules, granules);
    }
}

/*****************************************************************************************************/
/**
 * @brief From the middle, the first frames need data of frames that never came. They are silent,
 *        and the decoder goes on.
 */
static void test_from_the_middle(void)
{
    mp3_frame_t   frame;
    const uint8_t *data;
    mp3_sample_t  samples[2U * MP3_LINES];
    size_t        i;

    load("mpeg1_44100_stereo.mp3");
    (void)mp3_stream_put(&stream, &file[20000], MP3_STREAM_SIZE);
    TEST_ASSERT_TRUE(mp3_stream_next(&stream, &frame, &data));
    mp3_decoder_frame(&decoder, &frame, data);
    TEST_ASSERT_FALSE(decoder.whole);
    TEST_ASSERT_TRUE(mp3_decoder_granule(&decoder, &sound, samples));
    for (i = 0U; i < (2U * MP3_LINES); i++)
    {
        TEST_ASSERT_EQUAL_INT32(0, samples[i]);
    }

    setUp();
    (void)decode(20000U);
    TEST_ASSERT_GREATER_THAN_size_t(100000U, loud);
}

/*****************************************************************************************************/
/**
 * @brief Damaged files: noise may come out, but nothing is read or written out of place.
 */
static void test_damage(void)
{
    static const char *const names[] =
    {
        "mpeg1_44100_stereo.mp3", "mpeg1_32000_directions.mp3", "mpeg2_22050_directions.mp3", NULL,
    };
    uint32_t random = 1U;
    size_t   i;
    size_t   round;
    size_t   hit;

    for (i = 0U; names[i] != NULL; i++)
    {
        for (round = 0U; round < 10U; round++)
        {
            setUp();
            load(names[i]);
            for (hit = 0U; hit < ((size_t)1U << round); hit++)
            {
                random = (random * 1664525U) + 1013904223U;
                file[(random >> 8U) % file_len] = (uint8_t)(random >> 24U);
            }
            (void)decode(0U);
            TEST_ASSERT_GREATER_THAN_size_t(10U, granules);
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
    RUN_TEST(test_files);
    RUN_TEST(test_from_the_middle);
    RUN_TEST(test_damage);

    return UNITY_END();
}
