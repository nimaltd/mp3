/**
 * @file        mp3_stream.c
 * @brief       Finds the frames of an MP3 in whatever bytes come in.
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

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* The header of an ID3v2 tag. */
#define MP3_TAG_SIZE            10U

/*
 * ****************************************************************************************************
 * Constants
 * ****************************************************************************************************
*/

/* kbit/s by the header's four bits, for MPEG-1 and for the later two. 0 is none that is
   supported: the first is a free one, the last is forbidden. */
const uint16_t mp3_bitrates[2][16] =
{
    {0U, 32U, 40U, 48U, 56U, 64U, 80U, 96U, 112U, 128U, 160U, 192U, 224U, 256U, 320U, 0U},
    {0U,  8U, 16U, 24U, 32U, 40U, 48U, 56U,  64U,  80U,  96U, 112U, 128U, 144U, 160U, 0U},
};

/* Of MPEG-1. MPEG-2 has half of it, and MPEG-2.5 a quarter. */
const uint16_t mp3_rates[4] = {44100U, 48000U, 32000U, 0U};

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static void     mp3_stream_drop(mp3_stream_t *stream, size_t count);
static uint32_t mp3_stream_tag(const mp3_stream_t *stream);
static bool     mp3_stream_same(const mp3_frame_t *one, const mp3_frame_t *other);
static bool     mp3_stream_sure(const mp3_stream_t *stream, const mp3_frame_t *frame);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Read the header of a frame.
 *
 * @param[out] frame   What it says.
 * @param[in]  header  Its 4 bytes.
 * @return true, or false when these are not the header of an MP3 frame.
 */
bool mp3_frame_read(mp3_frame_t *frame, const uint8_t *header)
{
    /* The header's two bits: 0 is MPEG-2.5, 1 is reserved. */
    static const uint8_t versions[4] = {MP3_VERSION_25, 0U, MP3_VERSION_2, MP3_VERSION_1};
    uint8_t              version     = versions[(header[1] >> 3U) & 3U];
    uint8_t              row         = (version == MP3_VERSION_1) ? 0U : 1U;
    uint8_t              mode        = header[3] >> 6U;
    uint16_t             bitrate     = mp3_bitrates[row][header[2] >> 4U];
    uint16_t             rate        = mp3_rates[(header[2] >> 2U) & 3U];
    bool                 ok;

    /* Eleven ones, a version, layer 3, and nothing reserved. */
    ok = (header[0] == 0xFFU) && ((header[1] & 0xE0U) == 0xE0U) && (version != 0U) &&
         ((header[1] & 0x06U) == 0x02U) && (bitrate != 0U) && (rate != 0U) &&
         ((header[3] & 3U) != 2U);

    if (ok)
    {
        frame->version  = version;
        frame->rate     = rate >> (version - 1U);
        frame->bitrate  = bitrate;
        frame->samples  = (version == MP3_VERSION_1) ? 1152U : 576U;
        frame->size     = (uint16_t)((((uint32_t)frame->samples * 125U * bitrate) / frame->rate) +
                                      ((header[2] >> 1U) & 1U));
        frame->channels = (mode == 3U) ? 1U : 2U;
        frame->row      = (uint8_t)(((version - 1U) * 3U) + ((header[2] >> 2U) & 3U));
        frame->crc      = ((header[1] & 1U) == 0U);
        frame->ms       = (mode == 1U) && ((header[3] & 0x20U) != 0U);
        frame->is       = (mode == 1U) && ((header[3] & 0x10U) != 0U);
    }

    return ok;
}

/*****************************************************************************************************/
/**
 * @brief Take bytes in, as many as there is room for.
 *
 * @param[in,out] stream  Zeroed before the first call.
 * @param[in]     data    The bytes, cut anywhere.
 * @param[in]     len     How many.
 * @return How many were taken. After mp3_stream_next() returned false it is one at least.
 */
size_t mp3_stream_put(mp3_stream_t *stream, const uint8_t *data, size_t len)
{
    /* A tag goes by without a copy, however large the picture in it is. */
    size_t skipped = (len < stream->skip) ? len : (size_t)stream->skip;
    size_t taken   = len - skipped;

    stream->skip -= (uint32_t)skipped;

    /* Nothing to move when no frame was taken since: this is asked again and again while the song
       waits for the DMA. */
    if (stream->start != 0U)
    {
        memmove(stream->data, &stream->data[stream->start], stream->len);
        stream->start = 0U;
    }

    taken = (taken < (MP3_STREAM_SIZE - stream->len)) ? taken : (MP3_STREAM_SIZE - stream->len);
    memcpy(&stream->data[stream->len], &data[skipped], taken);
    stream->len += taken;

    return skipped + taken;
}

