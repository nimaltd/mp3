/**
 * @file        mp3_input.c
 * @brief       The way in of a recording: I2S, SAI, the ADC of the microcontroller, or PDM.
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

#if (MP3_INPUT != MP3_INPUT_NONE)

/*
 * ****************************************************************************************************
 * Macros
 * ****************************************************************************************************
*/

/* A PDM microphone is on an I2S too: that has the clock for it, and reads a bit with each. */
#define MP3_ON_I2S              ((MP3_INPUT == MP3_INPUT_I2S) || (MP3_INPUT == MP3_INPUT_PDM))

/* The DMA channel, as CubeMX has linked it. */
#if MP3_ON_I2S
#define MP3_DMA                 (MP3_I2S_IN.hdmarx)
#elif (MP3_INPUT == MP3_INPUT_SAI)
#define MP3_DMA                 (MP3_SAI_IN.hdmarx)
#else
#define MP3_DMA                 (MP3_ADC.DMA_Handle)
#endif

/* More than 16 bits come as one word. An SPI with a data register of 16 bits gives them in two
   halves. */
#if (MP3_INPUT == MP3_INPUT_I2S) && defined(SPI_DR_DR)
#define MP3_DMA_WORDS           false
#else
#define MP3_DMA_WORDS           (MP3_INPUT_BITS > 16U)
#endif

/* Samples are read in this many bits. 4 more than an MP3 takes are enough for what
   MP3_INPUT_GAIN brings up. */
#define MP3_READ_BITS           20U

/*
 * ****************************************************************************************************
 * Global variables
 * ****************************************************************************************************
*/

/* CubeMX makes them. */
#if MP3_ON_I2S
extern I2S_HandleTypeDef MP3_I2S_IN;
#elif (MP3_INPUT == MP3_INPUT_SAI)
extern SAI_HandleTypeDef MP3_SAI_IN;
#else
extern ADC_HandleTypeDef MP3_ADC;
extern TIM_HandleTypeDef MP3_ADC_TIMER;
#endif

/*
 * ****************************************************************************************************
 * Private function prototypes
 * ****************************************************************************************************
*/

static bool mp3_input_dma_ok(const DMA_HandleTypeDef *hdma);
static void mp3_input_half_irq(DMA_HandleTypeDef *hdma);
static void mp3_input_full_irq(DMA_HandleTypeDef *hdma);

/*
 * ****************************************************************************************************
 * Public function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Say whether the input is set up as the recorder needs it.
 *
 * @param[in] channels  Of the recording.
 * @return true if it is.
 */
bool mp3_input_ready(uint8_t channels)
{
    bool ok = mp3_input_dma_ok(MP3_DMA);

#if (MP3_INPUT == MP3_INPUT_PDM)
    /* The bits have to come without a gap, and the microphone has no clock of its own. An I2S reads
       the line once in each clock: that is one microphone. */
    ok = ok && (channels == 1U) && (MP3_I2S_IN.Init.Mode == I2S_MODE_MASTER_RX) &&
         (MP3_I2S_IN.Init.DataFormat == I2S_DATAFORMAT_16B);
#elif (MP3_INPUT == MP3_INPUT_I2S)
    (void)channels;
    ok = ok && ((MP3_I2S_IN.Init.Mode == I2S_MODE_MASTER_RX) ||
                (MP3_I2S_IN.Init.Mode == I2S_MODE_SLAVE_RX));
#if (MP3_INPUT_BITS == 16U)
    ok = ok && ((MP3_I2S_IN.Init.DataFormat == I2S_DATAFORMAT_16B) ||
                (MP3_I2S_IN.Init.DataFormat == I2S_DATAFORMAT_16B_EXTENDED));
#elif (MP3_INPUT_BITS == 24U)
    ok = ok && (MP3_I2S_IN.Init.DataFormat == I2S_DATAFORMAT_24B);
#if defined(I2S_DATA_24BIT_ALIGNMENT_RIGHT)
    ok = ok && (MP3_I2S_IN.Init.Data24BitAlignment == I2S_DATA_24BIT_ALIGNMENT_RIGHT);
#endif
#else
    ok = ok && (MP3_I2S_IN.Init.DataFormat == I2S_DATAFORMAT_32B);
#endif
#elif (MP3_INPUT == MP3_INPUT_SAI)
    (void)channels;
    ok = ok && ((MP3_SAI_IN.Init.AudioMode == SAI_MODEMASTER_RX) ||
                (MP3_SAI_IN.Init.AudioMode == SAI_MODESLAVE_RX));
#if (MP3_INPUT_BITS == 16U)
    ok = ok && (MP3_SAI_IN.Init.DataSize == SAI_DATASIZE_16);
#elif (MP3_INPUT_BITS == 24U)
    ok = ok && (MP3_SAI_IN.Init.DataSize == SAI_DATASIZE_24);
#else
    ok = ok && (MP3_SAI_IN.Init.DataSize == SAI_DATASIZE_32);
#endif
#else
    /* Started by software it would run as fast as it can. */
    ok = ok && (MP3_ADC_TIMER.Instance != NULL) &&
         (MP3_ADC.Init.ExternalTrigConv != ADC_SOFTWARE_START);
#if defined(ADC_SQR1_L)
    /* With more channels than the recording has, it would play too slowly, and with fewer too
       fast. The small ADC of an F0 or G0 has no number to look at. */
    ok = ok && (MP3_ADC.Init.NbrOfConversion == channels);
#else
    (void)channels;
#endif
#endif

    return ok;
}

