#include "clock.h"
#include "stm32f3xx.h" // dispatcher

void clock_init(void){
    FLASH->ACR = FLASH_ACR_PRFTBE | FLASH_ACR_LATENCY_1; 
    while ((FLASH->ACR & FLASH_ACR_LATENCY_Msk) != FLASH_ACR_LATENCY_1){
        // wait
    }

    // halve the APB1 clk
    RCC->CFGR &= ~RCC_CFGR_PPRE1_Msk; // clear
    RCC->CFGR |= RCC_CFGR_PPRE1_DIV2; // set
    // Feed the PLL from HSI/2
    RCC->CFGR &= ~RCC_CFGR_PLLSRC_Msk;
    RCC->CFGR |= RCC_CFGR_PLLSRC_HSI_DIV2;
    // Multiply by 16 (64MHz)
    RCC->CFGR &= ~RCC_CFGR_PLLMUL_Msk;
    RCC->CFGR |= RCC_CFGR_PLLMUL16;
    // Turn on PLL
    RCC->CR |= RCC_CR_PLLON;
    while ((RCC->CR & RCC_CR_PLLRDY_Msk) == 0U){
        // wait
    }
    // Run cpu from PLL
    RCC->CFGR &= ~RCC_CFGR_SW_Msk;
    RCC->CFGR |= RCC_CFGR_SW_PLL;
    while((RCC->CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL){
        // wait
    }

    /*
        Expected register values here (check in GDB):
        RCC->CFGR = 0x0038040A
            PPRE1_DIV2  0x00000400  APB1 = HCLK / 2 = 32 MHz
            PLLMUL16    0x00380000  HSI/2 (4 MHz) * 16 = 64 MHz
            SW_PLL      0x00000002  PLL requested as system clock
            SWS_PLL     0x00000008  PLL in use (set by hardware)
            PLLSRC adds nothing: HSI/2 is 0
        FLASH->ACR = 0x32
            LATENCY = 2 (0x02), PRFTBE (0x10), PRFTBS (0x20, set by hardware)
        RCC->CR & 0x03000000 = 0x03000000
            PLLON (bit 24) and PLLRDY (bit 25)
    */
}