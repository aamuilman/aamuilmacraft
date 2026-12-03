/*
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documnetation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to  whom the Software is
# furished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS OR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
# THE SOFTWARE.
#
******************************************************************************/
#include "EPD_3in97.h"
#include "Debug.h"
#include <time.h>
#include <esp_task_wdt.h>

static void epdFeedWdt(void)
{
    if (esp_task_wdt_status(xTaskGetCurrentTaskHandle()) == ESP_OK) {
        esp_task_wdt_reset();
    }
}

static void EPD_3IN97_Reset(void)
{
    DEV_Digital_Write(EPD_RST_PIN, 1);
    DEV_Delay_ms(20);
    DEV_Digital_Write(EPD_RST_PIN, 0);
    DEV_Delay_ms(2);
    DEV_Digital_Write(EPD_RST_PIN, 1);
    DEV_Delay_ms(20);
}

static void EPD_3IN97_SendCommand(UBYTE Reg)
{
    DEV_Digital_Write(EPD_DC_PIN, 0);
    DEV_Digital_Write(EPD_CS_PIN, 0);
    DEV_SPI_WriteByte(Reg);
    DEV_Digital_Write(EPD_CS_PIN, 1);
}

static void EPD_3IN97_SendData(UBYTE Data)
{
    DEV_Digital_Write(EPD_DC_PIN, 1);
    DEV_Digital_Write(EPD_CS_PIN, 0);
    DEV_SPI_WriteByte(Data);
    DEV_Digital_Write(EPD_CS_PIN, 1);
}

static uint32_t s_bulkUs = 0;

static void EPD_3IN97_SendDataBulk(const UBYTE *pData, UDOUBLE len)
{
    if (!pData || len == 0) return;
    DEV_Digital_Write(EPD_DC_PIN, 1);
    const uint32_t t0 = micros();
    DEV_SPI_Write_nByte(pData, len);
    s_bulkUs = micros() - t0;
}

uint32_t EPD_3IN97_LastBulkUs(void) { return s_bulkUs; }

enum EpdWaitPhase : uint8_t {
    EPD_WAIT_IDLE = 0,
    EPD_WAIT_ASSERT,
    EPD_WAIT_RELEASE
};

static EpdWaitPhase s_waitPhase = EPD_WAIT_IDLE;
static uint32_t     s_waitStart = 0;
static uint32_t     s_busyMs    = 0;
static bool         s_busyTimeout = false;

static uint32_t     s_timeouts = 0;

static void EPD_3IN97_BeginWait(void)
{
    s_waitPhase   = EPD_WAIT_ASSERT;
    s_waitStart   = millis();
    s_busyTimeout = false;
}

int EPD_3IN97_UpdatePoll(void)
{
    if (s_waitPhase == EPD_WAIT_IDLE) return 0;

    const uint32_t el = millis() - s_waitStart;
    if (el > EPD_UPDATE_TIMEOUT_MS) {
        s_waitPhase   = EPD_WAIT_IDLE;
        s_busyTimeout = true;
        s_timeouts++;
        return -1;
    }

    if (s_waitPhase == EPD_WAIT_ASSERT) {
        if (DEV_Digital_Read(EPD_BUSY_PIN) != 0) {
            s_waitPhase = EPD_WAIT_RELEASE;
        } else if (el > EPD_BUSY_ASSERT_TIMEOUT_MS) {

            s_waitPhase = EPD_WAIT_IDLE;
            s_busyMs    = el;
            return 0;
        }
        return 1;
    }

    if (DEV_Digital_Read(EPD_BUSY_PIN) == 0) {
        s_waitPhase = EPD_WAIT_IDLE;
        s_busyMs    = el;
        return 0;
    }
    return 1;
}

static void (*s_waitHook)(void) = nullptr;
void EPD_3IN97_SetWaitHook(void (*fn)(void)) { s_waitHook = fn; }

void EPD_3IN97_UpdateWait(void)
{
    while (EPD_3IN97_UpdatePoll() == 1) {

        epdFeedWdt();
        if (s_waitHook) s_waitHook();
        DEV_Delay_ms(EPD_BUSY_POLL_MS);
    }
}

