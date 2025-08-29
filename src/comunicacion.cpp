#include <Arduino.h>
#include <RCSwitch.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <set>
#include "config.h"
#include "pantalla.h"
#include "heltec.h"
#include "RadioLib.h"
#include "comunicacion.h"
#include "eeprom.h"
#include "interfaz.h"

extern SX1262 lora;

LoRaConfig configLora;
String ultimoComandoRecibido = "";
TwoWire I2CGral = TwoWire(1);

volatile bool rfSignalReceived = false;
unsigned long lastRFSignalTime = 0;
static RCSwitch mySwitch = RCSwitch();

unsigned long io1TimerStart = 0;
unsigned long io2TimerStart = 0;
bool io1TimerActive = false;
bool io2TimerActive = false;
unsigned long io1TimerSeconds = 0;
unsigned long io2TimerSeconds = 0;

// Definición de los objetos IRsend para cada reflector
IRsend irsend1(PIN_R1);
IRsend irsend2(PIN_R2);
IRsend irsend3(PIN_R3);
IRsend irsend4(PIN_R4);

IRsend* irsenders[] = {&irsend1, &irsend2, &irsend3, &irsend4};
const int NUM_REFLECTORS = sizeof(irsenders) / sizeof(irsenders[0]);

const uint64_t reflector_codes[] = {
    0xffa05f, 0xff20df, 0xff609f, 0xffe01f,
    0xff906f, 0xff10ef, 0xff50af, 0xffd02f,
    0xffb04f, 0xff30cf, 0xff708f, 0xfff00f,
    0xffa857, 0xff28d7, 0xff6897, 0xffe817,
    0xff9867, 0xff18e7, 0xff58a7, 0xffd827,
    0xff8877, 0xff08f7, 0xff48b7, 0xffc837
};
const int NUM_REFLECTOR_FUNCTIONS = sizeof(reflector_codes) / sizeof(reflector_codes[0]);

void habilitarPantalla() {
    configLora.Pantalla = true;
    configurarDisplay(true);
    imprimirSerial("Pantalla habilitada.", 'g');
    ManejoEEPROM::guardarTarjetaConfigEEPROM();
}

void deshabilitarPantalla() {
    configLora.Pantalla = false;
    configurarDisplay(false);
    imprimirSerial("Pantalla deshabilitada.", 'y');
    ManejoEEPROM::guardarTarjetaConfigEEPROM();
}

void parpadearLEDStatus(int veces, int periodo_ms) {
    for (int i = 0; i < veces; ++i) {
        digitalWrite(LED_STATUS, HIGH);
        delay(periodo_ms / 2);
        digitalWrite(LED_STATUS, LOW);
        delay(periodo_ms / 2);
    }
}

void manejarCodigoRF(unsigned long value) {
    parpadearLEDStatus(3, 200);

    if (value == 7969128 || value == 8046824 || value == 4495000 || value == 12984 || value == 10209048) {
        digitalWrite(PIN_IO1, HIGH);
        digitalWrite(PIN_IO2, LOW);
        io1TimerStart = millis();
        io1TimerActive = true;
        io2TimerActive = false;
        io2TimerStart = 0;
        imprimirSerial("PIN_IO1 habilitado por RF", 'g');
    } else if (value == 7969124 || value == 10209044 || value == 12980 || value == 8046820 || value == 4494996) {
        digitalWrite(PIN_IO2, HIGH);
        digitalWrite(PIN_IO1, LOW);
        io2TimerStart = millis();
        io2TimerActive = true;
        io1TimerActive = false;
        io1TimerStart = 0;
        imprimirSerial("PIN_IO2 habilitado por RF", 'g');
    } else if (value == 7969122 || value == 8046818 || value == 10209042 || value == 12978 || value == 4494994) {
        digitalWrite(PIN_IO1, HIGH);
        digitalWrite(PIN_IO2, LOW);
        io1TimerStart = millis();
        io1TimerActive = true;
        io2TimerActive = false;
        io2TimerStart = 0;
        imprimirSerial("PIN_IO1 habilitado por RF", 'g');
    } else if (value == 7969121 || value == 4494993 || value == 12977 || value == 10209041 || value == 8046817) {
        digitalWrite(PIN_IO1, LOW);
        digitalWrite(PIN_IO2, LOW);
        io1TimerActive = false;
        io2TimerActive = false;
        io1TimerStart = 0;
        io2TimerStart = 0;
        imprimirSerial("PIN_IO1 y PIN_IO2 deshabilitados por RF", 'y');
    }
}

