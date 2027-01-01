/**
 * @file        test_mp3_encoder.c
 * @brief       The encoder, and what the decoder makes of its files.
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

/* Samples of each channel in the longest signal: a little more than 1.3 seconds at 48 kHz. */
#define COUNT_MAX               65536U

/* So many samples later a sound comes out of a decoder. */
#define DELAY                   1057U

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static int16_t       in[2U * COUNT_MAX];
static int16_t       out[2U * (COUNT_MAX + (4U * MP3_LINES) + DELAY)];
static uint8_t       file[80000];
static size_t        file_len;
static size_t        calls;
static size_t        blocks[4]; /* Granules of each kind. */
static size_t        joint;     /* Frames with middle and side. */
static size_t        shared;    /* And with data in the frame before. */
static mp3_stream_t  stream;
static mp3_decoder_t decoder;
static mp3_sound_t   sound;

/*
 * ****************************************************************************************************
 * Tests
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief The bytes of the MP3, one frame at most in each call.
 */
void mp3_encoded_cb(const uint8_t *data, size_t len)
{
    TEST_ASSERT_TRUE((len > 0U) && (len <= MP3_OUT_SIZE));
    TEST_ASSERT_TRUE((file_len + len) <= sizeof(file));
    memcpy(&file[file_len], data, len);
    file_len += len;
    calls++;
}

/*****************************************************************************************************/
/**
 * @brief Before each test: no signal, and no file.
 */
void setUp(void)
{
    memset(in, 0, sizeof(in));
    file_len = 0U;
    calls    = 0U;
}

/*****************************************************************************************************/
/**
 * @brief After each test: no MP3 is left open.
 */
void tearDown(void)
{
    (void)mp3_encode_end();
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
 * @brief A sine, added to a channel.
 */
static void add_sine(uint8_t channel, uint8_t channels, size_t count, double turns,
                     double size)
{
    size_t i;

    for (i = 0U; i < count; i++)
    {
        in[(i * channels) + channel] = (int16_t)(in[(i * channels) + channel] +
                                                 lrint(size * sin(6.283185307179586 * turns *
                                                                  (double)i)));
    }
}

/*****************************************************************************************************/
/**
 * @brief Something of everything, and the same on every computer: ramps of three rates, noise, and
 *        a click now and then. Right has other numbers than left.
 */
static void add_mix(uint8_t channels, size_t count)
{
    static const int32_t steps[2][3] = {{311, 1789, 7013}, {397, 1511, 9973}};
    uint32_t             random      = 1U;
    int32_t              value;
    size_t               i;
    uint8_t              channel;
    uint8_t              k;

    for (i = 0U; i < (count * channels); i++)
    {
        channel = (uint8_t)(i % channels);
        random  = (random * 1664525U) + 1013904223U;
        value   = ((int32_t)(random >> 20U) - 2048) / 4;
        for (k = 0U; k < 3U; k++)
        {
            /* A ramp that goes round in 16 bits, and its size. */
            value += (((int32_t)(((uint32_t)(i / channels) * (uint32_t)steps[channel][k]) &
                                 0xFFFFU) - 32768) / 8) * ((k == 1U) ? 2 : 1);
        }
        value += ((((i / channels) % 7919U) < 20U) ? (((i % 4U) < 2U) ? 12000 : -12000) : 0);
        in[i]  = (int16_t)value;
    }
}

/*****************************************************************************************************/
/**
 * @brief Make one sound in the middle, with a little that differs left and right. It is struck
 *        again and again and dies away, and there are pauses, as in music.
 *
 * @param[in] count  Samples of each channel.
 */
static void add_struck(size_t count)
{
    uint32_t random = 7U;
    int32_t  size   = 0;
    int32_t  value;
    int32_t  apart;
    size_t   i;

    for (i = 0U; i < count; i++)
    {
        size    = ((i % 5003U) == 900U) ? 24000 : (size - (size / 700) - ((size > 0) ? 1 : 0));
        size    = ((i % 15013U) > 11000U) ? 0 : size;
        random  = (random * 1664525U) + 1013904223U;
        value   = ((int32_t)((i * 2654U) & 0xFFFFU) - 32768) / 2;
        value  += (((i * 411U) & 0x8000U) != 0U) ? 9000 : -9000;
        value  += ((int32_t)(random >> 18U) - 8192) / 2;
        value   = (value * size) / 32768;
        apart   = (((int32_t)((i * 977U) & 0xFFFFU) - 32768) * size) / 1000000;

        in[2U * i]        = (int16_t)(value + apart);
        in[(2U * i) + 1U] = (int16_t)(value - apart);
    }
}

/*****************************************************************************************************/
/**
 * @brief Encode what there is.
 *
 * @param[in] rate      Samples a second.
 * @param[in] channels  1 or 2.
 * @param[in] bitrate   kbit/s.
 * @param[in] count     Samples of each channel.
 */
static void encode(uint32_t rate, uint8_t channels, uint16_t bitrate, size_t count)
{
    file_len = 0U;
    calls    = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode_start(rate, channels, bitrate));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode(in, count * channels));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode_end());
}

