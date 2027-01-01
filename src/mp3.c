/**
 * @file        mp3.c
 * @brief       The player: bytes in, sound out.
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

#if (MP3_OUTPUT != MP3_OUTPUT_NONE)

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* The DMA plays a half in 500 ms at most. After twice that without its interrupt, none comes. */
#define MP3_BEAT_MS             1000U

/*
 * ****************************************************************************************************
 * Types
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief What was asked for last.
 */
typedef struct
{
    const uint8_t *data;     /**< The bytes that are still to be taken.          */
    size_t        len;       /**< How many.                                      */
    bool          end;       /**< The file ends with them.                       */
    bool          nb;        /**< Nobody waits for it.                           */
    bool          busy;      /**< It is not done.                                */
    mp3_err_t     result;    /**< How it ended.                                  */
    mp3_err_t     nb_result; /**< How the last one that nobody waited for ended. */

} mp3_job_t;

/*****************************************************************************************************/
/**
 * @brief Who is where in the buffer. Halves are counted on and on.
 */
typedef struct
{
    __IO uint32_t filled;   /**< Halves that are full, or were.               */
    __IO uint32_t played;   /**< Halves the DMA is done with.                 */
    __IO uint32_t beat;     /**< Tick of its last interrupt.                  */
    __IO uint32_t gaps;     /**< Halves that were not full in time.           */
    uint32_t      half;     /**< The one that is being filled.                */
    uint32_t      pieces;   /**< Pieces of 576 samples there are in it.       */
    uint32_t      rate;     /**< Of what is in the buffer, or 0.              */
    bool          last;     /**< The song ends with what is in it.            */
    bool          failed;   /**< The HAL would not start.                     */
    __IO bool     running;  /**< The DMA is on.                               */
    __IO bool     draining; /**< Nothing more comes.                          */
    __IO bool     drained;  /**< And all of it is played.                     */

} mp3_out_t;

/*****************************************************************************************************/
/**
 * @brief The player. There is one.
 */
typedef struct
{
    mp3_stream_t  stream;   /**< Bytes that came in.                 */
    mp3_decoder_t decoder;  /**< The frame they make.                */
    mp3_sound_t   sound;    /**< Volume and equalizer.               */
    mp3_out_t     out;      /**< Samples on their way out.           */
    mp3_job_t     job;      /**< What was asked for last.            */
    uint32_t      granules; /**< Pieces of the song that were made.  */
    uint32_t      frames;   /**< Frames it had so far.               */
    bool          ready;    /**< mp3_init() was called.              */
    __IO bool     song;     /**< A song is on.                       */
    __IO bool     paused;   /**< mp3_pause() was called.             */
    __IO bool     stop;     /**< mp3_stop() was called.              */

} mp3_player_t;

/*
 * ****************************************************************************************************
 * Constants
 * ****************************************************************************************************
*/

const int8_t mp3_eq_flat[MP3_EQ_BANDS]   = {0, 0, 0, 0, 0};
const int8_t mp3_eq_bass[MP3_EQ_BANDS]   = {8, 5, 0, 0, 0};
const int8_t mp3_eq_treble[MP3_EQ_BANDS] = {0, 0, 0, 4, 8};
const int8_t mp3_eq_rock[MP3_EQ_BANDS]   = {5, 2, -2, 2, 5};
const int8_t mp3_eq_pop[MP3_EQ_BANDS]    = {-1, 2, 4, 2, -1};
const int8_t mp3_eq_jazz[MP3_EQ_BANDS]   = {4, 2, -1, 2, 4};
const int8_t mp3_eq_voice[MP3_EQ_BANDS]  = {-6, 0, 4, 4, -2};

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static mp3_player_t mp3;

