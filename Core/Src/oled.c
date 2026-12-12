/**
 * @file    oled.c
 * @brief   0.96 寸 128x64 OLED 驱动程序（SSD1306/SSD1315/NFP1315 兼容）
 *
 * 本驱动使用 GPIO 模拟 I2C（软件 I2C），不依赖 STM32 硬件 I2C 外设。
 * 层次结构：
 *   1. GPIO 模拟 I2C 时序：Start/Stop/写字节/读 ACK
 *   2. SSD1306 命令与显存刷新
 *   3. 图形绘制 API：点、线、矩形、圆、位图
 *   4. 文本显示 API：基于 5x7 ASCII 字库
 *
 * 绘图操作先写入片内显存，只有调用 OLED_Refresh() 才会把显存发送到屏幕。
 */
#include "oled.h"
#include <string.h>

/* PB6 -> SCL, PB7 -> SDA；由本驱动重新配置为开漏输出并启用内部上拉 */
#define OLED_I2C_SCL_PORT   GPIOB
#define OLED_I2C_SCL_PIN    GPIO_PIN_6
#define OLED_I2C_SDA_PORT   GPIOB
#define OLED_I2C_SDA_PIN    GPIO_PIN_7

#define OLED_SCL_HIGH()     HAL_GPIO_WritePin(OLED_I2C_SCL_PORT, OLED_I2C_SCL_PIN, GPIO_PIN_SET)
#define OLED_SCL_LOW()      HAL_GPIO_WritePin(OLED_I2C_SCL_PORT, OLED_I2C_SCL_PIN, GPIO_PIN_RESET)
#define OLED_SDA_HIGH()     HAL_GPIO_WritePin(OLED_I2C_SDA_PORT, OLED_I2C_SDA_PIN, GPIO_PIN_SET)
#define OLED_SDA_LOW()      HAL_GPIO_WritePin(OLED_I2C_SDA_PORT, OLED_I2C_SDA_PIN, GPIO_PIN_RESET)
#define OLED_SDA_READ()     HAL_GPIO_ReadPin(OLED_I2C_SDA_PORT, OLED_I2C_SDA_PIN)

/* 当前探测到的 OLED 7 位 I2C 地址，初始化成功后为 0x3C 或 0x3D */
static uint8_t s_oled_address = OLED_I2C_ADDR_DEFAULT;

/* 最近一次OLED初始化失败阶段：0成功，1未找到设备，2命令失败，3刷新失败，4开显示失败 */
static uint8_t s_oled_init_error = OLED_INIT_ERR_NONE;

/* 片内显存：64 行分成 8 页，每页 128 字节，共 1024 字节。
   布局与 SSD1306 页地址模式一致：s_framebuffer[page][x] 的 bit(n)
   对应坐标 (x, page*8+n) 的像素。 */
static uint8_t s_framebuffer[OLED_HEIGHT / 8U][OLED_WIDTH];

/* NFP1315/SSD1315 垂直寻址刷新缓冲区：按“列 -> 页”顺序暂存 1024 字节 */
static uint8_t s_refresh_buffer[OLED_WIDTH * (OLED_HEIGHT / 8U)];

/* 5x7 ASCII 点阵，0x20 ~ 0x7E 共 95 个字符。
   每个字符 5 列，每列 1 字节；bit0 为最上面一行，bit7 为最下面一行。 */
