/**
 * @file        fake_hal.c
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

/*
 * ****************************************************************************************************
 * Includes
 * ****************************************************************************************************
*/

#include "fake_hal.h"
#include <string.h>

#include "main.h"
#include "osal.h"
#include "unity.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* Room for 12 seconds. */
#define FAKE_HEARD_MAX          (2U * 48000U * 12U)

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

fake_t            fake;
I2S_HandleTypeDef hi2s1;
SAI_HandleTypeDef hsai_BlockA1;
DAC_HandleTypeDef hdac1;
TIM_HandleTypeDef htim6;

static DMA_HandleTypeDef  fake_dma;
#if defined(DMA_LINKEDLIST)
static DMA_QListTypeDef   fake_list;
static DMA_NodeTypeDef    fake_node;
#endif
static DAC_TypeDef        fake_dac;
static TIM_TypeDef        fake_timer;
static bool               fake_clocked;
static mp3_sample_t       fake_heard[FAKE_HEARD_MAX];
static mp3_sample_t       fake_before[MP3_HALF];
static mp3_sample_t       fake_first[2];
static const mp3_sample_t *fake_buffer;
#if defined(__DCACHE_PRESENT)
static mp3_sample_t       fake_memory[2U * MP3_HALF];
static const uint8_t      *fake_base;
#endif
static uint64_t           fake_us;
static uint64_t           fake_begin;
static uint32_t           fake_halves;

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static bool     fake_start(const void *buffer, uint32_t rate);
static void     fake_stop(void);
static uint32_t fake_timer_rate(void);
static uint64_t fake_due(void);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Begin again, with everything set up right.
 */
void fake_reset(void)
{
    memset(&fake, 0, sizeof(fake));
    fake.heard            = fake_heard;
    hi2s1.hdmatx          = &fake_dma;
    hi2s1.Init.DataFormat = (MP3_BITS == 24U) ? I2S_DATAFORMAT_24B : I2S_DATAFORMAT_16B;
    hdac1.Instance        = &fake_dac;
    hdac1.DMA_Handle1     = &fake_dma;
    htim6.Instance        = &fake_timer;
    fake_timer.is_wide    = false;
    fake_timer.repeats    = true;

    htim6.hdma[TIM_DMA_ID_UPDATE] = &fake_dma;
    hsai_BlockA1.hdmatx           = &fake_dma;
    hsai_BlockA1.Init.DataSize    = (MP3_BITS == 24U) ? SAI_DATASIZE_24 : SAI_DATASIZE_16;
    fake_dma_setup(FAKE_STEP, FAKE_STEP, true, true, DMA_MEMORY_TO_PERIPH);
}

/*****************************************************************************************************/
/**
 * @brief Set the DMA up, as CubeMX would: bytes of a step, whether it moves on and goes
 *        round, and its direction.
 */
void fake_dma_setup(size_t reads, size_t writes, bool moves, bool circular, uint32_t direction)
{
#if defined(DMA_LINKEDLIST)
    /* A step of 1, 2 or 4 bytes is 0, 1 or 2 in the register. */
    fake_node.LinkRegisters[NODE_CTR1_DEFAULT_OFFSET] =
        (uint32_t)(reads / 2U) | ((uint32_t)(writes / 2U) << 16) |
        (moves ? DMA_SINC_INCREMENTED : 0U);
    fake_node.LinkRegisters[NODE_CTR2_DEFAULT_OFFSET] = direction;

    fake_list.Head           = &fake_node;
    fake_dma.LinkedListQueue = &fake_list;
    fake_dma.Mode            = circular ? DMA_LINKEDLIST_CIRCULAR : DMA_LINKEDLIST;
#else
    fake_dma.Init.Direction           = direction;
    fake_dma.Init.MemDataAlignment    = (uint32_t)(reads / 2U) * DMA_MDATAALIGN_HALFWORD;
    fake_dma.Init.PeriphDataAlignment = (uint32_t)(writes / 2U) * DMA_PDATAALIGN_HALFWORD;
    fake_dma.Init.MemInc              = moves ? DMA_MINC_ENABLE : DMA_MINC_DISABLE;
    fake_dma.Init.Mode                = circular ? DMA_CIRCULAR : DMA_NORMAL;
#endif
}

#if defined(DMA_LINKEDLIST)
/*****************************************************************************************************/
/**
 * @brief Take the node out of the list of the DMA, or the whole list away.
 */
void fake_dma_unlink(bool whole)
{
    fake_list.Head = NULL;
    if (whole)
    {
        fake_dma.LinkedListQueue = NULL;
    }
}
#endif

/*****************************************************************************************************/
/**
 * @brief Let time pass, and the DMA play.
 */
