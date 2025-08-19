#include <Arduino.h>
#include "config.h"
#include "eeprom.h"

extern LoRaConfig configLora;
Preferences preferences;

// Frecuencias de los 9 canales equidistantes de 433.00 MHz a 435.00 MHz
float canales[9] = {
  433.00, 433.25, 433.50, 433.75, 434.00, 434.25, 434.50, 434.75, 435.00
};