/*****************************************************************************************************/
/**
 * @brief Set the rate, and let the DMA go round in the buffer.
 *
 * @param[in]  rate    Samples a second.
 * @param[out] buffer  Two halves of MP3_INPUT_HALF samples.
 * @return true, or false when the HAL refused.
 */
bool mp3_input_start(uint32_t rate, mp3_raw_t *buffer)
{
    HAL_StatusTypeDef status = HAL_OK;

#if (MP3_INPUT == MP3_INPUT_PDM)
    /* For each sample the I2S believes to read, left and right, it makes 32 clocks. */
    mp3_pdm_start(MP3_INPUT_SLOTS(rate, 1U));
    rate *= MP3_INPUT_SLOTS(rate, 1U) / 2U;
#endif

#if MP3_ON_I2S
    /* A slave has the clock of the other side, and nothing of it is touched. For a master the HAL
       finds the dividers, and refuses a rate the clock cannot make. */
    if (MP3_I2S_IN.Init.Mode == I2S_MODE_MASTER_RX)
    {
        MP3_I2S_IN.Init.AudioFreq = rate;
        status                    = HAL_I2S_Init(&MP3_I2S_IN);
    }
    if (status == HAL_OK)
    {
        status = HAL_I2S_Receive_DMA(&MP3_I2S_IN, (uint16_t *)buffer, 2U * MP3_INPUT_HALF);
    }
#elif (MP3_INPUT == MP3_INPUT_SAI)
    /* The same here. A block that is synchronous to the other one of its SAI is a slave too. */
    if (MP3_SAI_IN.Init.AudioMode == SAI_MODEMASTER_RX)
    {
        MP3_SAI_IN.Init.AudioFrequency = rate;
        status                         = HAL_SAI_Init(&MP3_SAI_IN);
    }
    if (status == HAL_OK)
    {
        status = HAL_SAI_Receive_DMA(&MP3_SAI_IN, (uint8_t *)buffer, 2U * MP3_INPUT_HALF);
    }
#else
    /* Each period of the timer starts the ADC. Prescaler and period count from the next update on:
       that is now, before the ADC listens. */
    MODIFY_REG(MP3_ADC_TIMER.Instance->CR2, TIM_CR2_MMS, TIM_TRGO_UPDATE);
    __HAL_TIM_SET_PRESCALER(&MP3_ADC_TIMER, 0U);
    __HAL_TIM_SET_AUTORELOAD(&MP3_ADC_TIMER,
                             (((MP3_ADC_TIMER_MHZ * 1000000U) + (rate / 2U)) / rate) - 1U);
    (void)HAL_TIM_GenerateEvent(&MP3_ADC_TIMER, TIM_EVENTSOURCE_UPDATE);

    status = HAL_ADC_Start_DMA(&MP3_ADC, (uint32_t *)(uintptr_t)buffer, 2U * MP3_INPUT_HALF);
    if (status == HAL_OK)
    {
        status = HAL_TIM_Base_Start(&MP3_ADC_TIMER);
        if (status != HAL_OK)
        {
            (void)HAL_ADC_Stop_DMA(&MP3_ADC);
        }
    }
#endif

    if (status == HAL_OK)
    {
        /* In place of what the HAL has just put there: its own callbacks stay free for the project,
           and there is nothing to write in them. */
        MP3_DMA->XferHalfCpltCallback = mp3_input_half_irq;
        MP3_DMA->XferCpltCallback     = mp3_input_full_irq;
    }

    return status == HAL_OK;
}

/*****************************************************************************************************/
/**
 * @brief Stop the DMA.
 */
