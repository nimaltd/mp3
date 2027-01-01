/**
 * @file        wav_to_mp3.c
 * @brief       Make an MP3 of a WAV on a PC, to hear what the encoder makes of a song.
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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "main.h"

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static FILE *wav_to;

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static uint32_t wav_number(const uint8_t *bytes, size_t count);
static uint32_t wav_open(FILE *from, uint32_t *rate, uint8_t *channels);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief A NULL where none may be: a fault of this program.
 *
 * @param[in] where  The file.
 * @param[in] line   The line.
 */
void assert_failed(uint8_t *where, uint32_t line)
{
    (void)fprintf(stderr, "%s: %u\n", (const char *)where, (unsigned)line);
    abort();
}

/*****************************************************************************************************/
/**
 * @brief The next bytes of the MP3.
 *
 * @param[in] data  The bytes.
 * @param[in] len   How many.
 */
void mp3_encoded_cb(const uint8_t *data, size_t len)
{
    (void)fwrite(data, 1U, len, wav_to);
}

/*****************************************************************************************************/
/**
 * @brief wav_to_mp3 song.wav song.mp3 [kbit/s]
 *
 * @param[in] argc  3 or 4.
 * @param[in] argv  The program, a WAV of 16 bits, the MP3, and the bitrate: 128 if there is none.
 * @return EXIT_SUCCESS, or EXIT_FAILURE when there is no such file or no MP3 like that.
 */
int main(int argc, char *argv[])
{
    static uint8_t bytes[4096];
    static int16_t samples[sizeof(bytes) / 2U];
    FILE           *from    = (argc >= 3) ? fopen(argv[1], "rb") : NULL;
    uint32_t       rate     = 0U;
    uint8_t        channels = 0U;
    uint32_t       left     = (from != NULL) ? wav_open(from, &rate, &channels) : 0U;
    uint16_t       bitrate  = (uint16_t)((argc > 3) ? atoi(argv[3]) : 128);
    const char     *wrong   = NULL;
    size_t         len;
    size_t         i;

    if (argc < 3)
    {
        wrong = "wav_to_mp3 song.wav song.mp3 [kbit/s]";
    }
    else if (left == 0U)
    {
        wrong = "There is no such WAV of 16 bits.";
    }
    else if (mp3_encode_start(rate, channels, bitrate) != MP3_ERR_NONE)
    {
        wrong = "No MP3 has this rate with this many kbit/s.";
    }
    else
    {
        wav_to = fopen(argv[2], "wb");
        wrong  = (wav_to == NULL) ? "The MP3 cannot be written." : NULL;
    }

    if (wrong == NULL)
    {
        do
        {
            len   = fread(bytes, 1U, (left < sizeof(bytes)) ? left : sizeof(bytes), from);
            left -= (uint32_t)len;
            for (i = 0U; i < (len / 2U); i++)
            {
                samples[i] = (int16_t)wav_number(&bytes[2U * i], 2U);
            }
            (void)mp3_encode(samples, len / 2U);
        }
        while ((left > 0U) && (len > 0U));
        (void)mp3_encode_end();
        (void)fclose(wav_to);
    }
    else
    {
        (void)fprintf(stderr, "%s\n", wrong);
    }

    if (from != NULL)
    {
        (void)fclose(from);
    }

    return (wrong == NULL) ? EXIT_SUCCESS : EXIT_FAILURE;
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Read a number, its lowest byte first.
 *
 * @param[in] bytes  The bytes.
 * @param[in] count  How many, up to 4.
 * @return The number.
 */
static uint32_t wav_number(const uint8_t *bytes, size_t count)
{
    uint32_t number = 0U;
    size_t   i;

    for (i = count; i > 0U; i--)
    {
        number = (number << 8U) | bytes[i - 1U];
    }

    return number;
}

/*****************************************************************************************************/
/**
 * @brief Go to the samples of a WAV.
 *
 * @param[in,out] from      The file.
 * @param[out]    rate      Samples a second.
 * @param[out]    channels  1 or 2.
 * @return Bytes of samples, or 0 when there are none of 16 bits.
 */
static uint32_t wav_open(FILE *from, uint32_t *rate, uint8_t *channels)
{
    uint8_t  bytes[16];
    uint32_t bits = 0U;
    uint32_t size = 0U;
    bool     more = (fread(bytes, 1U, 12U, from) == 12U) && (memcmp(&bytes[8], "WAVE", 4U) == 0);

    while (more)
    {
        /* One part after the other, each with its name and size. Nobody needs most of them. */
        more = (fread(bytes, 1U, 8U, from) == 8U);
        size = more ? wav_number(&bytes[4], 4U) : 0U;
        if (more && (memcmp(bytes, "data", 4U) == 0))
        {
            more = false;
        }
        else if (more && (memcmp(bytes, "fmt ", 4U) == 0) && (size >= 16U))
        {
            more      = (fread(bytes, 1U, 16U, from) == 16U);
            *channels = (uint8_t)wav_number(&bytes[2], 2U);
            *rate     = wav_number(&bytes[4], 4U);
            bits      = wav_number(&bytes[14], 2U);
            more      = more && (fseek(from, (long)(size - 16U + (size & 1U)), SEEK_CUR) == 0);
        }
        else
        {
            more = more && (fseek(from, (long)(size + (size & 1U)), SEEK_CUR) == 0);
        }
    }

    return (bits == 16U) ? size : 0U;
}