static const uint8_t s_font5x7[95][5] =
{
    {0x00,0x00,0x00,0x00,0x00}, /* space */
    {0x00,0x00,0x5F,0x00,0x00}, /* ! */
    {0x00,0x07,0x00,0x07,0x00}, /* " */
    {0x14,0x7F,0x14,0x7F,0x14}, /* # */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* $ */
    {0x23,0x13,0x08,0x64,0x62}, /* % */
    {0x36,0x49,0x55,0x22,0x50}, /* & */
    {0x00,0x05,0x03,0x00,0x00}, /* ' */
    {0x00,0x1C,0x22,0x41,0x00}, /* ( */
    {0x00,0x41,0x22,0x1C,0x00}, /* ) */
    {0x14,0x08,0x3E,0x08,0x14}, /* * */
    {0x08,0x08,0x3E,0x08,0x08}, /* + */
    {0x00,0x50,0x30,0x00,0x00}, /* , */
    {0x08,0x08,0x08,0x08,0x08}, /* - */
    {0x00,0x60,0x60,0x00,0x00}, /* . */
    {0x20,0x10,0x08,0x04,0x02}, /* / */
    {0x3E,0x51,0x49,0x45,0x3E}, /* 0 */
    {0x00,0x42,0x7F,0x40,0x00}, /* 1 */
    {0x42,0x61,0x51,0x49,0x46}, /* 2 */
    {0x21,0x41,0x45,0x4B,0x31}, /* 3 */
    {0x18,0x14,0x12,0x7F,0x10}, /* 4 */
    {0x27,0x45,0x45,0x45,0x39}, /* 5 */
    {0x3C,0x4A,0x49,0x49,0x30}, /* 6 */
    {0x01,0x71,0x09,0x05,0x03}, /* 7 */
    {0x36,0x49,0x49,0x49,0x36}, /* 8 */
    {0x06,0x49,0x49,0x29,0x1E}, /* 9 */
    {0x00,0x36,0x36,0x00,0x00}, /* : */
    {0x00,0x56,0x36,0x00,0x00}, /* ; */
    {0x08,0x14,0x22,0x41,0x00}, /* < */
    {0x14,0x14,0x14,0x14,0x14}, /* = */
    {0x00,0x41,0x22,0x14,0x08}, /* > */
    {0x02,0x01,0x51,0x09,0x06}, /* ? */
    {0x32,0x49,0x79,0x41,0x3E}, /* @ */
    {0x7E,0x11,0x11,0x11,0x7E}, /* A */
    {0x7F,0x49,0x49,0x49,0x36}, /* B */
    {0x3E,0x41,0x41,0x41,0x22}, /* C */
    {0x7F,0x41,0x41,0x22,0x1C}, /* D */
    {0x7F,0x49,0x49,0x49,0x41}, /* E */
    {0x7F,0x09,0x09,0x09,0x01}, /* F */
    {0x3E,0x41,0x49,0x49,0x7A}, /* G */
    {0x7F,0x08,0x08,0x08,0x7F}, /* H */
    {0x00,0x41,0x7F,0x41,0x00}, /* I */
    {0x20,0x40,0x41,0x3F,0x01}, /* J */
    {0x7F,0x08,0x14,0x22,0x41}, /* K */
    {0x7F,0x40,0x40,0x40,0x40}, /* L */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* M */
    {0x7F,0x04,0x08,0x10,0x7F}, /* N */
    {0x3E,0x41,0x41,0x41,0x3E}, /* O */
    {0x7F,0x09,0x09,0x09,0x06}, /* P */
    {0x3E,0x41,0x51,0x21,0x5E}, /* Q */
    {0x7F,0x09,0x19,0x29,0x46}, /* R */
    {0x46,0x49,0x49,0x49,0x31}, /* S */
    {0x01,0x01,0x7F,0x01,0x01}, /* T */
    {0x3F,0x40,0x40,0x40,0x3F}, /* U */
    {0x1F,0x20,0x40,0x20,0x1F}, /* V */
    {0x3F,0x40,0x38,0x40,0x3F}, /* W */
    {0x63,0x14,0x08,0x14,0x63}, /* X */
    {0x07,0x08,0x70,0x08,0x07}, /* Y */
    {0x61,0x51,0x49,0x45,0x43}, /* Z */
    {0x00,0x7F,0x41,0x41,0x00}, /* [ */
    {0x02,0x04,0x08,0x10,0x20}, /* \ */
    {0x00,0x41,0x41,0x7F,0x00}, /* ] */
    {0x04,0x02,0x01,0x02,0x04}, /* ^ */
    {0x40,0x40,0x40,0x40,0x40}, /* _ */
    {0x00,0x01,0x02,0x04,0x00}, /* ` */
    {0x20,0x54,0x54,0x54,0x78}, /* a */
    {0x7F,0x48,0x44,0x44,0x38}, /* b */
    {0x38,0x44,0x44,0x44,0x20}, /* c */
    {0x38,0x44,0x44,0x48,0x7F}, /* d */
    {0x38,0x54,0x54,0x54,0x18}, /* e */
    {0x08,0x7E,0x09,0x01,0x02}, /* f */
    {0x0C,0x52,0x52,0x52,0x3E}, /* g */
    {0x7F,0x08,0x04,0x04,0x78}, /* h */
    {0x00,0x44,0x7D,0x40,0x00}, /* i */
    {0x20,0x40,0x44,0x3D,0x00}, /* j */
    {0x7F,0x10,0x28,0x44,0x00}, /* k */
    {0x00,0x41,0x7F,0x40,0x00}, /* l */
    {0x7C,0x04,0x18,0x04,0x78}, /* m */
    {0x7C,0x08,0x04,0x04,0x78}, /* n */
    {0x38,0x44,0x44,0x44,0x38}, /* o */
    {0x7C,0x14,0x14,0x14,0x08}, /* p */
    {0x08,0x14,0x14,0x18,0x7C}, /* q */
    {0x7C,0x08,0x04,0x04,0x08}, /* r */
    {0x48,0x54,0x54,0x54,0x20}, /* s */
    {0x04,0x3F,0x44,0x40,0x20}, /* t */
    {0x3C,0x40,0x40,0x20,0x7C}, /* u */
    {0x1C,0x20,0x40,0x20,0x1C}, /* v */
    {0x3C,0x40,0x30,0x40,0x3C}, /* w */
    {0x44,0x28,0x10,0x28,0x44}, /* x */
    {0x0C,0x50,0x50,0x50,0x3C}, /* y */
    {0x44,0x64,0x54,0x4C,0x44}, /* z */
    {0x00,0x08,0x36,0x41,0x00}, /* { */
    {0x00,0x00,0x7F,0x00,0x00}, /* | */
    {0x00,0x41,0x36,0x08,0x00}, /* } */
    {0x08,0x08,0x2A,0x1C,0x08}  /* ~ */
};

