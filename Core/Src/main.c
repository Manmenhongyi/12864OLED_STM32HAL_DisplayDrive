/*请使用系统安装的外置CMake工具生成项目文件:
命令为：cmake --build --preset Debug
不要使用IDE（如Visual Studio Code+STM32CubeIDE）自带的CMake工具生成项目文件，
如果指向CMake配置有问题的话可能会出现编译错误！！！
*/





/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
/* 引入 OLED 驱动头文件：提供初始化、绘图、文本显示和刷新接口 */
#include "oled.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
/* USER CODE BEGIN PFP */
/* OLED 初始化失败时进入死循环，便于调试时定位硬件连接问题 */
void Error_Handler(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* OLED 初始化失败时的诊断指示：按错误码闪烁，避免进入 Error_Handler() 后关闭中断导致假死。
   1 次：未找到设备；2 次：命令发送失败；3 次：显存刷新失败；4 次：开显示失败；5 次：未知错误 */
static void OLED_InitFailed_Handler(void)
{
  uint8_t code = OLED_GetInitError();
  uint8_t i;

  if (code == 0U)
  {
    code = 5U;
  }

  while (1)
  {
    for (i = 0U; i < code; i++)
    {
      HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);
      HAL_Delay(150U);
    }
    HAL_Delay(600U);
  }
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  /* HAL 初始化：复位外设、配置 Flash 等待周期，并启动 SysTick 作为时基 */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  /* 配置系统时钟：本工程使用 HSI 8MHz，不分频 */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  /* 配置 CubeMX 生成的外设引脚：PA1 为 LED，PB6/PB7 初始为 I2C 引脚；
     OLED_Init() 内部会把 PB6/PB7 重新配置为开漏软件 I2C */
  MX_GPIO_Init();
  /* USER CODE BEGIN 2 */

  /* 初始化 OLED：自动探测 0x3C/0x3D 地址，发送 SSD1306 配置命令并清空屏幕。
     最多重试 3 次；若仍失败，LED 快闪，便于判断是 OLED 初始化问题。 */
  uint8_t retry;
  for (retry = 0U; retry < 3U; retry++)
  {
    if (OLED_Init() == HAL_OK)
    {
      break;
    }
    HAL_Delay(300U);
  }

  if (retry >= 3U)
  {
    OLED_InitFailed_Handler();
  }

  /* 下面几条绘图 API 只修改 OLED 驱动内部的显存，并不会立即刷新到屏幕。
     这样做可以避免每画一个点就发送一次 I2C 数据，提高效率。 */

  /* 在 (0,0) 处显示 1 倍大小的标题字符串 */
  OLED_ShowString(0, 0,  "128*64 PB6SCL/PB7SDA", 1, OLED_COLOR_WHITE);

  /* 在 (0,12) 和 (0,36) 处显示 2-3 倍大小的字符串 */
  OLED_ShowString(0, 12, "(QwQ)", 3, OLED_COLOR_WHITE);
  OLED_ShowString(0, 36, "WOLFMMHY", 2, OLED_COLOR_WHITE);

  /* 在 (0,56) 处显示 6 位数字，不足 6 位时左侧补 0 */
  OLED_ShowNum(0, 56, 114514U, 6U, 1U, OLED_COLOR_WHITE);

  /* 在右下角画一个 27x11 像素的空心矩形边框 */
  OLED_DrawRect(100, 52, 27, 11, OLED_COLOR_WHITE);

  /* 把整块显存一次性写入 OLED，屏幕上才会真正显示上面的内容 */
  (void)OLED_Refresh();

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    /* 主循环只做状态指示：每 500ms 翻转一次 PA1 上的 LED，
       用于确认单片机程序仍在正常运行。OLED 内容无需重复刷新。 */
    HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);
    HAL_Delay(500U);
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(LED_GPIO_Port, LED_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin : LED_Pin */
  GPIO_InitStruct.Pin = LED_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(LED_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : OLED_Clock_Pin OLED_SDA_Pin */
  GPIO_InitStruct.Pin = OLED_Clock_Pin|OLED_SDA_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_OD;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
