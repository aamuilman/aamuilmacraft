// Waveshare team
#ifndef _DEV_CONFIG_H_
#define _DEV_CONFIG_H_

#include <Arduino.h>
#include <stdint.h>
#include <stdio.h>

#include "config.h"

#define UBYTE   uint8_t
#define UWORD   uint16_t
#define UDOUBLE uint32_t

#define EPD_SCK_PIN   11
#define EPD_MOSI_PIN  12
#define EPD_CS_PIN    10
#define EPD_DC_PIN    9
#define EPD_RST_PIN   46
#define EPD_BUSY_PIN  3
#define EPD_PWR_PIN   -1

#define GPIO_PIN_SET   1
#define GPIO_PIN_RESET 0

#define DEV_Digital_Write(_pin, _value) digitalWrite(_pin, (_value == 0) ? LOW : HIGH)
#define DEV_Digital_Read(_pin) digitalRead(_pin)
#define DEV_Delay_ms(__xms) delay(__xms)

UBYTE DEV_Module_Init(void);
void GPIO_Mode(UWORD GPIO_Pin, UWORD Mode);

void DEV_SPI_WriteByte(UBYTE data);

void DEV_SPI_Write_nByte(const UBYTE *pData, UDOUBLE len);

UBYTE DEV_SPI_ReadByte();
void DEV_Module_Exit(void);

#endif
