/**
 * @file        mp3_pdm.c
 * @brief       The bits of a PDM microphone to samples.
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

#if (MP3_INPUT == MP3_INPUT_PDM)

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* The second filter looks at this many values, and goes 4 on for each sample. */
#define MP3_PDM_SPAN            (2U * MP3_PDM_TAPS)
#define MP3_PDM_STEP            4U
#define MP3_PDM_PAST            (MP3_PDM_SPAN - MP3_PDM_STEP)

/* The short filter between the two looks at 7, and keeps these. */
#define MP3_PDM_TWICE           6U

/* The sum of the second one has 31 bits for the loudest there is, and a sample 20. */
#define MP3_PDM_SHIFT           11U

/*
 * ****************************************************************************************************
 * Types
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief What was heard before.
 */
typedef struct
{
    uint64_t sums;                             /**< Four of the first filter, one to end next. */
    uint32_t slots;                            /**< Values of 16 bits in a sample: 4 or 8.     */
    int16_t  twice[MP3_PDM_TWICE + MP3_PART];  /**< With 8 of them: what the first one makes.  */
    int16_t  values[MP3_PDM_PAST + MP3_PART];  /**< 4 a sample, for the second one.            */

} mp3_pdm_t;

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

static mp3_pdm_t mp3_pdm;

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static size_t mp3_pdm_values(const uint16_t *raw, size_t count);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Begin with a PDM microphone: nothing was heard yet.
 *
 * @param[in] slots  Values of 16 bits in a sample: 4 or 8.
 */
void mp3_pdm_start(uint32_t slots)
{
    (void)memset(&mp3_pdm, 0, sizeof(mp3_pdm));
    mp3_pdm.slots = slots;
}

/*****************************************************************************************************/
/**
 * @brief Make samples of its bits.
 *
 * @param[out] samples  The samples in 20 bits, at 0 and then at each slots-th place.
 * @param[in]  raw      The bits, the oldest one highest.
 * @param[in]  count    Values of 16 bits: whole samples, and at most MP3_PART.
 */
MP3_FAST
void mp3_pdm_read(int32_t *samples, const uint16_t *raw, size_t count)
{
    size_t        made = mp3_pdm_values(raw, count);
    size_t        at;
    const int16_t *tap;
    const int16_t *up;
    const int16_t *down;
    int32_t       sum;

    for (at = 0U; at < made; at += MP3_PDM_STEP)
    {
        /* The same from the middle to both sides, so one factor does for two values. Four in a pass
           take a third less time than one. */
        up   = &mp3_pdm.values[at + MP3_PDM_TAPS];
        down = up - 4;
        sum  = 0;
        for (tap = mp3_pdm_taps; tap < &mp3_pdm_taps[MP3_PDM_TAPS]; tap += 4)
        {
            sum  += tap[0] * (up[0] + down[3]);
            sum  += tap[1] * (up[1] + down[2]);
            sum  += tap[2] * (up[2] + down[1]);
            sum  += tap[3] * (up[3] + down[0]);
            up   += 4;
            down -= 4;
        }
        *samples  = sum >> MP3_PDM_SHIFT;
        samples  += mp3_pdm.slots;
    }

    (void)memmove(mp3_pdm.values, &mp3_pdm.values[made], MP3_PDM_PAST * sizeof(int16_t));
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Add what the first filter makes of new bits to the values for the second one.
 *
 * @param[in] raw    The bits.
 * @param[in] count  Values of 16 bits.
 * @return How many were added: 4 for each sample.
 */
MP3_FAST
static size_t mp3_pdm_values(const uint16_t *raw, size_t count)
{
    const bool    often   = (mp3_pdm.slots != MP3_PDM_STEP);
    int16_t       *values = &mp3_pdm.values[MP3_PDM_PAST];
    int16_t       *first  = often ? &mp3_pdm.twice[MP3_PDM_TWICE] : values;
    const int16_t *twice  = &mp3_pdm.twice[1];
    uint64_t      sums    = mp3_pdm.sums;
    size_t        made    = count;
    size_t        i;

    /* The filter looks at 64 bits and goes on by 16, so these are in four of its sums. One of them
       ends here, and it is exact. */
    for (i = 0U; i < count; i++)
    {
        sums     = (sums >> 16U) + mp3_pdm_bits[raw[i] >> 8U] +
                   mp3_pdm_bits[256U + (raw[i] & 0xFFU)];
        first[i] = (int16_t)((int32_t)(sums & 0xFFFFU) - MP3_PDM_ZERO);
    }
    mp3_pdm.sums = sums;

    if (often)
    {
        /* Twice as many as the second one takes. A short filter more makes one of two. */
        made = count / 2U;
        for (i = 0U; i < made; i++)
        {
            values[i] = (int16_t)((twice[0] + twice[6] + (6 * (twice[1] + twice[5])) +
                                   (15 * (twice[2] + twice[4])) + (20 * twice[3]) + 32) >> 6U);
            twice    += 2;
        }
        (void)memmove(mp3_pdm.twice, &mp3_pdm.twice[count], MP3_PDM_TWICE * sizeof(int16_t));
    }

    return made;
}

#endif /* MP3_INPUT */
