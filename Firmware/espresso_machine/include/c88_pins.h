#pragma once
#include <Arduino.h>

// C88 terminal labels: https://4dot0.net/upload/image/posts/22.png
namespace C88 {
constexpr uint8_t I0 = 5;  // PD5
constexpr uint8_t I1 = 6;  // PD6
constexpr uint8_t I2 = 7;  // PD7
constexpr uint8_t I3 = 8;  // PB0
constexpr uint8_t I4 = 11; // PB3
constexpr uint8_t I5 = 12; // PB4
constexpr uint8_t I6 = 13; // PB5
constexpr uint8_t I7 = A0; // PC0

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

// SPI shares pins with P1 and I.4 through I.6.
constexpr uint8_t SPI_SS = P1;
constexpr uint8_t SPI_MOSI = I4;
constexpr uint8_t SPI_MISO = I5;
constexpr uint8_t SPI_SCK = I6;
}
