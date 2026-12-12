#ifndef __OLED_H__
#define __OLED_H__

#include "stm32f1xx_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 0.96 寸 128x64 单色 OLED，兼容 SSD1306/SSD1315/NFP1315 控制器 */
#define OLED_WIDTH   128U
#define OLED_HEIGHT  64U

/* 默认 7 位 I2C 地址；部分模块为 0x3D，OLED_Init() 会自动探测 */
#define OLED_I2C_ADDR_DEFAULT  0x3CU

/* OLED_Init() 失败原因，便于用 LED 闪烁次数做无调试器诊断 */
#define OLED_INIT_ERR_NONE        0U
#define OLED_INIT_ERR_NO_DEVICE   1U
#define OLED_INIT_ERR_COMMAND     2U
#define OLED_INIT_ERR_REFRESH     3U
#define OLED_INIT_ERR_DISPLAY_ON  4U

typedef enum
{
    OLED_COLOR_BLACK = 0U,
    OLED_COLOR_WHITE = 1U
} OLED_Color_TypeDef;

/* 初始化：自动探测 0x3C / 0x3D，使用片内显存 */
HAL_StatusTypeDef OLED_Init(void);
HAL_StatusTypeDef OLED_InitEx(uint8_t address7);
uint8_t OLED_GetAddress(void);
uint8_t OLED_GetInitError(void);

/* 显示控制 */
HAL_StatusTypeDef OLED_DisplayOn(void);
HAL_StatusTypeDef OLED_DisplayOff(void);
HAL_StatusTypeDef OLED_Invert(uint8_t invert);
HAL_StatusTypeDef OLED_SetBrightness(uint8_t brightness);
void OLED_Clear(void);
void OLED_Fill(uint8_t fill);
HAL_StatusTypeDef OLED_Refresh(void);

/* 绘图接口：坐标原点在左上角，x 向右，y 向下 */
void OLED_DrawPixel(uint8_t x, uint8_t y, OLED_Color_TypeDef color);
void OLED_FillRect(uint8_t x, uint8_t y, uint8_t width, uint8_t height, OLED_Color_TypeDef color);
void OLED_ClearRect(uint8_t x, uint8_t y, uint8_t width, uint8_t height);
void OLED_DrawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, OLED_Color_TypeDef color);
void OLED_DrawRect(uint8_t x, uint8_t y, uint8_t width, uint8_t height, OLED_Color_TypeDef color);
void OLED_DrawCircle(int16_t cx, int16_t cy, int16_t r, OLED_Color_TypeDef color);

/* 位图数据为页格式：每字节 8 个纵向像素，低位在上 */
void OLED_DrawBitmap(uint8_t x, uint8_t y, uint8_t width, uint8_t height, const uint8_t *bitmap);

/* 文本接口：size 为放大倍数(1~4)，字符点阵为 5x7，字符间距 1 点 */
void OLED_ShowChar(uint8_t x, uint8_t y, char ch, uint8_t size, OLED_Color_TypeDef color);
void OLED_ShowString(uint8_t x, uint8_t y, const char *str, uint8_t size, OLED_Color_TypeDef color);
void OLED_ShowNum(uint8_t x, uint8_t y, uint32_t num, uint8_t len, uint8_t size, OLED_Color_TypeDef color);
void OLED_ShowSignedNum(uint8_t x, uint8_t y, int32_t num, uint8_t len, uint8_t size, OLED_Color_TypeDef color);
void OLED_ShowHexNum(uint8_t x, uint8_t y, uint32_t num, uint8_t len, uint8_t size, OLED_Color_TypeDef color);

#ifdef __cplusplus
}
#endif

#endif /* __OLED_H__ */
