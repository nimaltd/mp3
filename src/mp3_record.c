/**
 * @file        mp3_record.c
 * @brief       The recorder: takes samples from the input, and makes an MP3 of them.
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
#include "osal.h"

#if (MP3_INPUT != MP3_INPUT_NONE)

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* The middle of a microphone is found as an average over so many samples: 2^10 are 23 ms at
   44.1 kHz. What is below 7 Hz goes with it. That of a PDM one still moves for a second or two, and
   2^8 samples follow it. */
#if (MP3_INPUT == MP3_INPUT_PDM)
#define MP3_MIDDLE_SHIFT        8U
#else
#define MP3_MIDDLE_SHIFT        10U
#endif

/* It begins as the average of so many, left and right both counted: the smallest half there is.
   More would not fit into 32 bits. */
#define MP3_MIDDLE_FIRST        1152U

/* A PDM microphone wakes up with its clock. The one on an F4 Discovery is silent for 10 ms, and
   then comes with a thump that is over after 150: that is not recorded. */
#define MP3_WAKE_MS             150U

/*
 * ****************************************************************************************************
 * Types
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief The input. It may be on while nothing is recorded.
 */
typedef struct
{
    __IO uint32_t filled;     /**< Halves the DMA has filled, counted on and on.       */
    __IO uint32_t beat;       /**< Tick of its last interrupt.                         */
    uint32_t      wait_ms;    /**< That long after it, none comes any more.            */
    uint32_t      rate;       /**< Samples a second.                                   */
    uint8_t       channels;   /**< Of the recording it is set up for.                  */
    bool          on;         /**< The DMA is on.                                      */
    bool          stays;      /**< mp3_input_on(): also after a recording.             */

} mp3_source_t;

/*****************************************************************************************************/
/**
 * @brief The recorder. There is one.
 */
typedef struct
{
    uint64_t      samples;    /**< Of each channel, so far.                            */
    uint64_t      end;        /**< As many as were asked for. 0: until it is stopped.  */
    uint32_t      taken;      /**< Halves that were encoded.                           */
    uint32_t      last;       /**< Halves there were when it was stopped.              */
    uint32_t      at;         /**< Samples of the next one that were.                  */
#if (MP3_INPUT == MP3_INPUT_PDM)
    uint32_t      wakes;      /**< Halves until the microphone is awake.               */
#endif
    uint32_t      rate;       /**< Samples a second.                                   */
    uint32_t      gaps;       /**< Times the DMA was faster.                           */
    int32_t       middles[2]; /**< Of each channel, x 2^MP3_MIDDLE_SHIFT.              */
    uint16_t      peak;       /**< Loudest sample since somebody asked.                */
    uint8_t       channels;   /**< Of the MP3.                                         */
    uint8_t       slots;      /**< Of the input.                                       */
    bool          nb;         /**< Nobody waits for it.                                */
    bool          busy;       /**< It is not done.                                     */
    bool          running;    /**< It takes what comes in.                             */
    __IO bool     stop;       /**< mp3_record_stop_nb() was called.                    */
    mp3_err_t     result;     /**< How it ended.                                       */
    mp3_err_t     nb_result;  /**< How the last one that nobody waited for ended.      */

} mp3_recorder_t;

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static mp3_source_t   mp3_source;
static mp3_recorder_t mp3_recorder;

/* The DMA goes round in it. A line of the data cache is 32 bytes. */
static mp3_raw_t mp3_record_buffer[2U * MP3_INPUT_HALF] __ALIGNED(32);

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static mp3_err_t mp3_record_begin(uint32_t rate, uint8_t channels, uint16_t bitrate,
                                  uint32_t time_ms, bool nb);
static bool      mp3_record_open(uint32_t rate, uint8_t channels);
static void      mp3_record_close(void);
static bool      mp3_record_late(void);
static bool      mp3_record_step(void);
static void      mp3_record_part(void);
#if (MP3_INPUT == MP3_INPUT_ADC) || (MP3_INPUT == MP3_INPUT_PDM)
static void      mp3_record_middle(uint32_t half);
#endif
static int16_t   mp3_record_shape(int32_t value, uint32_t slot);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Switch the input on before it is needed, and let it stay on between recordings. With the
 *        same rate and channels they begin at once.
 *
 * @param[in] rate      Samples a second, as for mp3_record().
 * @param[in] channels  1 or 2.
 * @return MP3_ERR_NONE, MP3_ERR_FORMAT when there is no MP3 like that, MP3_ERR_BUSY while something
 *         is encoded or recorded, or MP3_ERR_INPUT.
 */