/**
 * @brief  微秒级延时
 * @param  us 延时的微秒数
 * @note   使用 Cortex-M3 的 DWT 周期计数器实现，比空循环更准确；
 *         第一次调用时使能 TRCENA 和 CYCCNT。
 */
static void OLED_DelayUs(uint16_t us)
{
    static uint8_t dwt_started = 0U;
    uint32_t ticks;
    uint32_t start;

    if (dwt_started == 0U)
    {
        CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
        DWT->CYCCNT = 0U;
        DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
        dwt_started = 1U;
    }

    /* SystemCoreClock 为 Hz，换算成 us 对应的 CPU 周期数 */
    ticks = (uint32_t)us * (SystemCoreClock / 1000000UL);
    start = DWT->CYCCNT;
    while ((DWT->CYCCNT - start) < ticks)
    {
    }
}

/**
 * @brief  初始化软件 I2C 使用的 GPIO
 * @note   PB6/PB7 配置为开漏输出 + 上拉，空闲时由外部/内部上拉拉高。
 *         如果上电时 SDA 被从机拉低，则补 9 个 SCL 时钟释放总线。
 */
static void OLED_I2C_InitPins(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpio.Pin = OLED_I2C_SCL_PIN | OLED_I2C_SDA_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);

    OLED_SCL_HIGH();
    OLED_SDA_HIGH();
    HAL_Delay(5U);

    /* 若 SDA 被从机拉低，补 9 个时钟释放总线 */
    if (OLED_SDA_READ() == GPIO_PIN_RESET)
    {
        uint8_t i;
        for (i = 0U; i < 9U; i++)
        {
            OLED_SCL_LOW();
            OLED_DelayUs(4U);
            OLED_SCL_HIGH();
            OLED_DelayUs(4U);
        }
        OLED_SDA_LOW();
        OLED_SCL_LOW();
        OLED_DelayUs(4U);
        OLED_SCL_HIGH();
        OLED_DelayUs(4U);
        OLED_SDA_HIGH();
    }
}

/**
 * @brief  产生 I2C 起始信号
 * @note   SCL 为高时把 SDA 从高拉低，随后拉低 SCL 准备发送第一个数据位。
 */
static void OLED_I2C_Start(void)
{
    OLED_SDA_HIGH();
    OLED_SCL_HIGH();
    OLED_DelayUs(5U);
    OLED_SDA_LOW();
    OLED_DelayUs(5U);
    OLED_SCL_LOW();
}

/**
 * @brief  产生 I2C 停止信号
 * @note   SCL 为高时把 SDA 从低释放为高，总线回到空闲状态。
 */
static void OLED_I2C_Stop(void)
{
    OLED_SDA_LOW();
    OLED_SCL_LOW();
    OLED_DelayUs(5U);
    OLED_SCL_HIGH();
    OLED_DelayUs(5U);
    OLED_SDA_HIGH();
    OLED_DelayUs(5U);
}

/**
 * @brief  通过软件 I2C 发送一个字节，并读取从机 ACK
 * @param  byte 待发送字节
 * @retval HAL_OK   从机应答（SDA 被拉低）
 * @retval HAL_ERROR 从机无应答（SDA 保持高）
 * @note   高位先发；第 9 个时钟用于读取 ACK。
 */
static HAL_StatusTypeDef OLED_I2C_WriteByte(uint8_t byte)
{
    uint8_t i;
    HAL_StatusTypeDef status;

    /* I2C 高位先发：取最高位到 SDA，再产生一个 SCL 上升沿。
       10us 低 + 10us 高，约 50kHz，兼容上拉较弱/线路较长的情况。 */
    for (i = 0U; i < 8U; i++)
    {
        OLED_SCL_LOW();
        if ((byte & 0x80U) != 0U)
        {
            OLED_SDA_HIGH();
        }
        else
        {
            OLED_SDA_LOW();
        }
        OLED_DelayUs(10U);
        OLED_SCL_HIGH();
        OLED_DelayUs(10U);
        byte <<= 1;
    }

    /* 8 位发送完成后释放 SDA，并产生第 9 个时钟读取 ACK */
    OLED_SCL_LOW();
    OLED_SDA_HIGH();
    OLED_DelayUs(10U);
    OLED_SCL_HIGH();
    OLED_DelayUs(10U);
    status = (OLED_SDA_READ() == GPIO_PIN_RESET) ? HAL_OK : HAL_ERROR;
    OLED_SCL_LOW();

    return status;
}

