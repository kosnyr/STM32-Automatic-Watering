#ifndef INIT_H
#define INIT_H

#include "stm32f4xx.h"

void RCC_Config(void);
void GPIO_Config(void);
void TIM2_Config(void);
void ADC_Config(void);
void EXTI_Config(void);

extern volatile uint32_t button_time;

#endif