void fake_run(uint32_t us)
{
    uint64_t           until = fake_us + us;
    const mp3_sample_t *half;

    /* What comes first is first. */
    while ((fake_in_due() <= until) || (fake_due() <= until))
    {
        if (fake_in_due() <= fake_due())
        {
            fake_us = fake_in_due();
            fake_in_next();
            continue;
        }

        fake_us = fake_due();
        half    = &fake_buffer[(fake_halves & 1U) * MP3_HALF];

        TEST_ASSERT_TRUE((fake.heard_len + MP3_HALF) <= FAKE_HEARD_MAX);
        memcpy(&fake_heard[fake.heard_len], half, sizeof(fake_before));
        memcpy(&fake_heard[fake.heard_len], fake_first, sizeof(fake_first));
        fake.heard_len += MP3_HALF;
        fake.torn      += (memcmp(half, fake_before, sizeof(fake_before)) != 0) ? 1U : 0U;
        fake_halves++;

        /* It has read the first samples of the next half before anyone knows. */
        memcpy(fake_first, &fake_buffer[(fake_halves & 1U) * MP3_HALF], sizeof(fake_first));

        if (fake.lost != 0U)
        {
            fake.lost--;
        }
        else if (fake.deaf)
        {
            /* It is not connected. */
        }
        else if ((fake_halves & 1U) == 1U)
        {
            fake_dma.XferHalfCpltCallback(&fake_dma);
        }
        else
        {
            fake_dma.XferCpltCallback(&fake_dma);
        }

        memcpy(fake_before, &fake_buffer[(fake_halves & 1U) * MP3_HALF], sizeof(fake_before));
    }
    fake_us = until;
}

/*****************************************************************************************************/
/**
 * @brief The time, in us.
 */
uint64_t fake_now(void)
{
    return fake_us;
}

/*****************************************************************************************************/
/**
 * @brief The tick.
 */
uint32_t HAL_GetTick(void)
{
    return (uint32_t)(fake_us / 1000U);
}

/*****************************************************************************************************/
/**
 * @brief Let some time pass.
 */
void osal_pause(void)
{
    fake_run(1000U);
}

/*****************************************************************************************************/
/**
 * @brief Interrupts off. One that is due comes right before.
 */
uint32_t osal_critical_enter(void)
{
    uint32_t us = fake.critical_us;

    fake.critical_us = 0U;
    fake_run(us);

    return 0U;
}

/*****************************************************************************************************/
/**
 * @brief Interrupts as they were.
 */
void osal_critical_exit(uint32_t state)
{
    (void)state;
}

/*****************************************************************************************************/
/**
 * @brief Set the rate.
 */
HAL_StatusTypeDef HAL_I2S_Init(I2S_HandleTypeDef *hi2s)
{
    if (hi2s == &hi2s1)
    {
        TEST_ASSERT_FALSE(fake.running);
    }
    else
    {
        TEST_ASSERT_FALSE(fake_in.running);
        fake_in.inits++;
    }

    return HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief Let the DMA run, with the size in samples.
 */
HAL_StatusTypeDef HAL_I2S_Transmit_DMA(I2S_HandleTypeDef *hi2s, const uint16_t *data,
                                       uint16_t size)
{
    TEST_ASSERT_EQUAL_UINT32(2U * MP3_HALF, size);
    TEST_ASSERT_TRUE((size * sizeof(mp3_sample_t)) <= 65535U);

    return fake_start(data, hi2s->Init.AudioFreq) ? HAL_OK : HAL_ERROR;
}

/*****************************************************************************************************/
/**
 * @brief Stop the DMA.
 */
HAL_StatusTypeDef HAL_I2S_DMAStop(I2S_HandleTypeDef *hi2s)
{
    if (hi2s == &hi2s1)
    {
        fake_stop();
    }
    else
    {
        fake_in_stop();
    }

    return HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief Let the DMA of the DAC run, with the length in words of both channels.
 */
HAL_StatusTypeDef HAL_DMA_Start_IT(DMA_HandleTypeDef *hdma, uint32_t from, uint32_t to,
                                   uint32_t length)
{
    /* On a PC an address has 64 bits. All of this program has the same upper ones. */
    uintptr_t upper = (uintptr_t)&fake & ~(uintptr_t)UINT32_MAX;

    TEST_ASSERT_EQUAL_PTR(&fake_dma, hdma);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)(uintptr_t)&fake_dac.DHR12LD, to);
    TEST_ASSERT_EQUAL_UINT32(MP3_HALF, length);
    TEST_ASSERT_TRUE(hdma->XferHalfCpltCallback != NULL);

    return fake_start((const void *)(upper | from), fake_timer_rate()) ? HAL_OK : HAL_ERROR;
}