/**
 * @brief  探测指定 7 位 I2C 地址上是否有设备应答
 * @param  address7 7 位从机地址
 * @retval HAL_OK 有设备应答 / HAL_ERROR 无应答
 */
static HAL_StatusTypeDef OLED_I2C_Probe(uint8_t address7)
{
    HAL_StatusTypeDef status;

    OLED_I2C_Start();
    status = OLED_I2C_WriteByte((uint8_t)(address7 << 1));
    OLED_I2C_Stop();

    return status;
}

/**
 * @brief  向 OLED 发送一组 I2C 数据
 * @param  address7 7 位从机地址
 * @param  control  控制字节：0x00 表示后面是命令，0x40 表示后面是显示数据
 * @param  data     待发送数据缓冲区
 * @param  length   数据长度
 * @note   SSD1306 的 I2C 协议为：地址 + 控制字节 + 命令/数据字节流。
 */
static HAL_StatusTypeDef OLED_I2C_Transmit(uint8_t address7, uint8_t control,
                                           const uint8_t *data, uint16_t length)
{
    HAL_StatusTypeDef status;
    uint16_t i;

    OLED_I2C_Start();

    /* 7 位地址左移 1 位，最低位 0 表示写操作 */
    status = OLED_I2C_WriteByte((uint8_t)(address7 << 1));
    if (status == HAL_OK)
    {
        status = OLED_I2C_WriteByte(control);
    }

    for (i = 0U; (i < length) && (status == HAL_OK); i++)
    {
        status = OLED_I2C_WriteByte(data[i]);
    }

    OLED_I2C_Stop();

    return status;
}

/**
 * @brief  向 OLED 写入一条 SSD1306 控制命令
 * @param  command 命令字节
 * @note   命令使用控制字节 0x00 发送，和数据传输区分开。
 */
static HAL_StatusTypeDef OLED_WriteCommand(uint8_t command)
{
    if (s_oled_address == 0U)
    {
        return HAL_ERROR;
    }
    return OLED_I2C_Transmit(s_oled_address, 0x00U, &command, 1U);
}

/**
 * @brief  使用指定地址完成 SSD1306/SSD1315/NFP1315 兼容初始化序列
 * @param  address7 已探测成功的 7 位 I2C 地址
 * @note   依次设置多路复用、电荷泵、扫描方向、对比度等参数。
 *         显示开启命令 0xAF 只在显存刷新成功后发送，避免初始化失败时屏幕出现残影。
 */
static HAL_StatusTypeDef OLED_InitDevice(uint8_t address7)
{
    static const uint8_t init_commands[] =
    {
        0xAE,       /* display off */
        0xA8, 0x3F, /* multiplex ratio: 64 */
        0xD3, 0x00, /* display offset */
        0x40,       /* start line */
        0xA1,       /* segment remap */
        0xC8,       /* COM scan direction */
        0xDA, 0x12, /* COM pins hardware configuration */
        0x81, 0x7F, /* contrast: NFP1315/SSD1315 推荐值 */
        0xA4,       /* display follows GDDRAM */
        0xA6,       /* normal display */
        0xD5, 0x80, /* oscillator frequency / divide ratio */
        0x8D, 0x14, /* charge pump on */
        0x20, 0x01  /* vertical addressing mode，匹配 NFP1315 参考配置 */
    };

    s_oled_address = address7;
    OLED_Clear();

    if (OLED_I2C_Transmit(s_oled_address, 0x00U, init_commands,
                          (uint16_t)sizeof(init_commands)) != HAL_OK)
    {
        s_oled_init_error = OLED_INIT_ERR_COMMAND;
        return HAL_ERROR;
    }

    HAL_Delay(10U);

    if (OLED_Refresh() != HAL_OK)
    {
        s_oled_init_error = OLED_INIT_ERR_REFRESH;
        return HAL_ERROR;
    }

    if (OLED_DisplayOn() != HAL_OK)
    {
        s_oled_init_error = OLED_INIT_ERR_DISPLAY_ON;
        return HAL_ERROR;
    }

    s_oled_init_error = OLED_INIT_ERR_NONE;
    return HAL_OK;
}

/**
 * @brief  初始化 OLED（自动探测地址）
 * @retval HAL_OK 初始化成功；HAL_ERROR 未找到屏幕
 * @note   依次尝试 0x3C 和 0x3D 两个常见 SSD1306 地址。
 */
HAL_StatusTypeDef OLED_Init(void)
{
    static const uint8_t candidates[] = {0x3CU, 0x3DU};
    uint8_t i;

    s_oled_init_error = OLED_INIT_ERR_NONE;
    OLED_I2C_InitPins();
    HAL_Delay(100U);

    for (i = 0U; i < (uint8_t)sizeof(candidates); i++)
    {
        if (OLED_I2C_Probe(candidates[i]) == HAL_OK)
        {
            return OLED_InitDevice(candidates[i]);
        }
    }

    s_oled_init_error = OLED_INIT_ERR_NO_DEVICE;
    return HAL_ERROR;
}