mp3_err_t mp3_input_on(uint32_t rate, uint8_t channels)
{
    /* The encoder knows what there is. Each rate has 64 kbit/s. */
    mp3_err_t err = mp3_encode_start(rate, channels, 64U);

    if (err == MP3_ERR_NONE)
    {
        mp3_encode_cancel();
        mp3_source.stays = mp3_record_open(rate, channels);
        err              = mp3_source.stays ? MP3_ERR_NONE : MP3_ERR_INPUT;
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Switch the input off, or let the recording that is on do that at its end.
 */
void mp3_input_off(void)
{
    mp3_source.stays = false;
    if (!mp3_recorder.busy)
    {
        mp3_record_close();
    }
}

/*****************************************************************************************************/
/**
 * @brief Record from the input of mp3_config.h. Returns once it is done.
 *
 * @param[in] rate      Samples a second, as for mp3_encode_start(). A slave has the rate of the
 *                      other side, and this says what it is.
 * @param[in] channels  1 or 2. Of an I2S or SAI, 1 is the left one.
 * @param[in] bitrate   kbit/s, as for mp3_encode_start().
 * @param[in] time_ms   How long, or 0: until mp3_record_stop_nb().
 * @return MP3_ERR_NONE, MP3_ERR_FORMAT when there is no MP3 like that, MP3_ERR_BUSY when another
 *         one is not done, or MP3_ERR_INPUT.
 */
mp3_err_t mp3_record(uint32_t rate, uint8_t channels, uint16_t bitrate, uint32_t time_ms)
{
    mp3_err_t err = mp3_record_begin(rate, channels, bitrate, time_ms, false);

    if (err == MP3_ERR_NONE)
    {
        while (mp3_recorder.busy)
        {
            /* Nothing to do until the DMA has filled a half: the others may have the CPU. */
            if (!mp3_record_step() && mp3_recorder.busy)
            {
                osal_pause();
            }
        }
        err = mp3_recorder.result;
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Start recording. mp3_record_process() is busy until it is done.
 *
 * @param[in] rate      As for mp3_record().
 * @param[in] channels  1 or 2.
 * @param[in] bitrate   kbit/s.
 * @param[in] time_ms   How long, or 0: until mp3_record_stop().
 * @return MP3_ERR_NONE: started, or as mp3_record().
 */
mp3_err_t mp3_record_nb(uint32_t rate, uint8_t channels, uint16_t bitrate, uint32_t time_ms)
{
    return mp3_record_begin(rate, channels, bitrate, time_ms, true);
}

/*****************************************************************************************************/
/**
 * @brief Move the recording on, in every pass of your loop: at least every 13 ms.
 *
 * @return MP3_ERR_BUSY while mp3_record_nb() is at work, then how it ended.
 */
mp3_err_t mp3_record_process(void)
{
    uint32_t taken = mp3_recorder.taken;

    /* One half at most. With a CPU that is too slow there would always be one more. */
    while (mp3_record_step() && (mp3_recorder.taken == taken))
    {
        /* Go on. */
    }

    return (mp3_recorder.busy && mp3_recorder.nb) ? MP3_ERR_BUSY : mp3_recorder.nb_result;
}

/*****************************************************************************************************/
/**
 * @brief End the recording. mp3_encoded_cb() gets its last bytes before this returns. From the
 *        thread that records, and not from mp3_encoded_cb().
 *
 * @return MP3_ERR_NONE, or MP3_ERR_INPUT when the input had failed before.
 */
mp3_err_t mp3_record_stop(void)
{
    mp3_record_stop_nb();
    while (mp3_recorder.busy)
    {
        (void)mp3_record_step();
    }

    return mp3_recorder.result;
}

/*****************************************************************************************************/
/**
 * @brief End the recording, from any thread or interrupt, and from mp3_encoded_cb().
 */
void mp3_record_stop_nb(void)
{
    mp3_recorder.stop = true;
}

/*****************************************************************************************************/
/**
 * @brief Ask how long it is, and how loud.
 *
 * @param[out] info  The answer.
 */
void mp3_record_info(mp3_record_info_t *info)
{
    uint32_t rate = mp3_recorder.rate;

    assert_param(info != NULL);

    info->time_ms     = (rate != 0U) ? (uint32_t)((mp3_recorder.samples * 1000U) / rate) : 0U;
    info->gaps        = mp3_recorder.gaps;
    info->peak        = mp3_recorder.peak;
    info->recording   = mp3_recorder.busy;
    mp3_recorder.peak = 0U;
}

/*****************************************************************************************************/
/**
 * @brief The DMA has filled a half, and is in the other one. From its interrupt.
 *
 * @param[in] half  0 or 1.
 */
void mp3_recorded_irq(uint32_t half)
{
    mp3_source.beat = HAL_GetTick();

    /* When the other half is due, an interrupt was lost, as while the flash is erased. */
    mp3_source.filled += ((mp3_source.filled & 1U) == half) ? 1U : 2U;
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Begin a recording.
 *
 * @param[in] rate      Samples a second.
 * @param[in] channels  1 or 2.
 * @param[in] bitrate   kbit/s.
 * @param[in] time_ms   How long, or 0.
 * @param[in] nb        Nobody waits for it.
 * @return MP3_ERR_NONE, MP3_ERR_FORMAT, MP3_ERR_BUSY or MP3_ERR_INPUT.
 */
static mp3_err_t mp3_record_begin(uint32_t rate, uint8_t channels, uint16_t bitrate,
                                  uint32_t time_ms, bool nb)
{
    mp3_recorder_t *recorder = &mp3_recorder;
    mp3_err_t      nb_result = recorder->nb_result;
    mp3_err_t      err       = mp3_encode_start(rate, channels, bitrate);
    uint32_t       filled;

    if (err == MP3_ERR_NONE)
    {
        (void)memset(recorder, 0, sizeof(*recorder));
        recorder->nb_result = nb_result;
        recorder->rate      = rate;
        recorder->channels  = channels;
        recorder->slots     = (uint8_t)MP3_INPUT_SLOTS(rate, channels);
        recorder->nb        = nb;

        /* Any time there is, however short, has a sample. */
        recorder->end = (((uint64_t)time_ms * rate) + 999U) / 1000U;

        if (mp3_record_open(rate, channels))
        {
            /* If it was on already, it begins with the half that is filled just now. */
            filled          = mp3_source.filled;
            recorder->taken = filled;
#if (MP3_INPUT == MP3_INPUT_PDM)
            /* It may still have to wake up. If not, the half before tells its middle. */
            recorder->wakes = 1U + ((MP3_WAKE_MS * rate * recorder->slots) /
                                    (1000U * MP3_INPUT_HALF));
            if (filled >= recorder->wakes)
            {
                recorder->wakes = filled;
                recorder->taken = filled - 1U;
            }
#endif
            recorder->running = true;
            recorder->busy    = true;
        }
        else
        {
            mp3_encode_cancel();
            err = MP3_ERR_INPUT;
        }
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Switch the input on, if it is not on like that already.
 *
 * @param[in] rate      Samples a second.
 * @param[in] channels  1 or 2.
 * @return true, or false when it is not set up right or the HAL refused.
 */
static bool mp3_record_open(uint32_t rate, uint8_t channels)
{
    mp3_source_t *source = &mp3_source;

    if (!source->on || (source->rate != rate) || (source->channels != channels) ||
        mp3_record_late())
    {
        mp3_record_close();
        source->filled   = 0U;
        source->rate     = rate;
        source->channels = channels;

        /* Twice as long as a half takes, and a little for a module that has to wake up. */
        source->wait_ms = ((2U * MP3_INPUT_HALF * 1000U) /
                           (rate * MP3_INPUT_SLOTS(rate, channels))) + 100U;
        source->beat    = HAL_GetTick();
        source->on      = mp3_input_ready(channels) && mp3_input_start(rate, mp3_record_buffer);
    }

    return source->on;
}

/*****************************************************************************************************/
/**
 * @brief Switch the input off, if it is on.
 */
static void mp3_record_close(void)
{
    if (mp3_source.on)
    {
        mp3_source.on = false;
        mp3_input_stop();
    }
}

/*****************************************************************************************************/
/**
 * @brief Say whether nothing comes in any more.
 *
 * @return true when the next half should have been there long ago.
 */
static bool mp3_record_late(void)
{
    /* Read before the tick: an interrupt in between would seem to be from the future. */
    uint32_t beat = mp3_source.beat;

    return (HAL_GetTick() - beat) > mp3_source.wait_ms;
}

/*****************************************************************************************************/
/**
 * @brief One step: encode a few samples, if there are any.
 *
 * @return true if there was something to do.
 */
static bool mp3_record_step(void)
{
    mp3_recorder_t *recorder = &mp3_recorder;
    bool           late      = mp3_record_late();
    bool           full      = (recorder->end != 0U) && (recorder->samples >= recorder->end);
    bool           worked    = false;

    if (recorder->busy)
    {
        /* An input that stays on fills more and more. What comes after the stop is not wanted. */
        if (recorder->running)
        {
            recorder->last = mp3_source.filled;
        }

        if (recorder->running && (late || full || recorder->stop))
        {
            /* What is in the buffer is still encoded, and with it there is a whole MP3 even when
               the input has failed. */
            recorder->running = false;
            recorder->result  = (late && !full) ? MP3_ERR_INPUT : MP3_ERR_NONE;
            if (late || !mp3_source.stays)
            {
                mp3_record_close();
            }
        }

        if (!full && ((int32_t)(recorder->last - recorder->taken) > 0))
        {
#if (MP3_INPUT == MP3_INPUT_PDM)
            if (recorder->taken < recorder->wakes)
            {
                recorder->taken = recorder->last;
                mp3_record_middle((recorder->taken - 1U) & 1U);
            }
            else
#endif
            {
                mp3_record_part();
            }
            worked = true;
        }
        else if (!recorder->running)
        {
            (void)mp3_encode_end();
            recorder->nb_result = recorder->nb ? recorder->result : recorder->nb_result;
            recorder->busy      = false;
        }
        else
        {
            /* The DMA has to fill a half first. */
        }
    }

    return worked;
}

/*****************************************************************************************************/
/**
 * @brief Encode the next few samples of the buffer.
 */
static void mp3_record_part(void)
{
    mp3_recorder_t *recorder = &mp3_recorder;
    uint64_t       left      = (recorder->end - recorder->samples) * recorder->slots;
    uint32_t       count     = MP3_PART;
    uint32_t       used      = 0U;
    uint32_t       filled;
    uint32_t       slot;
    uint32_t       i;
    int32_t        values[MP3_PART];
    int16_t        samples[MP3_PART];

    if ((recorder->end != 0U) && (left < count))
    {
        count = (uint32_t)left;
    }

#if (MP3_INPUT == MP3_INPUT_ADC)
    if (recorder->samples == 0U)
    {
        mp3_record_middle(recorder->taken & 1U);
    }
#endif

    mp3_input_read(values, &mp3_record_buffer[((recorder->taken & 1U) * MP3_INPUT_HALF) +
                                              recorder->at], count);

    filled = mp3_source.filled;
    if ((filled - recorder->taken) > 1U)
    {
        /* The DMA is in this half again, and what was read may be of both times. Only the newest
           half is whole. */
        recorder->taken = filled - 1U;
        recorder->at    = 0U;
        recorder->gaps++;
    }
    else
    {
        for (i = 0U; i < count; i++)
        {
            /* One channel of an I2S is the left one, and nothing may be connected to the other. */
            slot = i % recorder->slots;
            if (slot < recorder->channels)
            {
                samples[used] = mp3_record_shape(values[i], slot);
                used++;
            }
        }
        (void)mp3_encode(samples, used);

        recorder->samples += count / recorder->slots;
        recorder->at      += count;
        if (recorder->at == MP3_INPUT_HALF)
        {
            recorder->at = 0U;
            recorder->taken++;
        }
    }
}

#if (MP3_INPUT == MP3_INPUT_ADC) || (MP3_INPUT == MP3_INPUT_PDM)
/*****************************************************************************************************/
/**
 * @brief Begin with the average of what the microphone has given first.
 *
 * @param[in] half  Of the buffer: 0 or 1.
 */
static void mp3_record_middle(uint32_t half)
{
    mp3_recorder_t *recorder = &mp3_recorder;
    int32_t        sums[2]   = {0, 0};
    uint32_t       at;
    uint32_t       slot;
    uint32_t       i;
    int32_t        values[MP3_PART];

    /* In silence an ADC reads about half of its reference, and that from the first sample on. It
       would be a loud click. One sample is not enough to find it: somebody may speak already. */
    for (at = 0U; at < MP3_INPUT_HALF; at += MP3_PART)
    {
        mp3_input_read(values, &mp3_record_buffer[(half * MP3_INPUT_HALF) + at], MP3_PART);
        for (i = 0U; (i < MP3_PART) && ((at + MP3_MIDDLE_FIRST) >= MP3_INPUT_HALF); i++)
        {
            slot = i % recorder->slots;
            if (slot < recorder->channels)
            {
                sums[slot] += values[i];
            }
        }
    }

    for (i = 0U; i < recorder->channels; i++)
    {
        recorder->middles[i] = (sums[i] / (int32_t)(MP3_MIDDLE_FIRST / recorder->slots)) *
                               (1 << MP3_MIDDLE_SHIFT);
    }
}
#endif

/*****************************************************************************************************/
/**
 * @brief Put a sample around 0, and make it louder.
 *
 * @param[in] value  The sample, in 20 bits.
 * @param[in] slot   Its channel.
 * @return The sample, in 16 bits.
 */
static int16_t mp3_record_shape(int32_t value, uint32_t slot)
{
    mp3_recorder_t *recorder = &mp3_recorder;
    int32_t        *middle   = &recorder->middles[slot];
    int32_t        sample;
    int32_t        size;

    sample   = value - (*middle >> MP3_MIDDLE_SHIFT);
    *middle += sample;

    sample = ((sample * (int32_t)MP3_INPUT_GAIN) + 8) >> 4U;
    sample = (sample < INT16_MAX) ? sample : INT16_MAX;
    sample = (sample > INT16_MIN) ? sample : INT16_MIN;

    size           = (sample < 0) ? -(sample + 1) : sample;
    recorder->peak = (size > (int32_t)recorder->peak) ? (uint16_t)size : recorder->peak;

    return (int16_t)sample;
}

#endif /* MP3_INPUT */