int  EPD_3IN97_UpdateBusy(void)      { return s_waitPhase != EPD_WAIT_IDLE; }

static void EPD_3IN97_ReadBusy(void)
{
    EPD_3IN97_BeginWait();
    EPD_3IN97_UpdateWait();
}

uint32_t EPD_3IN97_LastBusyMs(void)   { return s_busyMs; }
bool     EPD_3IN97_BusyTimedOut(void) { return s_busyTimeout; }
uint32_t EPD_3IN97_TimeoutCount(void) { return s_timeouts; }

static void EPD_3IN97_Activate(UBYTE mode)
{
    EPD_3IN97_SendCommand(0x22);
    EPD_3IN97_SendData(mode);
    EPD_3IN97_SendCommand(0x20);
    EPD_3IN97_BeginWait();
}

static void EPD_3IN97_TurnOnDisplay(void)
{
    EPD_3IN97_Activate(0xF7);
    EPD_3IN97_UpdateWait();
}

static void EPD_3IN97_TurnOnDisplay_Fast(void)
{
    EPD_3IN97_Activate(0xD7);
    EPD_3IN97_UpdateWait();
}

static void EPD_3IN97_TurnOnDisplay_4GRAY(void)
{
    EPD_3IN97_Activate(0xD7);
    EPD_3IN97_UpdateWait();
}

static void EPD_3IN97_TurnOnDisplay_Part(void)
{
    EPD_3IN97_Activate(0xFF);
    EPD_3IN97_UpdateWait();
}

void EPD_3IN97_Init(void)
{
    EPD_3IN97_Reset();

    EPD_3IN97_ReadBusy();
    EPD_3IN97_SendCommand(0x12);
    EPD_3IN97_ReadBusy();

    EPD_3IN97_SendCommand(0x18);
    EPD_3IN97_SendData(0x80);

    EPD_3IN97_SendCommand(0x0C);
	EPD_3IN97_SendData(0xAE);
	EPD_3IN97_SendData(0xC7);
	EPD_3IN97_SendData(0xC3);
	EPD_3IN97_SendData(0xC0);
	EPD_3IN97_SendData(0x80);

    EPD_3IN97_SendCommand(0x01);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)%256);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)/256);
    EPD_3IN97_SendData(0x02);

    EPD_3IN97_SendCommand(0x3C);
    EPD_3IN97_SendData(0x01);

    EPD_3IN97_SendCommand(0x11);
	EPD_3IN97_SendData(0x01);

	EPD_3IN97_SendCommand(0x44);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData((EPD_3IN97_WIDTH-1)%256);
	EPD_3IN97_SendData((EPD_3IN97_WIDTH-1)/256);

	EPD_3IN97_SendCommand(0x45);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)%256);
	EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)/256);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);

    EPD_3IN97_SendCommand(0x4E);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendCommand(0x4F);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);
    EPD_3IN97_ReadBusy();

}

static void EPD_3IN97_SetFullWindow(void)
{
    EPD_3IN97_SendCommand(0x44);
    EPD_3IN97_SendData(0x00);
    EPD_3IN97_SendData(0x00);
    EPD_3IN97_SendData((EPD_3IN97_WIDTH-1)%256);
    EPD_3IN97_SendData((EPD_3IN97_WIDTH-1)/256);

    EPD_3IN97_SendCommand(0x45);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)%256);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)/256);
    EPD_3IN97_SendData(0x00);
    EPD_3IN97_SendData(0x00);

    EPD_3IN97_SendCommand(0x4E);
    EPD_3IN97_SendData(0x00);
    EPD_3IN97_SendData(0x00);

    EPD_3IN97_SendCommand(0x4F);
    EPD_3IN97_SendData(0x00);
    EPD_3IN97_SendData(0x00);
}

void EPD_3IN97_Init_Partial(void)
{
    EPD_3IN97_SendCommand(0x18);
    EPD_3IN97_SendData(0x80);

    EPD_3IN97_SendCommand(0x01);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)%256);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)/256);
    EPD_3IN97_SendData(0x02);

    EPD_3IN97_SendCommand(0x3C);
    EPD_3IN97_SendData(0x80);

    EPD_3IN97_SendCommand(0x11);
    EPD_3IN97_SendData(0x01);

    EPD_3IN97_SetFullWindow();
}

