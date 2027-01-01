/**
 * @file        mp3_encoder.c
 * @brief       Makes an MP3 of samples. Calls of the encoder, and the frames it writes.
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
#include "main.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* A sample comes out of a decoder this many samples later than it went in here. */
#define MP3_DELAY               1057U

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static mp3_encoder_t mp3_encoder;

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static void mp3_sample_in(mp3_encoder_t *encoder, int16_t sample);
static void mp3_granule(mp3_encoder_t *encoder);
static void mp3_frame_begin(mp3_encoder_t *encoder);
static void mp3_frame_end(mp3_encoder_t *encoder);
static void mp3_header_write(mp3_encoder_t *encoder);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Begin an MP3.
 *
 * @param[in] rate      Samples a second: 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100 or
 *                      48000.
 * @param[in] channels  1 or 2.
 * @param[in] bitrate   kbit/s. From 32 kHz on 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224,
 *                      256 or 320. Below it 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144 or
 *                      160.
 * @return MP3_ERR_NONE, MP3_ERR_FORMAT when there is no MP3 like that, or MP3_ERR_BUSY when one
 *         is not ended yet.
 */
mp3_err_t mp3_encode_start(uint32_t rate, uint8_t channels, uint16_t bitrate)
{
    mp3_encoder_t *encoder = &mp3_encoder;
    mp3_err_t     err      = encoder->running ? MP3_ERR_BUSY : MP3_ERR_FORMAT;
    uint32_t      hz;
    uint8_t       i;

    if (err != MP3_ERR_BUSY)
    {
        (void)memset(encoder, 0, sizeof(*encoder));
    }

    /* MPEG-1 has three rates, MPEG-2 half of each, and MPEG-2.5 a quarter. */
    for (i = 0U; (err != MP3_ERR_BUSY) && (i < 9U); i++)
    {
        if (rate == ((uint32_t)mp3_rates[i % 3U] >> (i / 3U)))
        {
            encoder->frame.rate    = (uint16_t)rate;
            encoder->frame.version = (uint8_t)(MP3_VERSION_1 + (i / 3U));
            encoder->frame.row     = i;
            encoder->frame.samples = (i < 3U) ? (2U * MP3_LINES) : MP3_LINES;
        }
    }

    for (i = 1U; (err != MP3_ERR_BUSY) && (i < 15U); i++)
    {
        if (bitrate == mp3_bitrates[(encoder->frame.row < 3U) ? 0U : 1U][i])
        {
            encoder->frame.bitrate = bitrate;
            encoder->index         = i;
        }
    }

    if ((err != MP3_ERR_BUSY) && (encoder->frame.rate != 0U) && (encoder->frame.bitrate != 0U) &&
        ((channels == 1U) || (channels == 2U)))
    {
        encoder->frame.channels = channels;

        /* What is above this many Hz is left out. Few bits for many lines make a sound like
           water. */
        hz = (bitrate * ((channels == 1U) ? 175U : 100U)) + 3200U;
        hz = (hz < 20000U) ? hz : 20000U;

        encoder->top = (uint16_t)(((hz * 2U * MP3_LINES) + (rate / 2U)) / rate);
        encoder->top = (encoder->top < MP3_LINES) ? encoder->top : MP3_LINES;

        mp3_frame_begin(encoder);
        encoder->running = true;
        err              = MP3_ERR_NONE;
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Encode the next samples, as many as you have. mp3_encoded_cb() gets the bytes.
 *
 * @param[in] samples  The samples, of two channels left and right by turns.
 * @param[in] count    How many numbers that are, left and right both counted.
 * @return MP3_ERR_NONE, or MP3_ERR_STOPPED when mp3_encode_start() was not first.
 */
mp3_err_t mp3_encode(const int16_t *samples, size_t count)
{
    mp3_encoder_t *encoder = &mp3_encoder;
    size_t        i;

    assert_param((samples != NULL) || (count == 0U));

    for (i = 0U; encoder->running && (i < count); i++)
    {
        mp3_sample_in(encoder, samples[i]);
    }

    return encoder->running ? MP3_ERR_NONE : MP3_ERR_STOPPED;
}

/*****************************************************************************************************/
/**
 * @brief End the MP3. mp3_encoded_cb() gets its last bytes before this returns.
 *
 * @return MP3_ERR_NONE, or MP3_ERR_STOPPED when there is none to end.
 */
mp3_err_t mp3_encode_end(void)
{
    mp3_encoder_t *encoder = &mp3_encoder;
    mp3_err_t     err      = encoder->running ? MP3_ERR_NONE : MP3_ERR_STOPPED;
    uint32_t      samples  = MP3_DELAY * encoder->frame.channels;

    if (encoder->running)
    {
        /* Silence, until the last sample is through, and then to the end of the frame. */
        while ((samples > 0U) || (encoder->granule != 0U) || (encoder->slot != 0U) ||
               (encoder->count != 0U) || (encoder->channel != 0U))
        {
            mp3_sample_in(encoder, 0);
            samples -= (samples > 0U) ? 1U : 0U;
        }

        /* Nothing comes that could use what is left of the last frame. */
        if (encoder->spare > 0U)
        {
            (void)memset(encoder->writer.data, 0, encoder->spare);
            mp3_encoded_cb(encoder->writer.data, encoder->spare);
        }
        encoder->running = false;
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief The next bytes of the MP3. Write your own, and store them or send them on.
 *
 * @param[in] data  The bytes. They are yours until this returns.
 * @param[in] len   How many: about one frame.
 */
__weak void mp3_encoded_cb(const uint8_t *data, size_t len)
{
    (void)data;
    (void)len;
}

/*****************************************************************************************************/
/**
 * @brief Forget an MP3 that has no samples yet.
 */
void mp3_encode_cancel(void)
{
    mp3_encoder.running = false;
}

/*****************************************************************************************************/
/**
 * @brief Write bits into the frame, the highest one first.
 *
 * @param[in,out] writer  The frame.
 * @param[in]     value   The bits.
 * @param[in]     count   How many, up to 24.
 */
void mp3_bits_put(mp3_writer_t *writer, uint32_t value, uint32_t count)
{
    writer->rest   = (writer->rest << count) | value;
    writer->count += count;
    writer->bits  += count;

    while (writer->count >= 8U)
    {
        writer->count            -= 8U;
        writer->data[writer->len] = (uint8_t)(writer->rest >> writer->count);
        writer->len++;

        /* The header is in the way, between what the frame before had left and the rest. */
        if (writer->len == writer->gap)
        {
            writer->len += writer->gap_len;
        }
    }
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Take one sample in. With the last one of a granule that is encoded, and with the last one
 *        of a frame that is written.
 *
 * @param[in,out] encoder  The encoder.
 * @param[in]     sample   Of the channel whose turn it is.
 */
static void mp3_sample_in(mp3_encoder_t *encoder, int16_t sample)
{
    encoder->past[encoder->channel][encoder->at + encoder->count] = sample;

    encoder->channel++;
    if (encoder->channel == encoder->frame.channels)
    {
        encoder->channel = 0U;
        encoder->count++;
    }

    if (encoder->count == MP3_BANDS)
    {
        mp3_analysis_slot(encoder);
        encoder->count = 0U;
        encoder->at    = (uint16_t)((encoder->at + MP3_BANDS) % MP3_PAST);
        encoder->slot++;
    }

    if (encoder->slot == MP3_SLOTS)
    {
        mp3_granule(encoder);
        encoder->slot = 0U;
        encoder->granule++;
    }

    if ((encoder->granule * MP3_LINES) == encoder->frame.samples)
    {
        mp3_frame_end(encoder);
        encoder->granule = 0U;
        mp3_frame_begin(encoder);
    }
}

/*****************************************************************************************************/
/**
 * @brief Encode a granule.
 *
 * @param[in,out] encoder  The encoder, with all its samples.
 */
static void mp3_granule(mp3_encoder_t *encoder)
{
    mp3_side_t *side = encoder->side[encoder->granule];
    uint8_t    block;
    uint8_t    channel;

    /* The filters are 8 steps late, so what was sudden in these samples comes to lie in the middle
       of the next granule. That one has short blocks then, or the noise of its lines would be heard
       before the sound. This one goes over to them, and the one behind them back. */
    if (encoder->sharp)
    {
        block = 2U;
    }
    else if (encoder->sudden)
    {
        block = (encoder->block == 2U) ? 2U : 1U;
    }
    else
    {
        block = (encoder->block == 2U) ? 3U : 0U;
    }
    encoder->sharp  = encoder->sudden;
    encoder->sudden = false;
    encoder->block  = block;

    for (channel = 0U; channel < encoder->frame.channels; channel++)
    {
        side[channel].block = block;
        mp3_analysis_granule(encoder, channel);
    }

    mp3_quantizer_granule(encoder);
    encoder->newer ^= 1U;
}

/*****************************************************************************************************/
/**
 * @brief Begin a frame: how long it is, and where its data goes.
 *
 * @param[in,out] encoder  The encoder.
 */
static void mp3_frame_begin(mp3_encoder_t *encoder)
{
    mp3_frame_t  *frame  = &encoder->frame;
    mp3_writer_t *writer = &encoder->writer;
    uint32_t     bytes   = ((uint32_t)frame->samples / 8U) * frame->bitrate * 1000U;
    uint32_t     side    = (frame->channels == 1U) ? 17U : 32U;

    /* At some rates it is no whole number of bytes. What is left over adds up to one more now and
       then. */
    encoder->rest += bytes % frame->rate;
    frame->size    = (uint16_t)(bytes / frame->rate);
    encoder->longer = (encoder->rest >= frame->rate);
    if (encoder->longer)
    {
        encoder->rest -= frame->rate;
        frame->size++;
    }

    if (frame->version != MP3_VERSION_1)
    {
        side = (frame->channels == 1U) ? 9U : 17U;
    }

    /* The data begins in what the frame before did not need, and goes on behind the header. */
    (void)memset(writer, 0, sizeof(*writer));
    writer->gap     = encoder->spare;
    writer->gap_len = MP3_HEADER_SIZE + side;
    writer->len     = (writer->gap == 0U) ? writer->gap_len : 0U;
    writer->room    = (encoder->spare + frame->size - writer->gap_len) * 8U;
}

/*****************************************************************************************************/
/**
 * @brief End a frame, and hand out what is done.
 *
 * @param[in,out] encoder  The encoder.
 */
static void mp3_frame_end(mp3_encoder_t *encoder)
{
    mp3_writer_t *writer = &encoder->writer;
    uint32_t     most    = mp3_spare_max(encoder);

    /* The next one begins at a whole byte. What may not be left to it is filled with zeros, which
       no decoder reads. */
    mp3_bits_put(writer, 0U, (8U - writer->count) % 8U);
    while (((writer->room - writer->bits) / 8U) > most)
    {
        mp3_bits_put(writer, 0U, 8U);
    }

    mp3_header_write(encoder);
    encoder->spare = (uint16_t)((writer->room - writer->bits) / 8U);
    mp3_encoded_cb(writer->data, writer->len);
}

/*****************************************************************************************************/
/**
 * @brief Write header and side information of a frame into the place that was left for them.
 *
 * @param[in,out] encoder  The encoder, with all granules of the frame done.
 */
static void mp3_header_write(mp3_encoder_t *encoder)
{
    const mp3_frame_t *frame = &encoder->frame;
    const mp3_side_t  *side;
    mp3_writer_t      *writer = &encoder->writer;
    uint32_t          len     = writer->len;
    uint32_t          bits    = writer->bits;
    bool              first   = (frame->version == MP3_VERSION_1);
    uint8_t           granule;
    uint8_t           channel;
    uint8_t           i;

    writer->len = writer->gap;
    writer->gap = MP3_OUT_SIZE;

    /* Eleven ones, the version, layer 3, no checksum. The rate, and whether this is one of the
       longer frames. The channels, and whether they are middle and side. An original. */
    mp3_bits_put(writer, 0x7FFU, 11U);
    mp3_bits_put(writer, first ? 3U : ((frame->version == MP3_VERSION_2) ? 2U : 0U), 2U);
    mp3_bits_put(writer, 3U, 3U);
    mp3_bits_put(writer, encoder->index, 4U);
    mp3_bits_put(writer, frame->row % 3U, 2U);
    mp3_bits_put(writer, encoder->longer ? 2U : 0U, 2U);
    mp3_bits_put(writer, (frame->channels == 1U) ? 3U : 1U, 2U);
    mp3_bits_put(writer, frame->ms ? 2U : 0U, 2U);
    mp3_bits_put(writer, 4U, 4U);

    /* How far back the data begins. Then bits that are free, and no granule takes scale factors
       from the one before. */
    mp3_bits_put(writer, encoder->spare, first ? 9U : 8U);
    if (first)
    {
        mp3_bits_put(writer, 0U, (frame->channels == 1U) ? 9U : 11U);
    }
    else
    {
        mp3_bits_put(writer, 0U, frame->channels);
    }

    for (granule = 0U; granule < (frame->samples / MP3_LINES); granule++)
    {
        for (channel = 0U; channel < frame->channels; channel++)
        {
            side = &encoder->side[granule][channel];
            mp3_bits_put(writer, side->bits, 12U);
            mp3_bits_put(writer, side->pairs, 9U);
            mp3_bits_put(writer, side->gain, 8U);
            mp3_bits_put(writer, side->scale, first ? 4U : 9U);

            if (side->block != 0U)
            {
                mp3_bits_put(writer, 1U, 1U);
                mp3_bits_put(writer, side->block, 2U);
                mp3_bits_put(writer, 0U, 1U);
                mp3_bits_put(writer, side->tables[0], 5U);
                mp3_bits_put(writer, side->tables[1], 5U);
                for (i = 0U; i < 3U; i++)
                {
                    mp3_bits_put(writer, side->gains[i], 3U);
                }
            }
            else
            {
                mp3_bits_put(writer, 0U, 1U);
                for (i = 0U; i < 3U; i++)
                {
                    mp3_bits_put(writer, side->tables[i], 5U);
                }
                mp3_bits_put(writer, side->regions[0], 4U);
                mp3_bits_put(writer, side->regions[1], 3U);
            }

            if (first)
            {
                mp3_bits_put(writer, side->raised ? 1U : 0U, 1U);
            }
            mp3_bits_put(writer, side->coarse ? 1U : 0U, 1U);
            mp3_bits_put(writer, side->flat ? 1U : 0U, 1U);
        }
    }

    writer->len  = len;
    writer->bits = bits;
}