void mp3_input_stop(void)
{
#if MP3_ON_I2S
    (void)HAL_I2S_DMAStop(&MP3_I2S_IN);
#elif (MP3_INPUT == MP3_INPUT_SAI)
    (void)HAL_SAI_DMAStop(&MP3_SAI_IN);
#else
    (void)HAL_TIM_Base_Stop(&MP3_ADC_TIMER);
    (void)HAL_ADC_Stop_DMA(&MP3_ADC);
#endif
}

/*****************************************************************************************************/
/**
 * @brief Read samples the DMA has written.
 *
 * @param[out] samples  The samples, in MP3_READ_BITS bits. Of PDM one in each MP3_INPUT_SLOTS().
 * @param[in]  raw      The first one, at the beginning of a line of the data cache.
 * @param[in]  count    How many.
 */
void mp3_input_read(int32_t *samples, const mp3_raw_t *raw, size_t count)
{
#if (MP3_INPUT != MP3_INPUT_PDM)
    size_t i;
#endif

#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    /* The cache may have what was there before the DMA wrote. */
    SCB_InvalidateDCache_by_Addr((uint32_t *)(uintptr_t)raw, (int32_t)(count * sizeof(*raw)));
#endif

#if (MP3_INPUT == MP3_INPUT_PDM)
    mp3_pdm_read(samples, raw, count);
#else
    for (i = 0U; i < count; i++)
    {
#if (MP3_INPUT == MP3_INPUT_ADC)
        samples[i] = (int32_t)((uint32_t)raw[i] << (MP3_READ_BITS - MP3_INPUT_BITS));
#elif (MP3_INPUT_BITS == 16U)
        samples[i] = (int32_t)(int16_t)raw[i] * (1 << (MP3_READ_BITS - 16U));
#elif (MP3_INPUT == MP3_INPUT_I2S) && defined(SPI_DR_DR)
        /* The upper 16 bits came first. Those of 24 end with 8 zeros. */
        samples[i] = (int32_t)((raw[i] << 16U) | (raw[i] >> 16U)) >> (32U - MP3_READ_BITS);
#else
        samples[i] = (int32_t)(raw[i] << (32U - MP3_INPUT_BITS)) >> (32U - MP3_READ_BITS);
#endif
    }
#endif
}

/*
 * ****************************************************************************************************
 * Private function implementations
 * ****************************************************************************************************
*/

/*****************************************************************************************************/
/**
 * @brief Say whether the DMA writes the samples one after the other, as they are, round and round.
 *
 * @param[in] hdma  The DMA CubeMX linked to the input, or NULL.
 * @return true if it does.
 */
static bool mp3_input_dma_ok(const DMA_HandleTypeDef *hdma)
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
           bytes and an address that stands still, which would keep one half of one sample. */
        ok = (hdma->Mode == DMA_LINKEDLIST_CIRCULAR) && (hdma->LinkedListQueue != NULL) &&
             (hdma->LinkedListQueue->Head != NULL) &&
             ((hdma->LinkedListQueue->Head->LinkRegisters[NODE_CTR1_DEFAULT_OFFSET] &
               (DMA_CTR1_SDW_LOG2 | DMA_CTR1_DDW_LOG2 | DMA_CTR1_DINC)) ==
              (reads | writes | DMA_DINC_INCREMENTED)) &&
             ((hdma->LinkedListQueue->Head->LinkRegisters[NODE_CTR2_DEFAULT_OFFSET] &
               (DMA_CTR2_DREQ | DMA_CTR2_SWREQ)) == DMA_PERIPH_TO_MEMORY);
#else
        const uint32_t reads  = MP3_DMA_WORDS ? DMA_PDATAALIGN_WORD : DMA_PDATAALIGN_HALFWORD;
        const uint32_t writes = MP3_DMA_WORDS ? DMA_MDATAALIGN_WORD : DMA_MDATAALIGN_HALFWORD;

        ok = (hdma->Init.Mode == DMA_CIRCULAR) && (hdma->Init.Direction == DMA_PERIPH_TO_MEMORY) &&
             (hdma->Init.MemInc == DMA_MINC_ENABLE) &&
             (hdma->Init.PeriphDataAlignment == reads) && (hdma->Init.MemDataAlignment == writes);
#endif
    }

    return ok;
}

/*****************************************************************************************************/
/**
 * @brief The DMA has filled the first half.
 *
 * @param[in] hdma  Its channel.
 */
static void mp3_input_half_irq(DMA_HandleTypeDef *hdma)
{
    (void)hdma;
    mp3_recorded_irq(0U);
}

/*****************************************************************************************************/
/**
 * @brief The DMA has filled the second half.
 *
 * @param[in] hdma  Its channel.
 */
static void mp3_input_full_irq(DMA_HandleTypeDef *hdma)
{
    (void)hdma;
    mp3_recorded_irq(1U);
}

#endif /* MP3_INPUT */
