/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2025 STMicroelectronics.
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
#include "adc.h"
#include "icache.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>

#include "nextion.h"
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
uint8_t Cmd_End[3] = {0xFF, 0xFF, 0xFF}; // O "ponto final" do Nextion
char msg_buffer[50]; // Espaço para montar o texto
uint16_t leitura_adc = 0;


// Movidos para cá para ver no Debug:
float temperatura = 0.0;
float set_point = 0.0;
float kp_ganho = 0.0;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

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
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_ADC1_Init();
  MX_ICACHE_Init();
  MX_TIM2_Init();
  MX_USART3_UART_Init();
  /* USER CODE BEGIN 2 */

  nextion_init();
  HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_1); // Inicia PWM Aquecedor
  HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2); // Inicia PWM Ventilador
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
//	  // Pisca o LED a cada 1000ms (500ms ligado, 500ms desligado = 0.5Hz mais ou menos)
//	  HAL_GPIO_TogglePin(HEARTBEAT_LED_GPIO_Port, HEARTBEAT_LED_Pin);
//	  HAL_Delay(1000);



    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
	// --- INÍCIO DO FILTRO DE MÉDIA ---
	uint32_t soma_adc = 0;
	int numero_de_amostras = 100;

	for(int i = 0; i < numero_de_amostras; i++)
	{
		HAL_ADC_Start(&hadc1);
		if (HAL_ADC_PollForConversion(&hadc1, 10) == HAL_OK)
		{
			soma_adc += HAL_ADC_GetValue(&hadc1);
		}
		// Pequeno delay para pegar ruídos em momentos diferentes
		HAL_Delay(1);
	}

	// Calcula a média aritmética
	leitura_adc = soma_adc / numero_de_amostras;
	// --- FIM DO FILTRO ---

	// 1. CONVERSÃO TMP36 (Escala x10 para o Nextion)
	// Ex: 25°C -> (0.75V - 0.5) * 1000 = 250
	temperatura = ((leitura_adc * 3.3f / 4095.0f) - 0.5f) * 1000.0f;

	// Envia valor "inteiro" para o Nextion (ele põe a vírgula visualmente)
	nextion_set_component_value("t_pv", (uint32_t)temperatura);

	// ---------------------------------------------------------
	// 2. PREPARAÇÃO PARA O CONTROLE (Normalização)
	// ---------------------------------------------------------

	// Converte de volta para Celsius REAL para fazer a conta certa
	// Ex: 342 vira 34.2
	float temp_real = temperatura / 10.0f;

	// O Set-Point vem bruto (ex: 34). Assumimos que é 34.0
	float set_point = (float)sp_raw;

	// O Kp vem bruto (ex: 5). Assumimos 5.0
	float kp_ganho = (float)kp_raw;

	// ---------------------------------------------------------
	// 3. LÓGICA DE CONTROLE E DRIVER
	// ---------------------------------------------------------

	// Se Driver DESABILITADO (Regra 9.4 [cite: 261-264])
	if (driver_en == 0)
	{
		// Zera PWMs
		__HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_1, 0);
		__HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, 0);

		// LED deve ficar ACESO DIRETO (Regra 9.4 [cite: 264])
		// --- HEARTBEAT & LED EXTERNO ACESOS FIXOS ---
		HAL_GPIO_WritePin(HEARTBEAT_LED_GPIO_Port, HEARTBEAT_LED_Pin, GPIO_PIN_SET);

		// Adicione esta linha para o LED externo:
        HAL_GPIO_WritePin(LED_EXT_GPIO_Port, LED_EXT_Pin, GPIO_PIN_SET);
	}


	// Se Driver HABILITADO (Modo Automático)
	else
	{
		// LED deve PISCAR (Regra 8 )
		// --- PISCA OS DOIS LEDS JUNTOS ---
	    HAL_GPIO_TogglePin(HEARTBEAT_LED_GPIO_Port, HEARTBEAT_LED_Pin);

	    // Adicione esta linha para o LED externo piscar junto:
	    HAL_GPIO_TogglePin(LED_EXT_GPIO_Port, LED_EXT_Pin);

		// Cálculo do Erro e Ação (Baseado em graus reais)
		float erro = set_point - temp_real;
		float acao_controle = erro * kp_ganho; // P = Erro * Kp [cite: 298]

		long pwm_value = 0;

		// AQUECER (SP > PV -> Erro Positivo) [cite: 221]
		if (acao_controle > 0)
		{
			// Saturação em 100%
			if (acao_controle > 100.0f) acao_controle = 100.0f;

			// Converte % para PWM (0-4095)
			pwm_value = (long)((acao_controle / 100.0f) * 4095.0f);

			__HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_1, pwm_value); // Liga Aquecedor
			__HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, 0);         // Desliga Fan
		}
		// RESFRIAR (PV > SP -> Erro Negativo) [cite: 232]
		else
		{
			float acao_fan = acao_controle * -1.0f; // Inverte sinal
			if (acao_fan > 100.0f) acao_fan = 100.0f;

			pwm_value = (long)((acao_fan / 100.0f) * 4095.0f);

			__HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_1, 0);         // Desliga Aquecedor
			__HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, pwm_value); // Liga Fan
		}
	}

	// Delay de loop (ajusta a velocidade do pisca-pisca também)
	HAL_Delay(200);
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
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE3);

  while(!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSIDiv = RCC_HSI_DIV2;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2
                              |RCC_CLOCKTYPE_PCLK3;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure the programming delay
  */
  __HAL_FLASH_SET_PROGRAM_DELAY(FLASH_PROGRAMMING_DELAY_0);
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
