/* USER CODE BEGIN Header */
/**
 ******************************************************************************
  * @file    user_diskio.c
  * @brief   This file includes a diskio driver skeleton to be completed by the user.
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

#ifdef USE_OBSOLETE_USER_CODE_SECTION_0
/*
 * Warning: the user section 0 is no more in use (starting from CubeMx version 4.16.0)
 * To be suppressed in the future.
 * Kept to ensure backward compatibility with previous CubeMx versions when
 * migrating projects.
 * User code previously added there should be copied in the new user sections before
 * the section contents can be deleted.
 */
/* USER CODE BEGIN 0 */
/* USER CODE END 0 */
#endif

/* USER CODE BEGIN DECL */

/* Includes ------------------------------------------------------------------*/
#include <string.h>
#include "ff_gen_drv.h"

/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/
/* Disk status */
static volatile DSTATUS Stat = STA_NOINIT;
typedef enum{
	SDSC = 0,
	SDHC,
	NOINIT
} addressingModes;
static addressingModes addrMode = NOINIT;

static HAL_StatusTypeDef sd_transmit_receive(SPI_HandleTypeDef *hspi, const uint8_t *pTxData, uint8_t *pRxData,
        uint16_t SizeSend, uint16_t SizeRcv, uint32_t Timeout){
	uint8_t dummy[SizeRcv];
	uint8_t dummyRcv[SizeSend];
	uint8_t R1;
	uint8_t dummyB = 0xFF;

	memset(dummy, 0xFF, sizeof(dummy));

	if(pTxData && SizeSend > 0){
		uint8_t discard;

		    if (HAL_SPI_TransmitReceive(
		            hspi, &dummyB, &discard, 1, Timeout) != HAL_OK) {
		        return STA_NOINIT;
		    }
		if(HAL_SPI_TransmitReceive(hspi, pTxData, dummyRcv, SizeSend,Timeout) != HAL_OK){ return STA_NOINIT;}
	}
	if (SizeRcv > 0){
		uint8_t attempts;
		for (attempts = 0; attempts < 10; attempts++) {
			if (HAL_SPI_TransmitReceive(hspi, &dummyB, &R1, sizeof(uint8_t), Timeout)
				!= HAL_OK) {
				return STA_NOINIT;
			}

			if ((R1 & 0x80) == 0) {
				break;
			}
		}

		if (attempts == 10) {return STA_NOINIT;}

		pRxData[0] = R1;
		if (SizeRcv > 1) {
			if(HAL_SPI_TransmitReceive(
				hspi, dummy, &pRxData[1], SizeRcv - 1, Timeout
			) != HAL_OK) return STA_NOINIT;
	}
	}
	return 0;
}
static DSTATUS SD_cleanup(DSTATUS status){
	HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);
	uint8_t dummyByte = 0xFF;
	HAL_SPI_Transmit(&hspi1, &dummyByte, 1, 10);
	Stat = status;
	return status;
}
static DRESULT SD_read_cleanup(DRESULT result){
	HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);
	uint8_t dummyByte = 0xFF;
	HAL_SPI_Transmit(&hspi1, &dummyByte, 1, 10);
	return result;
}
/* USER CODE END DECL */

/* Private function prototypes -----------------------------------------------*/
DSTATUS USER_initialize (BYTE pdrv);
DSTATUS USER_status (BYTE pdrv);
DRESULT USER_read (BYTE pdrv, BYTE *buff, DWORD sector, UINT count);
#if _USE_WRITE == 1
  DRESULT USER_write (BYTE pdrv, const BYTE *buff, DWORD sector, UINT count);
#endif /* _USE_WRITE == 1 */
#if _USE_IOCTL == 1
  DRESULT USER_ioctl (BYTE pdrv, BYTE cmd, void *buff);
#endif /* _USE_IOCTL == 1 */

Diskio_drvTypeDef  USER_Driver =
{
  USER_initialize,
  USER_status,
  USER_read,
#if  _USE_WRITE
  USER_write,
#endif  /* _USE_WRITE == 1 */
#if  _USE_IOCTL == 1
  USER_ioctl,
#endif /* _USE_IOCTL == 1 */
};

/* Private functions ---------------------------------------------------------*/

/**
  * @brief  Initializes a Drive
  * @param  pdrv: Physical drive number (0..)
  * @retval DSTATUS: Operation status
  */
