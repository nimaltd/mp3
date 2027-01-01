/**
 * @file        test_mp3_stream.c
 * @brief       Host tests of finding the frames of an MP3.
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
#include "unity.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* Headers: MPEG-1 at 44.1 kHz, and a mono MPEG-2 one of 64 kbit/s at 22.05 kHz. */
#define FRAME_128K              0xFFFB9064U
#define FRAME_128K_PADDED       0xFFFB9264U
#define FRAME_320K              0xFFFBE064U
#define FRAME_MONO_22K          0xFFF380C4U

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static mp3_stream_t stream;
static uint8_t      file[65536];
static size_t       file_len;
static size_t       frame_at[64];
static size_t       frame_size[64];
static size_t       frame_count;

/*
 * ****************************************************************************************************
 * Tests
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Before each test: an empty file and an empty stream.
 */
void setUp(void)
{
    memset(&stream, 0, sizeof(stream));
    file_len    = 0U;
    frame_count = 0U;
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
 * @brief Put bytes at the end of the file.
 */
static void add(const void *data, size_t len)
{
    TEST_ASSERT_LESS_OR_EQUAL_size_t(sizeof(file), file_len + len);
    memcpy(&file[file_len], data, len);
    file_len += len;
}

/*****************************************************************************************************/
/**
 * @brief Put a frame at the end of the file, and remember it.
 */
static void add_frame(uint32_t header, size_t size)
{
    size_t i;

    frame_at[frame_count]   = file_len;
    frame_size[frame_count] = size;
    frame_count++;

    for (i = 0U; i < size; i++)
    {
        file[file_len + i] = (i < 4U) ? (uint8_t)(header >> (24U - (8U * i)))
                                      : (uint8_t)((i * 7U) + frame_count);
    }
    file_len += size;
}

/*****************************************************************************************************/
/**
 * @brief Put an ID3v2 tag at the end of the file, with whole frames in it that are not to be found.
 */
static void add_tag(size_t size)
{
    uint8_t head[10] = {'I', 'D', '3', 4U, 0U, 0U, 0U, 0U, 0U, 0U};
    size_t  count    = frame_count;
    size_t  end;

    head[8] = (uint8_t)(size >> 7U);
    head[9] = (uint8_t)(size & 0x7FU);
    head[7] = (uint8_t)(size >> 14U);
    add(head, sizeof(head));

    end = file_len + size;
    while ((file_len + 417U) <= end)
    {
        add_frame(FRAME_128K, 417U);
    }
    memset(&file[file_len], 0, end - file_len);
    file_len    = end;
    frame_count = count;
}

/*****************************************************************************************************/
/**
 * @brief Hand the file over in pieces, and see that every frame comes out, whole and in order.
 */
static void check(size_t piece)
{
    mp3_frame_t   frame;
    const uint8_t *data;
    size_t        done  = 0U;
    size_t        found = 0U;
    size_t        taken;

    memset(&stream, 0, sizeof(stream));

    while (!stream.ended)
    {
        stream.ended = (done == file_len);

        while (mp3_stream_next(&stream, &frame, &data))
        {
            TEST_ASSERT_LESS_THAN_size_t(frame_count, found);
            TEST_ASSERT_EQUAL_size_t(frame_size[found], frame.size);
            TEST_ASSERT_EQUAL_MEMORY(&file[frame_at[found]], data, frame.size);
            found++;
        }

        if (!stream.ended)
        {
            taken = file_len - done;
            taken = mp3_stream_put(&stream, &file[done], (piece < taken) ? piece : taken);
            TEST_ASSERT_GREATER_THAN_size_t(0U, taken);
            TEST_ASSERT_LESS_OR_EQUAL_size_t(MP3_STREAM_SIZE, stream.start + stream.len);
            done += taken;
        }
    }

    TEST_ASSERT_EQUAL_size_t(frame_count, found);
}

/*****************************************************************************************************/
/**
 * @brief Hand the file over in pieces of every kind.
 */
static void check_all(void)
{
    static const size_t pieces[] = {1U, 7U, 100U, 512U, 4096U, sizeof(file), 0U};
    size_t              i;

    for (i = 0U; pieces[i] != 0U; i++)
    {
        check(pieces[i]);
    }
}

/*****************************************************************************************************/
/**
 * @brief What a header says, against numbers worked out by hand.
 */
static void test_headers(void)
{
    static const uint8_t mpeg1[4]  = {0xFFU, 0xFBU, 0x92U, 0x64U};
    static const uint8_t mpeg2[4]  = {0xFFU, 0xF2U, 0x80U, 0xC4U};
    static const uint8_t mpeg25[4] = {0xFFU, 0xE3U, 0x18U, 0x50U};
    mp3_frame_t          frame;

    /* 144 x 128000 / 44100 is 417.96, and one byte of padding. */
    TEST_ASSERT_TRUE(mp3_frame_read(&frame, mpeg1));
    TEST_ASSERT_EQUAL(MP3_VERSION_1, frame.version);
    TEST_ASSERT_EQUAL_UINT16(44100U, frame.rate);
    TEST_ASSERT_EQUAL_UINT16(128U, frame.bitrate);
    TEST_ASSERT_EQUAL_UINT16(418U, frame.size);
    TEST_ASSERT_EQUAL_UINT16(1152U, frame.samples);
    TEST_ASSERT_EQUAL_UINT8(2U, frame.channels);
    TEST_ASSERT_FALSE(frame.crc);
    TEST_ASSERT_TRUE(frame.ms);
    TEST_ASSERT_FALSE(frame.is);

    /* 72 x 64000 / 22050 is 208.98. */
    TEST_ASSERT_TRUE(mp3_frame_read(&frame, mpeg2));
    TEST_ASSERT_EQUAL(MP3_VERSION_2, frame.version);
    TEST_ASSERT_EQUAL_UINT16(22050U, frame.rate);
    TEST_ASSERT_EQUAL_UINT16(64U, frame.bitrate);
    TEST_ASSERT_EQUAL_UINT16(208U, frame.size);
    TEST_ASSERT_EQUAL_UINT16(576U, frame.samples);
    TEST_ASSERT_EQUAL_UINT8(1U, frame.channels);
    TEST_ASSERT_TRUE(frame.crc);
    TEST_ASSERT_FALSE(frame.ms);

    /* 72 x 8000 / 8000. */
    TEST_ASSERT_TRUE(mp3_frame_read(&frame, mpeg25));
    TEST_ASSERT_EQUAL(MP3_VERSION_25, frame.version);
    TEST_ASSERT_EQUAL_UINT16(8000U, frame.rate);
    TEST_ASSERT_EQUAL_UINT16(72U, frame.size);
    TEST_ASSERT_TRUE(frame.is);
    TEST_ASSERT_FALSE(frame.ms);
}

/*****************************************************************************************************/
/**
 * @brief Every bit rate. At 48 and at 24 kHz a frame has three bytes for each kbit/s.
 */
static void test_every_bitrate(void)
{
    static const uint16_t sizes[2][14] =
    {
        {96U, 120U, 144U, 168U, 192U, 240U, 288U, 336U, 384U, 480U, 576U, 672U, 768U, 960U},
        {24U,  48U,  72U,  96U, 120U, 144U, 168U, 192U, 240U, 288U, 336U, 384U, 432U, 480U},
    };
    mp3_frame_t frame;
    uint8_t     header[4] = {0xFFU, 0U, 0U, 0U};
    uint8_t     i;

    for (i = 0U; i < 28U; i++)
    {
        header[1] = (i < 14U) ? 0xFBU : 0xF3U;
        header[2] = (uint8_t)((((i % 14U) + 1U) << 4U) | 0x04U);
        TEST_ASSERT_TRUE(mp3_frame_read(&frame, header));
        TEST_ASSERT_EQUAL_UINT16(sizes[i / 14U][i % 14U], frame.size);
    }
}

/*****************************************************************************************************/
/**
 * @brief What is reserved, free or of another layer is not a frame.
 */
static void test_not_a_header(void)
{
    static const uint32_t wrong[] =
    {
        0xFEFB9064U, 0xFF1B9064U, 0xFFEB9064U, 0xFFF99064U, 0xFFFD9064U, 0xFFFF9064U,
        0xFFFB0064U, 0xFFFBF064U, 0xFFFB9C64U, 0xFFFB9066U, 0U,
    };
    mp3_frame_t frame;
    uint8_t     header[4];
    size_t      i;

    for (i = 0U; wrong[i] != 0U; i++)
    {
        header[0] = (uint8_t)(wrong[i] >> 24U);
        header[1] = (uint8_t)(wrong[i] >> 16U);
        header[2] = (uint8_t)(wrong[i] >> 8U);
        header[3] = (uint8_t)wrong[i];
        TEST_ASSERT_FALSE_MESSAGE(mp3_frame_read(&frame, header), "a wrong header was taken");
    }
}

/*****************************************************************************************************/
/**
 * @brief Of all headers there are, none is of a frame larger than the largest.
 */
static void test_the_largest_frame(void)
{
    mp3_frame_t frame;
    uint8_t     header[4] = {0xFFU, 0U, 0U, 0U};
    uint32_t    bits;
    uint16_t    largest = 0U;

    for (bits = 0U; bits < 0x10000U; bits++)
    {
        header[1] = (uint8_t)(bits >> 8U);
        header[2] = (uint8_t)bits;
        if (mp3_frame_read(&frame, header) && (frame.size > largest))
        {
            largest = frame.size;
        }
    }

    TEST_ASSERT_EQUAL_UINT16(MP3_FRAME_MAX, largest);
}

/*****************************************************************************************************/
/**
 * @brief A file as most are: a tag with a picture, several bit rates, and the old tag at the end.
 */
static void test_a_whole_file(void)
{
    static const uint8_t old[128] = {'T', 'A', 'G'};
    size_t               i;

    add_tag(9000U);
    for (i = 0U; i < 8U; i++)
    {
        add_frame(FRAME_128K, 417U);
        add_frame(FRAME_128K_PADDED, 418U);
        add_frame(FRAME_320K, 1044U);
    }
    add(old, sizeof(old));

    check_all();
}

/*****************************************************************************************************/
/**
 * @brief A file from its middle: it begins inside a frame, and bytes in it look like a header.
 */
static void test_from_the_middle(void)
{
    static const uint8_t header[4] = {0xFFU, 0xFBU, 0x90U, 0x64U};
    uint8_t              part[300];

    memset(part, 0x55, sizeof(part));
    memcpy(&part[40], header, sizeof(header));
    add(part, sizeof(part));
    add_frame(FRAME_128K, 417U);
    add_frame(FRAME_128K, 417U);
    add_frame(FRAME_128K, 417U);

    check_all();
}

/*****************************************************************************************************/
/**
 * @brief Bytes that went missing cost no frame but their own.
 */
static void test_a_hole_in_the_file(void)
{
    static const uint8_t other[4] = {0xFFU, 0xF3U, 0x80U, 0xC4U};
    static const uint8_t same[4]  = {0xFFU, 0xFBU, 0x90U, 0x64U};
    uint8_t              part[150];

    /* Right where a frame is due, and further on, it looks like one. */
    memset(part, 0x55, sizeof(part));
    memcpy(part, other, sizeof(other));
    memcpy(&part[60], same, sizeof(same));

    add_frame(FRAME_128K, 417U);
    add_frame(FRAME_128K, 417U);
    add(part, sizeof(part));
    add_frame(FRAME_128K, 417U);
    add_frame(FRAME_128K, 417U);

    check_all();
}

/*****************************************************************************************************/
/**
 * @brief One file right after another, at another rate and with a tag of its own.
 */
static void test_two_files(void)
{
    add_frame(FRAME_128K, 417U);
    add_frame(FRAME_128K, 417U);
    add_tag(3000U);
    add_frame(FRAME_MONO_22K, 208U);
    add_frame(FRAME_MONO_22K, 208U);
    add_frame(FRAME_128K, 417U);
    add_frame(FRAME_128K, 417U);

    check_all();
}

/*****************************************************************************************************/
/**
 * @brief A last frame that was cut off is no frame.
 */
static void test_a_cut_end(void)
{
    add_frame(FRAME_128K, 417U);
    add_frame(FRAME_128K, 417U);
    add_frame(FRAME_128K, 417U);
    file_len -= 10U;
    frame_count--;

    check_all();
}

/*****************************************************************************************************/
/**
 * @brief A file of a single frame, which has none behind it to be sure by.
 */
static void test_one_frame(void)
{
    add_frame(FRAME_128K, 417U);

    check_all();
}

/*****************************************************************************************************/
/**
 * @brief Noise never leads out of the buffer, and never stops the search.
 */
static void test_noise(void)
{
    mp3_frame_t   frame;
    const uint8_t *data;
    uint32_t      random = 1U;
    uint32_t      round;
    size_t        i;

    for (round = 0U; round < 200U; round++)
    {
        for (i = 0U; i < 1000U; i++)
        {
            random  = (random * 1664525U) + 1013904223U;
            file[i] = ((random >> 28U) == 0U) ? 0xFFU : (uint8_t)(random >> 20U);
        }

        i = 0U;
        while (i < 1000U)
        {
            i += mp3_stream_put(&stream, &file[i], 1000U - i);
            while (mp3_stream_next(&stream, &frame, &data))
            {
                TEST_ASSERT_LESS_OR_EQUAL_size_t(MP3_STREAM_SIZE,
                                                 (size_t)(data - stream.data) + frame.size);
            }
            TEST_ASSERT_LESS_THAN_size_t(MP3_STREAM_SIZE, stream.len);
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
    RUN_TEST(test_headers);
    RUN_TEST(test_every_bitrate);
    RUN_TEST(test_not_a_header);
    RUN_TEST(test_the_largest_frame);
    RUN_TEST(test_a_whole_file);
    RUN_TEST(test_from_the_middle);
    RUN_TEST(test_a_hole_in_the_file);
    RUN_TEST(test_two_files);
    RUN_TEST(test_a_cut_end);
    RUN_TEST(test_one_frame);
    RUN_TEST(test_noise);

    return UNITY_END();
}
