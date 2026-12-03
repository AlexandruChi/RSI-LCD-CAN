#include "fsl_gpio.h"
#include "fsl_common.h"
#include "fsl_pwm.h"
#include "pin_mux.h"

#include <stdio.h>

#define LCD_RESYNC_WAIT 1

#define LCD_ICON_DISTANCE     0x08U
#define LCD_ICON_TEMPERATURE  0x09U
#define LCD_ICON_HUMIDITY     0x0AU
#define LCD_ICON_BRIGHTNESS   0x0BU

static uint8_t LCD_Buffer[2][20] = {0};
static char distance[5], temperature[5], humidity[5], brightness[5];
static char distanceUnit[3] = "mm\0", temperatureUnit[3] = {0xDF, 'C', '\0'};

static const uint8_t LCD_Icons[4][8] = {
    { /* distance */
        0b00010,
        0b01001,
        0b00101,
        0b10101,
        0b00101,
        0b01001,
        0b00010,
        0b00000,
    },
    { /* temperature */
        0b00100,
        0b01010,
        0b01010,
        0b01110,
        0b01110,
        0b11111,
        0b01110,
        0b00000,
    },
    { /* humidity. */
        0b00100,
        0b00100,
        0b01010,
        0b01010,
        0b10001,
        0b10001,
        0b01110,
        0b00000,
    },
    { /* brightness */
        0b00100,
        0b10101,
        0b01110,
        0b11111,
        0b01110,
        0b10101,
        0b00100,
        0b00000,
    },
};

static const struct {
    GPIO_Type *gpio;
    uint32_t   pin;
    uint8_t    initValue;
} dataPins[4] = {
    {BOARD_INITPINS_LCD_DB4_GPIO, BOARD_INITPINS_LCD_DB4_GPIO_PIN, BOARD_INITPINS_LCD_DB4_INIT_GPIO_VALUE},
    {BOARD_INITPINS_LCD_DB5_GPIO, BOARD_INITPINS_LCD_DB5_GPIO_PIN, BOARD_INITPINS_LCD_DB5_INIT_GPIO_VALUE},
    {BOARD_INITPINS_LCD_DB6_GPIO, BOARD_INITPINS_LCD_DB6_GPIO_PIN, BOARD_INITPINS_LCD_DB6_INIT_GPIO_VALUE},
    {BOARD_INITPINS_LCD_DB7_GPIO, BOARD_INITPINS_LCD_DB7_GPIO_PIN, BOARD_INITPINS_LCD_DB7_INIT_GPIO_VALUE},
}, rsPin = {
    BOARD_INITPINS_LCD_RS_GPIO, BOARD_INITPINS_LCD_RS_GPIO_PIN, BOARD_INITPINS_LCD_RS_INIT_GPIO_VALUE
}, rwPin = {
    BOARD_INITPINS_LCD_RW_GPIO, BOARD_INITPINS_LCD_RW_GPIO_PIN, BOARD_INITPINS_LCD_RW_INIT_GPIO_VALUE
}, ePin = {
    BOARD_INITPINS_LCD_E_GPIO,  BOARD_INITPINS_LCD_E_GPIO_PIN,  BOARD_INITPINS_LCD_E_INIT_GPIO_VALUE
};

static inline void LCD_SetRS(bool value) {
    GPIO_PinWrite(rsPin.gpio, rsPin.pin, value);
}

static inline void LCD_SetRW(bool value) {
    GPIO_PinWrite(rwPin.gpio, rwPin.pin, value);
}

#define E_PIN_TIME 1
static inline void LCD_SetE (bool value) {
    GPIO_PinWrite(ePin.gpio, ePin.pin, value);
}

static inline void LCD_BusDataDirection(bool input) {
    for (register uint32_t i = 0; i < 4; i++) {
        gpio_pin_config_t cfg = {
            .pinDirection = input ? kGPIO_DigitalInput : kGPIO_DigitalOutput,
            .outputLogic  = dataPins[i].initValue,
        };
        
        GPIO_PinInit(dataPins[i].gpio, dataPins[i].pin, &cfg);
    }
}

static inline void LCD_BusOutput() {
    LCD_BusDataDirection(false);
}

