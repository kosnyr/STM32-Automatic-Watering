#include "init.h"

void RCC_Config(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOCEN |
                    RCC_AHB1ENR_GPIODEN | RCC_AHB1ENR_GPIOFEN;
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN | RCC_APB2ENR_SYSCFGEN;
    (void)RCC->APB2ENR;
}

void GPIO_Config(void)
{
    // К1, К2, К3. Входы с подтяжкой к 3,3 В, кнопки замыкают на GND.
    GPIOD->PUPDR |= GPIO_PUPDR_PUPD14_0 | GPIO_PUPDR_PUPD15_0;
    GPIOF->PUPDR |= GPIO_PUPDR_PUPD12_0;

    // L298N. PD11 = ENA, PD12 = IN1, PD13 = IN2.
    GPIOD->BSRR = GPIO_BSRR_BR11 | GPIO_BSRR_BS12 | GPIO_BSRR_BR13;
    GPIOD->MODER |= GPIO_MODER_MODE11_0 | GPIO_MODER_MODE12_0 | GPIO_MODER_MODE13_0;

    // PA3 (A0) и PC0 (A1) в аналоговом режиме.
    GPIOA->MODER |= GPIO_MODER_MODE3;
    GPIOC->MODER |= GPIO_MODER_MODE0;
}

void TIM2_Config(void)
{
    // После сброса частота HSI равна 16 МГц. Один отсчёт TIM2 равен 1 мс.
    TIM2->PSC = 16000 - 1;
    TIM2->ARR = 0xFFFFFFFF;
    TIM2->EGR = TIM_EGR_UG;     // применяем делитель
    TIM2->CR1 = TIM_CR1_CEN;    // запускаем счётчик
}

void ADC_Config(void)
{
    // Максимальное время выборки для каналов 3 и 10.
    ADC1->SMPR2 = ADC_SMPR2_SMP3;
    ADC1->SMPR1 = ADC_SMPR1_SMP10;
    ADC1->CR2 = ADC_CR2_ADON;
    while (TIM2->CNT < 2) {}   // даём АЦП время на запуск
}

#define BUTTON_LINES (EXTI_PR_PR14 | EXTI_PR_PR15 | EXTI_PR_PR12)
volatile uint32_t button_time;

void EXTI_Config(void)
{
    // К1 — PD14, К2 — PD15, К3 — PF12. Реагируем на нажатие и отпускание.
    SYSCFG->EXTICR[3] = SYSCFG_EXTICR4_EXTI14_PD |
                        SYSCFG_EXTICR4_EXTI15_PD |
                        SYSCFG_EXTICR4_EXTI12_PF;

    EXTI->RTSR |= BUTTON_LINES;
    EXTI->FTSR |= BUTTON_LINES;
    EXTI->PR = BUTTON_LINES;
    EXTI->IMR |= BUTTON_LINES;
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}

void EXTI15_10_IRQHandler(void)
{
    EXTI->PR = BUTTON_LINES;
    button_time = TIM2->CNT;   // время последнего изменения на кнопках
}
