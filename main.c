/*
 * Copyright 2019 NXP
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "board.h"
#include "peripherals.h"
#include "app.h"
#include "lcd.h"

/*******************************************************************************
 * Definitions
 ******************************************************************************/
#define BRIGHTNESS_ADC_MIN 2000
#define BRIGHTNESS_ADC_MAX 63500

#define DEFAULT_BRIGHTNESS 100
#define DEFAULT_DISTANCE 0
#define DEFAULT_HUMIDITY 0
#define DEFAULT_TEMPERATURE 0

#define BRIGHTNESS_ADC_ID 0b0000
#define DISTANCE_ID 0b0001
#define HUMIDITY_ID 0b1111
#define TEMPERATURE_ID 0b0111

typedef uint16_t brightness_adc_t;
typedef uint16_t distance_t;
typedef uint8_t humidity_t;
typedef int8_t temperature_t;

#define DRAW_RETRY_COUNT 3

/*******************************************************************************
 * Prototypes
 ******************************************************************************/

/*******************************************************************************
 * Variables
 ******************************************************************************/
volatile bool   rxFlag = false;
volatile uint8_t rxMb[4];
flexcan_frame_t rxFrame[4];

/*******************************************************************************
 * Code
 ******************************************************************************/
/* CAN0_IRQn interrupt handler */
void CAN0_CAN_RX_IRQHANDLER(void) {
    register uint64_t flags = FLEXCAN_GetMbStatusFlags(CAN0, 0b1111);

    if (flags) {
        while (flags) {
            register uint8_t mbIdx = __CLZ(__RBIT(flags));
            register uint64_t mask = 1ULL << mbIdx;
            flags &= ~mask;

            FLEXCAN_ReadRxMb(CAN0, mbIdx, &rxFrame[mbIdx]);
            FLEXCAN_ClearMbStatusFlags(CAN0, mask);
            rxMb[mbIdx] = true;
            rxFlag = true;
        }
    }

    /* Add for ARM errata 838869, affects Cortex-M4, Cortex-M4F
        Store immediate overlapping exception return operation might vector to incorrect interrupt. */
    #if defined __CORTEX_M && (__CORTEX_M == 4U)
        __DSB();
    #endif
}

uint8_t ADC_To_Brightness(uint16_t adc)
{
    if (adc <= BRIGHTNESS_ADC_MIN) return 0;
    if (adc >= BRIGHTNESS_ADC_MAX) return 100;

    return (uint8_t)(((uint32_t)(adc - BRIGHTNESS_ADC_MIN) * 100 + (BRIGHTNESS_ADC_MAX - BRIGHTNESS_ADC_MIN) / 2) / (BRIGHTNESS_ADC_MAX - BRIGHTNESS_ADC_MIN));
}

uint16_t Brightness_To_ADC(uint8_t brightness)
{
    if (brightness == 0) return BRIGHTNESS_ADC_MIN;
    if (brightness >= 100) return BRIGHTNESS_ADC_MAX;

    return (uint16_t)(((uint32_t)brightness * (BRIGHTNESS_ADC_MAX - BRIGHTNESS_ADC_MIN) + 50) / 100 + BRIGHTNESS_ADC_MIN);
}

/*!
 * @brief Main function
 */
int main(void) {
    /* Board pin init */
    BOARD_InitHardware();

    uint64_t brightness = Brightness_To_ADC(DEFAULT_BRIGHTNESS);
    uint64_t distance = DEFAULT_DISTANCE;
    uint64_t temperature = DEFAULT_TEMPERATURE;
    uint64_t humidity = DEFAULT_HUMIDITY;

    while (true) {
        bool drawUI = true;
        while (LCD_4bit_Init()) {
            SDK_DelayAtLeastUs(1000000, SystemCoreClock);
        }

        while (true) { 
            if (rxFlag) {
                rxFlag = false;
                drawUI = true;

                for (uint8_t i = 0; i < 4; i++) {
                    if (rxMb[i]) {
                        rxMb[i] = false;

                        uint32_t id  = rxFrame[i].id >> CAN_ID_STD_SHIFT;
                        uint8_t  len = rxFrame[i].length;
                        uint8_t  d[8] = {
                            rxFrame[i].dataByte0, rxFrame[i].dataByte1, rxFrame[i].dataByte2, rxFrame[i].dataByte3,
                            rxFrame[i].dataByte4, rxFrame[i].dataByte5, rxFrame[i].dataByte6, rxFrame[i].dataByte7
                        };

                        uint64_t value = 0;
                        for (uint8_t j = 0; j < len; j++) {
                            value = (value << 8) | d[j];
                        }

                        switch (id) {
                            case BRIGHTNESS_ADC_ID:
                                brightness = value;
                                break;
                            case DISTANCE_ID:
                                distance = value;
                                break;
                            case HUMIDITY_ID:
                                humidity = value;
                                break;
                            case TEMPERATURE_ID:
                                temperature = value;
                                break;
                        }
                    }
                }
            }

            if (drawUI) {
                drawUI = false;

                LCD_SetBrightness_Procent(ADC_To_Brightness((brightness_adc_t)brightness));
                LCD_SetDistance_mm((distance_t)distance);
                LCD_SetHumidity_Procent((humidity_t)humidity);
                LCD_SetTemperature_C((temperature_t)temperature);
            }
            

            size_t retries = DRAW_RETRY_COUNT;
            for (; retries; retries--) {
                if (!LCD_4bit_DrawUI()) {
                    break;
                }
            }

            SDK_DelayAtLeastUs(100000, SystemCoreClock);

            if(!retries) {
                break;
            }
        }
    }
}