static inline void LCD_BusInput() {
    LCD_BusDataDirection(true);
}

static inline void LCD_DelayUS(uint32_t us) {
    SDK_DelayAtLeastUs(us, SystemCoreClock);
}

static inline void LCD_BusSend(uint8_t data) {
    for (register uint8_t i = 0; i < 4; i++) {
        GPIO_PinWrite(dataPins[i].gpio, dataPins[i].pin, (data >> i) & 1U);
    }

    LCD_SetE(0);
    LCD_DelayUS(E_PIN_TIME);
    LCD_SetE(1);
    LCD_DelayUS(E_PIN_TIME);
    LCD_SetE(0);
    LCD_DelayUS(E_PIN_TIME);
}

static inline uint8_t LCD_BusReceive() {
    register uint8_t data = 0U;

    LCD_SetE(0);
    LCD_DelayUS(E_PIN_TIME);
    LCD_SetE(1);
    LCD_DelayUS(E_PIN_TIME);

    for (register uint8_t i = 0; i < 4; i++) {
        data |= (GPIO_PinRead(dataPins[i].gpio, dataPins[i].pin) << i);
    }

    LCD_SetE(0);
    LCD_DelayUS(E_PIN_TIME);

    return data;
}

static inline void LCD_4bit_Send(uint8_t byte, bool rs) {
    LCD_SetRS(rs);
    LCD_SetRW(0);
    LCD_BusOutput();
    LCD_BusSend(byte >> 4);
    LCD_BusSend(byte & 0x0F);
}

static inline uint8_t LCD_4bit_Receive(bool rs) {
    register uint8_t byte;

    LCD_SetRS(rs);
    LCD_SetRW(1);
    LCD_BusInput();
    byte = LCD_BusReceive(4) << 4;
    byte |= LCD_BusReceive(4) & 0x0F;

    return byte;
}

static inline bool LCD_4bit_BusyGet() {
    return LCD_4bit_Receive(false) & 0x80;
}

static inline void LCD_4bit_Sync() {
    LCD_SetRS(0);
    LCD_SetRW(0);
    LCD_BusOutput();

    LCD_DelayUS(40);
    LCD_BusSend(0b0011);
    LCD_DelayUS(40);
    LCD_BusSend(0b0011);
    LCD_DelayUS(40);
    LCD_BusSend(0b0011);
    LCD_DelayUS(40);
    LCD_BusSend(0b0010);
    LCD_DelayUS(40);

    LCD_4bit_Send(0b00101000, 0);
    LCD_DelayUS(40);
}

#if defined(LCD_RESYNC_WAIT) && (LCD_RESYNC_WAIT == 1)

static inline uint8_t LCD_WaitBusy_resync(bool sync) {
    size_t timeout = 10;

    do {
        LCD_DelayUS(80);
        if (timeout-- == 0) {
            if (sync) {
                LCD_4bit_Sync();
            }

            return 1;
        }
    } while (LCD_4bit_BusyGet());

    return 0;
}

static inline uint8_t LCD_WaitBusy() {
    if (!LCD_WaitBusy_resync(true)) {
        return 0;
    }

    if (!LCD_WaitBusy_resync(false)) {
        return 0;
    }

    return 1;
}

#else // LCD_RESYNC_WAIT

static inline uint8_t LCD_WaitBusy() {
    size_t timeout = 10;

    do {
        LCD_DelayUS(80);
        if (timeout-- == 0) {
            return 1;
        }
    } while (LCD_4bit_BusyGet());

    return 0;
}

#endif // LCD_RESYNC_WAIT

static inline uint8_t LCD_4bit_WriteLineBuffer(bool line) {
    LCD_4bit_Send(line ? 0b11000000 : 0b10000000, 0);
    if (LCD_WaitBusy()) {
        return 1;
    }

    for (uint8_t i = 0; i < 20; i++) {
        LCD_4bit_Send((uint8_t)LCD_Buffer[line][i], 1);
        if (LCD_WaitBusy()) {
            return 1;
        }
    }

    return 0;
}