DSTATUS USER_initialize (
	BYTE pdrv           /* Physical drive nmuber to identify the drive */
)
{
  /* USER CODE BEGIN INIT */
	uint8_t CMD0[6] = {0x40, 0, 0, 0, 0, 0x95};
	uint8_t CMD8[6] = {0x48, 0, 0, 0x01, 0xAA, 0x87};
	uint8_t CMD55[6] = {0x77, 0, 0, 0, 0, 0x01};
	uint8_t ACMD41[6] = {0x69, 0x40, 0, 0, 0, 0x01};
	uint8_t CMD58[6] = {0x7A, 0, 0, 0, 0, 0x01};
	uint8_t CMD16[6] = {0x50, 0, 0, 0x02, 0, 0x01};
	uint8_t R1[1];
	uint8_t R7[5];
	uint8_t dummy[10];
	memset(dummy, 0xFF, sizeof(dummy));

	Stat = STA_NOINIT;
	HAL_Delay(1);
	HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);
	HAL_SPI_Transmit(&hspi1, dummy, sizeof(dummy),10);

	HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_RESET);

	//Reset Card and request SPI
	if(sd_transmit_receive(&hspi1, CMD0, R1, sizeof(CMD0), sizeof(R1),10) != 0) return SD_cleanup(STA_NOINIT);
	if(R1[0] != 0x01){
		return SD_cleanup(STA_NOINIT);
	}

	//Check Voltage range and card generation
	if(sd_transmit_receive(&hspi1, CMD8, R7, sizeof(CMD8), sizeof(R7),10) != 0) return SD_cleanup(STA_NOINIT);

	if(R7[0] != 0x01 || R7[3] != 0x01 || R7[4] != 0xAA){
		return SD_cleanup(STA_NOINIT);
	}

	//
	if(sd_transmit_receive(&hspi1, CMD55, R1, sizeof(CMD55), sizeof(R1),10) != 0) return SD_cleanup(STA_NOINIT);
	if(R1[0] != 0x01){
		return SD_cleanup(STA_NOINIT);
	}

	if(sd_transmit_receive(&hspi1, ACMD41, R1, sizeof(ACMD41), sizeof(R1),10) != 0) return SD_cleanup(STA_NOINIT);

	uint32_t start = HAL_GetTick();
	while(R1[0] == 0x01){
		if ((uint32_t)(HAL_GetTick() - start) >= 2000U) {
		        return SD_cleanup(STA_NOINIT);
		    }
		if(sd_transmit_receive(&hspi1, CMD55, R1, sizeof(CMD55), sizeof(R1),10) != 0) return SD_cleanup(STA_NOINIT);
		if(sd_transmit_receive(&hspi1, ACMD41, R1, sizeof(ACMD41), sizeof(R1),10) != 0) return SD_cleanup(STA_NOINIT);
	}

	if(R1[0] != 0x00){return SD_cleanup(STA_NOINIT);}

	if(sd_transmit_receive(&hspi1, CMD58, R7, sizeof(CMD58), sizeof(R7),10) != 0) return SD_cleanup(STA_NOINIT);
	if(R7[0] != 0x00){return SD_cleanup(STA_NOINIT);}

	//should be sector addressed
	addrMode = (R7[1] & 0x40) ? SDHC : SDSC;

	if(addrMode == SDSC){
		if(sd_transmit_receive(&hspi1, CMD16, R1, sizeof(CMD16), sizeof(R1),10) != 0) return SD_cleanup(STA_NOINIT);
		if(R1[0] != 0x00){
			return SD_cleanup(STA_NOINIT);
		}
	}

    return SD_cleanup(0);
  /* USER CODE END INIT */
}

/**
  * @brief  Gets Disk Status
  * @param  pdrv: Physical drive number (0..)
  * @retval DSTATUS: Operation status
  */
DSTATUS USER_status (
	BYTE pdrv       /* Physical drive number to identify the drive */
)
{
  /* USER CODE BEGIN STATUS */
    return Stat;
  /* USER CODE END STATUS */
}

/**
  * @brief  Reads Sector(s)
  * @param  pdrv: Physical drive number (0..)
  * @param  *buff: Data buffer to store read data
  * @param  sector: Sector address (LBA)
  * @param  count: Number of sectors to read (1..128)
  * @retval DRESULT: Operation result
  */