/*****************************************************************************************************/
/**
 * @brief Decode the file, and look at every frame on the way: what its header says, that all of its
 *        data is there, and that kinds of blocks follow each other as they may.
 *
 * @param[in] rate      As it was encoded.
 * @param[in] channels  1 or 2.
 * @param[in] bitrate   kbit/s.
 * @param[in] count     Samples of each channel.
 */
static void decode(uint32_t rate, uint8_t channels, uint16_t bitrate, size_t count)
{
    static mp3_sample_t samples[2U * MP3_LINES];
    const size_t        in_frame = (rate >= 32000U) ? 1152U : 576U;
    const size_t        wanted   = (count + DELAY + in_frame - 1U) / in_frame;
    mp3_frame_t         frame;
    const uint8_t       *data;
    size_t              frames   = 0U;
    size_t              size     = 0U;
    size_t              at       = 0U;
    size_t              len      = 0U;
    size_t              i;
    size_t              back;
    uint8_t             last     = 0U;
    uint8_t             block;

    memset(&stream, 0, sizeof(stream));
    memset(&decoder, 0, sizeof(decoder));
    memset(&sound, 0, sizeof(sound));
    memset(blocks, 0, sizeof(blocks));
    joint        = 0U;
    shared       = 0U;
    sound.volume = 100U;
    sound.target = 1 << 30; /* Loud from the first sample on, with no fade in. */

    while (!stream.ended)
    {
        stream.ended = (at == file_len);
        while (mp3_stream_next(&stream, &frame, &data))
        {
            TEST_ASSERT_EQUAL_UINT32(rate, frame.rate);
            TEST_ASSERT_EQUAL_UINT32(channels, frame.channels);
            TEST_ASSERT_EQUAL_UINT32(bitrate, frame.bitrate);
            TEST_ASSERT_EQUAL_UINT32(in_frame, frame.samples);
            TEST_ASSERT_FALSE(frame.is || frame.crc);
            frames++;
            size   += frame.size;
            joint  += frame.ms ? 1U : 0U;
            shared += (data[4] != 0U) ? 1U : 0U;

            /* A decoder need not keep more than 7680 bits of data. */
            back = (rate >= 32000U) ? (((size_t)data[4] << 1U) | (data[5] >> 7U)) : data[4];
            TEST_ASSERT_TRUE((back == 0U) || ((back + frame.size) <= 960U));

            mp3_decoder_frame(&decoder, &frame, data);
            TEST_ASSERT_TRUE(decoder.whole);
            while (mp3_decoder_granule(&decoder, &sound, samples))
            {
                /* The granule is counted already. */
                block = decoder.side[decoder.granule - 1U][0].block;
                TEST_ASSERT_EQUAL((last == 1U) || (last == 2U), (block == 2U) || (block == 3U));
                last = block;
                blocks[block]++;

                TEST_ASSERT_TRUE((len + (channels * MP3_LINES)) <= (sizeof(out) / sizeof(out[0])));
                for (i = 0U; i < (channels * MP3_LINES); i++)
                {
#if (MP3_BITS == 24U)
                    out[len] = (samples[i] < 0x7FFF80) ? (int16_t)((samples[i] + 128) >> 8U) :
                                                         INT16_MAX;
#else
                    out[len] = samples[i];
#endif
                    len++;
                }
            }
        }
        at += mp3_stream_put(&stream, &file[at], file_len - at);
    }

    /* No frame is missing, none is too many, and nothing is between them. Together they are as
       long as the bitrate says, to the byte. */
    TEST_ASSERT_EQUAL_size_t(wanted, frames);
    TEST_ASSERT_EQUAL_size_t(wanted * in_frame * channels, len);
    TEST_ASSERT_EQUAL_size_t(size, file_len);
    TEST_ASSERT_EQUAL_size_t((size_t)(((uint64_t)wanted * (in_frame / 8U) * bitrate * 1000U) /
                                      rate), file_len);
}

