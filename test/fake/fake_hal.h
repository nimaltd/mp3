/**
 * @file        fake_hal.h
 * @brief       A clock, and an I2S, SAI, DAC or PWM with a DMA that goes round in a buffer.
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

#ifndef FAKE_HAL_H
#define FAKE_HAL_H

/*
 * ****************************************************************************************************
 * Includes
 * ****************************************************************************************************
*/

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "main.h"
#include "mp3_priv.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* Bytes of one step of the DMA, as the table in the README has it. */
#if (MP3_OUTPUT == MP3_OUTPUT_DAC)
#define FAKE_STEP               4U
#elif (MP3_OUTPUT == MP3_OUTPUT_I2S) && defined(SPI_DR_DR)
#define FAKE_STEP               2U
#else
#define FAKE_STEP               sizeof(mp3_sample_t)
#endif

/*
 * ****************************************************************************************************
 * Types
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief What the tests set, and what they look at.
 */
typedef struct
{
    mp3_sample_t *heard;      /**< All halves the DMA has played, one after the other.  */
    size_t       heard_len;   /**< Samples of them.                                     */
    uint32_t     rate;        /**< What it runs at, or ran at last.                     */
    uint32_t     starts;      /**< Times it was started.                                */
    uint32_t     torn;        /**< Halves that were changed while they were played.     */
    mp3_sample_t last;        /**< First sample of the half it was stopped in.          */
    uint32_t     pulses;      /**< PWM: pulses a second.                                */
    uint32_t     on;          /**< PWM, DAC: a bit for each channel that is on.         */
    bool         running;     /**< It is on.                                            */
    bool         refuses;     /**< The HAL returns an error.                            */
    bool         deaf;        /**< No interrupt arrives.                                */
    uint32_t     lost;        /**< So many of the next ones do not.                     */
    uint32_t     critical_us; /**< Time that passes right before the next critical one. */

} fake_t;

/*****************************************************************************************************/
/**
 * @brief The same of a recording.
 */
typedef struct
{
    int32_t  (*source)(uint64_t at, uint32_t slot); /**< What comes in, as the input has it.   */
    uint32_t clock;      /**< Samples a second of a slave, that of the other side.             */
    uint32_t rate;       /**< What it runs at, or ran at last.                                 */
    uint32_t inits;      /**< Times the clock was set.                                         */
    uint32_t starts;     /**< Times it was started.                                            */
    uint32_t lost;       /**< So many of the next interrupts do not arrive.                    */
    bool     running;    /**< It is on.                                                        */
    bool     refuses;    /**< The HAL returns an error.                                        */
    bool     deaf;       /**< No interrupt arrives.                                            */
    bool     no_timer;   /**< The timer does not start.                                        */
    bool     timer;      /**< The timer runs.                                                  */

} fake_in_t;

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

extern fake_t    fake;
extern fake_in_t fake_in;

extern TIM_HandleTypeDef htim3;

/*
 * ****************************************************************************************************
 * Public function prototypes
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Begin again, with everything set up right.
 */
void fake_reset(void);

/*****************************************************************************************************/
/**
 * @brief Set the DMA up, as CubeMX would: bytes of a step, whether it moves on and goes
 *        round, and its direction.
 */
void fake_dma_setup(size_t reads, size_t writes, bool moves, bool circular, uint32_t direction);

#if defined(DMA_LINKEDLIST)
/*****************************************************************************************************/
/**
 * @brief Take the node out of the list of the DMA, or the whole list away.
 */
void fake_dma_unlink(bool whole);
#endif

/*****************************************************************************************************/
/**
 * @brief Let time pass, and the DMA play.
 */
void fake_run(uint32_t us);

/*****************************************************************************************************/
/**
 * @brief The time, in us.
 */
uint64_t fake_now(void);

/*****************************************************************************************************/
/**
 * @brief Begin again with the input, with everything set up right for so many channels.
 */
void fake_in_reset(uint8_t channels);

/*****************************************************************************************************/
/**
 * @brief Set the DMA of the input up, as fake_dma_setup().
 */
void fake_in_dma_setup(size_t reads, size_t writes, bool moves, bool circular, uint32_t direction);

#if defined(DMA_LINKEDLIST)
/*****************************************************************************************************/
/**
 * @brief Take the node out of the list of that DMA, or the whole list away.
 */
void fake_in_dma_unlink(bool whole);
#endif

/*****************************************************************************************************/
/**
 * @brief When the input has its next samples. Never, when it does not run.
 */
uint64_t fake_in_due(void);

/*****************************************************************************************************/
/**
 * @brief And let it write them.
 */
void fake_in_next(void);

/*****************************************************************************************************/
/**
 * @brief The timer of the ADC starts or stops.
 */
HAL_StatusTypeDef fake_in_timer(bool on);

/*****************************************************************************************************/
/**
 * @brief Stop the DMA of the input.
 */
void fake_in_stop(void);

#endif /* FAKE_HAL_H */