DRESULT USER_read (
	BYTE pdrv,      /* Physical drive nmuber to identify the drive */
	BYTE *buff,     /* Data buffer to store read data */
	DWORD sector,   /* Sector address in LBA */
	UINT count      /* Number of sectors to read */
)
{
  /* USER CODE BEGIN READ */
	if(pdrv != 0){
				stat = NOINIT;
				return RES_ERROR;
			}

	uint8_t dummySnd = 0xFF;
	uint8_t dummyRcv = 0xFF;
	uint8_t CMD17 = 0x51;

	for(int i = 0; i < count; i++){
		DWORD currSector = sector + i;
		BYTE *currBuff = buff + 512*i;
		uint32_t address = (addrMode == SDHC) ? currSector : currSector * 512U;
		uint8_t msbAddr[4] = {address>>24, address>>16, address>>8, address};

		HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_RESET);

		if(HAL_SPI_TransmitReceive(&hspi1, &CMD17, &dummyRcv, 1, 10)!= HAL_OK) return SD_read_cleanup(RES_ERROR);
		for(int i = 0; i < 4; i++){
			if(HAL_SPI_TransmitReceive(&hspi1, msbAddr + i, &dummyRcv, 1, 10)!= HAL_OK) return SD_read_cleanup(RES_ERROR);
		}
		if(HAL_SPI_TransmitReceive(&hspi1, &dummySnd, &dummyRcv, 1, 10)!= HAL_OK) return SD_read_cleanup(RES_ERROR);
		if(HAL_SPI_TransmitReceive(&hspi1, &dummySnd, &dummyRcv, 1, 10)!= HAL_OK) return SD_read_cleanup(RES_ERROR);
		if(dummyRcv != 0x00) return SD_read_cleanup(RES_ERROR);

		int timeOut = 0;
		while(dummyRcv != xFE && timeOut < 20){
			if(HAL_SPI_TransmitReceive(&hspi1, &dummySnd, &dummyRcv, 1, 10)!= HAL_OK) return SD_read_cleanup(RES_ERROR);
			timeOut++;
		}

		if (timeOut >= 20) return SD_read_cleanup(RES_ERROR);

		for(int num_bytes = 0; num_bytes < 512; num_bytes++){
			if(HAL_SPI_TransmitReceive(&hspi1, &dummySnd, currBuff + num_bytes, 1, 10)!= HAL_OK) return SD_read_cleanup(RES_ERROR);
		}
		if(HAL_SPI_TransmitReceive(&hspi1, &dummySnd, &dummyRcv, 1, 10)!= HAL_OK) return SD_read_cleanup(RES_ERROR);
		if(HAL_SPI_TransmitReceive(&hspi1, &dummySnd, &dummyRcv, 1, 10)!= HAL_OK) return SD_read_cleanup(RES_ERROR);

		HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);
		if(HAL_SPI_TransmitReceive(&hspi1, &dummySnd, &dummyRcv, 1, 10)!= HAL_OK) return SD_read_cleanup(RES_ERROR);
	}

    return SD_read_cleanup(RES_OK);
  /* USER CODE END READ */
}

/**
  * @brief  Writes Sector(s)
  * @param  pdrv: Physical drive number (0..)
  * @param  *buff: Data to be written
  * @param  sector: Sector address (LBA)
  * @param  count: Number of sectors to write (1..128)
  * @retval DRESULT: Operation result
  */
#if _USE_WRITE == 1
DRESULT USER_write (
	BYTE pdrv,          /* Physical drive nmuber to identify the drive */
	const BYTE *buff,   /* Data to be written */
	DWORD sector,       /* Sector address in LBA */
	UINT count          /* Number of sectors to write */
)
{
  /* USER CODE BEGIN WRITE */
  /* USER CODE HERE */
    return RES_OK;
  /* USER CODE END WRITE */
}
#endif /* _USE_WRITE == 1 */

/**
  * @brief  I/O control operation
  * @param  pdrv: Physical drive number (0..)
  * @param  cmd: Control code
  * @param  *buff: Buffer to send/receive control data
  * @retval DRESULT: Operation result
  */
#if _USE_IOCTL == 1
DRESULT USER_ioctl (
	BYTE pdrv,      /* Physical drive nmuber (0..) */
	BYTE cmd,       /* Control code */
	void *buff      /* Buffer to send/receive control data */
)
{
  /* USER CODE BEGIN IOCTL */
    DRESULT res = RES_ERROR;
    return res;
  /* USER CODE END IOCTL */
}
#endif /* _USE_IOCTL == 1 */

