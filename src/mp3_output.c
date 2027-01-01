/**
 * @file        mp3_output.c
 * @brief       The way out of an MP3: I2S, SAI, the DAC or the PWM of a timer.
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
#include "main.h"

#if (MP3_OUTPUT != MP3_OUTPUT_NONE)

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* The DMA channel, as CubeMX has linked it. */
#if (MP3_OUTPUT == MP3_OUTPUT_I2S)
#define MP3_DMA                 (MP3_I2S.hdmatx)
#elif (MP3_OUTPUT == MP3_OUTPUT_SAI)
#define MP3_DMA                 (MP3_SAI.hdmatx)
#elif (MP3_OUTPUT == MP3_OUTPUT_DAC)
#define MP3_DMA                 (MP3_DAC.DMA_Handle1)
#else
#define MP3_DMA                 (MP3_TIMER.hdma[TIM_DMA_ID_UPDATE])
#endif

/* The DAC takes left and right as one word, and 24 bits need one for each sample. An SPI with a
   data register of 16 bits takes those in two halves. */
#if (MP3_OUTPUT == MP3_OUTPUT_DAC)
#define MP3_DMA_WORDS           true
#elif (MP3_OUTPUT == MP3_OUTPUT_I2S) && defined(SPI_DR_DR)
#define MP3_DMA_WORDS           false
#else
#define MP3_DMA_WORDS           (MP3_BITS == 24U)
#endif

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

/* CubeMX makes them. */
#if (MP3_OUTPUT == MP3_OUTPUT_I2S)
extern I2S_HandleTypeDef MP3_I2S;
#elif (MP3_OUTPUT == MP3_OUTPUT_SAI)
extern SAI_HandleTypeDef MP3_SAI;
#elif (MP3_OUTPUT == MP3_OUTPUT_DAC)
extern DAC_HandleTypeDef MP3_DAC;
extern TIM_HandleTypeDef MP3_TIMER;
#else
extern TIM_HandleTypeDef MP3_TIMER;
#endif

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static bool mp3_output_dma_ok(const DMA_HandleTypeDef *hdma);
static void mp3_output_half_irq(DMA_HandleTypeDef *hdma);
static void mp3_output_full_irq(DMA_HandleTypeDef *hdma);
#if (MP3_OUTPUT == MP3_OUTPUT_DAC) || (MP3_OUTPUT == MP3_OUTPUT_PWM)
static void mp3_output_timer(uint32_t rate);
#endif

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Say whether the output is set up as the player needs it.
 *
 * @return true if it is.
 */
bool mp3_output_ready(void)
{
#if (MP3_OUTPUT == MP3_OUTPUT_I2S) && (MP3_BITS == 24U)
    return mp3_output_dma_ok(MP3_DMA) && (MP3_I2S.Init.DataFormat == I2S_DATAFORMAT_24B);
#elif (MP3_OUTPUT == MP3_OUTPUT_I2S)
    return mp3_output_dma_ok(MP3_DMA) && ((MP3_I2S.Init.DataFormat == I2S_DATAFORMAT_16B) ||
                                          (MP3_I2S.Init.DataFormat == I2S_DATAFORMAT_16B_EXTENDED));
#elif (MP3_OUTPUT == MP3_OUTPUT_SAI)
    return mp3_output_dma_ok(MP3_DMA) &&
           (MP3_SAI.Init.DataSize == ((MP3_BITS == 24U) ? SAI_DATASIZE_24 : SAI_DATASIZE_16));
#elif (MP3_OUTPUT == MP3_OUTPUT_DAC)
    return mp3_output_dma_ok(MP3_DMA) && (MP3_TIMER.Instance != NULL);
#else
    /* The DMA writes 16 bits. In a timer of 32 bits these would land in both halves. */
    return mp3_output_dma_ok(MP3_DMA) &&
           !(IS_TIM_32B_COUNTER_INSTANCE(MP3_TIMER.Instance));
#endif
}