/**
 * @brief  使用指定 I2C 地址初始化 OLED
 * @param  address7 7 位从机地址，通常为 0x3C 或 0x3D
 * @note   当自动探测失败或已知模块地址时，可使用此接口强制指定地址。
 */
HAL_StatusTypeDef OLED_InitEx(uint8_t address7)
{
    if ((address7 == 0U) || (address7 > 0x7FU))
    {
        s_oled_init_error = OLED_INIT_ERR_NO_DEVICE;
        return HAL_ERROR;
    }

    s_oled_init_error = OLED_INIT_ERR_NONE;
    OLED_I2C_InitPins();
    HAL_Delay(100U);

    if (OLED_I2C_Probe(address7) != HAL_OK)
    {
        s_oled_init_error = OLED_INIT_ERR_NO_DEVICE;
        return HAL_ERROR;
    }

    return OLED_InitDevice(address7);
}

/**
 * @brief  获取当前使用的 OLED 7 位 I2C 地址
 * @retval 7 位 I2C 地址
 */
uint8_t OLED_GetAddress(void)
{
    return s_oled_address;
}

/**
 * @brief  获取最近一次 OLED 初始化失败阶段
 * @retval 0成功；1未找到设备；2命令失败；3显存刷新失败；4开显示失败
 */
uint8_t OLED_GetInitError(void)
{
    return s_oled_init_error;
}

/**
 * @brief  打开 OLED 显示（命令 0xAF）
 */
HAL_StatusTypeDef OLED_DisplayOn(void)
{
    return OLED_WriteCommand(0xAFU);
}

/**
 * @brief  关闭 OLED 显示（命令 0xAE）
 * @note   只关闭屏幕输出，显存内容不会被清除。
 */
HAL_StatusTypeDef OLED_DisplayOff(void)
{
    return OLED_WriteCommand(0xAEU);
}

/**
 * @brief  设置正显/反显
 * @param  invert 0：正显（白底黑字关闭，黑底白点）；非 0：反显
 */
HAL_StatusTypeDef OLED_Invert(uint8_t invert)
{
    return OLED_WriteCommand(invert != 0U ? 0xA7U : 0xA6U);
}

/**
 * @brief  设置 OLED 对比度/亮度
 * @param  brightness 对比度值，范围 0~255，值越大越亮
 * @note   SSD1306 先发送 0x81 命令，再发送亮度参数。
 */
HAL_StatusTypeDef OLED_SetBrightness(uint8_t brightness)
{
    if (OLED_WriteCommand(0x81U) != HAL_OK)
    {
        return HAL_ERROR;
    }
    return OLED_WriteCommand(brightness);
}

/**
 * @brief  清空片内显存（全部写 0，即所有像素熄灭）
 * @note   需要调用 OLED_Refresh() 后屏幕才会真正清屏。
 */
void OLED_Clear(void)
{
    (void)memset(s_framebuffer, 0x00U, sizeof(s_framebuffer));
}

/**
 * @brief  整屏填充
 * @param  fill 非 0：全部点亮；0：全部熄灭
 */
void OLED_Fill(uint8_t fill)
{
    (void)memset(s_framebuffer, fill != 0U ? 0xFFU : 0x00U, sizeof(s_framebuffer));
}

/**
 * @brief  把片内显存完整刷新到 OLED 屏幕
 * @note   NFP1315/SSD1315 使用垂直寻址：
 *         先设置列范围 0~127、页范围 0~7，再按“列 -> 页”顺序发送 1024 字节。
 */
HAL_StatusTypeDef OLED_Refresh(void)
{
    static const uint8_t address_commands[] =
    {
        0x21, 0x00, 0x7F, /* set column address: 0..127 */
        0x22, 0x00, 0x07  /* set page address: 0..7 */
    };
    HAL_StatusTypeDef status;
    uint16_t index = 0U;
    uint8_t column;
    uint8_t page;

    if (s_oled_address == 0U)
    {
        return HAL_ERROR;
    }

    status = OLED_I2C_Transmit(s_oled_address, 0x00U, address_commands,
                               (uint16_t)sizeof(address_commands));
    if (status != HAL_OK)
    {
        return status;
    }

    /* 片内显存是页优先，垂直寻址需要列优先，这里转换顺序 */
    for (column = 0U; column < OLED_WIDTH; column++)
    {
        for (page = 0U; page < (OLED_HEIGHT / 8U); page++)
        {
            s_refresh_buffer[index++] = s_framebuffer[page][column];
        }
    }

    return OLED_I2C_Transmit(s_oled_address, 0x40U,
                             s_refresh_buffer,
                             (uint16_t)sizeof(s_refresh_buffer));
}

/**
 * @brief  画点函数的内部实现，支持有符号坐标并自动裁剪越界点
 * @param  x,y    像素坐标
 * @param  color  白色置位，黑色清位
 * @note   先判断边界，再定位到 s_framebuffer[page][x] 的对应 bit。
 */
