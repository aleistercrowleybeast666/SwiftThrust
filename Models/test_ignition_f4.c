#include "stm32f4xx_hal.h"
#include "st_ignition_f4.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
TIM_TypeDef pulse_model_timer;
GPIO_TypeDef pulse_model_gpio;
static unsigned checks, gpio_phase;
static uint32_t peripheral_hz = 48000000u, divider = RCC_HCLK_DIV2;
static uint32_t pulse_time_ms, primask;
static bool fault_before_enable, fault_before_af;
#define C(x)                                                                                       \
    do                                                                                             \
    {                                                                                              \
        checks++;                                                                                  \
        if (!(x))                                                                                  \
        {                                                                                          \
            fprintf(stderr, "pulse line%d: %s\n", __LINE__, #x);                                   \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
void PulseModel_Reset(void)
{
    memset(&pulse_model_timer, 0, sizeof pulse_model_timer);
}
uint32_t __get_PRIMASK(void)
{
    return primask;
}
void __disable_irq(void)
{
    primask = 1;
}
void __set_PRIMASK(uint32_t mask)
{
    primask = mask;
}
TIM_TypeDef *PulseModel_GetTimer(void)
{
    if (fault_before_enable && pulse_model_timer.CCMR1 == TIM_OCMODE_PWM2)
    {
        /* Interrupt the next register access, just before Start writes CEN. */
        fault_before_enable = false;
        IgnitionPulse_FaultIsr();
    }
    return &pulse_model_timer;
}
void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint32_t pin, uint32_t state)
{
    C(port == GPIOA && pin == GPIO_PIN_0 && state == GPIO_PIN_RESET);
    gpio_phase = 1;
}
void HAL_GPIO_Init(GPIO_TypeDef *port, const GPIO_InitTypeDef *gpio)
{
    C(port == GPIOA && gpio->Pin == GPIO_PIN_0 && gpio->Pull == GPIO_PULLDOWN);
    if (fault_before_af && gpio->Mode == GPIO_MODE_AF_PP)
    {
        fault_before_af = false;
        IgnitionPulse_FaultIsr();
    }
    port->MODER = gpio->Mode;
    if (gpio->Mode == GPIO_MODE_OUTPUT_PP)
    {
        C(gpio_phase == 1);
        gpio_phase = 2;
    }
    else
    {
        C(gpio_phase == 2 && gpio->Mode == GPIO_MODE_AF_PP && gpio->Alternate == GPIO_AF1_TIM2);
        C(pulse_model_timer.CCMR1 == TIM_OCMODE_FORCED_INACTIVE &&
          !(pulse_model_timer.CR1 & TIM_CR1_CEN));
        gpio_phase = 3;
    }
}
void HAL_RCC_GetClockConfig(RCC_ClkInitTypeDef *clocks, uint32_t *latency)
{
    clocks->APB1CLKDivider = divider;
    *latency = 3;
}
uint32_t HAL_RCC_GetPCLK1Freq(void)
{
    return peripheral_hz;
}
static bool PulseModel_IsHigh(void)
{
    return (pulse_model_gpio.MODER & GPIO_MODER_MODER0) == GPIO_MODE_AF_PP &&
           pulse_model_timer.CCMR1 == TIM_OCMODE_PWM2 && (pulse_model_timer.CCER & TIM_CCER_CC1E) &&
           pulse_model_timer.CNT >= pulse_model_timer.CCR1;
}
static void PulseModel_Tick(void)
{
    if (!(pulse_model_timer.CR1 & TIM_CR1_CEN))
        return;
    pulse_model_timer.CNT++;
    if (pulse_model_timer.CNT > pulse_model_timer.ARR)
    {
        pulse_model_timer.CNT = 0;
        if (pulse_model_timer.CR1 & TIM_CR1_OPM)
            pulse_model_timer.CR1 &= ~TIM_CR1_CEN;
    }
}
static uint32_t PulseModel_Clock(void *ctx)
{
    (void)ctx;
    C(primask == 1);
    return pulse_time_ms;
}
static IgnitionOutputResult PulseModel_Start(void)
{
    return IgnitionPulse_Start(NULL, PulseModel_Clock, pulse_time_ms + IGNITION_ARM_MS);
}
static void PulseModel_CheckDeadline(void)
{
    pulse_time_ms = UINT32_MAX;
    C(IgnitionPulse_Start(NULL, PulseModel_Clock, 0) == IGNITION_OUTPUT_EXPIRED);
    C(primask == 0 && !PulseModel_IsHigh() && !IgnitionPulse_IsRunning(NULL));
    pulse_time_ms = 0;
    primask = 1;
    C(IgnitionPulse_Start(NULL, PulseModel_Clock, UINT32_MAX) == IGNITION_OUTPUT_EXPIRED);
    C(primask == 1 && !(pulse_model_timer.CR1 & TIM_CR1_CEN));
    primask = 0;
}
static void PulseModel_CheckStartFault(void)
{
    C(IgnitionPulse_Init() == IGNITION_OUTPUT_OK);
    fault_before_enable = true;
    IgnitionOutputResult result = PulseModel_Start();
    C(!fault_before_enable && !PulseModel_IsHigh() && !IgnitionPulse_IsRunning(NULL));
    C(result == IGNITION_OUTPUT_FAULT);
    C((pulse_model_gpio.MODER & GPIO_MODER_MODER0) == GPIO_MODE_OUTPUT_PP);
    C(!(pulse_model_timer.CR1 & TIM_CR1_CEN));
    C(pulse_model_timer.CCMR1 == TIM_OCMODE_FORCED_INACTIVE);
    printf("PASS clock NMI before timer enable returns a start fault and retains cutoff: %u checks\n",
           checks);
}
static void PulseModel_CheckInitFault(void)
{
    fault_before_af = true;
    C(IgnitionPulse_Init() == IGNITION_OUTPUT_FAULT && !fault_before_af);
    C((pulse_model_gpio.MODER & GPIO_MODER_MODER0) == GPIO_MODE_OUTPUT_PP);
    C(pulse_model_gpio.BSRR == (GPIO_PIN_0 << 16));
    C(!(pulse_model_timer.CR1 & TIM_CR1_CEN) && !PulseModel_IsHigh());
    C(PulseModel_Start() == IGNITION_OUTPUT_INVALID);
    printf("PASS clock NMI during alternate-function init leaves the output low: %u checks\n",
           checks);
}
int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--fault-before-enable"))
    {
        PulseModel_CheckStartFault();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--fault-during-init"))
    {
        PulseModel_CheckInitFault();
        return 0;
    }
    C(PulseModel_Start() == IGNITION_OUTPUT_INVALID);
    C(IgnitionPulse_Init() == IGNITION_OUTPUT_OK && gpio_phase == 3);
    C(pulse_model_timer.PSC == 95 && pulse_model_timer.ARR == IGNITION_PULSE_MS * 1000u);
    C(ST_OUTPUT_HARDWARE_ENABLED && ST_OUTPUT_SAFETY_REVIEWED);
    C(IGNITION_PULSE_MS == 1000u);
    PulseModel_CheckDeadline();
    C(!IgnitionPulse_IsRunning(NULL) && !PulseModel_IsHigh());
    C(PulseModel_Start() == IGNITION_OUTPUT_OK);
    C(!PulseModel_IsHigh() && IgnitionPulse_IsRunning(NULL));
    PulseModel_Tick();
    C(PulseModel_IsHigh());
    C(PulseModel_Start() == IGNITION_OUTPUT_BUSY);
    /* No foreground service or interrupt is invoked during the entire pulse. */
    for (unsigned i = 1; i < IGNITION_PULSE_MS * 1000u; i++)
        PulseModel_Tick();
    C(PulseModel_IsHigh() && IgnitionPulse_IsRunning(NULL));
    PulseModel_Tick();
    C(!PulseModel_IsHigh() && !IgnitionPulse_IsRunning(NULL));
    C(PulseModel_Start() == IGNITION_OUTPUT_OK);
    PulseModel_Tick();
    C(PulseModel_IsHigh());
    C(IgnitionPulse_Stop(NULL) == IGNITION_OUTPUT_OK && !PulseModel_IsHigh());
    PulseModel_Tick();
    C(!PulseModel_IsHigh() && !IgnitionPulse_IsRunning(NULL));
    peripheral_hz = 16000000;
    divider = RCC_HCLK_DIV1;
    C(IgnitionPulse_Init() == IGNITION_OUTPUT_OK && pulse_model_timer.PSC == 15);
    peripheral_hz = 16000001;
    C(IgnitionPulse_Init() == IGNITION_OUTPUT_INVALID);
    C(PulseModel_Start() == IGNITION_OUTPUT_INVALID && !PulseModel_IsHigh());
    peripheral_hz = 48000000u;
    divider = RCC_HCLK_DIV2;
    C(IgnitionPulse_Init() == IGNITION_OUTPUT_OK);
    C(PulseModel_Start() == IGNITION_OUTPUT_OK);
    PulseModel_Tick();
    C(PulseModel_IsHigh());
    IgnitionPulse_FaultIsr();
    C(pulse_model_gpio.BSRR == (GPIO_PIN_0 << 16));
    C((pulse_model_gpio.MODER & GPIO_MODER_MODER0) == GPIO_MODE_OUTPUT_PP);
    C(!PulseModel_IsHigh() && !IgnitionPulse_IsRunning(NULL));
    /* Simulate Start resuming after an NMI between its ready check and final
     * timer writes. GPIO ownership must still keep the physical output low. */
    pulse_model_timer.CCMR1 = TIM_OCMODE_PWM2;
    pulse_model_timer.CR1 = TIM_CR1_OPM | TIM_CR1_CEN;
    pulse_model_timer.CNT = 1u;
    C(!PulseModel_IsHigh() && !IgnitionPulse_IsRunning(NULL));
    C(PulseModel_Start() == IGNITION_OUTPUT_INVALID);
    C(IgnitionPulse_Init() == IGNITION_OUTPUT_FAULT);
    IgnitionPulse_FaultIsr();
    C(!PulseModel_IsHigh());
    printf("PASS actual F4 pulse driver on register model: %u checks; enabled 1s one-shot, "
           "reset-low, busy rejection, deadline wrap, autonomous end, early stop, clock divider, permanent NMI cutoff\n",
           checks);
    return 0;
}
