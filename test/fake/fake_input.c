/**
 * @file        fake_input.c
 * @brief       The input of a recording on a PC: I2S, SAI or ADC, with its DMA.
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
#include "unity.h"

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* The DMA writes that many samples at once here. */
#define FAKE_IN_PART            64U

/* Bytes of one step of the DMA, as the table in the README has it. */
#if (MP3_INPUT == MP3_INPUT_I2S) && defined(SPI_DR_DR)
#define FAKE_IN_STEP            2U
#else
#define FAKE_IN_STEP            sizeof(mp3_raw_t)
#endif

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

fake_in_t         fake_in;
I2S_HandleTypeDef hi2s2;
SAI_HandleTypeDef hsai_BlockB1;
ADC_HandleTypeDef hadc1;
TIM_HandleTypeDef htim3;

static DMA_HandleTypeDef fake_in_dma;
#if defined(DMA_LINKEDLIST)
static DMA_QListTypeDef  fake_in_list;
static DMA_NodeTypeDef   fake_in_node;
#endif
static TIM_TypeDef       fake_in_tim;
static mp3_raw_t         *fake_in_buffer;
static mp3_raw_t         fake_in_memory[2U * MP3_INPUT_HALF];
static uint64_t          fake_in_begin;
static uint64_t          fake_in_at;
static uint32_t          fake_in_slots;
static bool              fake_in_open;

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static HAL_StatusTypeDef fake_in_start(void *buffer, uint32_t size, uint32_t rate);
static mp3_raw_t         fake_in_raw(int32_t sample);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Begin again with the input, with everything set up right for so many channels.
 */
void fake_in_reset(uint8_t channels)
{
    static const uint32_t formats[3] = {I2S_DATAFORMAT_16B, I2S_DATAFORMAT_24B, I2S_DATAFORMAT_32B};
    static const uint32_t sizes[3]   = {SAI_DATASIZE_16, SAI_DATASIZE_24, SAI_DATASIZE_32};
    const uint32_t        row        = (MP3_INPUT_BITS <= 16U) ? 0U : ((MP3_INPUT_BITS / 8U) - 2U);

    memset(&fake_in, 0, sizeof(fake_in));
    memset(&fake_in_tim, 0, sizeof(fake_in_tim));
    fake_in_slots = (MP3_INPUT == MP3_INPUT_ADC) ? channels : 2U;

    /* As CubeMX leaves a timer nobody has looked at. */
    fake_in_tim.PSC = 99U;
    fake_in_tim.ARR = 65535U;
    fake_in_open  = false;

    hi2s2.hdmarx                  = &fake_in_dma;
    hi2s2.Init.Mode               = I2S_MODE_MASTER_RX;
    hi2s2.Init.DataFormat         = formats[row];
    hi2s2.Init.Data24BitAlignment = 0U;
    hsai_BlockB1.hdmarx           = &fake_in_dma;
    hsai_BlockB1.Init.AudioMode   = SAI_MODEMASTER_RX;
    hsai_BlockB1.Init.DataSize    = sizes[row];
    hadc1.DMA_Handle              = &fake_in_dma;
    hadc1.Init.NbrOfConversion    = channels;
    hadc1.Init.ExternalTrigConv   = ADC_SOFTWARE_START + 1U;
    htim3.Instance                = &fake_in_tim;
    fake_in_dma_setup(FAKE_IN_STEP, FAKE_IN_STEP, true, true, DMA_PERIPH_TO_MEMORY);
}

/*****************************************************************************************************/
/**
 * @brief Set the DMA of the input up, as fake_dma_setup().
 */
