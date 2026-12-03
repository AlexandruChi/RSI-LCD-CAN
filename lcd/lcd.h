#ifndef __LCD_H__
#define __LCD_H__

uint8_t LCD_4bit_Init();
uint8_t LCD_4bit_DrawUI();

void LCD_SetDistance_mm(uint16_t value);
void LCD_SetTemperature_C(int16_t value);
void LCD_SetHumidity_Procent(uint16_t value);
void LCD_SetBrightness_Procent(uint16_t value);

#endif /* __LCD_H__ */