void EPD_3IN97_Init_Base(void)
{
    EPD_3IN97_SendCommand(0x18);
    EPD_3IN97_SendData(0x80);

    EPD_3IN97_SendCommand(0x01);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)%256);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)/256);
    EPD_3IN97_SendData(0x02);

    EPD_3IN97_SendCommand(0x3C);
    EPD_3IN97_SendData(0x01);

    EPD_3IN97_SendCommand(0x11);
    EPD_3IN97_SendData(0x01);

    EPD_3IN97_SetFullWindow();
}

void EPD_3IN97_Init_Fast(void)
{
	EPD_3IN97_Reset();

	EPD_3IN97_ReadBusy();
	EPD_3IN97_SendCommand(0x12);
	EPD_3IN97_ReadBusy();

	EPD_3IN97_SendCommand(0x0C);
	EPD_3IN97_SendData(0xAE);
	EPD_3IN97_SendData(0xC7);
	EPD_3IN97_SendData(0xC3);
	EPD_3IN97_SendData(0xC0);
	EPD_3IN97_SendData(0x80);

	EPD_3IN97_SendCommand(0x01);
	EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)%256);
	EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)/256);
	EPD_3IN97_SendData(0x02);

	EPD_3IN97_SendCommand(0x11);
	EPD_3IN97_SendData(0x01);

	EPD_3IN97_SendCommand(0x44);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData((EPD_3IN97_WIDTH-1)%256);
	EPD_3IN97_SendData((EPD_3IN97_WIDTH-1)/256);

	EPD_3IN97_SendCommand(0x45);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)%256);
	EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)/256);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);

	EPD_3IN97_SendCommand(0x4E);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendCommand(0x4F);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);
    EPD_3IN97_ReadBusy();

	EPD_3IN97_SendCommand(0x3C);
	EPD_3IN97_SendData(0x01);

	EPD_3IN97_SendCommand(0x18);
	EPD_3IN97_SendData(0x80);

	EPD_3IN97_SendCommand(0x1A);
	EPD_3IN97_SendData(0x6A);

}

void EPD_3IN97_Init_4GRAY(void)
{
	EPD_3IN97_Reset();

	EPD_3IN97_ReadBusy();
	EPD_3IN97_SendCommand(0x12);
	EPD_3IN97_ReadBusy();

	EPD_3IN97_SendCommand(0x0C);
	EPD_3IN97_SendData(0xAE);
	EPD_3IN97_SendData(0xC7);
	EPD_3IN97_SendData(0xC3);
	EPD_3IN97_SendData(0xC0);
	EPD_3IN97_SendData(0x80);

	EPD_3IN97_SendCommand(0x01);
	EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)%256);
	EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)/256);
	EPD_3IN97_SendData(0x02);

	EPD_3IN97_SendCommand(0x11);
	EPD_3IN97_SendData(0x01);

	EPD_3IN97_SendCommand(0x44);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData((EPD_3IN97_WIDTH-1)%256);
	EPD_3IN97_SendData((EPD_3IN97_WIDTH-1)/256);

	EPD_3IN97_SendCommand(0x45);
    EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)%256);
	EPD_3IN97_SendData((EPD_3IN97_HEIGHT-1)/256);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);

	EPD_3IN97_SendCommand(0x4E);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendCommand(0x4F);
	EPD_3IN97_SendData(0x00);
	EPD_3IN97_SendData(0x00);
    EPD_3IN97_ReadBusy();

	EPD_3IN97_SendCommand(0x3C);
	EPD_3IN97_SendData(0x01);

	EPD_3IN97_SendCommand(0x18);
	EPD_3IN97_SendData(0x80);

	EPD_3IN97_SendCommand(0x1A);
	EPD_3IN97_SendData(0x5A);

}

