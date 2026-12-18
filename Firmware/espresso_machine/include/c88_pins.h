#pragma once
#include <Arduino.h>

// C88 terminal labels: https://4dot0.net/upload/image/posts/22.png
namespace C88 {
constexpr uint8_t I0 = A0;
constexpr uint8_t I1 = 7;
constexpr uint8_t I2 = 8;
// I3 and I4 unconfirmed on this revision. D9 and D10 are PWM.
constexpr uint8_t I5 = 11;
constexpr uint8_t I6 = 12;
constexpr uint8_t I7 = 13;

constexpr uint8_t R0 = 4;
constexpr uint8_t R1 = 3;
constexpr uint8_t R2 = 2;
constexpr uint8_t R3 = A3;
constexpr uint8_t R4 = A2;
constexpr uint8_t R5 = A1;

constexpr uint8_t P0 = 9;  // OC1A on this board
constexpr uint8_t P1 = 10; // OC1B on this board

// ADC only
constexpr uint8_t ANALOG_A6 = A6;
constexpr uint8_t ANALOG_A7 = A7;

constexpr uint8_t UART_RX = 0;
constexpr uint8_t UART_TX = 1;
constexpr uint8_t I2C_SDA = A4;
constexpr uint8_t I2C_SCL = A5;

// SPI shares pins with P1 and I.5 through I.7.
constexpr uint8_t SPI_SS = P1;
constexpr uint8_t SPI_MOSI = I5;
constexpr uint8_t SPI_MISO = I6;
constexpr uint8_t SPI_SCK = I7;
}