static void OLED_DrawPixelAbs(int16_t x, int16_t y, OLED_Color_TypeDef color)
{
    uint8_t *byte;

    if ((x < 0) || (x >= OLED_WIDTH) || (y < 0) || (y >= OLED_HEIGHT))
    {
        return;
    }

    byte = &s_framebuffer[(uint8_t)(y >> 3)][(uint8_t)x];
    if (color == OLED_COLOR_WHITE)
    {
        *byte |= (uint8_t)(1U << (y & 7));
    }
    else
    {
        *byte &= (uint8_t)~(1U << (y & 7));
    }
}

/**
 * @brief  在指定坐标画一个像素点
 * @param  x,y    坐标，原点在左上角
 * @param  color  OLED_COLOR_WHITE 点亮，OLED_COLOR_BLACK 熄灭
 */
void OLED_DrawPixel(uint8_t x, uint8_t y, OLED_Color_TypeDef color)
{
    OLED_DrawPixelAbs((int16_t)x, (int16_t)y, color);
}

/**
 * @brief  填充实心矩形
 * @param  x,y      矩形左上角坐标
 * @param  width    矩形宽度（像素）
 * @param  height   矩形高度（像素）
 * @param  color    填充颜色
 * @note   通过逐点调用内部画点函数实现，越界部分自动裁剪。
 */
void OLED_FillRect(uint8_t x, uint8_t y, uint8_t width, uint8_t height,
                   OLED_Color_TypeDef color)
{
    uint8_t i;
    uint8_t j;

    for (i = 0U; i < height; i++)
    {
        for (j = 0U; j < width; j++)
        {
            OLED_DrawPixelAbs((int16_t)((uint16_t)x + j),
                              (int16_t)((uint16_t)y + i), color);
        }
    }
}

/**
 * @brief  清除指定矩形区域（把区域内所有像素熄灭）
 */
void OLED_ClearRect(uint8_t x, uint8_t y, uint8_t width, uint8_t height)
{
    OLED_FillRect(x, y, width, height, OLED_COLOR_BLACK);
}

/**
 * @brief  使用 Bresenham 算法绘制直线
 * @param  x0,y0 起点坐标
 * @param  x1,y1 终点坐标
 * @param  color 线条颜色
 * @note   只使用整数加减和比较，适合 MCU；坐标允许为负，越界点会被裁剪。
 */
void OLED_DrawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                   OLED_Color_TypeDef color)
{
    int16_t dx;
    int16_t dy;
    int16_t sx;
    int16_t sy;
    int16_t err;
    int16_t e2;

    dx = (x0 < x1) ? (int16_t)(x1 - x0) : (int16_t)(x0 - x1);
    dy = (y0 < y1) ? (int16_t)(y1 - y0) : (int16_t)(y0 - y1);
    sx = (x0 < x1) ? 1 : -1;
    sy = (y0 < y1) ? 1 : -1;
    err = (int16_t)(dx - dy);

    while (1)
    {
        OLED_DrawPixelAbs(x0, y0, color);

        if ((x0 == x1) && (y0 == y1))
        {
            break;
        }

        /* err 为误差项：e2 的符号决定下一步沿 x 或 y 方向前进 */
        e2 = (int16_t)(2 * err);
        if (e2 > -dy)
        {
            err = (int16_t)(err - dy);
            x0 = (int16_t)(x0 + sx);
        }
        if (e2 < dx)
        {
            err = (int16_t)(err + dx);
            y0 = (int16_t)(y0 + sy);
        }
    }
}

/**
 * @brief  绘制空心矩形边框
 * @param  x,y      矩形左上角坐标
 * @param  width    宽度（像素）
 * @param  height   高度（像素）
 * @param  color    边框颜色
 * @note   由 4 条直线组合而成：上、下、左、右。
 */
void OLED_DrawRect(uint8_t x, uint8_t y, uint8_t width, uint8_t height,
                   OLED_Color_TypeDef color)
{
    if ((width == 0U) || (height == 0U))
    {
        return;
    }

    OLED_DrawLine(x, y, (int16_t)((uint16_t)x + width - 1U), y, color);
    OLED_DrawLine(x, (int16_t)((uint16_t)y + height - 1U),
                  (int16_t)((uint16_t)x + width - 1U),
                  (int16_t)((uint16_t)y + height - 1U), color);
    OLED_DrawLine(x, y, x, (int16_t)((uint16_t)y + height - 1U), color);
    OLED_DrawLine((int16_t)((uint16_t)x + width - 1U), y,
                  (int16_t)((uint16_t)x + width - 1U),
                  (int16_t)((uint16_t)y + height - 1U), color);
}

/**
 * @brief  使用中点画圆算法绘制空心圆
 * @param  cx,cy 圆心坐标
 * @param  r     半径
 * @param  color 圆的颜色
 * @note   每计算出一个八分圆上的点，利用对称性一次画出 8 个对称点。
 */
