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
#include "fatfs.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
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
ADC_HandleTypeDef hadc1;

SPI_HandleTypeDef hspi1;

TIM_HandleTypeDef htim3;

USART_HandleTypeDef husart1;

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_SPI1_Init(void);
static void MX_USART1_Init(void);
static void MX_ADC1_Init(void);
static void MX_TIM3_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
void delay_us(uint16_t us) {
	uint16_t start = (uint16_t)__HAL_TIM_GET_COUNTER(&htim3);
	while ((uint16_t)(((uint16_t)__HAL_TIM_GET_COUNTER(&htim3) - start)) < us);
}

void init_sens() {
	uint32_t pm = __get_PRIMASK();
	__disable_irq();
	GPIOA->BSRR = (((uint32_t) GPIO_PIN_0) << 16); // set pin to low
	delay_us(480); // keep it there so that the temperature sensor recognizes it
	GPIOA->BSRR = ((uint32_t) GPIO_PIN_0); // put it in RX mode so that the temperature sensor can write
	// possibly add some checking code here to make sure that temp sensor is initialized
	delay_us(480);
	__set_PRIMASK(pm);
}
void write_bit(int i) {
	uint32_t pm = __get_PRIMASK();
	__disable_irq();
	GPIOA->BSRR = ((uint32_t) GPIO_PIN_0) << 16; // set pin to low to init write
	delay_us(10); // release "within 15us"
	if (i == 1) { // if we are writing a 1 to the sensor
		GPIOA->BSRR = ((uint32_t) GPIO_PIN_0); // set pin to high
	}
	delay_us(60); // hold the current pin state for at least an additional 60 us to finish off the write cycle
	GPIOA->BSRR = ((uint32_t) GPIO_PIN_0); // set pin to high/input
	__set_PRIMASK(pm);
}

int read_bit() { // occurs after we issue a command to the temperature sensor
	uint32_t pm = __get_PRIMASK();
	__disable_irq();
	GPIOA->BSRR = (((uint32_t) GPIO_PIN_0) << 16); // set pin to low for at least 1 us to init read
	delay_us(5); // release after "at least 1us" so we make it 5 to be safe
	GPIOA->BSRR = ((uint32_t) GPIO_PIN_0); // release pin so that the sensor can write to it
    delay_us(5); // make length of read at least 60 us
    int bit = ((GPIOA->IDR & GPIO_PIN_0) ? 1U : 0U);
    delay_us(60);
	__set_PRIMASK(pm);
    return bit; // read state of pin and return
}

void skip_rom() { // 1100 1100
	write_bit(0);
	write_bit(0);
	write_bit(1);
	write_bit(1);
	write_bit(0);
	write_bit(0);
	write_bit(1);
	write_bit(1); // should write 0xCC LSB-first to bypass any addressing since we only have one device on the wire
}

void conv_temp() { // 0100 0100
	write_bit(0);
	write_bit(0);
	write_bit(1);
	write_bit(0);
	write_bit(0);
	write_bit(0);
	write_bit(1);
	write_bit(0); // writes 0x44 to trigger storage of temperature data in scratchpad mem
	HAL_Delay(750); // delay by 750 ms to allow 12 bits of temp data to get written
}

float read_temp() { // 1011 1110
    write_bit(0);
    write_bit(1);
    write_bit(1);
    write_bit(1);
    write_bit(1);
    write_bit(1);
    write_bit(0);
    write_bit(1); // writes 0xBE to trigger read
    float result = 0;
    float mul = 0.0625;
    for (int i = 0; i < 12; i++) {
    	result += read_bit() * mul;
    	mul = mul * 2; // read eleven bits in order and turn them into a float
    }
    return result;
}

void myprintf(const char *fmt, ...) {
  static char buffer[256];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);

  int len = strlen(buffer);
  HAL_USART_Transmit(&husart1, (uint8_t*)buffer, len, -1);

}

static uint32_t adcRead(uint32_t channel) {
	ADC_ChannelConfTypeDef cfg = {0}; // initialize channel struct
	cfg.Channel = channel;
	cfg.Rank = 1;
	cfg.SamplingTime = ADC_SAMPLETIME_84CYCLES;
	HAL_ADC_ConfigChannel(&hadc1, &cfg);
	HAL_ADC_Start(&hadc1);
	HAL_ADC_PollForConversion(&hadc1, 10);
	uint32_t val = (uint32_t) HAL_ADC_GetValue(&hadc1);
	HAL_ADC_Stop(&hadc1);
	return val;
}

