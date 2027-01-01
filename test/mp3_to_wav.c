/**
 * @file        mp3_to_wav.c
 * @brief       Turns an MP3 into a WAV on your PC, to hear what the decoder makes of it.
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

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static void wav_head(FILE *to, const mp3_frame_t *frame, uint32_t size);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief mp3_to_wav song.mp3 song.wav [volume [five bands]]
 *
 * @param[in] argc  3 to 9.
 * @param[in] argv  The program, the MP3, the WAV, 0 to 100, and -12 to 12 for each band.
 * @return EXIT_SUCCESS, or EXIT_FAILURE when there is no such file or no MP3 in it.
 */
int main(int argc, char *argv[])
{
    static mp3_stream_t  stream;
    static mp3_decoder_t decoder;
    static mp3_sound_t   sound;
    static uint8_t       bytes[4096];
    static mp3_sample_t  samples[2U * MP3_LINES];
    static uint8_t       sound_bytes[sizeof(samples)];
    mp3_frame_t          frame = {0};
    const uint8_t        *data;
    FILE                 *from = (argc >= 3) ? fopen(argv[1], "rb") : NULL;
    FILE                 *to   = (from != NULL) ? fopen(argv[2], "wb") : NULL;
    uint32_t             size  = 0U;
    size_t               len;
    size_t               len_out;
    size_t               at_out;
    uint32_t             value;
    uint32_t             byte;
    size_t               at;

    int                  i;

    i            = (argc > 3) ? atoi(argv[3]) : 100;
    sound.volume = (uint8_t)(((i >= 0) && (i <= 100)) ? i : 100);
    for (i = 4; (i < argc) && (i < (4 + (int)MP3_EQ_BANDS)); i++)
    {
        sound.wanted[i - 4] = (int8_t)((abs(atoi(argv[i])) <= MP3_EQ_MAX) ? atoi(argv[i]) : 0);
    }

    if (to != NULL)
    {
        /* Its numbers are known at the end. */
        wav_head(to, &frame, 0U);

        while (!stream.ended)
        {
            len          = fread(bytes, 1U, sizeof(bytes), from);
            stream.ended = (len == 0U);
            at           = 0U;
            do
            {
                while (mp3_stream_next(&stream, &frame, &data))
                {
                    mp3_decoder_frame(&decoder, &frame, data);
                    while (mp3_decoder_granule(&decoder, &sound, samples))
                    {
                        len_out = 0U;
                        for (at_out = 0U; at_out < (MP3_LINES * (size_t)frame.channels); at_out++)
                        {
                            /* The lowest byte first. */
                            value = (uint32_t)samples[at_out];
                            for (byte = 0U; byte < (MP3_BITS / 8U); byte++)
                            {
                                sound_bytes[len_out] = (uint8_t)value;
                                value              >>= 8U;
                                len_out++;
                            }
                        }
                        size += (uint32_t)fwrite(sound_bytes, 1U, len_out, to);
                    }
                }
                at += mp3_stream_put(&stream, &bytes[at], len - at);
            }
            while (at < len);
        }

        /* Now they are known. */
        (void)fseek(to, 0, SEEK_SET);
        wav_head(to, &decoder.frame, size);
        (void)fclose(to);
        (void)printf("%u Hz, %u channels, %u bytes of sound\n", (unsigned)decoder.frame.rate,
                     (unsigned)decoder.frame.channels, (unsigned)size);
    }
    else
    {
        (void)fprintf(stderr, "mp3_to_wav song.mp3 song.wav [volume [five bands]]\n%s\n",
                      (argc < 3) ? "" : ((from == NULL) ? "There is no such MP3."
                                                        : "The WAV cannot be written."));
    }

    if (from != NULL)
    {
        (void)fclose(from);
    }

    return (size != 0U) ? EXIT_SUCCESS : EXIT_FAILURE;
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Write the 44 bytes a WAV begins with.
 *
 * @param[in] to     The file.
 * @param[in] frame  Rate and channels.
 * @param[in] size   Bytes of sound.
 */
static void wav_head(FILE *to, const mp3_frame_t *frame, uint32_t size)
{
    uint32_t block     = (MP3_BITS / 8U) * (uint32_t)frame->channels;
    uint32_t words[11] =
    {
        0x46464952U, 36U + size, 0x45564157U, 0x20746D66U, 16U,
        1U | ((uint32_t)frame->channels << 16U), frame->rate, frame->rate * block,
        block | (MP3_BITS << 16U), 0x61746164U, size,
    };
    uint8_t  bytes[44];
    size_t   i;

    /* All of it is numbers of 32 bits, the lowest byte first. The words of text are too. */
    for (i = 0U; i < sizeof(bytes); i++)
    {
        bytes[i] = (uint8_t)(words[i / 4U] >> (8U * (i % 4U)));
    }
    (void)fwrite(bytes, 1U, sizeof(bytes), to);
}
