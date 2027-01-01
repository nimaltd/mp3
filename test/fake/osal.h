/**
 * @file        osal.h
 * @brief       The osal calls mp3 makes, with the clock of the tests behind them.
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

#ifndef OSAL_H
#define OSAL_H

/*
 * ****************************************************************************************************
 * Includes
 * ****************************************************************************************************
*/

#include <stdint.h>

/*
 * ****************************************************************************************************
 * Public function prototypes
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Let some time pass.
 */
void osal_pause(void);

/*****************************************************************************************************/
/**
 * @brief Interrupts off, and as they were. One that is due comes right before.
 */
uint32_t osal_critical_enter(void);
void osal_critical_exit(uint32_t state);

#endif /* OSAL_H */