void EPD_3IN97_Clear(void)
{
    UWORD Width, Height;
    Width = (EPD_3IN97_WIDTH % 8 == 0)? (EPD_3IN97_WIDTH / 8 ): (EPD_3IN97_WIDTH / 8 + 1);
    Height = EPD_3IN97_HEIGHT;

    EPD_3IN97_SendCommand(0x24);
    for (UWORD j = 0; j < Height; j++) {
        for (UWORD i = 0; i < Width; i++) {
            EPD_3IN97_SendData(0XFF);
        }
        DEV_Delay_ms(1);
    }
    EPD_3IN97_SendCommand(0x26);
    for (UWORD j = 0; j < Height; j++) {
        for (UWORD i = 0; i < Width; i++) {
            EPD_3IN97_SendData(0XFF);
        }
        DEV_Delay_ms(1);
    }
    EPD_3IN97_TurnOnDisplay();
}

void EPD_3IN97_Clear_Black(void)
{
    UWORD Width, Height;
    Width = (EPD_3IN97_WIDTH % 8 == 0)? (EPD_3IN97_WIDTH / 8 ): (EPD_3IN97_WIDTH / 8 + 1);
    Height = EPD_3IN97_HEIGHT;

    EPD_3IN97_SendCommand(0x24);
    for (UWORD j = 0; j < Height; j++) {
        for (UWORD i = 0; i < Width; i++) {
            EPD_3IN97_SendData(0X00);
        }
        DEV_Delay_ms(1);
    }
    EPD_3IN97_SendCommand(0x26);
    for (UWORD j = 0; j < Height; j++) {
        for (UWORD i = 0; i < Width; i++) {
            EPD_3IN97_SendData(0X00);
        }
        DEV_Delay_ms(1);
    }
    EPD_3IN97_TurnOnDisplay();
}

void EPD_3IN97_Display(const UBYTE *Image)
{
    UWORD Width, Height;
    Width = (EPD_3IN97_WIDTH % 8 == 0)? (EPD_3IN97_WIDTH / 8 ): (EPD_3IN97_WIDTH / 8 + 1);
    Height = EPD_3IN97_HEIGHT;

    EPD_3IN97_SendCommand(0x24);
    for (UWORD j = 0; j < Height; j++) {
        for (UWORD i = 0; i < Width; i++) {
            EPD_3IN97_SendData(Image[i + j * Width]);
        }
        DEV_Delay_ms(1);
    }
    EPD_3IN97_TurnOnDisplay();
}

void EPD_3IN97_UpdateStart_Full(const UBYTE *Image)
{
    if (!Image) return;
    const UDOUBLE len = (UDOUBLE)EPD_3IN97_HEIGHT * (EPD_3IN97_WIDTH / 8);

    EPD_3IN97_SendCommand(0x24);
    EPD_3IN97_SendDataBulk(Image, len);

    EPD_3IN97_SendCommand(0x26);
    EPD_3IN97_SendDataBulk(Image, len);

    EPD_3IN97_Activate(0xF7);
}

void EPD_3IN97_Display_Base(const UBYTE *Image)
{
    EPD_3IN97_UpdateStart_Full(Image);
    EPD_3IN97_UpdateWait();
}

void EPD_3IN97_UpdateStart_Partial(const UBYTE *prev, const UBYTE *next)
{
    if (!prev || !next) return;
    const UDOUBLE len = (UDOUBLE)EPD_3IN97_HEIGHT * (EPD_3IN97_WIDTH / 8);

    EPD_3IN97_UpdateWait();

    EPD_3IN97_SendCommand(0x26);
    EPD_3IN97_SendDataBulk(prev, len);

    EPD_3IN97_SetFullWindow();

    EPD_3IN97_SendCommand(0x24);
    EPD_3IN97_SendDataBulk(next, len);

    EPD_3IN97_Activate(0xFF);
}

void EPD_3IN97_Display_Partial_Both(const UBYTE *prev, const UBYTE *next)
{
    EPD_3IN97_UpdateStart_Partial(prev, next);
    EPD_3IN97_UpdateWait();
}

void EPD_3IN97_Display_Fast(const UBYTE *Image)
{
    UWORD Width, Height;
    Width = (EPD_3IN97_WIDTH % 8 == 0)? (EPD_3IN97_WIDTH / 8 ): (EPD_3IN97_WIDTH / 8 + 1);
    Height = EPD_3IN97_HEIGHT;

    EPD_3IN97_SendCommand(0x24);
    for (UWORD j = 0; j < Height; j++) {
        for (UWORD i = 0; i < Width; i++) {
            EPD_3IN97_SendData(Image[i + j * Width]);
        }
        DEV_Delay_ms(1);
    }
    EPD_3IN97_TurnOnDisplay_Fast();
}

