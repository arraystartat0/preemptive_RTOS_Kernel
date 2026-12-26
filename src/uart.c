#include "uart.h"
#include "stm32f3xx.h" // dispatcher
#include <sys/types.h>
#include "clock.h"

__ssize_t _write(int fd, const void *buf, __ssize_t nbyte);

#define BAUD_RATE 115200U // Baud rate for UART communication from ST's docs
#define BRR_VALUE ((PCLK1_HZ + (BAUD_RATE/2U)) / BAUD_RATE)
#define ACHEIVED_BAUD (PCLK1_HZ / BRR_VALUE) // cycles per sec / cycles per bit = bits per second
#define BAUD_ERR ((ACHEIVED_BAUD > BAUD_RATE) ? (ACHEIVED_BAUD - BAUD_RATE) : (BAUD_RATE - ACHEIVED_BAUD))

_Static_assert(BRR_VALUE <= 0XFFFFU, "Baud rate value is greater than 0xFFFFU");
_Static_assert(BRR_VALUE >= 16, "Baud rate value is less than 16");
_Static_assert((BAUD_ERR * 100U) <= (BAUD_RATE * 2U), "Baud rate err > 2 percent");

void uart2_init(void){
    RCC->APB1ENR |= RCC_APB1ENR_USART2EN; // Set bit 17 of RCC->APB1ENR
    GPIOA->MODER &= ~(GPIO_MODER_MODER2_Msk); // clear mode bits for pin 2
    GPIOA->MODER |= (2 << GPIO_MODER_MODER2_Pos); // set pin 2 to alternate function enable
    GPIOA->AFR[0] &= ~GPIO_AFRL_AFRL2_Msk; // clear bits 11:8
    GPIOA->AFR[0] |=  (7 << GPIO_AFRL_AFRL2_Pos); // AF7 = USART2
    USART2->BRR = BRR_VALUE; // baud rate register | derivation: BRR holds how many USART clk cycle one bit lasts
    USART2->CR1 |= USART_CR1_TE; // enable transmitter
    USART2->CR1 |= USART_CR1_UE; // enable peripheral
}

void uart2_putc(char c){
    while(!(USART2->ISR & USART_ISR_TXE));
    USART2->TDR = c;
}

// todo: Understand what this does
__ssize_t _write(int fd, const void *buf, __ssize_t nbyte) {
    for(int i = 0; i < nbyte; i++){
        uart2_putc(((const char *)buf)[i]);
    }
    (void)fd;
    return nbyte;
}