void manejarComandoRGB(const String& color, String& respuesta) {
    pinMode(PIN_IO4, OUTPUT); // ROJO
    pinMode(PIN_IO5, OUTPUT); // VERDE
    pinMode(PIN_IO6, OUTPUT); // AZUL

    int valR = 0, valG = 0, valB = 0;

    String colorMayus = color;
    colorMayus.toUpperCase();

    if (colorMayus == "ROJO") {
        valR = 255;
        respuesta = "RGB: ROJO encendido";
    } else if (colorMayus == "VERDE") {
        valG = 255;
        respuesta = "RGB: VERDE encendido";
    } else if (colorMayus == "AZUL") {
        valB = 255;
        respuesta = "RGB: AZUL encendido";
    } else if (colorMayus == "BLANCO") {
        valR = 255; valG = 255; valB = 255;
        respuesta = "RGB: BLANCO encendido";
    } else if (colorMayus == "CIAN") {
        valG = 255; valB = 255;
        respuesta = "RGB: CIAN (VERDE+AZUL) encendido";
    } else if (colorMayus == "MORADO" || colorMayus == "VIOLETA" || colorMayus == "PURPURA") {
        valR = 128; valB = 255;
        respuesta = "RGB: MORADO (ROJO+AZUL) encendido";
    } else if (colorMayus == "NARANJA") {
        valR = 255; valG = 100;
        respuesta = "RGB: NARANJA (ROJO+VERDE) encendido";
    } else if (colorMayus == "ROSA") {
        valR = 255; valG = 50; valB = 150;
        respuesta = "RGB: ROSA (ROJO+AZUL+un poco de VERDE) encendido";
    } else if (colorMayus == "AMARILLO") {
        valR = 255; valG = 150;
        respuesta = "RGB: AMARILLO (ROJO+VERDE) encendido";
    } else if (colorMayus == "OCEAN") {
        valG = 100; valB = 255;
        respuesta = "RGB: OCEAN (VERDE+AZUL) encendido";
    } else if (colorMayus == "OFF" || colorMayus == "APAGADO") {
        respuesta = "RGB: Todos los colores apagados";
    } else {
        respuesta = "RGB: Color no reconocido: " + color;
    }

    analogWrite(PIN_IO4, valR); // ROJO
    analogWrite(PIN_IO5, valG); // VERDE
    analogWrite(PIN_IO6, valB); // AZUL
    imprimirSerial(respuesta, 'c');
}

void ManejoComunicacion::initRFReceiver() {
    mySwitch.enableReceive(RECEPTOR_RF);
    imprimirSerial("Receptor RF RX500 inicializado con rc-switch en pin " + String(RECEPTOR_RF), 'g');
}

void ManejoComunicacion::leerRFReceiver() {
    static unsigned long ultimoValor = 0;
    static unsigned long ultimoTiempo = 0;
    const unsigned long intervalo = 200;

    if (mySwitch.available()) {
        unsigned long value = mySwitch.getReceivedValue();
        unsigned long ahora = millis();

        if (value == 0) {
            Serial.println("Codigo desconocido recibido (demasiado corto o ruido)");
        } else {
            if (value != ultimoValor || (ahora - ultimoTiempo) >= intervalo) {
                Serial.println("Codigo RF recibido: " + String(value));
                manejarCodigoRF(value);
                ultimoValor = value;
                ultimoTiempo = ahora;
            }
        }
        mySwitch.resetAvailable();
    }
}

void inicializarPinesIR() {
    pinMode(PIN_R1, OUTPUT);
    pinMode(PIN_R2, OUTPUT);
    pinMode(PIN_R3, OUTPUT);
    pinMode(PIN_R4, OUTPUT);
}