/* The DMA goes round in it, left and right by turns. A line of the data cache is 32 bytes. */
static mp3_sample_t mp3_buffer[2U * MP3_HALF] __ALIGNED(32);

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static mp3_err_t mp3_begin(const void *data, size_t len, bool end, bool nb);
static mp3_err_t mp3_wait(mp3_err_t err);
static bool      mp3_step(void);
static bool      mp3_render(void);
static void      mp3_double(mp3_sample_t *samples);
static void      mp3_commit(void);
static void      mp3_pad(void);
static void      mp3_drain(bool last);
static void      mp3_start(void);
static void      mp3_halt(mp3_err_t reason);
static void      mp3_done(mp3_err_t result);
static void      mp3_silence(mp3_sample_t *samples, size_t count);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Get the player ready, at volume 50.
 *
 * @return MP3_ERR_NONE, or MP3_ERR_OUTPUT when CubeMX has not set the output up as
 *         mp3_config.h says.
 */
mp3_err_t mp3_init(void)
{
    mp3_err_t err = MP3_ERR_OUTPUT;

    if (mp3.song)
    {
        (void)mp3_stop();
    }

    (void)memset(&mp3, 0, sizeof(mp3));
    mp3.sound.volume = 50U;

    if (mp3_output_ready())
    {
        mp3.ready = true;
        err       = MP3_ERR_NONE;
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Send the next bytes of a file, cut anywhere. Returns once they are taken.
 *
 * @param[in] data  The bytes. The song begins with the first ones there are.
 * @param[in] len   How many.
 * @return MP3_ERR_NONE, MP3_ERR_STOPPED when the song was stopped, or MP3_ERR_OUTPUT.
 */
mp3_err_t mp3_write(const void *data, size_t len)
{
    return mp3_wait(mp3_begin(data, len, false, false));
}

/*****************************************************************************************************/
/**
 * @brief The file has ended. Returns once its last sound is out.
 *
 * @return MP3_ERR_NONE, MP3_ERR_FORMAT when there was no MP3 in it, MP3_ERR_STOPPED or
 *         MP3_ERR_OUTPUT.
 */
mp3_err_t mp3_end(void)
{
    /* With no song on there is nothing to end: mp3_stop() was first. */
    return mp3.song ? mp3_wait(mp3_begin(NULL, 0U, true, false)) : MP3_ERR_NONE;
}

/*****************************************************************************************************/
/**
 * @brief Play a whole file that is in memory. Returns once its last sound is out.
 *
 * @param[in] data  The file.
 * @param[in] size  Its bytes.
 * @return As mp3_end().
 */
mp3_err_t mp3_play(const void *data, size_t size)
{
    return mp3_wait(mp3_begin(data, size, true, false));
}

/*****************************************************************************************************/
/**
 * @brief Start sending the next bytes of a file. They stay yours until mp3_process() is not busy.
 *
 * @param[in] data  The bytes.
 * @param[in] len   How many.
 * @return MP3_ERR_NONE: started, MP3_ERR_BUSY: the call before is not done, or MP3_ERR_OUTPUT.
 */
mp3_err_t mp3_write_nb(const void *data, size_t len)
{
    return mp3_begin(data, len, false, true);
}

/*****************************************************************************************************/
/**
 * @brief The file has ended. mp3_process() is busy until its last sound is out.
 *
 * @return As mp3_write_nb().
 */
mp3_err_t mp3_end_nb(void)
{
    return mp3.song ? mp3_begin(NULL, 0U, true, true) : MP3_ERR_NONE;
}

/*****************************************************************************************************/
/**
 * @brief Start playing a whole file that is in memory.
 *
 * @param[in] data  The file. It has to stay there until mp3_process() is not busy.
 * @param[in] size  Its bytes.
 * @return As mp3_write_nb().
 */
mp3_err_t mp3_play_nb(const void *data, size_t size)
{
    return mp3_begin(data, size, true, true);
}

/*****************************************************************************************************/
/**
 * @brief Move the player on, in every pass of your loop: at least every 13 ms.
 *
 * @return MP3_ERR_BUSY while the last _nb call is at work, then how it ended.
 */
mp3_err_t mp3_process(void)
{
    /* Until the buffer is full, so that the next pass may come as late as it can. */
    while (mp3_step())
    {
        /* Go on. */
    }

    return (mp3.job.busy && mp3.job.nb) ? MP3_ERR_BUSY : mp3.job.nb_result;
}

/*****************************************************************************************************/
/**
 * @brief End the song. Returns once it is silent. From the thread that sends the file.
 *
 * @return MP3_ERR_NONE.
 */
mp3_err_t mp3_stop(void)
{
    mp3_stop_nb();
    while (mp3.song)
    {
        if (!mp3_step())
        {
            osal_pause();
        }
    }

    return MP3_ERR_NONE;
}

/*****************************************************************************************************/
/**
 * @brief End the song, from any thread or interrupt. What sends it gets MP3_ERR_STOPPED.
 */
void mp3_stop_nb(void)
{
    mp3.stop = true;
}

/*****************************************************************************************************/
/**
 * @brief Pause, from any thread or interrupt. Calls that wait go on waiting.
 */
void mp3_pause(void)
{
    mp3.paused = true;
}

/*****************************************************************************************************/
/**
 * @brief Go on where it was paused, from any thread or interrupt.
 */
void mp3_resume(void)
{
    mp3.paused = false;
}

/*****************************************************************************************************/
/**
 * @brief Set the volume, from any thread or interrupt.
 *
 * @param[in] volume  0 to 100, more is 100. Each step is half a decibel, and 0 is silence.
 */
void mp3_volume(uint8_t volume)
{
    mp3.sound.volume = volume;
}

/*****************************************************************************************************/
/**
 * @brief Silence it, or not, while the song goes on.
 *
 * @param[in] muted  true for silence.
 */
void mp3_mute(bool muted)
{
    mp3.sound.muted = muted;
}

/*****************************************************************************************************/
/**
 * @brief Set the five bands of the equalizer.
 *
 * @param[in] decibels  -12 to 12 each, from low to high. mp3_eq_rock and the others are ready made.
 */
void mp3_equalizer(const int8_t *decibels)
{
    uint32_t band;
    int8_t   wanted;

    assert_param(decibels != NULL);

    for (band = 0U; band < MP3_EQ_BANDS; band++)
    {
        wanted                 = decibels[band];
        wanted                 = (wanted > MP3_EQ_MAX) ? MP3_EQ_MAX : wanted;
        wanted                 = (wanted < -MP3_EQ_MAX) ? -MP3_EQ_MAX : wanted;
        mp3.sound.wanted[band] = wanted;
    }
}

/*****************************************************************************************************/
/**
 * @brief Ask what is playing.
 *
 * @param[out] info  The answer.
 */
void mp3_info(mp3_info_t *info)
{
    uint32_t rate    = mp3.decoder.frame.rate;
    uint64_t samples = (uint64_t)mp3.granules * MP3_LINES;

    assert_param(info != NULL);

    info->rate     = rate;
    info->time_ms  = (rate != 0U) ? (uint32_t)((samples * 1000U) / rate) : 0U;
    info->gaps     = mp3.out.gaps;
    info->bitrate  = mp3.decoder.frame.bitrate;
    info->channels = mp3.decoder.frame.channels;
    info->playing  = mp3.song;
    info->paused   = mp3.paused;
}

/*****************************************************************************************************/
/**
 * @brief A song begins. Write your own if you want it: this one does nothing.
 *
 * @param[in] info  Its rate and the rest.
 */
__weak void mp3_started_cb(const mp3_info_t *info)
{
    (void)info;
}

/*****************************************************************************************************/
/**
 * @brief A song is over. Write your own if you want it: this one does nothing.
 *
 * @param[in] reason  MP3_ERR_NONE: it was played to its end. Or what ended it.
 */
__weak void mp3_ended_cb(mp3_err_t reason)
{
    (void)reason;
}

/*****************************************************************************************************/
/**
 * @brief The DMA has played a half, and is in the other one. From its interrupt.
 *
 * @param[in] half  Which one it has played.
 */
void mp3_played_irq(uint32_t half)
{
    if (mp3.out.running)
    {
        mp3.out.beat = HAL_GetTick();

        /* The other half is due: an interrupt was lost, as when the flash was being erased. */
        mp3.out.played += ((mp3.out.played & 1U) == half) ? 1U : 2U;

        /* What is played is silent from now on. The DMA reads the first samples of a half before
           its interrupt gets here, and when no others came in time these make no click. */
        mp3_silence(&mp3_buffer[half * MP3_HALF], MP3_HALF);

        if ((int32_t)(mp3.out.filled - mp3.out.played) <= 0)
        {
            /* It is in a half that is not full, and that may have a part of the song already. */
            mp3_silence(&mp3_buffer[(mp3.out.played & 1U) * MP3_HALF], MP3_HALF);
            mp3.out.filled = mp3.out.played + 1U;

            if (mp3.out.draining)
            {
                mp3.out.drained = true;
            }
            else if (!mp3.paused && !mp3.stop)
            {
                mp3.out.gaps++;
            }
            else
            {
                /* Silence is what was asked for. */
            }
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
 * @brief Take a job on.
 *
 * @param[in] data  Bytes to send, or NULL.
 * @param[in] len   How many.
 * @param[in] end   They are the last ones of the file.
 * @param[in] nb    Nobody waits for it: mp3_process() tells how it ended.
 * @return MP3_ERR_NONE, MP3_ERR_BUSY or MP3_ERR_OUTPUT.
 */
static mp3_err_t mp3_begin(const void *data, size_t len, bool end, bool nb)
{
    mp3_err_t err = MP3_ERR_NONE;

    assert_param((data != NULL) || (len == 0U));

    if (!mp3.ready)
    {
        err = MP3_ERR_OUTPUT;
    }
    else if (mp3.job.busy)
    {
        err = MP3_ERR_BUSY;
    }
    else
    {
        if (!mp3.song)
        {
            /* Nothing stays of the song before, but volume and equalizer. */
            (void)memset(&mp3.stream, 0, sizeof(mp3.stream));
            (void)memset(&mp3.decoder, 0, sizeof(mp3.decoder));
            mp3_silence(mp3_buffer, 2U * MP3_HALF);
            mp3.granules = 0U;
            mp3.frames   = 0U;
            mp3.out.gaps = 0U;
            mp3.stop     = false;
            mp3.song     = true;
        }

        mp3.job.data = data;
        mp3.job.len  = len;
        mp3.job.end  = end;
        mp3.job.nb   = nb;
        mp3.job.busy = true;
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief Wait for the job.
 *
 * @param[in] err  What mp3_begin() returned.
 * @return How it ended.
 */
static mp3_err_t mp3_wait(mp3_err_t err)
{
    bool worked;

    if (err == MP3_ERR_NONE)
    {
        do
        {
            worked = mp3_step();

            /* Nothing to do until the DMA has played a half: the others may have the CPU. */
            if (!worked && mp3.job.busy)
            {
                osal_pause();
            }
        }
        while (worked || mp3.job.busy);
        err = mp3.job.result;
    }

    return err;
}

/*****************************************************************************************************/
/**
 * @brief One step: take bytes in, and make 576 samples of them if there is room.
 *
 * @return true if there was something to do.
 */
static bool mp3_step(void)
{
    /* Read before the tick: an interrupt in between would seem to be from the future. */
    uint32_t beat   = mp3.out.beat;
    bool     worked = false;
    size_t   taken;

    if (mp3.job.len != 0U)
    {
        taken         = mp3_stream_put(&mp3.stream, mp3.job.data, mp3.job.len);
        mp3.job.data += taken;
        mp3.job.len  -= taken;
        worked        = (taken != 0U);
    }

    /* The last frame has no other behind it to prove it is one. */
    mp3.stream.ended = mp3.job.busy && mp3.job.end && (mp3.job.len == 0U);

    if (mp3.job.busy && !mp3.job.end && (mp3.job.len == 0U) && !mp3.stop)
    {
        mp3_done(MP3_ERR_NONE);
    }

    if (mp3.out.failed ||
        (mp3.out.running && ((HAL_GetTick() - beat) > MP3_BEAT_MS)))
    {
        mp3_halt(MP3_ERR_OUTPUT);
    }
    else if (mp3.out.drained)
    {
        mp3_halt(mp3.stop ? MP3_ERR_STOPPED : MP3_ERR_NONE);
        worked = true;
    }
    else if (mp3.song && !mp3.out.draining && ((mp3.out.filled - mp3.out.played) < 2U))
    {
        worked = mp3_render() || worked;
    }
    else
    {
        /* Both halves are full, or the last one is on its way out. */
    }

    return worked;
}

/*****************************************************************************************************/
/**
 * @brief Make the next 576 samples, or find out that there are none.
 *
 * @return true if there was something to do.
 */
static bool mp3_render(void)
{
    bool          worked = true;
    mp3_sample_t  *samples;
    mp3_frame_t   frame;
    const uint8_t *data;

    /* The interrupt played this half before it was full: begin again, in the next one. */
    if (mp3.out.half != mp3.out.filled)
    {
        mp3.out.half   = mp3.out.filled;
        mp3.out.pieces = 0U;
    }
    samples = &mp3_buffer[((mp3.out.half & 1U) * MP3_HALF) + (mp3.out.pieces * 2U * MP3_LINES)];

    /* Before a pause, and before the end, the sound goes down over one more piece. */
    mp3.sound.quiet = mp3.paused || mp3.stop;

    if (mp3.sound.quiet && (mp3.sound.target == 0))
    {
        worked = mp3.stop;
        if (mp3.stop)
        {
            mp3_drain(true);
        }
        else
        {
            mp3_pad();
        }
    }
    else if (mp3_decoder_granule(&mp3.decoder, &mp3.sound, samples))
    {
        if (mp3.decoder.frame.channels == 1U)
        {
            mp3_double(samples);
        }
        mp3_output_shape(samples, 2U * MP3_LINES);

        mp3.out.rate = mp3.decoder.frame.rate;
        mp3.granules++;
        mp3.out.pieces++;
        if (mp3.out.pieces == MP3_BUFFER)
        {
            mp3_commit();
        }
    }
    else if (mp3_stream_next(&mp3.stream, &frame, &data))
    {
        mp3_decoder_frame(&mp3.decoder, &frame, data);
        mp3.frames++;
        if (mp3.frames == 1U)
        {
            mp3_info_t info;

            mp3_info(&info);
            mp3_started_cb(&info);
        }

        /* Another rate, as in a file made of two: what there is has to be played first. */
        if ((mp3.out.rate != 0U) && (mp3.out.rate != frame.rate))
        {
            mp3_drain(false);
        }
    }
    else if (mp3.stop || mp3.stream.ended)
    {
        mp3_drain(true);
    }
    else
    {
        /* More bytes have to come first. */
        worked = false;
    }

    return worked;
}

/*****************************************************************************************************/
/**
 * @brief Make both channels of one.
 *
 * @param[in,out] samples  576 samples in, twice as many out.
 */
static void mp3_double(mp3_sample_t *samples)
{
    uint32_t i;

    /* From the last one on, or it would write over what it still has to read. */
    for (i = MP3_LINES; i > 0U; i--)
    {
        samples[(2U * i) - 1U] = samples[i - 1U];
        samples[(2U * i) - 2U] = samples[i - 1U];
    }
}

/*****************************************************************************************************/
/**
 * @brief A half is full: it is the DMA's now. With both full it starts.
 */
static void mp3_commit(void)
{
    uint32_t critical;

    mp3_output_flush(&mp3_buffer[(mp3.out.half & 1U) * MP3_HALF], MP3_HALF);

    /* Too late, when the interrupt has given the DMA silence for it already. */
    critical = osal_critical_enter();
    if (mp3.out.filled == mp3.out.half)
    {
        mp3.out.filled++;
    }
    osal_critical_exit(critical);

    if (!mp3.out.running && ((mp3.out.filled - mp3.out.played) == 2U))
    {
        mp3_start();
    }
}

/*****************************************************************************************************/
/**
 * @brief No more comes for this half. The rest of it is silent already, as all that is not filled.
 */
static void mp3_pad(void)
{
    if (mp3.out.pieces != 0U)
    {
        mp3_commit();
    }
}

/*****************************************************************************************************/
/**
 * @brief No more comes: let the DMA play what there is.
 *
 * @param[in] last  The song is over, and not only its rate another.
 */
static void mp3_drain(bool last)
{
    mp3.out.last = last;
    mp3_pad();

    mp3.out.draining = true;
    if (!mp3.out.running)
    {
        if (mp3.out.filled == mp3.out.played)
        {
            mp3.out.drained = true;
        }
        else
        {
            /* Less than would start it. */
            mp3_start();
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief Let the DMA run.
 */
static void mp3_start(void)
{
    mp3.out.beat    = HAL_GetTick();
    mp3.out.running = true;

    if (!mp3_output_start(mp3.out.rate, mp3_buffer))
    {
        mp3.out.running = false;
        mp3.out.failed  = true;
    }
}

/*****************************************************************************************************/
/**
 * @brief The DMA has played all there is, or does not run at all: stop it.
 *
 * @param[in] reason  Why.
 */
static void mp3_halt(mp3_err_t reason)
{
    bool last = mp3.out.last || (reason != MP3_ERR_NONE);

    if (mp3.out.running)
    {
        /* First, or an interrupt that is on its way would count on. */
        mp3.out.running = false;
        mp3_output_stop();
    }

    mp3.out.rate     = 0U;
    mp3.out.filled   = 0U;
    mp3.out.played   = 0U;
    mp3.out.half     = 0U;
    mp3.out.pieces   = 0U;
    mp3.out.draining = false;
    mp3.out.drained  = false;
    mp3.out.failed   = false;

    if (last)
    {
        if ((reason == MP3_ERR_NONE) && (mp3.frames == 0U))
        {
            reason = MP3_ERR_FORMAT;
        }

        /* The next song fades in, and is not paused. */
        mp3.sound.target = 0;
        mp3.paused       = false;
        mp3.song         = false;
        mp3_done(reason);
        mp3_ended_cb(reason);
    }
}

/*****************************************************************************************************/
/**
 * @brief The job is over.
 *
 * @param[in] result  How it ended.
 */
static void mp3_done(mp3_err_t result)
{
    /* Also when it is done already, and the song was stopped before the next one: the loop that
       sends it hears of it. */
    if (mp3.job.nb)
    {
        mp3.job.nb_result = result;
    }
    mp3.job.result = result;
    mp3.job.len    = 0U;
    mp3.job.busy   = false;
}

/*****************************************************************************************************/
/**
 * @brief Fill a part of the buffer with silence.
 *
 * @param[out] samples  The first sample.
 * @param[in]  count    How many.
 */
static void mp3_silence(mp3_sample_t *samples, size_t count)
{
    /* One by one: out of a plain loop the compiler makes a memset(), and that of the small C
       library goes byte by byte, which is slow for an interrupt. */
    __IO mp3_sample_t *silent = samples;
    size_t            i;

    for (i = 0U; i < count; i++)
    {
        silent[i] = MP3_SILENCE;
    }
    mp3_output_flush(samples, count);
}

#endif /* MP3_OUTPUT */