void fake_in_dma_setup(size_t reads, size_t writes, bool moves, bool circular, uint32_t direction)
{
#if defined(DMA_LINKEDLIST)
    /* A step of 1, 2 or 4 bytes is 0, 1 or 2 in the register. */
    fake_in_node.LinkRegisters[NODE_CTR1_DEFAULT_OFFSET] =
        (uint32_t)(reads / 2U) | ((uint32_t)(writes / 2U) << 16) |
        (moves ? DMA_DINC_INCREMENTED : 0U);
    fake_in_node.LinkRegisters[NODE_CTR2_DEFAULT_OFFSET] = direction;

    fake_in_list.Head           = &fake_in_node;
    fake_in_dma.LinkedListQueue = &fake_in_list;
    fake_in_dma.Mode            = circular ? DMA_LINKEDLIST_CIRCULAR : DMA_LINKEDLIST;
#else
    fake_in_dma.Init.Direction           = direction;
    fake_in_dma.Init.PeriphDataAlignment = (uint32_t)(reads / 2U) * DMA_PDATAALIGN_HALFWORD;
    fake_in_dma.Init.MemDataAlignment    = (uint32_t)(writes / 2U) * DMA_MDATAALIGN_HALFWORD;
    fake_in_dma.Init.MemInc              = moves ? DMA_MINC_ENABLE : DMA_MINC_DISABLE;
    fake_in_dma.Init.Mode                = circular ? DMA_CIRCULAR : DMA_NORMAL;
#endif
}

#if defined(DMA_LINKEDLIST)
/*****************************************************************************************************/
/**
 * @brief Take the node out of the list of that DMA, or the whole list away.
 */
void fake_in_dma_unlink(bool whole)
{
    fake_in_list.Head = NULL;
    if (whole)
    {
        fake_in_dma.LinkedListQueue = NULL;
    }
}
#endif

/*****************************************************************************************************/
/**
 * @brief When the input has its next samples. Never, when it does not run.
 */
uint64_t fake_in_due(void)
{
    return !fake_in.running ? UINT64_MAX :
           (fake_in_begin + (((fake_in_at + FAKE_IN_PART) * 1000000U) /
                             ((uint64_t)fake_in.rate * fake_in_slots)));
}

/*****************************************************************************************************/
/**
 * @brief And let it write them.
 */
void fake_in_next(void)
{
    uint32_t  place;
    uint32_t  i;
    mp3_raw_t raw;

    for (i = 0U; i < FAKE_IN_PART; i++)
    {
        place = (uint32_t)(fake_in_at % (2U * MP3_INPUT_HALF));
        raw   = fake_in_raw(fake_in.source(fake_in_at / fake_in_slots,
                                           (uint32_t)(fake_in_at % fake_in_slots)));
        fake_in_memory[place] = raw;
#if !defined(__DCACHE_PRESENT)
        fake_in_buffer[place] = raw;
#endif
        fake_in_at++;
    }

    if ((fake_in_at % MP3_INPUT_HALF) == 0U)
    {
        if (fake_in.lost != 0U)
        {
            fake_in.lost--;
        }
        else if (fake_in.deaf)
        {
            /* It is not connected. */
        }
        else if ((fake_in_at % (2U * MP3_INPUT_HALF)) != 0U)
        {
            fake_in_dma.XferHalfCpltCallback(&fake_in_dma);
        }
        else
        {
            fake_in_dma.XferCpltCallback(&fake_in_dma);
        }
    }
}

/*****************************************************************************************************/
/**
 * @brief The timer of the ADC starts or stops.
 */
HAL_StatusTypeDef fake_in_timer(bool on)
{
    HAL_StatusTypeDef status = (on && fake_in.no_timer) ? HAL_ERROR : HAL_OK;

    if (on && (status == HAL_OK))
    {
        /* Each update of it starts the ADC, which listens already. */
        TEST_ASSERT_EQUAL_HEX32(TIM_TRGO_UPDATE, fake_in_tim.CR2 & TIM_CR2_MMS);
        TEST_ASSERT_TRUE(fake_in_open);
        fake_in.running = true;
        fake_in_begin   = fake_now();
    }

    fake_in.timer = on && (status == HAL_OK);

    return status;
}

/*****************************************************************************************************/
/**
 * @brief Stop the DMA of the input.
 */
void fake_in_stop(void)
{
    TEST_ASSERT_TRUE(fake_in_open);
    fake_in.running = false;
    fake_in_open    = false;
}

/*****************************************************************************************************/
/**
 * @brief Receive from an I2S, with the size in samples.
 */