/*****************************************************************************************************/
/**
 * @brief Stop the DMA of the DAC, which asks for no more. The pins stay on.
 */
HAL_StatusTypeDef HAL_DMA_Abort(DMA_HandleTypeDef *hdma)
{
    TEST_ASSERT_EQUAL_PTR(&fake_dma, hdma);
    TEST_ASSERT_EQUAL_HEX32(0U, fake_dac.CR);
    fake_stop();

    return HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief A channel of the DAC goes on.
 */
HAL_StatusTypeDef HAL_DAC_Start(DAC_HandleTypeDef *hdac, uint32_t channel)
{
    TEST_ASSERT_EQUAL_PTR(&hdac1, hdac);
#if !defined(DMA_LINKEDLIST)
    TEST_ASSERT_EQUAL_HEX32(DAC_CR_DMAEN1, fake_dac.CR);
#endif
    fake.on |= 1U << (channel / 16U);

    return HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief Set the rate of a SAI.
 */
HAL_StatusTypeDef HAL_SAI_Init(SAI_HandleTypeDef *hsai)
{
    if (hsai == &hsai_BlockA1)
    {
        TEST_ASSERT_FALSE(fake.running);
    }
    else
    {
        TEST_ASSERT_FALSE(fake_in.running);
        fake_in.inits++;
    }

    return HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief Let the DMA of a SAI run, with the size in samples.
 */
HAL_StatusTypeDef HAL_SAI_Transmit_DMA(SAI_HandleTypeDef *hsai, uint8_t *data, uint16_t size)
{
    TEST_ASSERT_EQUAL_UINT32(2U * MP3_HALF, size);

    return fake_start(data, hsai->Init.AudioFrequency) ? HAL_OK : HAL_ERROR;
}

/*****************************************************************************************************/
/**
 * @brief Stop the DMA of a SAI.
 */
HAL_StatusTypeDef HAL_SAI_DMAStop(SAI_HandleTypeDef *hsai)
{
    if (hsai == &hsai_BlockA1)
    {
        fake_stop();
    }
    else
    {
        fake_in_stop();
    }

    return HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief Let the DMA run, with the length in words of both channels. It waits for the timer.
 */
HAL_StatusTypeDef HAL_DACEx_DualStart_DMA(DAC_HandleTypeDef *hdac, uint32_t channel,
                                          const uint32_t *data, uint32_t length,
                                          uint32_t alignment)
{
    TEST_ASSERT_EQUAL_PTR(&hdac1, hdac);
    TEST_ASSERT_EQUAL_UINT32(DAC_CHANNEL_1, channel);
    TEST_ASSERT_EQUAL_UINT32(MP3_HALF, length);
    TEST_ASSERT_EQUAL_UINT32(DAC_ALIGN_12B_L, alignment);

    return fake_start(data, fake_timer_rate()) ? HAL_OK : HAL_ERROR;
}

/*****************************************************************************************************/
/**
 * @brief Stop the DMA.
 */
HAL_StatusTypeDef HAL_DACEx_DualStop_DMA(DAC_HandleTypeDef *hdac, uint32_t channel)
{
    (void)hdac;
    (void)channel;
    fake.on = 0U;
    fake_stop();

    return HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief The timer takes its new period.
 */
HAL_StatusTypeDef HAL_TIM_GenerateEvent(TIM_HandleTypeDef *htim, uint32_t source)
{
    TEST_ASSERT_TRUE((htim == &htim6) || (htim == &htim3));
    TEST_ASSERT_EQUAL_UINT32(TIM_EVENTSOURCE_UPDATE, source);

    return HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief The timer runs.
 */
HAL_StatusTypeDef HAL_TIM_Base_Start(TIM_HandleTypeDef *htim)
{
    HAL_StatusTypeDef status = HAL_OK;

    if (htim == &htim3)
    {
        status = fake_in_timer(true);
    }
    else
    {
        fake_clocked = true;
        TEST_ASSERT_EQUAL_PTR(&htim6, htim);
    }

    return status;
}

/*****************************************************************************************************/
/**
 * @brief The timer stops.
 */
HAL_StatusTypeDef HAL_TIM_Base_Stop(TIM_HandleTypeDef *htim)
{
    TEST_ASSERT_TRUE((htim == &htim6) || (htim == &htim3));

    return (htim == &htim3) ? fake_in_timer(false) : HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief A channel goes on, once. Before that it is in the middle: no click.
 */
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *htim, uint32_t channel)
{
    uint32_t          bit    = 1U << (channel / 4U);
    HAL_StatusTypeDef status = ((fake.on & bit) == 0U) ? HAL_OK : HAL_ERROR;

    TEST_ASSERT_EQUAL_PTR(&htim6, htim);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)MP3_SILENCE, htim->Instance->CCR[channel / 4U]);
    fake.on |= bit;

    return status;
}

/*****************************************************************************************************/
/**
 * @brief Let the DMA run, two samples with each update of the timer.
 */
HAL_StatusTypeDef HAL_TIM_DMABurst_MultiWriteStart(TIM_HandleTypeDef *htim, uint32_t base,
                                                   uint32_t source, const uint32_t *data,
                                                   uint32_t burst, uint32_t length)
{
#if defined(DMA_LINKEDLIST)
    uint32_t size = 2U;
#else
    uint32_t size = 1U;
#endif

    TEST_ASSERT_EQUAL_PTR(&htim6, htim);
    TEST_ASSERT_EQUAL_UINT32(TIM_DMABASE_CCR1, base);
    TEST_ASSERT_EQUAL_UINT32(TIM_DMA_UPDATE, source);
    TEST_ASSERT_EQUAL_UINT32(TIM_DMABURSTLENGTH_2TRANSFERS, burst);
    TEST_ASSERT_EQUAL_UINT32(2U * MP3_HALF * size, length);
    TEST_ASSERT_TRUE(length <= 65535U);
    TEST_ASSERT_EQUAL_HEX32(3U, fake.on);

    fake.pulses = fake_timer_rate();

    return fake_start(data, fake.pulses / (fake_timer.RCR + 1U)) ? HAL_OK : HAL_ERROR;
}

/*****************************************************************************************************/
/**
 * @brief Stop the DMA. The pulses go on.
 */
HAL_StatusTypeDef HAL_TIM_DMABurst_WriteStop(TIM_HandleTypeDef *htim, uint32_t source)
{
    TEST_ASSERT_EQUAL_PTR(&htim6, htim);
    TEST_ASSERT_EQUAL_UINT32(TIM_DMA_UPDATE, source);
    fake_stop();

    return HAL_OK;
}

#if defined(__DCACHE_PRESENT)
/*****************************************************************************************************/
/**
 * @brief What the CPU wrote gets to the memory, where the DMA sees it. The first time it is all of
 *        the buffer.
 */
void SCB_CleanDCache_by_Addr(uint32_t *address, int32_t size)
{
    const uint8_t *from = (const uint8_t *)address;

    fake_base = ((size_t)size == sizeof(fake_memory)) ? from : fake_base;
    TEST_ASSERT_TRUE((from >= fake_base) &&
                     ((from + size) <= (fake_base + sizeof(fake_memory))));
    memcpy((uint8_t *)fake_memory + (from - fake_base), from, (size_t)size);
}
#endif

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Go round in a buffer from now on.
 *
 * @param[in] buffer  Both halves.
 * @param[in] rate    Samples a second.
 * @return false when the HAL refuses.
 */
static bool fake_start(const void *buffer, uint32_t rate)
{
    TEST_ASSERT_FALSE(fake.running);
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)((uintptr_t)buffer & 31U));

    if (!fake.refuses)
    {
#if defined(__DCACHE_PRESENT)
        TEST_ASSERT_EQUAL_PTR(fake_base, buffer);
        fake_buffer  = fake_memory;
#else
        fake_buffer  = (const mp3_sample_t *)buffer;
#endif
        fake_begin   = fake_us;
        fake_halves  = 0U;
        fake.rate    = rate;
        fake.running = true;
        fake_clocked = (MP3_OUTPUT != MP3_OUTPUT_DAC);
        fake.starts++;
        memcpy(fake_before, fake_buffer, sizeof(fake_before));
        memcpy(fake_first, fake_buffer, sizeof(fake_first));
    }

    return !fake.refuses;
}

/*****************************************************************************************************/
/**
 * @brief No more, a little into the half that began last.
 */
static void fake_stop(void)
{
    TEST_ASSERT_TRUE(fake.running);
    fake.running = false;
    fake.last    = fake_first[0];
}

/*****************************************************************************************************/
/**
 * @brief How often the timer starts again in a second.
 */
static uint32_t fake_timer_rate(void)
{
    TEST_ASSERT_EQUAL_UINT32(0U, fake_timer.PSC);
    TEST_ASSERT_TRUE(fake_timer.ARR <= 65535U);

    return ((MP3_TIMER_MHZ * 1000000U) + (fake_timer.ARR / 2U)) / (fake_timer.ARR + 1U);
}

/*****************************************************************************************************/
/**
 * @brief When the half that is played ends. Each at its own time, whoever is late.
 */
static uint64_t fake_due(void)
{
    /* The DAC waits for its timer. */
    return (!fake.running || !fake_clocked) ? UINT64_MAX :
           (fake_begin + (((uint64_t)(fake_halves + 1U) * (MP3_HALF / 2U) * 1000000U) / fake.rate));
}
