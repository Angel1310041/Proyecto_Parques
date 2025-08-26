#include <Arduino.h>
#include "config.h"
#include "eeprom.h"

extern LoRaConfig configLora;
Preferences preferences;

// Frecuencias de los 9 canales equidistantes de 433.00 MHz a 435.00 MHz
float canales[9] = {
  433.05, 433.07, 433.09, 433.11, 433.13, 433.15, 433.17, 433.19, 433.21
};