float get_turbidity(uint32_t adc_value)
{
    float voltage = adc_value * (3.3f / 4095.0f);
    float V = voltage * (5.0f / 3.3f);

    float ntu = -148.66f * V * V * V
                + 1788.1f * V * V
                - 7768.8f * V
                + 12097.0f
                - 1115.355342792789f;

    return (ntu < 0.0f) ? 0.0f : ntu;
}

float get_pH(uint32_t adc_val)
{
    float voltage = 2.0f * adc_val / 4095.0f * 3.3f;

    return 3.5f * voltage - 0.5025641025641017f;
}

float get_TDS(uint32_t adc_value, float temperature)
{
    float K = 1.0f;

    float V = adc_value * (3.3f / 4095.0f);

    float EC = K * (133.42f * V * V * V
                  - 255.86f * V * V
                  + 857.39f * V);

    float EC25 = EC / (1.0f + 0.02f * (temperature - 25.0f));

    return EC25 * 0.5f;
}

int SD_test() {
	  HAL_Delay(1000); //delay to let the SD card settle

	  //some variables for FatFs
	  FATFS FatFs; 	//Fatfs handle
	  FIL fil; 		//File handle
	  FRESULT fres; //Result after operations

	  //Open the file system
	  fres = f_mount(&FatFs, "", 1); //1=mount now
	  if (fres != FR_OK) {
		myprintf("f_mount error (%i)\r\n", fres);
		return 1;
	  }

	  //statistics from the SD card
	  DWORD free_clusters, free_sectors, total_sectors;

	  FATFS* getFreeFs;

	  fres = f_getfree("", &free_clusters, &getFreeFs);
	  if (fres != FR_OK) {
		myprintf("f_getfree error (%i)\r\n", fres);
		return 1;
	  }

	  //Formula comes from ChaN's documentation
	  total_sectors = (getFreeFs->n_fatent - 2) * getFreeFs->csize;
	  free_sectors = free_clusters * getFreeFs->csize;

	  myprintf("SD card stats:\r\n%10lu KiB total drive space.\r\n%10lu KiB available.\r\n", total_sectors / 2, free_sectors / 2);

	  //open file "test.txt"
	  fres = f_open(&fil, "test.txt", FA_READ);
	  if (fres != FR_OK) {
		myprintf("f_open error (%i)\r\n");
		return 1;
	  }
	  myprintf("I was able to open 'test.txt' for reading!\r\n");

	  //Read 30 bytes from "test.txt" on the SD card
	  BYTE readBuf[30];

	  //f_gets is a wrapper on f_read that does some string formatting for us
	  TCHAR* rres = f_gets((TCHAR*)readBuf, 30, &fil);
	  if(rres != 0) {
		myprintf("Read string from 'test.txt' contents: %s\r\n", readBuf);
	  } else {
		myprintf("f_gets error (%i)\r\n", fres);
	  }

	  f_close(&fil);

	  //write a file "write.txt"
	  fres = f_open(&fil, "write.txt", FA_WRITE | FA_OPEN_ALWAYS | FA_CREATE_ALWAYS);
	  if(fres == FR_OK) {
		myprintf("I was able to open 'write.txt' for writing\r\n");
	  } else {
		myprintf("f_open error (%i)\r\n", fres);
	  }

	  //Copy in a string
	  strncpy((char*)readBuf, "a new file is made!", 19);
	  UINT bytesWrote;
	  fres = f_write(&fil, readBuf, 19, &bytesWrote);
	  if(fres == FR_OK) {
		myprintf("Wrote %i bytes to 'write.txt'!\r\n", bytesWrote);
	  } else {
		myprintf("f_write error (%i)\r\n");
	  }

	  f_close(&fil);

	  //de-mount the drive
	  f_mount(NULL, "", 0);

	  return 0;
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
	float temperature = 0;
	int len = 0;

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_SPI1_Init();
  MX_USART1_Init();
  MX_FATFS_Init();
  MX_ADC1_Init();
  MX_TIM3_Init();
  /* USER CODE BEGIN 2 */

  HAL_TIM_Base_Start(&htim3);
  SD_test();

  FATFS FatFs; 	//Fatfs handle
  FIL fil; 		//File handle
  FRESULT fres; //Result after operations
  UINT bytesWrote;

  //Open the file system
  fres = f_mount(&FatFs, "", 1); //1=mount now
  if (fres != FR_OK) {
	myprintf("f_mount error (%i)\r\n", fres);
	return 1;
  }
  uint32_t channels[3] = {ADC_CHANNEL_1, ADC_CHANNEL_2, ADC_CHANNEL_3};
  uint8_t msg[100]; // we can change the print length in snprintf, also 16 may be the max length of this data type

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
	  fres = f_open(&fil, "data.txt", FA_WRITE | FA_OPEN_APPEND);
	  if(fres != FR_OK) {
		myprintf("f_open error (%i)\r\n", fres);
	  }
	  init_sens(); // reset
	  	skip_rom();
	  	conv_temp(); // send out temp conv signal
	  	init_sens(); // reset again (hopefully this doesn't erase data)
	  	skip_rom();
	  	temperature = read_temp();
	  	/*
	  	uint8_t msg[4];
	  	msg[0] = ((temperature & 0xFF00) >> 8);
	  	msg[1] = (temperature & 0x00FF);
	  	msg[2] = '\r';
	  	msg[3] = '\n';
	  	*/

	  	HAL_ADC_Start(&hadc1);
	  	for (int i = 0; i < 3; i++) { // number of analog sensors is 3 currently
	  		HAL_ADC_PollForConversion(&hadc1, 1); // poll the adc
	  		uint32_t val = adcRead(channels[i]);
	  		float newval = 0;
	  		if (i == 0) {
	  			newval = get_pH(val);
	  			char str[100] = "pH: %.3f\t";
	  			len = snprintf(msg, 100, str, newval);
	  			HAL_USART_Transmit(&husart1, msg, len, 10);
				fres = f_write(&fil, msg, len, &bytesWrote);

	  		}
	  		else if (i == 1) {
	  			newval = get_TDS(val, temperature);
	  			char str[100] = "TDS: %.3f\t";
	  			len = snprintf(msg, 100, str, newval);
	  			HAL_USART_Transmit(&husart1, msg, len, 10);
				fres = f_write(&fil, msg, len, &bytesWrote);
	  		}
	  		else {
	  			newval = get_turbidity(val);
	  			char str[100] = "Turbidity: %.3f\r\n";
	  			len = snprintf(msg, 100, str, newval);
	  			HAL_USART_Transmit(&husart1, msg, len, 10);
				fres = f_write(&fil, msg, len, &bytesWrote);
	  		}
	  	}
	HAL_ADC_Stop(&hadc1);
	len = snprintf(msg, 100, "Temp: %.3f\t", temperature);
	HAL_USART_Transmit(&husart1, msg, len, 10);
	  fres = f_write(&fil, msg, len, &bytesWrote);
	  if(fres != FR_OK) {
		myprintf("f_write error (%i)\r\n");
	  }
	  f_close(&fil);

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

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE2);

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
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Configure the global features of the ADC (Clock, Resolution, Data Alignment and number of conversion)
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV8;
  hadc1.Init.Resolution = ADC_RESOLUTION_12B;
  hadc1.Init.ScanConvMode = DISABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion = 1;
  hadc1.Init.DMAContinuousRequests = DISABLE;
  hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure for the selected ADC regular channel its corresponding rank in the sequencer and its sample time.
  */
  sConfig.Channel = ADC_CHANNEL_1;
  sConfig.Rank = 1;
  sConfig.SamplingTime = ADC_SAMPLETIME_84CYCLES;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_64;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief TIM3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM3_Init(void)
{

  /* USER CODE BEGIN TIM3_Init 0 */

  /* USER CODE END TIM3_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM3_Init 1 */

  /* USER CODE END TIM3_Init 1 */
  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 16-1;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 65535;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim3, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM3_Init 2 */

  /* USER CODE END TIM3_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  husart1.Instance = USART1;
  husart1.Init.BaudRate = 115200;
  husart1.Init.WordLength = USART_WORDLENGTH_8B;
  husart1.Init.StopBits = USART_STOPBITS_1;
  husart1.Init.Parity = USART_PARITY_NONE;
  husart1.Init.Mode = USART_MODE_TX_RX;
  husart1.Init.CLKPolarity = USART_POLARITY_LOW;
  husart1.Init.CLKPhase = USART_PHASE_1EDGE;
  husart1.Init.CLKLastBit = USART_LASTBIT_DISABLE;
  if (HAL_USART_Init(&husart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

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
  HAL_GPIO_WritePin(GPIOA, GPIO_PIN_0, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin : PA0 */
  GPIO_InitStruct.Pin = GPIO_PIN_0;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : SD_CS_Pin */
  GPIO_InitStruct.Pin = SD_CS_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(SD_CS_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : SPI1_DET_Pin */
  GPIO_InitStruct.Pin = SPI1_DET_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(SPI1_DET_GPIO_Port, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */
  GPIO_InitStruct.Pin = GPIO_PIN_0;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH; // initialize in open-drain mode
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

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