void enviarComandoReflector(int reflectorID, int functionIndex, String &respuesta) {
    if (reflectorID < 0 || reflectorID > NUM_REFLECTORS) {
        respuesta = "ERR: ID de reflector fuera de rango. Usar 0 (todos) o 1-" + String(NUM_REFLECTORS);
        imprimirSerial(respuesta, 'r');
        return;
    }
    if (functionIndex < 0 || functionIndex >= NUM_REFLECTOR_FUNCTIONS) {
        respuesta = "ERR: Indice de funcion de reflector fuera de rango (0-" + String(NUM_REFLECTOR_FUNCTIONS - 1) + ")";
        imprimirSerial(respuesta, 'r');
        return;
    }

    String destino = String(configLora.IDLora);
    char red = 'L';
    String comando = "R" + String(reflectorID) + (functionIndex + 1 < 10 ? "0" : "") + String(functionIndex + 1);
    String valorAleatorio = String(random(10, 99));
    String comandoCompleto = destino + "@" + red + "@" + comando + "@" + valorAleatorio;

    imprimirSerial("Enviando comando reflector a procesarComando: " + comandoCompleto, 'c');
    ManejoComunicacion::procesarComando(comandoCompleto, respuesta, String(configLora.IDLora));
}

void ManejoComunicacion::inicializar() {
    Serial.begin(9600);
    delay(1000);
    initI2C();
    initUART();
    initRFReceiver();
    inicializarPinesIR();

    for (int i = 0; i < NUM_REFLECTORS; ++i) {
        irsenders[i]->begin();
    }
    imprimirSerial("Emisores IR inicializados.", 'g');

    if (lora.begin() != RADIOLIB_ERR_NONE) {
        Serial.println("LoRa init failed!");
        while (true);
    }
}

void ManejoComunicacion::initUART() {
    if (configLora.UART) {
        Serial2.begin(9600, SERIAL_8N1, UART_RX, UART_TX);
        imprimirSerial("UART inicializado correctamente.", 'g');
    } else {
        imprimirSerial("UART inhabilitado", 'y');
    }
}

String ManejoComunicacion::leerVecinal() {
    if (configLora.UART) {
        String comandoVecinal = "";
        if (Serial2.available()) {
            comandoVecinal = Serial2.readStringUntil('\n');
            if (comandoVecinal != "") {
                imprimirSerial("Comando recibido en Serial2: " + comandoVecinal, 'y');
                return comandoVecinal;
            }
        }
        return "";
    } else {
        imprimirSerial("Comunicacion UART deshabilitada", 'y');
        return "";
    }
}

void ManejoComunicacion::escribirVecinal(String envioVecinal) {
    if (configLora.UART) {
        Serial2.println(envioVecinal);
        imprimirSerial("Comando enviado a la Alarma Vecinal:\n   -> " + envioVecinal, 'g');
    }
}

void ManejoComunicacion::initI2C() {
    if (configLora.I2C) {
        Wire.begin(I2C_SDA, I2C_SCL);
        imprimirSerial("I2C inicializado correctamente.", 'g');
    } else {
        imprimirSerial("I2C inhabilitado", 'y');
    }
}

int ManejoComunicacion::scannerI2C() {
    byte error, address;
    int nDevices = 0;
    imprimirSerial("Escaneando puerto I2C...\n", 'y');

    for (address = 1; address < 127; address++) {
        Wire.beginTransmission(address);
        error = Wire.endTransmission();

        if (error == 0) {
            String mensaje = "I2C encontrado en la direccion 0x";
            if (address < 16)
                mensaje += "0";
            mensaje += String(address, HEX);
            mensaje += " !";
            imprimirSerial(mensaje, 'c');
            nDevices++;
        } else if (error == 4) {
            String mensaje = "Error desconocido en la direccion 0x";
            if (address < 16)
                mensaje += "0";
            mensaje += String(address, HEX);
            imprimirSerial(mensaje, 'r');
        }
        delay(5);
    }

    if (nDevices == 0) {
        imprimirSerial("Ningun dispositivo I2C encontrado", 'r');
    } else {
        imprimirSerial("\nEscaneo completado!", 'g');
    }
    return nDevices;
}

String ManejoComunicacion::leerSerial() {
    String comandoVecinal = "";
    if (Serial.available()) {
        comandoVecinal = Serial.readStringUntil('\n');
        if (comandoVecinal != "") {
            imprimirSerial("Comando recibido en Serial: " + comandoVecinal, 'y');
            return comandoVecinal;
        }
    }
    return "";
}