/*****************************************************************************************************/
/**
 * @brief Set the rate, and let the DMA go round in the buffer.
 *
 * @param[in] rate    Samples a second.
 * @param[in] buffer  Two halves of MP3_HALF samples.
 * @return true, or false when the HAL refused.
 */
bool mp3_output_start(uint32_t rate, const mp3_sample_t *buffer)
{
    HAL_StatusTypeDef status;

#if (MP3_OUTPUT == MP3_OUTPUT_I2S)
    /* The HAL finds the dividers for the rate, and refuses one the clock cannot make. */
    MP3_I2S.Init.AudioFreq = rate;
    status                 = HAL_I2S_Init(&MP3_I2S);
    if (status == HAL_OK)
    {
        status = HAL_I2S_Transmit_DMA(&MP3_I2S, (uint16_t *)(uintptr_t)buffer, 2U * MP3_HALF);
    }
#elif (MP3_OUTPUT == MP3_OUTPUT_SAI)
    MP3_SAI.Init.AudioFrequency = rate;
    status                      = HAL_SAI_Init(&MP3_SAI);
    if (status == HAL_OK)
    {
        status = HAL_SAI_Transmit_DMA(&MP3_SAI, (uint8_t *)(uintptr_t)buffer, 2U * MP3_HALF);
    }
#elif (MP3_OUTPUT == MP3_OUTPUT_DAC)
    /* The timer triggers both channels once for each sample. */
    mp3_output_timer(rate);

    /* Left and right in 16 bits each, the upper 12 for the DAC, are one word for both channels. */
#if defined(DMA_LINKEDLIST)
    status = HAL_DACEx_DualStart_DMA(&MP3_DAC, DAC_CHANNEL_1, (uint32_t *)(uintptr_t)buffer,
                                     MP3_HALF, DAC_ALIGN_12B_L);
#else
    /* The HAL of the older families has no such function, so this is what it would do. The DMA only
       tells of a half when there is someone to tell. */
    MP3_DMA->XferHalfCpltCallback = mp3_output_half_irq;

    status = HAL_DMA_Start_IT(MP3_DMA, (uint32_t)(uintptr_t)buffer,
                              (uint32_t)(uintptr_t)&MP3_DAC.Instance->DHR12LD, MP3_HALF);

    MP3_DAC.Instance->CR |= DAC_CR_DMAEN1;
    (void)HAL_DAC_Start(&MP3_DAC, DAC_CHANNEL_1);
    (void)HAL_DAC_Start(&MP3_DAC, DAC_CHANNEL_2);
#endif
    if (status == HAL_OK)
    {
        status = HAL_TIM_Base_Start(&MP3_TIMER);
    }
#else
    uint32_t pulses = 1U;
    uint32_t length = 2U * MP3_HALF;

    /* Below 32 kHz the pulses themselves could be heard. A timer that can repeat, such as TIM1 or
       TIM8, sends each sample two or four times. */
    if (IS_TIM_REPETITION_COUNTER_INSTANCE(MP3_TIMER.Instance))
    {
        while ((rate * pulses) < 32000U)
        {
            pulses *= 2U;
        }
        MP3_TIMER.Instance->RCR = pulses - 1U;
    }
    mp3_output_timer(rate * pulses);

    /* Both pins go to the middle, and stay there from song to song: later on the HAL says that they
       run already. */
    __HAL_TIM_SET_COMPARE(&MP3_TIMER, TIM_CHANNEL_1, (uint32_t)MP3_SILENCE);
    __HAL_TIM_SET_COMPARE(&MP3_TIMER, TIM_CHANNEL_2, (uint32_t)MP3_SILENCE);
    (void)HAL_TIM_PWM_Start(&MP3_TIMER, TIM_CHANNEL_1);
    (void)HAL_TIM_PWM_Start(&MP3_TIMER, TIM_CHANNEL_2);

#if defined(DMA_LINKEDLIST)
    /* The HAL hands this length to the DMA as it is, and that of the newer families, as the H5,
       counts bytes. */
    length *= (uint32_t)sizeof(mp3_sample_t);
#endif

    /* Each update of the timer asks for two samples: the first for channel 1, then one for 2. */
    status = HAL_TIM_DMABurst_MultiWriteStart(&MP3_TIMER, TIM_DMABASE_CCR1, TIM_DMA_UPDATE,
                                              (uint32_t *)(uintptr_t)buffer,
                                              TIM_DMABURSTLENGTH_2TRANSFERS, length);
#endif

    if (status == HAL_OK)
    {
        /* In place of what the HAL has just put there: its own callbacks stay free for the project,
           and there is nothing to write in them. */
        MP3_DMA->XferHalfCpltCallback = mp3_output_half_irq;
        MP3_DMA->XferCpltCallback     = mp3_output_full_irq;
    }

    return status == HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief Stop the DMA.
 */
void mp3_output_stop(void)
{
#if (MP3_OUTPUT == MP3_OUTPUT_I2S)
    (void)HAL_I2S_DMAStop(&MP3_I2S);
#elif (MP3_OUTPUT == MP3_OUTPUT_SAI)
    (void)HAL_SAI_DMAStop(&MP3_SAI);
#elif (MP3_OUTPUT == MP3_OUTPUT_DAC)
    (void)HAL_TIM_Base_Stop(&MP3_TIMER);
#if defined(DMA_LINKEDLIST)
    /* This turns the DAC off too. On again, both pins stay in the middle, or each song would begin
       and end with a click. */
    (void)HAL_DACEx_DualStop_DMA(&MP3_DAC, DAC_CHANNEL_1);
    (void)HAL_DAC_Start(&MP3_DAC, DAC_CHANNEL_1);
    (void)HAL_DAC_Start(&MP3_DAC, DAC_CHANNEL_2);
#else
    /* The DAC stays on, so both pins stay in the middle and do not click. */
    MP3_DAC.Instance->CR &= ~DAC_CR_DMAEN1;
    (void)HAL_DMA_Abort(MP3_DMA);
#endif
#else
    (void)HAL_TIM_DMABurst_WriteStop(&MP3_TIMER, TIM_DMA_UPDATE);
#endif
}

/*****************************************************************************************************/
/**
 * @brief Put samples in the shape the output takes.
 *
 * @param[in,out] samples  The samples.
 * @param[in]     count    How many.
 */
void mp3_output_shape(mp3_sample_t *samples, size_t count)
{
#if (MP3_OUTPUT == MP3_OUTPUT_DAC)
    size_t i;

    for (i = 0U; i < count; i++)
    {
        samples[i] = (mp3_sample_t)(samples[i] ^ INT16_MIN);
    }
#elif (MP3_OUTPUT == MP3_OUTPUT_PWM)
    size_t   i;
    uint32_t sample;

    for (i = 0U; i < count; i++)
    {
        sample     = (uint32_t)((int32_t)samples[i] - INT16_MIN);
        samples[i] = (mp3_sample_t)((sample * MP3_PWM_STEPS) >> 16U);
    }
#elif (MP3_OUTPUT == MP3_OUTPUT_I2S) && (MP3_BITS == 24U) && defined(SPI_DR_DR)
    size_t   i;
    uint32_t sample;

    /* The I2S of the older families takes 16 bits at a time, the upper ones first. */
    for (i = 0U; i < count; i++)
    {
        sample     = (uint32_t)samples[i] << 8U;
        samples[i] = (int32_t)((sample >> 16U) | (sample << 16U));
    }
#else
    (void)samples;
    (void)count;
#endif
}

/*****************************************************************************************************/
/**
 * @brief Let the DMA see what is in the buffer. With a data cache it is not in the memory yet.
 *
 * @param[in] samples  The first one, at the beginning of a half.
 * @param[in] count    How many.
 */
void mp3_output_flush(const mp3_sample_t *samples, size_t count)
{
#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    SCB_CleanDCache_by_Addr((uint32_t *)(uintptr_t)samples, (int32_t)(count * sizeof(*samples)));
#else
    (void)samples;
    (void)count;
#endif
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Say whether the DMA takes the samples one after the other, as they are, round and round.
 *
 * @param[in] hdma  The DMA CubeMX linked to the output, or NULL.
 * @return true if it does.
 */
static bool mp3_output_dma_ok(const DMA_HandleTypeDef *hdma)
{
    bool ok = false;

    if (hdma != NULL)
    {
#if defined(DMA_LINKEDLIST)
        const uint32_t reads  = MP3_DMA_WORDS ? DMA_SRC_DATAWIDTH_WORD :
                                                DMA_SRC_DATAWIDTH_HALFWORD;
        const uint32_t writes = MP3_DMA_WORDS ? DMA_DEST_DATAWIDTH_WORD :
                                                DMA_DEST_DATAWIDTH_HALFWORD;

        /* This kind goes round as a linked list, and its setup is in there. CubeMX begins with
           bytes, the wrong direction and an address that stands still: noise, or silence. */
        ok = (hdma->Mode == DMA_LINKEDLIST_CIRCULAR) && (hdma->LinkedListQueue != NULL) &&
             (hdma->LinkedListQueue->Head != NULL) &&
             ((hdma->LinkedListQueue->Head->LinkRegisters[NODE_CTR1_DEFAULT_OFFSET] &
               (DMA_CTR1_SDW_LOG2 | DMA_CTR1_DDW_LOG2 | DMA_CTR1_SINC)) ==
              (reads | writes | DMA_SINC_INCREMENTED)) &&
             ((hdma->LinkedListQueue->Head->LinkRegisters[NODE_CTR2_DEFAULT_OFFSET] &
               DMA_CTR2_DREQ) == DMA_MEMORY_TO_PERIPH);
#else
        const uint32_t reads  = MP3_DMA_WORDS ? DMA_MDATAALIGN_WORD : DMA_MDATAALIGN_HALFWORD;
        const uint32_t writes = MP3_DMA_WORDS ? DMA_PDATAALIGN_WORD : DMA_PDATAALIGN_HALFWORD;

        ok = (hdma->Init.Mode == DMA_CIRCULAR) && (hdma->Init.Direction == DMA_MEMORY_TO_PERIPH) &&
             (hdma->Init.MemInc == DMA_MINC_ENABLE) &&
             (hdma->Init.MemDataAlignment == reads) && (hdma->Init.PeriphDataAlignment == writes);
#endif
    }

    return ok;
}

/*****************************************************************************************************/
/**
 * @brief The DMA has played the first half.
 *
 * @param[in] hdma  Its channel.
 */
static void mp3_output_half_irq(DMA_HandleTypeDef *hdma)
{
    (void)hdma;
    mp3_played_irq(0U);
}

/*****************************************************************************************************/
/**
 * @brief The DMA has played the second half.
 *
 * @param[in] hdma  Its channel.
 */
static void mp3_output_full_irq(DMA_HandleTypeDef *hdma)
{
    (void)hdma;
    mp3_played_irq(1U);
}

#if (MP3_OUTPUT == MP3_OUTPUT_DAC) || (MP3_OUTPUT == MP3_OUTPUT_PWM)
/*****************************************************************************************************/
/**
 * @brief Set how often the timer starts again.
 *
 * @param[in] rate  Times a second.
 */
static void mp3_output_timer(uint32_t rate)
{
    __HAL_TIM_SET_PRESCALER(&MP3_TIMER, 0U);
    __HAL_TIM_SET_AUTORELOAD(&MP3_TIMER,
                             (((MP3_TIMER_MHZ * 1000000U) + (rate / 2U)) / rate) - 1U);

    /* It takes both with its next update: that is now. */
    (void)HAL_TIM_GenerateEvent(&MP3_TIMER, TIM_EVENTSOURCE_UPDATE);
}
#endif

#endif /* MP3_OUTPUT */