/*****************************************************************************************************/
/**
 * @brief How much louder a piece of a channel is than what the MP3 has added to it, in decibels.
 *        What comes out is DELAY samples late, and not one more or less.
 */
static double clean(uint8_t channel, uint8_t channels, size_t from, size_t count)
{
    double signal = 1e-9;
    double noise  = 1e-9;
    double other;
    size_t i;

    for (i = from; i < (from + count); i++)
    {
        other   = in[(i * channels) + channel];
        signal += other * other;
        other  -= out[((i + DELAY) * channels) + channel];
        noise  += other * other;
    }

    return 10.0 * log10(signal / noise);
}

/*****************************************************************************************************/
/**
 * @brief Each rate with each bitrate, mono and stereo: 252 kinds of file.
 */
static void test_formats(void)
{
    static const uint32_t rates[10]      = {48000U, 44100U, 32000U, 24000U, 22050U, 16000U, 12000U,
                                            11025U, 8000U, 0U};
    static const uint16_t bitrates[2][14] =
    {
        {32U, 40U, 48U, 56U, 64U, 80U, 96U, 112U, 128U, 160U, 192U, 224U, 256U, 320U},
        {8U, 16U, 24U, 32U, 40U, 48U, 56U, 64U, 80U, 96U, 112U, 128U, 144U, 160U},
    };
    uint16_t bitrate;
    uint8_t  channels;
    uint8_t  i;
    uint8_t  k;
    double   before;
    double   now = 0.0;

    for (channels = 1U; channels <= 2U; channels++)
    {
        add_mix(channels, 12000U);
        for (i = 0U; rates[i] != 0U; i++)
        {
            before = 0.0;
            for (k = 0U; k < 14U; k++)
            {
                bitrate = bitrates[(rates[i] >= 32000U) ? 0U : 1U][k];
                encode(rates[i], channels, bitrate, 12000U);
                decode(rates[i], channels, bitrate, 12000U);

                /* More bits make it better. */
                now = clean(0U, channels, 0U, 12000U);
                TEST_ASSERT_TRUE(now > (before - 1.5));
                before = now;
            }

            /* And the most of them good, for a signal that is half noise. */
            TEST_ASSERT_TRUE(now > 13.5);
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief A plain tone is clean, and that from its first moment on: each piece of 576 samples.
 */
static void test_tones(void)
{
    static const double hz[] = {50.0, 100.0, 440.0, 1000.0, 3000.0, 8000.0, 0.0};
    uint16_t            bitrate;
    uint8_t             channels;
    size_t              piece;
    size_t              i;
    double              least;
    double              now;

    for (i = 0U; hz[i] != 0.0; i++)
    {
        for (channels = 1U; channels <= 2U; channels++)
        {
            memset(in, 0, sizeof(in));
            add_sine(0U, channels, 20000U, hz[i] / 44100.0, 10000.0);
            add_sine(channels - 1U, channels, 20000U, hz[i] / 44100.0, 10000.0);
            for (bitrate = 64U; bitrate <= 256U; bitrate *= 2U)
            {
                encode(44100U, channels, bitrate, 20000U);
                decode(44100U, channels, bitrate, 20000U);

                least = 99.0;
                for (piece = 0U; piece < 34U; piece++)
                {
                    now   = clean(channels - 1U, channels, piece * 576U, 576U);
                    least = (now < least) ? now : least;
                }
                TEST_ASSERT_TRUE(least > 15.0);
                TEST_ASSERT_TRUE(clean(0U, channels, 5760U, 11520U) > 40.0);
            }
        }
    }

    /* So deep that it lies in the two lowest bands, and nothing is in the others. */
    for (i = 3U; i <= 30000U; i *= 10U)
    {
        memset(in, 0, sizeof(in));
        add_sine(0U, 1U, 20000U, 60.0 / 48000.0, (double)i);
        encode(48000U, 1U, 32U, 20000U);
        decode(48000U, 1U, 32U, 20000U);
        TEST_ASSERT_TRUE(clean(0U, 1U, 5760U, 11520U) > ((i < 300U) ? 20.0 : 40.0));
    }
}

/*****************************************************************************************************/
/**
 * @brief The loudest there is: a square, every other sample, a hiss, one sample, and a level that
 *        stays. Nothing overflows on the way, which would be heard as a crack.
 */
static void test_loudest(void)
{
    /* The second one is all at a pitch that is left out. */
    static const double least[5] = {28.0, 0.0, 7.5, 8.0, 50.0};
    uint32_t            random   = 1U;
    uint8_t             kind;
    size_t              i;

    for (kind = 0U; kind < 5U; kind++)
    {
        for (i = 0U; i < (2U * 20000U); i++)
        {
            random = (random * 1664525U) + 1013904223U;
            switch (kind)
            {
                case 0U:
                    in[i] = (((i / 2U) % 100U) < 50U) ? INT16_MAX : INT16_MIN;
                    break;

                case 1U:
                    in[i] = (((i / 2U) % 2U) == 0U) ? INT16_MAX : INT16_MIN;
                    break;

                case 2U:
                    in[i] = (int16_t)((int32_t)(random >> 16U) + INT16_MIN);
                    break;

                case 3U:
                    in[i] = ((i / 2U) == 9000U) ? INT16_MAX : 0;
                    break;

                default:
                    in[i] = INT16_MIN;
                    break;
            }
        }
        encode(44100U, 2U, 320U, 20000U);
        decode(44100U, 2U, 320U, 20000U);
        TEST_ASSERT_TRUE(clean(0U, 2U, 0U, 20000U) >= least[kind]);
        TEST_ASSERT_TRUE(clean(1U, 2U, 0U, 20000U) >= least[kind]);

        /* And with next to no room for it. */
        encode(48000U, 2U, 32U, 20000U);
        decode(48000U, 2U, 32U, 20000U);
        encode(24000U, 2U, 8U, 20000U);
        decode(24000U, 2U, 8U, 20000U);
    }
}

/*****************************************************************************************************/
/**
 * @brief Silence, then a sound out of nothing, wherever in a frame that is. What is heard of it
 *        before it is there is soft: it is spread over no more than a short block.
 */
static void test_sudden(void)
{
    uint32_t random;
    size_t   begin;
    size_t   i;
    double   before;
    double   after;

    for (begin = 9000U; begin < (9000U + 1152U); begin += 64U)
    {
        random = 1U;
        memset(in, 0, sizeof(in));
        for (i = begin; i < 20000U; i++)
        {
            random = (random * 1664525U) + 1013904223U;
            in[i]  = (int16_t)(((int32_t)(random >> 17U) - 16384) / 2);
        }
        encode(44100U, 1U, 96U, 20000U);
        decode(44100U, 1U, 96U, 20000U);
        TEST_ASSERT_TRUE(blocks[2] >= 1U);

        before = 1.0;
        after  = 1.0;
        for (i = 0U; i < 1000U; i++)
        {
            before += (double)out[begin + DELAY - 1250U + i] * out[begin + DELAY - 1250U + i];
            after  += (double)out[begin + DELAY + i] * out[begin + DELAY + i];
        }
        TEST_ASSERT_TRUE((10.0 * log10(after / before)) > 30.0);
    }

    /* One after the other, so close that the short blocks of the first are not over yet. */
    for (begin = 300U; begin <= 2400U; begin += 300U)
    {
        memset(in, 0, sizeof(in));
        for (i = 0U; i < 20000U; i++)
        {
            /* Each is ten times as loud as the one before it. */
            random = (random * 1664525U) + 1013904223U;
            in[i]  = (int16_t)((i < 9000U) ? 0 : (((int32_t)(random >> 17U) - 16384) / 100));
            in[i]  = (int16_t)((i < (9000U + begin)) ? in[i] : (in[i] * 10));
            in[i]  = (int16_t)((i < (9000U + (2U * begin))) ? in[i] : (in[i] * 10));
        }
        encode(44100U, 1U, 96U, 20000U);
        decode(44100U, 1U, 96U, 20000U);
        TEST_ASSERT_TRUE(blocks[2] >= 2U);
    }
}

/*****************************************************************************************************/
/**
 * @brief Two channels: the same in both, one against the other, and one of them silent.
 */
static void test_channels(void)
{
    size_t  i;
    uint8_t kind;

    for (kind = 0U; kind < 3U; kind++)
    {
        add_mix(1U, 20000U);
        for (i = 20000U; i > 0U; i--)
        {
            in[(2U * i) - 2U] = in[i - 1U];
            in[(2U * i) - 1U] = (kind == 0U) ? in[i - 1U] : 0;
            in[(2U * i) - 1U] = (kind == 1U) ? (int16_t)-in[(2U * i) - 2U] : in[(2U * i) - 1U];
        }
        encode(44100U, 2U, 128U, 20000U);
        decode(44100U, 2U, 128U, 20000U);
        TEST_ASSERT_TRUE(clean(0U, 2U, 0U, 20000U) > 13.0);

        if (kind == 2U)
        {
            /* Nothing of the one is heard in the other. */
            TEST_ASSERT_EQUAL_size_t(0U, joint);
            for (i = 0U; i < (20000U + DELAY); i++)
            {
                TEST_ASSERT_EQUAL_INT16(0, out[(2U * i) + 1U]);
            }
        }
        else
        {
            /* Middle and side, and one of them is silent. So both stay exactly alike. */
            TEST_ASSERT_EQUAL_size_t((20000U + DELAY + 1151U) / 1152U, joint);
            TEST_ASSERT_TRUE(clean(1U, 2U, 0U, 20000U) > 13.0);
            for (i = 0U; i < (20000U + DELAY); i++)
            {
                TEST_ASSERT_INT32_WITHIN(1, (kind == 0U) ? out[2U * i] : -out[2U * i],
                                         out[(2U * i) + 1U]);
            }
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief Silence is silent, and needs no data at all.
 */
static void test_silence(void)
{
    size_t i;

    encode(44100U, 2U, 128U, 20000U);
    decode(44100U, 2U, 128U, 20000U);
    for (i = 0U; i < (2U * 20000U); i++)
    {
        TEST_ASSERT_EQUAL_INT16(0, out[i]);
    }
    for (i = 0U; i < 4U; i++)
    {
        TEST_ASSERT_EQUAL_UINT32(0U, decoder.side[i / 2U][i % 2U].bits);
    }

    /* After a loud sound as well. */
    add_mix(2U, 6000U);
    encode(44100U, 2U, 128U, 20000U);
    decode(44100U, 2U, 128U, 20000U);
    for (i = 2U * (6000U + (4U * MP3_LINES)); i < (2U * 20000U); i++)
    {
        TEST_ASSERT_EQUAL_INT16(0, out[i]);
    }
}

/*****************************************************************************************************/
/**
 * @brief However few samples there are, the last one comes out.
 */
static void test_short(void)
{
    static const size_t counts[] = {1U, 2U, 31U, 32U, 33U, 94U, 95U, 96U, 575U, 576U, 1246U, 1247U,
                                    1248U, 0U};
    size_t              i;
    int32_t             largest;
    size_t              k;

    for (i = 0U; counts[i] != 0U; i++)
    {
        memset(in, 0, sizeof(in));
        in[counts[i] - 1U] = 20000;
        encode(44100U, 1U, 320U, counts[i]);
        decode(44100U, 1U, 320U, counts[i]);

        k       = DELAY + counts[i] - 1U;
        largest = out[k];
        TEST_ASSERT_TRUE(largest > 10000);
        TEST_ASSERT_TRUE((out[k - 1U] < largest) && (out[k + 1U] < largest));
    }

    /* And with none at all there is a file, and it is silent. */
    encode(44100U, 1U, 128U, 0U);
    decode(44100U, 1U, 128U, 0U);
}

/*****************************************************************************************************/
/**
 * @brief However the samples are cut, the bytes are the same.
 */
static void test_pieces(void)
{
    static uint8_t whole[sizeof(file)];
    size_t         whole_len;
    size_t         at;
    size_t         len;
    size_t         step;

    add_mix(2U, 20000U);
    encode(44100U, 2U, 128U, 20000U);
    whole_len = file_len;
    memcpy(whole, file, file_len);

    for (step = 1U; step < 5000U; step = (step * 3U) + 1U)
    {
        file_len = 0U;
        TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode_start(44100U, 2U, 128U));
        for (at = 0U; at < (2U * 20000U); at += len)
        {
            /* An odd number too, that ends between left and right. */
            len = ((at + step) < (2U * 20000U)) ? step : ((2U * 20000U) - at);
            TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode(&in[at], len));
            TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode(NULL, 0U));
        }
        TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode_end());
        TEST_ASSERT_EQUAL_size_t(whole_len, file_len);
        TEST_ASSERT_EQUAL_MEMORY(whole, file, whole_len);
    }
}

/*****************************************************************************************************/
/**
 * @brief Calls in the wrong order, and formats there are none of. What is at work goes on.
 */
static void test_calls(void)
{
    static const struct
    {
        uint32_t rate;
        uint8_t  channels;
        uint16_t bitrate;

    } wrong[] =
    {
        {44101U, 2U, 128U}, {96000U, 2U, 128U}, {0U, 2U, 128U}, {44100U, 0U, 128U},
        {44100U, 3U, 128U}, {44100U, 2U, 0U}, {44100U, 2U, 144U}, {44100U, 2U, 8U},
        {22050U, 2U, 320U}, {22050U, 1U, 192U}, {65536U + 44100U, 2U, 128U}, {0U, 0U, 0U},
    };
    size_t whole_len;
    size_t i;

    TEST_ASSERT_EQUAL(MP3_ERR_STOPPED, mp3_encode(in, 100U));
    TEST_ASSERT_EQUAL(MP3_ERR_STOPPED, mp3_encode_end());

    for (i = 0U; (wrong[i].rate != 0U) || (wrong[i].channels != 0U); i++)
    {
        TEST_ASSERT_EQUAL(MP3_ERR_FORMAT, mp3_encode_start(wrong[i].rate, wrong[i].channels,
                                                           wrong[i].bitrate));
        TEST_ASSERT_EQUAL(MP3_ERR_STOPPED, mp3_encode(in, 100U));
        TEST_ASSERT_EQUAL(MP3_ERR_STOPPED, mp3_encode_end());
    }
    TEST_ASSERT_EQUAL_size_t(0U, calls);

    add_mix(2U, 20000U);
    encode(44100U, 2U, 128U, 20000U);
    whole_len = file_len;

    /* A second one has to wait, and the first one does not notice. */
    file_len = 0U;
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode_start(44100U, 2U, 128U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode(in, 20000U));
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_encode_start(22050U, 1U, 64U));
    TEST_ASSERT_EQUAL(MP3_ERR_BUSY, mp3_encode_start(1U, 1U, 64U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode(&in[20000], 20000U));
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode_end());
    TEST_ASSERT_EQUAL(MP3_ERR_STOPPED, mp3_encode_end());
    TEST_ASSERT_EQUAL_size_t(whole_len, file_len);
    decode(44100U, 2U, 128U, 20000U);

    /* One that is given up leaves nothing to the next. */
    TEST_ASSERT_EQUAL(MP3_ERR_NONE, mp3_encode_start(8000U, 1U, 8U));
    mp3_encode_cancel();
    TEST_ASSERT_EQUAL(MP3_ERR_STOPPED, mp3_encode(in, 100U));
    encode(44100U, 2U, 128U, 20000U);
    decode(44100U, 2U, 128U, 20000U);
}

/*****************************************************************************************************/
/**
 * @brief The same bytes from every compiler and on every processor. When you change how the encoder
 *        spends its bits, these sums change: listen first, and then put the new ones here.
 */
static void test_sums(void)
{
    static const struct
    {
        uint32_t rate;
        uint8_t  channels;
        uint16_t bitrate;
        bool     struck;
        uint32_t sum;

    } files[] =
    {
        {44100U, 2U, 128U, false, 0x3F19FC0DU},
        {48000U, 1U, 64U, false, 0x574E2CC0U},
        {22050U, 2U, 64U, false, 0xC93492CFU},
        {8000U, 1U, 16U, false, 0x2EA67336U},
        {44100U, 2U, 96U, true, 0x1FFC3A0FU},
        {32000U, 2U, 320U, true, 0xBBBF2578U},
        {24000U, 2U, 32U, true, 0x68BD8514U},
        {0U, 0U, 0U, false, 0U},
    };
    uint32_t sum;
    size_t   i;
    size_t   at;
    uint32_t bit;

    for (i = 0U; files[i].rate != 0U; i++)
    {
        if (files[i].struck)
        {
            add_struck(30000U);
        }
        else
        {
            add_mix(files[i].channels, 30000U);
        }
        encode(files[i].rate, files[i].channels, files[i].bitrate, 30000U);

        /* A CRC-32, bit by bit. */
        sum = 0xFFFFFFFFU;
        for (at = 0U; at < file_len; at++)
        {
            for (bit = 0U; bit < 8U; bit++)
            {
                sum ^= ((uint32_t)file[at] >> bit) & 1U;
                sum  = (sum >> 1U) ^ (((sum & 1U) != 0U) ? 0xEDB88320U : 0U);
            }
        }
        TEST_ASSERT_EQUAL_HEX32(files[i].sum, ~sum);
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
    RUN_TEST(test_formats);
    RUN_TEST(test_tones);
    RUN_TEST(test_loudest);
    RUN_TEST(test_sudden);
    RUN_TEST(test_channels);
    RUN_TEST(test_silence);
    RUN_TEST(test_short);
    RUN_TEST(test_pieces);
    RUN_TEST(test_calls);
    RUN_TEST(test_sums);

    return UNITY_END();
}