void ManejoComunicacion::gestionarTimersSalidas() {
    if (io1TimerActive && io1TimerSeconds > 0) {
        if ((millis() - io1TimerStart) >= io1TimerSeconds * 1000) {
            digitalWrite(PIN_IO1, LOW);
            io1TimerActive = false;
            io1TimerSeconds = 0;
            imprimirSerial("PIN_IO1 apagado por timeout dinámica.", 'y');
        }
    }
    if (io2TimerActive && io2TimerSeconds > 0) {
        if ((millis() - io2TimerStart) >= io2TimerSeconds * 1000) {
            digitalWrite(PIN_IO2, LOW);
            io2TimerActive = false;
            io2TimerSeconds = 0;
            imprimirSerial("PIN_IO2 apagado por timeout dinámica.", 'y');
        }
    }
}

void ManejoComunicacion::envioMsjLoRa(String comandoLoRa, const String& destino) {
    esp_task_wdt_reset();

    if (destino.isEmpty()) {
        imprimirSerial("ERROR: intento de enviar un mensaje LoRa a destino vacío.", 'r');
        return;
    }

    String msgID = String(configLora.IDLora) + "-" + String(millis());

    // Calcular tamaño overhead de todos los campos menos MSG
    String tagBase = String("ORIG:") + configLora.IDLora +
                     "|DEST:" + destino +
                     "|MSG:" +
                     "|HOP:" + destino +
                     "|CANAL:" + String(configLora.Canal) +
                     "|ID:" + msgID;
    const int LORA_PAYLOAD_MAX = 64; // Ajusta según lo soportado por tu chip/config.
    int maxComandoLen = LORA_PAYLOAD_MAX - tagBase.length();
    String comandoLoRaTrunc = comandoLoRa;
    if (comandoLoRa.length() > maxComandoLen) {
        comandoLoRaTrunc = comandoLoRa.substring(0, maxComandoLen-1);
        imprimirSerial("Advertencia: comando LoRa truncado para caber en payload máximo.", 'y');
    }

    char paquete[LORA_PAYLOAD_MAX + 2];
    snprintf(paquete, sizeof(paquete), "ORIG:%s|DEST:%s|MSG:%s|HOP:%s|CANAL:%d|ID:%s",
        configLora.IDLora, destino.c_str(), comandoLoRaTrunc.c_str(), destino.c_str(), configLora.Canal, msgID.c_str());
    imprimirSerial("Enviando " + String(paquete) + " a lora " + destino);
    lora.standby();
    int resultado = lora.transmit(paquete);
    esp_task_wdt_reset();
    lora.startReceive();
    vTaskDelay(1050 / portTICK_PERIOD_MS);
}

void ManejoComunicacion::enviarRespuestaRemota(const String& idOrigen, char red, const String& mensaje, const String& valorAleatorio) {
    if (red == 'L') {
        if (idOrigen.isEmpty()) { // NUNCA responder si idOrigen está vacío
            imprimirSerial("ERROR: intento de enviar respuesta LoRa a origen vacío.", 'r');
            return;
        }
        // Solo responde si el idOrigen es diferente a mí
        if (idOrigen == String(configLora.IDLora)) {
            imprimirSerial("No se responde a sí mismo en LoRa.", 'c');
            return;
        }
        // RESPUESTA BIEN FORMADA
        String respuestaCmd = idOrigen + "@L@RESP:" + mensaje + "@" + valorAleatorio + "@";
        ManejoComunicacion::envioMsjLoRa(respuestaCmd, idOrigen);
        imprimirSerial("Respuesta enviada " + idOrigen + ": " + mensaje, 'g');
        vTaskDelay(10 / portTICK_PERIOD_MS);
    } else if (red == 'V') {
        String respuestaCmd = mensaje + ">" + valorAleatorio;
        ManejoComunicacion::escribirVecinal(respuestaCmd);
        imprimirSerial("Respuesta enviada " + idOrigen + ": " + mensaje, 'g');
    } else {
        imprimirSerial("Red desconocida para enviar respuesta: " + String(red), 'r');
    }
}