HAL_StatusTypeDef HAL_I2S_Receive_DMA(I2S_HandleTypeDef *hi2s, uint16_t *data, uint16_t size)
{
    TEST_ASSERT_EQUAL_PTR(&hi2s2, hi2s);

    return fake_in_start(data, size, (hi2s->Init.Mode == I2S_MODE_MASTER_RX) ? hi2s->Init.AudioFreq
                                                                            : fake_in.clock);
}

/*****************************************************************************************************/
/**
 * @brief Receive from a SAI, with the size in samples.
 */
HAL_StatusTypeDef HAL_SAI_Receive_DMA(SAI_HandleTypeDef *hsai, uint8_t *data, uint16_t size)
{
    TEST_ASSERT_EQUAL_PTR(&hsai_BlockB1, hsai);

    return fake_in_start(data, size, (hsai->Init.AudioMode == SAI_MODEMASTER_RX)
                                         ? hsai->Init.AudioFrequency
                                         : fake_in.clock);
}

/*****************************************************************************************************/
/**
 * @brief Let the ADC wait for its timer.
 */
HAL_StatusTypeDef HAL_ADC_Start_DMA(ADC_HandleTypeDef *hadc, uint32_t *data, uint32_t length)
{
    HAL_StatusTypeDef status;

    TEST_ASSERT_EQUAL_PTR(&hadc1, hadc);
    TEST_ASSERT_EQUAL_UINT32(0U, fake_in_tim.PSC);
    TEST_ASSERT_TRUE(fake_in_tim.ARR <= 65535U);
    status = fake_in_start(data, length, ((MP3_ADC_TIMER_MHZ * 1000000U) + (fake_in_tim.ARR / 2U)) /
                                             (fake_in_tim.ARR + 1U));
    fake_in.running = false;

    return status;
}

/*****************************************************************************************************/
/**
 * @brief Stop the ADC.
 */
HAL_StatusTypeDef HAL_ADC_Stop_DMA(ADC_HandleTypeDef *hadc)
{
    TEST_ASSERT_EQUAL_PTR(&hadc1, hadc);
    TEST_ASSERT_FALSE(fake_in.timer);
    fake_in_stop();

    return HAL_OK;
}

#if defined(__DCACHE_PRESENT)
/*****************************************************************************************************/
/**
 * @brief The CPU sees what is in the memory from now on, in whole lines of the cache.
 */
void SCB_InvalidateDCache_by_Addr(uint32_t *address, int32_t size)
{
    size_t at = (size_t)((uint8_t *)address - (uint8_t *)fake_in_buffer);

    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)((uintptr_t)address & 31U));
    memcpy(address, (uint8_t *)fake_in_memory + at, ((size_t)size + 31U) & ~(size_t)31U);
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
 */
static HAL_StatusTypeDef fake_in_start(void *buffer, uint32_t size, uint32_t rate)
{
    TEST_ASSERT_FALSE(fake_in_open);
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)((uintptr_t)buffer & 31U));
    TEST_ASSERT_EQUAL_UINT32(2U * MP3_INPUT_HALF, size);
    TEST_ASSERT_TRUE((size * sizeof(mp3_raw_t)) <= 65535U);

    if (!fake_in.refuses)
    {
        fake_in_buffer  = (mp3_raw_t *)buffer;
        fake_in_begin   = fake_now();
        fake_in_at      = 0U;
        fake_in.rate    = rate;
        fake_in_open    = true;
        fake_in.starts++;

        /* A slave runs when the other side does. */
        fake_in.running = (rate != 0U);
    }

    return fake_in.refuses ? HAL_ERROR : HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief A sample as the DMA writes it.
 */
static mp3_raw_t fake_in_raw(int32_t sample)
{
#if (MP3_INPUT_BITS <= 16U)
    return (mp3_raw_t)sample;
#elif (MP3_INPUT == MP3_INPUT_I2S) && defined(SPI_DR_DR)
    /* The upper half first, and behind 24 bits there are 8 zeros. */
    uint32_t left = (uint32_t)sample << (32U - MP3_INPUT_BITS);

    return (left << 16U) | (left >> 16U);
#else
    /* 24 bits are in the lower end, and above them is anything. */
    return (MP3_INPUT_BITS == 24U) ? (((uint32_t)sample & 0xFFFFFFU) | 0x5A000000U)
                                   : (uint32_t)sample;
#endif
}