void EPD_3IN97_Display_Fast_Base(const UBYTE *Image)
{
    UWORD Width, Height;
    Width = (EPD_3IN97_WIDTH % 8 == 0)? (EPD_3IN97_WIDTH / 8 ): (EPD_3IN97_WIDTH / 8 + 1);
    Height = EPD_3IN97_HEIGHT;

    EPD_3IN97_SendCommand(0x24);
    for (UWORD j = 0; j < Height; j++) {
        for (UWORD i = 0; i < Width; i++) {
            EPD_3IN97_SendData(Image[i + j * Width]);
        }
        DEV_Delay_ms(1);
    }

    EPD_3IN97_SendCommand(0x26);
    for (UWORD j = 0; j < Height; j++) {
        for (UWORD i = 0; i < Width; i++) {
            EPD_3IN97_SendData(Image[i + j * Width]);
        }
        DEV_Delay_ms(1);
    }
    EPD_3IN97_TurnOnDisplay_Fast();
}

void EPD_3IN97_V2_Display_Window(const UBYTE *Image, UWORD xstart, UWORD ystart, UWORD image_width, UWORD image_heigh)
{
	unsigned long i, j;
	UWORD Width, Height;
	Width = (EPD_3IN97_WIDTH % 8 == 0)? (EPD_3IN97_WIDTH / 8 ): (EPD_3IN97_WIDTH / 8 + 1);
	Height = EPD_3IN97_HEIGHT;

	EPD_3IN97_SendCommand(0x24);
	for(i=0; i<Height; i++) {
		for(j=0; j<Width; j++) {
			if(i<image_heigh+ystart && i>=ystart && j<(image_width+xstart)/8 && j>=xstart/8) {
				EPD_3IN97_SendData(Image[(j-xstart/8) + (image_width/8*(i-ystart))]);
			}
			else {
				EPD_3IN97_SendData(0xff);
			}
		}
        DEV_Delay_ms(1);
	}
	EPD_3IN97_TurnOnDisplay();
}

void EPD_3IN97_V2_Display_Window_Base(const UBYTE *Image, UWORD xstart, UWORD ystart, UWORD image_width, UWORD image_heigh)
{
	unsigned long i, j;
	UWORD Width, Height;
	Width = (EPD_3IN97_WIDTH % 8 == 0)? (EPD_3IN97_WIDTH / 8 ): (EPD_3IN97_WIDTH / 8 + 1);
	Height = EPD_3IN97_HEIGHT;

	EPD_3IN97_SendCommand(0x24);
	for(i=0; i<Height; i++) {
		for(j=0; j<Width; j++) {
			if(i<image_heigh+ystart && i>=ystart && j<(image_width+xstart)/8 && j>=xstart/8) {
				EPD_3IN97_SendData(Image[(j-xstart/8) + (image_width/8*(i-ystart))]);
			}
			else {
				EPD_3IN97_SendData(0xff);
			}
		}
        DEV_Delay_ms(1);
	}

    EPD_3IN97_SendCommand(0x26);
	for(i=0; i<Height; i++) {
		for(j=0; j<Width; j++) {
			if(i<image_heigh+ystart && i>=ystart && j<(image_width+xstart)/8 && j>=xstart/8) {
				EPD_3IN97_SendData(Image[(j-xstart/8) + (image_width/8*(i-ystart))]);
			}
			else {
				EPD_3IN97_SendData(0xff);
			}
		}
        DEV_Delay_ms(1);
	}
	EPD_3IN97_TurnOnDisplay();
}