void OLED_DrawCircle(int16_t cx, int16_t cy, int16_t r,
                     OLED_Color_TypeDef color)
{
    int16_t x = 0;
    int16_t y = r;
    int16_t d = 1 - r;

    if (r <= 0)
    {
        OLED_DrawPixelAbs(cx, cy, color);
        return;
    }

    while (x <= y)
    {
        /* 利用圆的八对称性，一次绘制 8 个镜像点 */
        OLED_DrawPixelAbs((int16_t)(cx + x), (int16_t)(cy + y), color);
        OLED_DrawPixelAbs((int16_t)(cx - x), (int16_t)(cy + y), color);
        OLED_DrawPixelAbs((int16_t)(cx + x), (int16_t)(cy - y), color);
        OLED_DrawPixelAbs((int16_t)(cx - x), (int16_t)(cy - y), color);
        OLED_DrawPixelAbs((int16_t)(cx + y), (int16_t)(cy + x), color);
        OLED_DrawPixelAbs((int16_t)(cx - y), (int16_t)(cy + x), color);
        OLED_DrawPixelAbs((int16_t)(cx + y), (int16_t)(cy - x), color);
        OLED_DrawPixelAbs((int16_t)(cx - y), (int16_t)(cy - x), color);

        if (d < 0)
        {
            d = (int16_t)(d + 2 * x + 3);
        }
        else
        {
            d = (int16_t)(d + 2 * (x - y) + 5);
            y = (int16_t)(y - 1);
        }
        x++;
    }
}

/**
 * @brief  显示单色位图
 * @param  x,y       位图左上角坐标
 * @param  width     位图宽度（像素）
 * @param  height    位图高度（像素）
 * @param  bitmap    位图数据指针
 * @note   位图采用页格式：每字节代表纵向 8 个像素，bit0 在最上方；
 *         数据排列为 bitmap[(by/8)*width + bx]。
 */
void OLED_DrawBitmap(uint8_t x, uint8_t y, uint8_t width, uint8_t height,
                     const uint8_t *bitmap)
{
    uint8_t bx;
    uint8_t by;

    if ((bitmap == NULL) || (width == 0U) || (height == 0U))
    {
        return;
    }

    for (by = 0U; by < height; by++)
    {
        for (bx = 0U; bx < width; bx++)
        {
            /* by>>3 找到页号，by&7 找到该字节内的纵向 bit */
            uint16_t index = (uint16_t)((uint16_t)(by >> 3) * width + bx);
            uint8_t bit = (uint8_t)((bitmap[index] >> (by & 7U)) & 1U);
            OLED_DrawPixelAbs((int16_t)((uint16_t)x + bx),
                              (int16_t)((uint16_t)y + by),
                              bit != 0U ? OLED_COLOR_WHITE : OLED_COLOR_BLACK);
        }
    }
}

/**
 * @brief  计算一个字符在屏幕上占用的水平像素数
 * @note   字库宽 5 像素，再加 1 像素字符间距，因此为 6*size。
 */
static uint8_t OLED_TextStep(uint8_t size)
{
    return (uint8_t)(6U * (size == 0U ? 1U : size));
}

/**
 * @brief  推进文本显示的 x 坐标，并限制在 uint8_t 范围内防止回绕
 */
static uint8_t OLED_AdvanceX(uint8_t x, uint8_t size)
{
    uint16_t next = (uint16_t)x + OLED_TextStep(size);
    return (next > 255U) ? 255U : (uint8_t)next;
}

/**
 * @brief  显示一个 ASCII 字符
 * @param  x,y     字符左上角坐标
 * @param  ch      字符，支持 0x20~0x7E
 * @param  size    放大倍数，1~4
 * @param  color   字符颜色
 * @note   从 5x7 字库取出每一列的 8 个 bit，为置位的 bit 画一个 size×size 方块。
 */
void OLED_ShowChar(uint8_t x, uint8_t y, char ch, uint8_t size,
                   OLED_Color_TypeDef color)
{
    uint8_t index;
    uint8_t col;
    uint8_t row;

    if (((uint8_t)ch < 0x20U) || ((uint8_t)ch > 0x7EU))
    {
        return;
    }

    if (size == 0U)
    {
        size = 1U;
    }
    if (size > 4U)
    {
        size = 4U;
    }

    /* 字库从空格 0x20 开始，字符码减去 0x20 即为数组下标 */
    index = (uint8_t)((uint8_t)ch - 0x20U);

    for (col = 0U; col < 5U; col++)
    {
        /* bits 表示当前列的 8 个纵向像素，bit0 在最上方 */
        uint8_t bits = s_font5x7[index][col];
        for (row = 0U; row < 8U; row++)
        {
            if ((bits & (1U << row)) != 0U)
            {
                OLED_FillRect((uint8_t)((uint16_t)x + col * size),
                              (uint8_t)((uint16_t)y + row * size),
                              size, size, color);
            }
        }
    }
}