void ManejoComunicacion::procesarComando(const String &comandoRecibido, String &respuesta, const String &idOrigen) {
    esp_task_wdt_reset();

    // Evita procesar vacíos o repeticiones literales recientes
    if (comandoRecibido.isEmpty()) { 
        respuesta = "Comando vacío";
        imprimirSerial(respuesta, 'r');
        return;
    } else if (comandoRecibido == ultimoComandoRecibido) {
        imprimirSerial("Comando repetido, no se ejecutará una nueva acción\n", 'c');
        respuesta = "Comando repetido";
        return;
    }
    ultimoComandoRecibido = comandoRecibido;
    
    // Parseo robusto: Busca separadores @
    int primerSep   = comandoRecibido.indexOf('@');
    int segundoSep  = comandoRecibido.indexOf('@', primerSep + 1);
    int tercerSep   = comandoRecibido.indexOf('@', segundoSep + 1);

    // Formato mínimo válido: ID@R@CMD@##
    if (primerSep <= 0 || segundoSep <= primerSep + 1 || tercerSep <= segundoSep + 1) {
        respuesta = "ERR: Formato de comando inválido. Usa: ID@R@CMD@##";
        imprimirSerial(respuesta, 'r');
        return;
    }

    String idDestino        = comandoRecibido.substring(0, primerSep);
    char red                = comandoRecibido.charAt(primerSep + 1);
    String comandoProcesar  = comandoRecibido.substring(segundoSep + 1, tercerSep);
    String valorAleatorio   = comandoRecibido.substring(tercerSep + 1);

    // Filtros de posibles loops/recursion mesh:
    bool esRespuesta = comandoProcesar.startsWith("RESP:");

    // NO responde a mensajes "RESP:" para evitar loops mesh
    if (red == 'L' && esRespuesta) {
        return;
    }
    // Filtro especial: evade INFOV recibido por LoRa para evitar watchdog
    if (red == 'L' && comandoProcesar.indexOf("INFOV") != -1) {
        imprimirSerial("Comando INFOV por LoRa ignorado para evitar watchdog.", 'y');
        respuesta = "";
        return;
    }
    
    imprimirSerial("\nComando recibido en procesado de comando: " + comandoRecibido, 'b');
    imprimirSerial("ID destino -> " + idDestino, 'c');
    imprimirSerial("Red -> " + String(red), 'c');
    imprimirSerial("Acción -> " + comandoProcesar, 'c');
    imprimirSerial("Aleatorio -> " + valorAleatorio, 'c');

    // Procesa SÓLO si es para mí o para broadcast "000"
    if (idDestino == String(configLora.IDLora) || idDestino == "000") {
        imprimirSerial("Procesando comando dirigido a este nodo (" + String(configLora.IDLora) + ") o broadcast.", 'g');

        // ---- BLOQUE DE ACCIONES / COMANDOS ----
        if (red == 'L') { 
            if (comandoProcesar.startsWith("ID")) {
                String accion = comandoProcesar.substring(2, 3);
                if (accion == "L") {
                    respuesta = "ID del nodo: " + String(configLora.IDLora);
                } else if (accion == "C") {
                    if (comandoProcesar.length() >= 7) { 
                        String nuevoID = comandoProcesar.substring(4, 7); 
                        imprimirSerial("Cambiando el ID del nodo a -> " + nuevoID, 'c');
                        strncpy(configLora.IDLora, nuevoID.c_str(), sizeof(configLora.IDLora) - 1);
                        configLora.IDLora[sizeof(configLora.IDLora) - 1] = '\0';
                        ManejoEEPROM::guardarTarjetaConfigEEPROM();
                        respuesta = "ID cambiado a: " + nuevoID;
                    } else {
                        respuesta = "Formato ID inválido";
                        imprimirSerial("Formato de comando ID inválido para cambio. Esperado: IDC:XXX", 'r');
                    }
                }
            } else if (comandoProcesar.startsWith("CH")) {
                String accion = comandoProcesar.substring(2, 3);
                if (accion == "L") {
                    respuesta = "Canal actual: " + String(configLora.Canal);
                } else if (accion == "C") {
                    int idxMayor = comandoProcesar.indexOf('>');
                    if (idxMayor != -1 && idxMayor + 1 < comandoProcesar.length()) {
                        String nuevoCanal = comandoProcesar.substring(idxMayor + 1);
                        int canalNum = nuevoCanal.toInt();
                        if (canalNum >= 0 && canalNum < (int)(sizeof(canales)/sizeof(canales[0]))) {
                            imprimirSerial("Cambiando el canal del nodo a -> " + nuevoCanal, 'c');
                            configLora.Canal = canalNum;
                            ManejoEEPROM::guardarTarjetaConfigEEPROM();
                            lora.begin(canales[canalNum]);
                            respuesta = "Canal cambiado a: " + nuevoCanal;
                            esp_restart();
                        } else {
                            respuesta = "Canal fuera de rango";
                            imprimirSerial("Canal especificado fuera de rango: " + nuevoCanal, 'r');
                        }
                    } else {
                        respuesta = "Formato de comando de canal inválido";
                        imprimirSerial("Formato de comando de canal inválido", 'r');
                    }
                } 
            } else if (comandoProcesar == "AP") {
                int nuevaPotencia = 22;
                int canalAlto = 8;
                lora.setOutputPower(nuevaPotencia);
                configLora.LoRaPower = nuevaPotencia;
                configLora.Canal = canalAlto;
                ManejoEEPROM::guardarTarjetaConfigEEPROM();
                lora.setFrequency(canales[canalAlto]);
                respuesta = "PWR:22, Canal:8";
            } else if (comandoProcesar == "BP") {
                int nuevaPotencia = 17;
                int canalBajo = 0;
                lora.setOutputPower(nuevaPotencia);
                configLora.LoRaPower = nuevaPotencia;
                configLora.Canal = canalBajo;
                ManejoEEPROM::guardarTarjetaConfigEEPROM();
                lora.setFrequency(canales[canalBajo]);
                respuesta = "PWR:17, Canal:0";
            } else if (comandoProcesar.startsWith("RGB>")) {
                String color = comandoProcesar.substring(4);
                manejarComandoRGB(color, respuesta);
            } else if (comandoProcesar.startsWith("SCR")) {
                String accion = comandoProcesar.substring(4, 5);
                if (accion == "L") {
                    respuesta = "Pantalla " + String(configLora.Pantalla ? "activada" : "desactivada");
                } else if (accion == "0") {
                    configurarDisplay(false);
                    respuesta = "Pantalla deshabilitada";
                } else if (accion == "1") {
                    configurarDisplay(true);
                    respuesta = "Pantalla habilitada";
                }
            } else if (comandoProcesar.startsWith("R") && comandoProcesar.length() == 4) {
                int reflectorID = comandoProcesar.substring(1, 2).toInt();
                int funcion = comandoProcesar.substring(2, 4).toInt();
                if (reflectorID < 0 || reflectorID > NUM_REFLECTORS) {
                    respuesta = "ERR: ID reflector fuera de rango. Usar 0 (todos) o 1-" + String(NUM_REFLECTORS);
                } else if (funcion < 1 || funcion > NUM_REFLECTOR_FUNCTIONS) {
                    respuesta = "ERR: Función reflector fuera de rango (01-" + String(NUM_REFLECTOR_FUNCTIONS) + ")";
                } else {
                    uint64_t irCode = reflector_codes[funcion - 1];
                    if (reflectorID == 0) {
                        for (int i = 0; i < NUM_REFLECTORS; ++i) {
                            irsenders[i]->sendNEC(irCode, 32);
                            delay(50);
                        }
                        respuesta = "R:0,F:" + String(funcion) + ",C:" + String(irCode, HEX);
                    } else {
                        irsenders[reflectorID - 1]->sendNEC(irCode, 32);
                        respuesta = "IR " + String(irCode, HEX) + " a reflector " + String(reflectorID);
                    }
                }
            } else if (comandoProcesar.startsWith("OUT")) {
                // OUTxyz
                if (comandoProcesar.length() >= 7) {
                    int salidaId = comandoProcesar.charAt(3) - '0';
                    int estado = comandoProcesar.charAt(4) - '0';
                    int timerSegundos = comandoProcesar.substring(5, 8).toInt();
                    if ((salidaId >= 0 && salidaId <= 2) && (estado == 0 || estado == 1) && timerSegundos >= 0) {
                        if (salidaId == 0) {
                            pinMode(PIN_IO1, OUTPUT);
                            pinMode(PIN_IO2, OUTPUT);
                            digitalWrite(PIN_IO1, estado ? HIGH : LOW);
                            digitalWrite(PIN_IO2, estado ? HIGH : LOW);
                            if (estado == 1 && timerSegundos > 0) {
                                io1TimerStart = millis();
                                io2TimerStart = millis();
                                io1TimerActive = io2TimerActive = true;
                                io1TimerSeconds = io2TimerSeconds = timerSegundos;
                            } else {
                                io1TimerActive = io2TimerActive = false;
                                io1TimerSeconds = io2TimerSeconds = 0;
                            }
                        } else if (salidaId == 1) {
                            pinMode(PIN_IO1, OUTPUT);
                            digitalWrite(PIN_IO1, estado ? HIGH : LOW);
                            if (estado == 1 && timerSegundos > 0) {
                                io1TimerStart = millis();
                                io1TimerActive = true;
                                io1TimerSeconds = timerSegundos;
                            } else {
                                io1TimerActive = false;
                                io1TimerSeconds = 0;
                            }
                        } else if (salidaId == 2) {
                            pinMode(PIN_IO2, OUTPUT);
                            digitalWrite(PIN_IO2, estado ? HIGH : LOW);
                            if (estado == 1 && timerSegundos > 0) {
                                io2TimerStart = millis();
                                io2TimerActive = true;
                                io2TimerSeconds = timerSegundos;
                            } else {
                                io2TimerActive = false;
                                io2TimerSeconds = 0;
                            }
                        }
                        respuesta = "OUT: Pin " + String(salidaId) + " => " + String(estado) + " por " + String(timerSegundos) + "s";
                    } else {
                        respuesta = "Formato OUT inválido o fuera de rango";
                    }
                } else {
                    respuesta = "Formato OUT demasiado corto";
                }
            } else if (comandoProcesar == "INFO") {
                String idStr = String(configLora.IDLora).substring(0, 3);
                String versionStr = Version;
                if (versionStr.length() > 7) versionStr = versionStr.substring(0, 7);
                respuesta = "I:" + idStr +
                            ",C:" + String(configLora.Canal) +
                            ",U:" + (configLora.UART ? "Y" : "N") +
                            ",I:" + (configLora.I2C ? "Y" : "N") +
                            ",V:" + versionStr;
            } else if (comandoProcesar.startsWith("I2C")) {
                String accion = comandoProcesar.substring(4, 5);
                if (accion == "L") {
                    respuesta = "I2C " + String(configLora.I2C ? "activada" : "desactivada");
                } else if (accion == "0") {
                    configLora.I2C = false;
                    ManejoEEPROM::guardarTarjetaConfigEEPROM();
                    respuesta = "I2C deshabilitada";
                } else if (accion == "1") {
                    configLora.I2C = true;
                    ManejoEEPROM::guardarTarjetaConfigEEPROM();
                    ManejoComunicacion::initI2C();
                    respuesta = "I2C activada";
                }
            } else if (comandoProcesar.startsWith("SCANI2C")) {
                if (configLora.I2C) {
                    int encontrados = ManejoComunicacion::scannerI2C();
                    respuesta = "Se encontraron " + String(encontrados) + " I2C";
                } else {
                    respuesta = "I2C desactivada, no se puede escanear";
                }
            } else if (comandoProcesar.startsWith("UART")) {
                String accion = comandoProcesar.substring(5, 6);
                if (accion == "L") {
                    respuesta = "UART " + String(configLora.UART ? "activada" : "desactivada");
                } else if (accion == "0") {
                    configLora.UART = false;
                    ManejoEEPROM::guardarTarjetaConfigEEPROM();
                    respuesta = "UART deshabilitada";
                } else if (accion == "1") {
                    configLora.UART = true;
                    ManejoEEPROM::guardarTarjetaConfigEEPROM();
                    ManejoComunicacion::initUART();
                    respuesta = "UART activada";
                }
            }if (comandoProcesar.startsWith("FORMAT")) {
    // --- Antes de reiniciar, responde a la vecinal remota
    /*if (red == 'L' && configLora.UART && idDestino == configLora.IDLora && !idOrigen.isEmpty()) {
        enviarComandoEstructurado(idOrigen, 'V', "TBL");
        imprimirSerial("Redirigiendo respuesta TBL pre-FORMAT a la vecinal de [" + idOrigen + "] vía LoRa", 'g');
    }*/
    respuesta = "Reiniciando la tarjeta LoRa...";
    delay(1000);
    ManejoEEPROM::borrarTarjetaConfigEEPROM(); 
    esp_restart();
} else if (comandoProcesar.startsWith("RESET")) {
    /*if (red == 'L' && configLora.UART && idDestino == configLora.IDLora && !idOrigen.isEmpty()) {
        enviarComandoEstructurado(idOrigen, 'V', "TBL");
        imprimirSerial("Redirigiendo respuesta TBL pre-RESET a la vecinal de [" + idOrigen + "] vía LoRa", 'g');
    }*/
    respuesta = "Reiniciando el sistema...";
    delay(1000);
    esp_restart();
} else if (comandoProcesar.startsWith("MPROG")) {
    if (!modoProgramacion) { 
        Interfaz::entrarModoProgramacion(); 
    }
    /*if (red == 'L' && configLora.UART && idDestino == configLora.IDLora && !idOrigen.isEmpty()) {
        enviarComandoEstructurado(idOrigen, 'V', "TBL");
        imprimirSerial("Redirigiendo respuesta TBL tras MPROG a la vecinal de [" + idOrigen + "] vía LoRa", 'g');
    }*/
    respuesta = "Entrando a modo programación";
} else if (comandoProcesar == "TEST") {
    Heltec.display->clear();
    Heltec.display->drawString(0, 0, "TEST: Esta es una prueba de LoRa");
    Heltec.display->display();
    unsigned long startTime = millis();
    while (millis() - startTime < 10000) {
        digitalWrite(LED_STATUS, HIGH); delay(100);
        digitalWrite(LED_STATUS, LOW); delay(100);
    }
    /*if (red == 'L' && configLora.UART && idDestino == configLora.IDLora && !idOrigen.isEmpty()) {
        enviarComandoEstructurado(idOrigen, 'V', "TBL");
        imprimirSerial("Redirigiendo respuesta TBL tras TEST a la vecinal de [" + idOrigen + "] vía LoRa", 'g');
    }*/
    respuesta = "TEST completado";
}
        } else if (red == 'V') {
            String comandoVecinal = comandoProcesar + ">" + valorAleatorio;
            ManejoComunicacion::escribirVecinal(comandoVecinal); 
            respuesta = "Comando enviado a vecinal: " + comandoVecinal;
        } else {
            respuesta = "ERR: Red desconocida";
        }
    } else {
        // No es para mí ni broadcast: SOLO ignorar, NUNCA responder ni reenviar aquí.
        imprimirSerial("Comando ignorado, no es para este nodo (" + String(configLora.IDLora) + ") ni para 000. Destino recibido: " + idDestino, 'y');
        respuesta = "IGNORADO: " + idDestino;
    }

    // Truncado de respuesta para LoRa
    const size_t MAX_RESPUESTA_LORA = 70;
    if (red == 'L' && respuesta.length() > MAX_RESPUESTA_LORA) {
        respuesta = respuesta.substring(0, MAX_RESPUESTA_LORA);
        imprimirSerial("Advertencia: respuesta truncada a 70 caracteres", 'y');
    }

    // RESPONDER sólo si NO es respuesta, no está vacía, el origen no está vacío y no soy yo mismo
    if (
        red == 'L' &&
        !respuesta.isEmpty() &&
        !esRespuesta &&
        !idOrigen.isEmpty() &&
        idOrigen != String(configLora.IDLora)
    ) {
        ManejoComunicacion::enviarRespuestaRemota(idOrigen, red, respuesta, valorAleatorio);
    }

    if ((red == 'L' || red == 'V') &&
        configLora.UART &&
        idDestino == configLora.IDLora &&
        !idOrigen.isEmpty())
    {
        if (!comandoProcesar.equals("TBL")) {
            String valorAleatorio = String(random(10, 99));
            String respuestaVecinal = idOrigen + "@V@TBL@" + valorAleatorio;
            enviarComandoEstructurado(idOrigen, 'V', "TBL");
            imprimirSerial("Redirigiendo respuesta TBL a la vecinal de [" + idOrigen + "] vía LoRa", 'g');
        } else {
            imprimirSerial("Evito ciclo: No reenvío comando TBL a la vecinal", 'y');
        }
    }
}