void EPD_3IN97_Display_Partial(const UBYTE *Image, UWORD Xstart, UWORD Ystart, UWORD Xend, UWORD Yend)
{
	if((Xstart % 8 + Xend % 8 == 8 && Xstart % 8 > Xend % 8) || Xstart % 8 + Xend % 8 == 0 || (Xend - Xstart)%8 == 0)
    {
        Xstart = Xstart / 8 ;
        Xend = Xend / 8;
    }
    else
    {
        Xstart = Xstart / 8 ;
        Xend = Xend % 8 == 0 ? Xend / 8 : Xend / 8 + 1;
    }

    UWORD i, Width;
	Width = Xend -  Xstart;
	UDOUBLE IMAGE_COUNTER = Width * (Yend-Ystart);

    Xend -= 1;
	Yend -= 1;

    EPD_3IN97_Reset();

    EPD_3IN97_SendCommand(0x18);
    EPD_3IN97_SendData(0x80);

    EPD_3IN97_SendCommand(0x3C);
    EPD_3IN97_SendData(0x80);

	EPD_3IN97_SendCommand(0x44);
    EPD_3IN97_SendData((Xstart*8) & 0xFF);
    EPD_3IN97_SendData(((Xstart*8) >> 8) & 0xFF);
    EPD_3IN97_SendData((Xend*8) & 0xFF);
    EPD_3IN97_SendData(((Xend*8) >> 8) & 0xFF);

    EPD_3IN97_SendCommand(0x45);
    EPD_3IN97_SendData(Ystart & 0xFF);
    EPD_3IN97_SendData((Ystart >> 8) & 0xFF);
    EPD_3IN97_SendData(Yend & 0xFF);
    EPD_3IN97_SendData((Yend >> 8) & 0xFF);

    EPD_3IN97_SendCommand(0x4E);
    EPD_3IN97_SendData((Xstart*8) & 0xFF);
    EPD_3IN97_SendData(((Xstart*8) >> 8) & 0xFF);

    EPD_3IN97_SendCommand(0x4F);
    EPD_3IN97_SendData(Ystart & 0xFF);
    EPD_3IN97_SendData((Ystart >> 8) & 0xFF);

	EPD_3IN97_SendCommand(0x24);
    for (i = 0; i < IMAGE_COUNTER; i++) {
	    EPD_3IN97_SendData(Image[i]);
	}

	EPD_3IN97_TurnOnDisplay_Part();
}

void EPD_3IN97_Display_4Gray(const UBYTE *Image)
{
    UDOUBLE i,j,k;
    UBYTE temp1,temp2,temp3;
    UWORD Width, Height;
    Width = (EPD_3IN97_WIDTH % 8 == 0)? (EPD_3IN97_WIDTH / 8 ): (EPD_3IN97_WIDTH / 8 + 1);
    Height = EPD_3IN97_HEIGHT;
    UDOUBLE IMAGE_COUNTER = Width * Height;

    EPD_3IN97_SendCommand(0x24);
    for(i=0; i<IMAGE_COUNTER; i++) {
        temp3=0;
        for(j=0; j<2; j++) {
            temp1 = Image[i*2+j];
            for(k=0; k<2; k++) {
                temp2 = temp1&0xC0;
                if(temp2 == 0xC0)
                    temp3 |= 0x00;
                else if(temp2 == 0x00)
                    temp3 |= 0x01;
                else if(temp2 == 0x80)
                    temp3 |= 0x01;
                else
                    temp3 |= 0x00;
                temp3 <<= 1;

                temp1 <<= 2;
                temp2 = temp1&0xC0 ;
                if(temp2 == 0xC0)
                    temp3 |= 0x00;
                else if(temp2 == 0x00)
                    temp3 |= 0x01;
                else if(temp2 == 0x80)
                    temp3 |= 0x01;
                else
                    temp3 |= 0x00;
                if(j!=1 || k!=1)
                    temp3 <<= 1;

                temp1 <<= 2;
            }
        }
        EPD_3IN97_SendData(temp3);

    }
    DEV_Delay_ms(1);
    EPD_3IN97_SendCommand(0x26);
    for(i=0; i<IMAGE_COUNTER; i++) {
        temp3=0;
        for(j=0; j<2; j++) {
            temp1 = Image[i*2+j];
            for(k=0; k<2; k++) {
                temp2 = temp1&0xC0 ;
                if(temp2 == 0xC0)
                    temp3 |= 0x00;
                else if(temp2 == 0x00)
                    temp3 |= 0x01;
                else if(temp2 == 0x80)
                    temp3 |= 0x00;
                else
                    temp3 |= 0x01;
                temp3 <<= 1;

                temp1 <<= 2;
                temp2 = temp1&0xC0 ;
                if(temp2 == 0xC0)
                    temp3 |= 0x00;
                else if(temp2 == 0x00)
                    temp3 |= 0x01;
                else if(temp2 == 0x80)
                    temp3 |= 0x00;
                else
                    temp3 |= 0x01;
                if(j!=1 || k!=1)
                    temp3 <<= 1;

                temp1 <<= 2;
            }
        }
        EPD_3IN97_SendData(temp3);

    }
    EPD_3IN97_TurnOnDisplay_4GRAY();
}