static inline uint8_t LCD_4bit_Clear() {
    LCD_4bit_Send(0b00000001, 0);
    if (LCD_WaitBusy()) {
        return 1;
    }

    return 0;
}

void LCD_SetBrightnessPWM(uint8_t percent) {
    if (percent > 100) {
        percent = 100;
    }

    PWM_UpdatePwmDutycycle(PWM1, kPWM_Module_3, kPWM_PwmA, kPWM_EdgeAligned, percent);
    PWM_SetPwmLdok(PWM1, kPWM_Control_Module_3, true);
}

void LCD_SetDistance_mm(uint16_t value) {
    value = MIN(value, 9999);
    snprintf(distance, sizeof(distance), "%4u", value);
}

void LCD_SetTemperature_C(int16_t value) {
    value = MAX(MIN(value, 999), -999);
    snprintf(temperature, sizeof(temperature), "%4d", value);
}

void LCD_SetHumidity_Procent(uint16_t value) {
    value = MIN(value, 100);
    snprintf(humidity, sizeof(humidity), "%4u", value);
}

void LCD_SetBrightness_Procent(uint16_t value) {
    value = MIN(value, 100);
    LCD_SetBrightnessPWM(value);
    snprintf(brightness, sizeof(brightness), "%4u", value);
}

uint8_t LCD_4bit_LoadIcons() {
    LCD_4bit_Send(0b01000000, 0);
    if (LCD_WaitBusy()) {
        return 1;
    }

    for (uint8_t i = 0; i < 4; i++) {
        for (uint8_t row = 0; row < 8; row++) {
            LCD_4bit_Send(LCD_Icons[i][row], 1);
            if (LCD_WaitBusy()) {
                return 1;
            }
        }
    }

    LCD_4bit_Send(0b10000000, 0);
    return LCD_WaitBusy();
}

uint8_t LCD_4bit_WriteBuffer() {
    if (LCD_4bit_WriteLineBuffer(false)) {
        return 1;
    }

    if (LCD_4bit_WriteLineBuffer(true)) {
        return 1;
    }

    return 0;
}

uint8_t LCD_4bit_DrawUI() {
    memset(LCD_Buffer, ' ', sizeof(LCD_Buffer));

    LCD_Buffer[0][0] = LCD_ICON_DISTANCE;
    LCD_Buffer[0][11] = LCD_ICON_HUMIDITY;
    LCD_Buffer[1][0] = LCD_ICON_TEMPERATURE;
    LCD_Buffer[1][11] = LCD_ICON_BRIGHTNESS;

    LCD_Buffer[0][1] = ':';
    LCD_Buffer[0][12] = ':';
    LCD_Buffer[1][1] = ':';
    LCD_Buffer[1][12] = ':';

    memcpy(&LCD_Buffer[0][3], distance, 4);
    memcpy(&LCD_Buffer[0][14], humidity, 4);
    memcpy(&LCD_Buffer[1][3], temperature, 4);
    memcpy(&LCD_Buffer[1][14], brightness, 4);

    memcpy(&LCD_Buffer[0][8], distanceUnit, 2);
    memcpy(&LCD_Buffer[1][8], temperatureUnit, 2);

    LCD_Buffer[0][19] = '%';
    LCD_Buffer[1][19] = '%';

    if (LCD_4bit_WriteBuffer()) {
        return 1;
    }

    return 0;
}

uint8_t LCD_4bit_Init() {
    LCD_DelayUS(50000);
    LCD_4bit_Sync();

    LCD_SetRS(0);
    LCD_SetRW(0);
    LCD_BusOutput();

    LCD_4bit_Send(0b00001100, 0);
    LCD_DelayUS(40);

    LCD_4bit_Send(0b00000001, 0);
    LCD_DelayUS(16000);

    LCD_4bit_Send(0b00000110, 0);
    if (LCD_WaitBusy()) {
        return 1;
    }

    LCD_4bit_LoadIcons();

    LCD_SetDistance_mm(0);
    LCD_SetTemperature_C(0);
    LCD_SetHumidity_Procent(0);
    LCD_SetBrightness_Procent(0);

    if (LCD_4bit_DrawUI()) {
        return 1;
    }

    return 0;
}