/**
 * @brief  显示 ASCII 字符串
 * @param  x,y     字符串起始坐标
 * @param  str     以 '\0' 结尾的字符串
 * @param  size    放大倍数，1~4
 * @param  color   字符颜色
 * @note   支持 '\n' 换行；当一行超过屏幕宽度时自动换到下一行。
 */
void OLED_ShowString(uint8_t x, uint8_t y, const char *str, uint8_t size,
                     OLED_Color_TypeDef color)
{
    uint8_t start_x = x;

    if (str == NULL)
    {
        return;
    }

    while (*str != '\0')
    {
        if (*str == '\r')
        {
            str++;
            continue;
        }

        /* 换行：x 回到起始列，y 下移一个字符高度 */
        if (*str == '\n')
        {
            uint16_t new_y = (uint16_t)y + 8U * (size == 0U ? 1U : size);
            if (new_y >= OLED_HEIGHT)
            {
                return;
            }
            x = start_x;
            y = (uint8_t)new_y;
            str++;
            continue;
        }

        OLED_ShowChar(x, y, *str, size, color);

        /* 当前行剩余空间不足一个字符时，自动换到下一行 */
        if ((uint16_t)((uint16_t)x + 6U * (size == 0U ? 1U : size)) >= OLED_WIDTH)
        {
            uint16_t new_y = (uint16_t)y + 8U * (size == 0U ? 1U : size);
            if (new_y >= OLED_HEIGHT)
            {
                return;
            }
            x = start_x;
            y = (uint8_t)new_y;
        }
        else
        {
            x = OLED_AdvanceX(x, size);
        }
        str++;
    }
}

/**
 * @brief  显示无符号十进制数字
 * @param  x,y     起始坐标
 * @param  num     待显示数字
 * @param  len     显示位数，不足时左侧补 0；最大 10 位
 * @param  size    放大倍数，1~4
 * @param  color   字符颜色
 * @note   先按个位到高位存入数组，再倒序输出，得到正常阅读顺序。
 */
void OLED_ShowNum(uint8_t x, uint8_t y, uint32_t num, uint8_t len,
                  uint8_t size, OLED_Color_TypeDef color)
{
    char digits[10];
    uint8_t count = 0U;

    if (len == 0U)
    {
        len = 1U;
    }
    if (len > 10U)
    {
        len = 10U;
    }

    /* 从个位开始拆分数字，直到没有剩余数字且达到指定位数 len */
    do
    {
        digits[count++] = (char)('0' + (num % 10U));
        num /= 10U;
    } while ((num != 0U) || (count < len));

    while (count > 0U)
    {
        count--;
        OLED_ShowChar(x, y, digits[count], size, color);
        x = OLED_AdvanceX(x, size);
    }
}

/**
 * @brief  显示有符号十进制数字
 * @param  x,y     起始坐标
 * @param  num     待显示数字
 * @param  len     数字位数（不含负号）
 * @param  size    放大倍数，1~4
 * @param  color   字符颜色
 * @note   负数先显示 '-'，再显示绝对值；用补码取反加一可安全处理 INT32_MIN。
 */
void OLED_ShowSignedNum(uint8_t x, uint8_t y, int32_t num, uint8_t len,
                        uint8_t size, OLED_Color_TypeDef color)
{
    uint32_t magnitude;

    if (num >= 0)
    {
        OLED_ShowNum(x, y, (uint32_t)num, len, size, color);
        return;
    }

    magnitude = (uint32_t)(~(uint32_t)num + 1U);
    OLED_ShowChar(x, y, '-', size, color);
    x = OLED_AdvanceX(x, size);

    if (len > 1U)
    {
        len--;
    }
    OLED_ShowNum(x, y, magnitude, len, size, color);
}

/**
 * @brief  显示十六进制数字（大写 A~F）
 * @param  x,y     起始坐标
 * @param  num     待显示数值
 * @param  len     显示位数，最大 8 位
 * @param  size    放大倍数，1~4
 * @param  color   字符颜色
 * @note   从最高位到最低位依次取 4 bit，映射为字符后输出。
 */
void OLED_ShowHexNum(uint8_t x, uint8_t y, uint32_t num, uint8_t len,
                     uint8_t size, OLED_Color_TypeDef color)
{
    static const char hex_digits[] = "0123456789ABCDEF";
    uint8_t i;

    if (len == 0U)
    {
        len = 1U;
    }
    if (len > 8U)
    {
        len = 8U;
    }

    for (i = len; i > 0U; i--)
    {
        uint8_t shift = (uint8_t)((i - 1U) * 4U);
        uint8_t digit = (uint8_t)((num >> shift) & 0x0FU);
        OLED_ShowChar(x, y, hex_digits[digit], size, color);
        x = OLED_AdvanceX(x, size);
    }
}