void EPD_3IN97_WritePicture_4Gray(const UBYTE *Image)
{
    UDOUBLE i,j,k,o;
    UBYTE temp1,temp2,temp3;
    UWORD Width, Height;
	Width = (EPD_3IN97_WIDTH % 8 == 0)? (EPD_3IN97_WIDTH / 8 ): (EPD_3IN97_WIDTH / 8 + 1);
	Height = EPD_3IN97_HEIGHT;

    EPD_3IN97_SendCommand(0x24);
    for(i=0; i<Height; i++) {
        for(o=0; o<Width; o++) {
            if((o < Width/4)&&(i < Height/2))
            {
                temp3=0;
                for(j=0; j<2; j++) {
                    temp1 = Image[(i*Width/4+o)*2+j];
                    for(k=0; k<2; k++) {
                        temp2 = temp1&0xC0;
                        if(temp2 == 0xC0)
                            temp3 |= 0x00;
                        else if(temp2 == 0x00)
                            temp3 |= 0x01;
                        else if(temp2 == 0x80)
                            temp3 |= 0x01;
                        else
                            temp3 |= 0x00;
                        temp3 <<= 1;

                        temp1 <<= 2;
                        temp2 = temp1&0xC0 ;
                        if(temp2 == 0xC0)
                            temp3 |= 0x00;
                        else if(temp2 == 0x00)
                            temp3 |= 0x01;
                        else if(temp2 == 0x80)
                            temp3 |= 0x01;
                        else
                            temp3 |= 0x00;
                        if(j!=1 || k!=1)
                            temp3 <<= 1;

                        temp1 <<= 2;
                    }

                }
                EPD_3IN97_SendData(temp3);

            }
            else
            {
                EPD_3IN97_SendData(0x00);
            }
        }
    }

    DEV_Delay_ms(1);
    EPD_3IN97_SendCommand(0x26);
    for(i=0; i<Height; i++) {
        for(o=0; o<Width; o++) {
            if((o < Width/4)&&(i < Height/2))
            {
                for(j=0; j<2; j++) {
                    temp1 = Image[(i*Width/4+o)*2+j];
                    for(k=0; k<2; k++) {
                        temp2 = temp1&0xC0 ;
                        if(temp2 == 0xC0)
                            temp3 |= 0x00;
                        else if(temp2 == 0x00)
                            temp3 |= 0x01;
                        else if(temp2 == 0x80)
                            temp3 |= 0x00;
                        else
                            temp3 |= 0x01;
                        temp3 <<= 1;

                        temp1 <<= 2;
                        temp2 = temp1&0xC0 ;
                        if(temp2 == 0xC0)
                            temp3 |= 0x00;
                        else if(temp2 == 0x00)
                            temp3 |= 0x01;
                        else if(temp2 == 0x80)
                            temp3 |= 0x00;
                        else
                            temp3 |= 0x01;
                        if(j!=1 || k!=1)
                            temp3 <<= 1;

                        temp1 <<= 2;
                    }
                }
                EPD_3IN97_SendData(temp3);

            }
            else
            {
                EPD_3IN97_SendData(0x00);
            }
        }
    }
    EPD_3IN97_TurnOnDisplay_4GRAY();
}

void EPD_3IN97_Sleep(void)
{
    EPD_3IN97_SendCommand(0x10);
    EPD_3IN97_SendData(0x01);
    DEV_Delay_ms(100);
}