/*****************************************************************************************************/
/**
 * @brief Get the next whole frame.
 *
 * @param[in,out] stream  The bytes.
 * @param[out]    frame   What its header says.
 * @param[out]    data    Its bytes, the header first. They stay until the next call.
 * @return true, or false when more bytes have to come first.
 */
bool mp3_stream_next(mp3_stream_t *stream, mp3_frame_t *frame, const uint8_t **data)
{
    bool     found = false;
    bool     more  = false;
    uint32_t tag;

    mp3_stream_drop(stream, stream->given);
    stream->given = 0U;

    while (!found && !more)
    {
        tag = mp3_stream_tag(stream);

        if ((stream->len < MP3_HEADER_SIZE) || ((stream->len < MP3_TAG_SIZE) && !stream->ended))
        {
            more = true;
        }
        else if (tag != 0U)
        {
            stream->skip = (tag > stream->len) ? (uint32_t)(tag - stream->len) : 0U;
            mp3_stream_drop(stream, (tag > stream->len) ? stream->len : (size_t)tag);
        }
        else if (!mp3_frame_read(frame, &stream->data[stream->start]))
        {
            stream->locked = false;
            mp3_stream_drop(stream, 1U);
        }
        else if (stream->locked && !mp3_stream_same(frame, &stream->last))
        {
            /* Another file begins here, or it only looks so. */
            stream->locked = false;
        }
        else if (stream->len < ((size_t)frame->size +
                                ((stream->locked || stream->ended) ? 0U : MP3_HEADER_SIZE)))
        {
            /* At the end of the file nothing completes the last one, and it is left out. */
            more = true;
        }
        else if (!stream->locked && !mp3_stream_sure(stream, frame))
        {
            mp3_stream_drop(stream, 1U);
        }
        else
        {
            *data          = &stream->data[stream->start];
            stream->given  = frame->size;
            stream->last   = *frame;
            stream->locked = true;
            found          = true;
        }
    }

    return found;
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Forget the first bytes.
 *
 * @param[in,out] stream  The bytes.
 * @param[in]     count   How many, no more than there are.
 */
static void mp3_stream_drop(mp3_stream_t *stream, size_t count)
{
    stream->start += count;
    stream->len   -= count;
}

/*****************************************************************************************************/
/**
 * @brief See whether an ID3v2 tag begins here: the title, the artist and often a picture.
 *
 * @param[in] stream  The bytes.
 * @return Its size with all of it, or 0 when none does.
 */
static uint32_t mp3_stream_tag(const mp3_stream_t *stream)
{
    const uint8_t *at  = &stream->data[stream->start];
    uint32_t      size = 0U;

    if ((stream->len >= MP3_TAG_SIZE) && (memcmp(at, "ID3", 3U) == 0) &&
        (((at[6] | at[7] | at[8] | at[9]) & 0x80U) == 0U))
    {
        /* Seven bits a byte, so that it never looks like a frame. */
        size = ((uint32_t)at[6] << 21U) | ((uint32_t)at[7] << 14U) |
               ((uint32_t)at[8] << 7U) | at[9];
        size += MP3_TAG_SIZE;
    }

    return size;
}

/*****************************************************************************************************/
/**
 * @brief See whether two frames are of one file. The bit rate may differ.
 *
 * @param[in] one    A frame.
 * @param[in] other  Another one.
 * @return true when they are.
 */
static bool mp3_stream_same(const mp3_frame_t *one, const mp3_frame_t *other)
{
    return (one->version == other->version) && (one->rate == other->rate) &&
           (one->channels == other->channels);
}

/*****************************************************************************************************/
/**
 * @brief See whether a frame is one, by the header of the next one right behind it. Sound and
 *        pictures have bytes that look like a header, but hardly ever two of them in place.
 *
 * @param[in] stream  The bytes, the whole frame at least.
 * @param[in] frame   What the header says.
 * @return true when it is.
 */
static bool mp3_stream_sure(const mp3_stream_t *stream, const mp3_frame_t *frame)
{
    mp3_frame_t next;
    bool        sure = (stream->len == frame->size);

    if (stream->len >= ((size_t)frame->size + MP3_HEADER_SIZE))
    {
        sure = mp3_frame_read(&next, &stream->data[stream->start + frame->size]) &&
               mp3_stream_same(frame, &next);
    }

    return sure;
}
