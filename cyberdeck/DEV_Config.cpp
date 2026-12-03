// Waveshare team
#include "DEV_Config.h"
#include <SPI.h>

#if EPD_SPI_HW
static SPIClass     epdSPI(FSPI);
static SPISettings  epdCfg(EPD_SPI_HZ, MSBFIRST, SPI_MODE0);
#endif

void GPIO_Config(void)
{
    pinMode(EPD_BUSY_PIN, INPUT);
    pinMode(EPD_RST_PIN,  OUTPUT);
    pinMode(EPD_DC_PIN,   OUTPUT);
    pinMode(EPD_CS_PIN,   OUTPUT);

#if !EPD_SPI_HW

    pinMode(EPD_SCK_PIN,  OUTPUT);
    pinMode(EPD_MOSI_PIN, OUTPUT);
#endif

    digitalWrite(EPD_CS_PIN,  HIGH);
    digitalWrite(EPD_DC_PIN,  LOW);
    digitalWrite(EPD_RST_PIN, HIGH);
#if !EPD_SPI_HW
    digitalWrite(EPD_SCK_PIN, LOW);
#endif
}

void GPIO_Mode(UWORD GPIO_Pin, UWORD Mode)
{

    if (Mode == 0) {
        pinMode(GPIO_Pin, INPUT);
    } else {
        pinMode(GPIO_Pin, OUTPUT);
    }
}

UBYTE DEV_Module_Init(void)
{
    GPIO_Config();

#if EPD_SPI_HW
    epdSPI.begin(EPD_SCK_PIN, -1, EPD_MOSI_PIN, -1);
#endif

    return 0;
}

void DEV_SPI_WriteByte(UBYTE data)
{
#if EPD_SPI_HW
    epdSPI.beginTransaction(epdCfg);
    epdSPI.write(data);
    epdSPI.endTransaction();
#else
    for (int i = 0; i < 8; i++) {
        if ((data & 0x80) == 0) digitalWrite(EPD_MOSI_PIN, GPIO_PIN_RESET);
        else                    digitalWrite(EPD_MOSI_PIN, GPIO_PIN_SET);

        data <<= 1;
        digitalWrite(EPD_SCK_PIN, GPIO_PIN_SET);
        digitalWrite(EPD_SCK_PIN, GPIO_PIN_RESET);
    }
#endif
}

void DEV_SPI_Write_nByte(const UBYTE *pData, UDOUBLE len)
{
    if (!pData || len == 0) return;

    digitalWrite(EPD_CS_PIN, LOW);

#if EPD_SPI_HW

    epdSPI.beginTransaction(epdCfg);
    epdSPI.writeBytes(pData, (uint32_t)len);
    epdSPI.endTransaction();
#else
    for (UDOUBLE i = 0; i < len; i++) {
        UBYTE d = pData[i];
        for (int b = 0; b < 8; b++) {
            if ((d & 0x80) == 0) digitalWrite(EPD_MOSI_PIN, GPIO_PIN_RESET);
            else                 digitalWrite(EPD_MOSI_PIN, GPIO_PIN_SET);
            d <<= 1;
            digitalWrite(EPD_SCK_PIN, GPIO_PIN_SET);
            digitalWrite(EPD_SCK_PIN, GPIO_PIN_RESET);
        }
    }
#endif

    digitalWrite(EPD_CS_PIN, HIGH);
}

UBYTE DEV_SPI_ReadByte()
{
    UBYTE j = 0xff;
    GPIO_Mode(EPD_MOSI_PIN, 0);
    digitalWrite(EPD_CS_PIN, LOW);

    for (int i = 0; i < 8; i++)
    {
        j = j << 1;
        if (digitalRead(EPD_MOSI_PIN)) j = j | 0x01;
        else                           j = j & 0xfe;

        digitalWrite(EPD_SCK_PIN, HIGH);
        digitalWrite(EPD_SCK_PIN, LOW);
    }

    digitalWrite(EPD_CS_PIN, HIGH);
    GPIO_Mode(EPD_MOSI_PIN, 1);
    return j;
}

void DEV_Module_Exit(void)
{
    digitalWrite(EPD_RST_PIN, LOW);
    digitalWrite(EPD_CS_PIN, HIGH);
}

