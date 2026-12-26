#include "init.h"

enum { AUTO, MANUAL, ECO };
enum { WORK, SET_HUMIDITY, SET_TIME, SET_PAUSE };


volatile uint32_t k1, k2, k3;
volatile uint32_t soil, pot, humidity, adc_error;
volatile uint32_t mode = AUTO;
volatile uint32_t setting = WORK;
volatile uint32_t pump_state, paused;
volatile uint32_t threshold = 40;       // порог влажности, %
volatile uint32_t watering_time = 3;   // длительность импульса, с
volatile uint32_t pause_time = 10;     // длительность паузы, с
volatile uint32_t new_value;           // значение выбранного параметра

static uint32_t phase_start;           // начало импульса или паузы, мс

static void motor(uint32_t on)
{
    if (on)
        GPIOD->BSRR = GPIO_BSRR_BS11;  // ENA = 1
    else
        GPIOD->BSRR = GPIO_BSRR_BR11;  // ENA = 0

    pump_state = on;
}

// Усредняем 16 измерений, чтобы уменьшить влияние помех.
static uint32_t read_adc(uint32_t channel)
{
    uint32_t sum = 0;
    ADC1->SQR3 = channel;

    for (int i = 0; i < 16; i++) {
        uint32_t start = TIM2->CNT;
        ADC1->CR2 |= ADC_CR2_SWSTART;
        while (!(ADC1->SR & ADC_SR_EOC)) {
            if (TIM2->CNT - start >= 3) {
                adc_error = 1;    // АЦП не ответил, останавливаем полив
                motor(0);
                return 0;
            }
        }
        sum += ADC1->DR;
    }
    return sum / 16;
}

static void measure(void)
{
    soil = read_adc(3);       // PA3, датчик влажности
    pot = read_adc(10);       // PC0, потенциометр

    // 0...2000 соответствует 0...100%.
    humidity = soil / 20;
    if (humidity > 100)
        humidity = 100;
}

enum { NONE, K1, K2, K3_SHORT, K3_LONG };

// Короткое нажатие К3 распознаём при отпускании, длинное — через секунду.
static int read_button(void)
{
    static uint32_t k3_start;
    static int long_press;
    uint32_t last_change = button_time;
    if (TIM2->CNT - last_change < 30)
        return 0;   // ждём окончания дребезга контактов

    uint32_t a = !(GPIOD->IDR & GPIO_IDR_ID14);
    uint32_t b = !(GPIOD->IDR & GPIO_IDR_ID15);
    uint32_t c = !(GPIOF->IDR & GPIO_IDR_ID12);
    int key = NONE;

    if (c && !k3) {
        k3_start = TIM2->CNT;
        long_press = 0;
    }
    if (c && !long_press && TIM2->CNT - k3_start >= 1000) {
        long_press = 1;    // одно событие, даже если продолжаем держать кнопку
        key = K3_LONG;
    }
    else if (!c && k3 && !long_press)
        key = K3_SHORT;
    else if (!c && a && !k1)
        key = K1;
    else if (!c && b && !k2)
        key = K2;

    k1 = a;
    k2 = b;
    k3 = c;
    return key;
}

static void buttons(int key)
{
    static uint32_t pot_start;
    static int moved;

    if (setting == WORK) {
        if (key == K1) {
            motor(0);
            paused = 0;
            mode = (mode + 1) % 3;
        }
        else if (key == K2 && mode == MANUAL)
            motor(!pump_state);

        if (key != K3_LONG)
            return;

        // Длинное нажатие К3 открывает настройки. Рабочий режим запоминается.
        motor(0);
        paused = 0;
        setting = SET_HUMIDITY;
    }
    else {
        // Игнорируем небольшой шум АЦП, пока ручку не повернули.
        if (pot > pot_start + 32 || pot_start > pot + 32)
            moved = 1;

        if (moved) {
            if (setting == SET_HUMIDITY) new_value = 10 + pot * 81 / 4096;
            else if (setting == SET_TIME) new_value = 1 + pot * 15 / 4096;
            else new_value = 1 + pot * 60 / 4096;
        }

        if (key != K3_SHORT && key != K3_LONG)
            return;    // К1 и К2 в настройках ничего не делают

        // Сохраняем значение и переходим дальше либо выходим.
        if (setting == SET_HUMIDITY) threshold = new_value;
        else if (setting == SET_TIME) watering_time = new_value;
        else pause_time = new_value;

        if (key == K3_LONG) {
            setting = WORK;
            new_value = 0;
            return;
        }
        setting = (setting == SET_PAUSE) ? SET_HUMIDITY : setting + 1;
    }

    // При входе и смене параметра показываем его сохранённое значение.
    pot_start = pot;
    moved = 0;
    if (setting == SET_HUMIDITY) new_value = threshold;
    else if (setting == SET_TIME) new_value = watering_time;
    else new_value = pause_time;
}

static void watering(uint32_t now)
{
    if (setting != WORK || mode == MANUAL)
        return;

    // При пороге 40% стоп наступит при 45%.
    if (humidity >= threshold + 5) {
        if (pump_state) motor(0);
        paused = 0;
    }
    else if (mode == AUTO) {
        if (!pump_state && humidity < threshold)
            motor(1);
    }
    else if (mode == ECO) {
        if (pump_state) {
            if (now - phase_start >= watering_time * 1000) {
                motor(0);
                paused = 1;
                phase_start = now;
            }
        }
        else if (paused) {
            // До достижения верхнего порога повторяем импульсы.
            if (now - phase_start >= pause_time * 1000) {
                paused = 0;
                motor(1);
                phase_start = now;
            }
        }
        else if (humidity < threshold) {
            motor(1);
            phase_start = now;
        }
    }
}

int main(void)
{
    RCC_Config();
    GPIO_Config();
    TIM2_Config();
    ADC_Config();
    EXTI_Config();

    uint32_t last_measure = TIM2->CNT - 500u;  // первое измерение сразу
    while (1) {
        int key = read_button();
        uint32_t now = TIM2->CNT;

        // Перед повторным импульсом и при нажатии кнопки берём свежие данные.
        if (now - last_measure >= 500 || key ||
            (paused && now - phase_start >= pause_time * 1000)) {
            measure();
            last_measure = now;
            if (adc_error)
                break;  // мотор уже выключен, требуется сброс платы
            buttons(key);
        }

        watering(now);
    }

    while (1) {}     // остановка после ошибки АЦП
}
