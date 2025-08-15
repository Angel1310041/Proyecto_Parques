#include <Arduino.h>
#include <SPI.h>
#include <RadioLib.h>
#include "heltec.h"
#include "config.h"
#include "pantalla.h"
#include "comunicacion.h"
#include "eeprom.h"
#include "hardware.h"
#include "interfaz.h"
#include "freertos/queue.h"

SX1262 lora = new Module(LORA_CS, LORA_DIO1, LORA_RST, LORA_BUSY);
String Version = "4.2.1.1";
volatile bool receivedFlag = false;
bool modoProgramacion = false;

TaskHandle_t tareaComandosSerial = NULL;
TaskHandle_t tareaComandosVecinal = NULL;
TaskHandle_t tareaComandosLoRa = NULL;
TaskHandle_t tareaRFReceiver = NULL;
TaskHandle_t tareaLoraTx = NULL;

extern String ultimoComandoRecibido; 
#define MSG_ID_BUFFER_SIZE 16
String msgIdBuffer[MSG_ID_BUFFER_SIZE];
int msgIdBufferIndex = 0;

#define MAX_NODOS_ACTIVOS 32
String nodosActivos[MAX_NODOS_ACTIVOS];
int numNodosActivos = 0;
String mensaje = "";

#define LORA_TX_QUEUE_SIZE 8
typedef struct {
    String destino;
    String comando;
    char red;
    String valorAleatorio;
} LoraTxMsg;
QueueHandle_t loraTxQueue = NULL;

void imprimirSerial(String mensaje, char color) {
  String colorCode;
  switch (color) {
    case 'r': colorCode = "\033[31m"; break; 
    case 'g': colorCode = "\033[32m"; break; 
    case 'b': colorCode = "\033[34m"; break; 
    case 'y': colorCode = "\033[33m"; break; 
    case 'c': colorCode = "\033[36m"; break; 
    case 'm': colorCode = "\033[35m"; break; 
    case 'w': colorCode = "\033[37m"; break; 
    default: colorCode = "\033[0m"; 
  }
  Serial.print(colorCode);
  Serial.println(mensaje);
  Serial.print("\033[0m");
}

void agregarNodoActivo(const String& id) {
    for (int i = 0; i < numNodosActivos; i++)
        if (nodosActivos[i] == id) return;
    if (numNodosActivos < MAX_NODOS_ACTIVOS)
        nodosActivos[numNodosActivos++] = id;
}

void limpiarNodosActivos() { numNodosActivos = 0; }

void mostrarNodosActivos() {
    Serial.println("Nodos activos detectados:");
    for (int i = 0; i < numNodosActivos; i++)
        Serial.println(" - " + nodosActivos[i]);
}

String generarMsgID() { return String(configLora.IDLora) + "-" + String(millis()); }

bool esMsgDuplicado(const String& msgId) {
    for (int i = 0; i < MSG_ID_BUFFER_SIZE; i++)
        if (msgIdBuffer[i] == msgId) return true;
    return false;
}

void guardarMsgID(const String& msgId) {
    msgIdBuffer[msgIdBufferIndex] = msgId;
    msgIdBufferIndex = (msgIdBufferIndex + 1) % MSG_ID_BUFFER_SIZE;
}

void setFlag() { receivedFlag = true; }

void encolarTransmisionLoRa(const String& destino, char red, const String& comando, const String& valorAleatorio) {
    LoraTxMsg msg;
    msg.destino = destino;
    msg.comando = comando;
    msg.red = red;
    msg.valorAleatorio = valorAleatorio;
    if (xQueueSend(loraTxQueue, &msg, 0) != pdPASS) {
        imprimirSerial("Cola LoRa llena, no se pudo encolar el mensaje.", 'r');
    }
}

void tareaLoraTransmit(void *pvParameters) {
    LoraTxMsg msg;
    while (true) {
        if (xQueueReceive(loraTxQueue, &msg, portMAX_DELAY) == pdPASS) {
            esp_task_wdt_reset();
            int numAzar = msg.valorAleatorio.length() > 0 ? msg.valorAleatorio.toInt() : random(10, 99);
            String paqueteMsg = msg.destino + "@" + msg.red + "@" + msg.comando + "@" + String(numAzar);
            String siguienteHop = msg.destino, msgID = String(configLora.IDLora) + "-" + String(millis());
            char paquete[256];
            snprintf(paquete, sizeof(paquete), "ORIG:%s|DEST:%s|MSG:%s|HOP:%s|CANAL:%d|ID:%s",
                configLora.IDLora, msg.destino.c_str(), paqueteMsg.c_str(), siguienteHop.c_str(), configLora.Canal, msgID.c_str());
            imprimirSerial("Enviando comando estructurado a HOP:" + siguienteHop + " por canal " + String(configLora.Canal), 'c');
            lora.standby();
            int resultado = lora.transmit(paquete);
            esp_task_wdt_reset();
            lora.startReceive();
            if (resultado == RADIOLIB_ERR_NONE) {
                imprimirSerial("Comando enviado correctamente.", 'g');
                Hardware::manejarComandoPorFuente("lora");
                guardarMsgID(msgID);
            } else {
                imprimirSerial("Error al enviar: " + String(resultado), 'r');
                mostrarError("Error al enviar: " + String(resultado));
            }
            vTaskDelay(10 / portTICK_PERIOD_MS);
        }
    }
}

void enviarComandoEstructurado(const String& destino, char red, const String& comando) {
    String valorAleatorio = String(random(10, 99));
    encolarTransmisionLoRa(destino, red, comando, valorAleatorio);
}


void recibirComandoSerial(void *pvParameters) {
    imprimirSerial("Esperando comandos por Serial...", 'b');
    tareaComandosSerial = xTaskGetCurrentTaskHandle();
    String comandoSerial = "";
    String respuesta;
    while (true) {
        comandoSerial = ManejoComunicacion::leerSerial();
        comandoSerial.trim();

        if (!comandoSerial.isEmpty()) {
            imprimirSerial("Comando recibido por Serial: " + comandoSerial, 'y');
            Hardware::manejarComandoPorFuente("serial");
            int idx1 = comandoSerial.indexOf('@');
            int idx2 = comandoSerial.indexOf('@', idx1 + 1);
            int idx3 = comandoSerial.indexOf('@', idx2 + 1);
            if (idx1 > 0 && idx2 > idx1 && idx3 > idx2) {
                String destino = comandoSerial.substring(0, idx1);
                char red = comandoSerial.charAt(idx1 + 1);
                String comando = comandoSerial.substring(idx2 + 1, idx3);

                if (strcmp(destino.c_str(), configLora.IDLora) == 0 || strcmp(destino.c_str(), "000") == 0) {
                    imprimirSerial("Procesando comando serial localmente (destino: " + destino + ").", 'g');
                    ManejoComunicacion::procesarComando(comandoSerial, respuesta, String(configLora.IDLora));
                    if (!respuesta.isEmpty()) {
                        imprimirSerial("Respuesta local: " + respuesta, 'g');
                    }
                    if (strcmp(destino.c_str(), "000") == 0) {
                        enviarComandoEstructurado(destino, red, comando);
                    }
                } else {
                    enviarComandoEstructurado(destino, red, comando);
                }
            } else {
                imprimirSerial("Formato inválido. Usa: ID@R@CMD@##", 'r');
                //mostrarInfo("Formato invalido. Usa: ID@R@CMD@##");
                mostrarEstadoLoRa(String(configLora.IDLora), String(configLora.Canal), Version);

            }
            ultimoComandoRecibido = comandoSerial;
        }
        esp_task_wdt_reset();
        vTaskDelay(100 / portTICK_PERIOD_MS);
    }
    vTaskDelete(NULL);
}

void recibirComandosLoRa(void *pvParameters) {
    imprimirSerial("Esperando comandos por LoRa...", 'b');
    tareaComandosLoRa = xTaskGetCurrentTaskHandle();
    String msg;

    while (true) {
        if (receivedFlag) {
            receivedFlag = false;
            int state = lora.readData(msg); 
            Hardware::manejarComandoPorFuente("lora");
            if (state == RADIOLIB_ERR_NONE) {
                imprimirSerial("Paquete LoRa recibido: " + msg, 'c');
                
                // --- FILTRO DE DUPLICADOS POR ID ---
                int idxId = msg.indexOf("ID:");
                int idxPipeId = msg.indexOf("|", idxId);
                String msgId = "";
                if (idxId != -1) {
                    if (idxPipeId != -1)
                        msgId = msg.substring(idxId + 3, idxPipeId);
                    else
                        msgId = msg.substring(idxId + 3);
                    msgId.trim();
                }
                if (!msgId.isEmpty() && esMsgDuplicado(msgId)) {
                    imprimirSerial("Mensaje duplicado recibido, ignorando. ID: " + msgId, 'y');
                    lora.startReceive();
                    mostrarEstadoLoRa(String(configLora.IDLora), String(configLora.Canal), Version);
                    continue;
                }
                if (!msgId.isEmpty()) {
                    guardarMsgID(msgId);
                }

                String destinoRecibido = "";
                int idxDest = msg.indexOf("DEST:");
                int idxPipeDest = msg.indexOf("|", idxDest);
                if (idxDest != -1 && idxPipeDest != -1) {
                    destinoRecibido = msg.substring(idxDest + 5, idxPipeDest);
                    destinoRecibido.trim();
                }

                if (strcmp(destinoRecibido.c_str(), configLora.IDLora) == 0 || strcmp(destinoRecibido.c_str(), "000") == 0) {
                    imprimirSerial("Comando LoRa procesado (destino: " + destinoRecibido + ").", 'g');
                    
                    int idxMsg = msg.indexOf("MSG:");
                    int idxPipe = msg.indexOf("|", idxMsg);
                    if (idxMsg != -1) {
                        String comandoRecibido;
                        String respuesta;
                        if (idxPipe != -1)
                            comandoRecibido = msg.substring(idxMsg + 4, idxPipe);
                        else
                            comandoRecibido = msg.substring(idxMsg + 4);
                        comandoRecibido.trim();

                        // --- FILTRO ROBUSTO: Si es una respuesta, NO procesar ---
                        int idx1 = comandoRecibido.indexOf('@');
                        int idx2 = comandoRecibido.indexOf('@', idx1 + 1);
                        int idx3 = comandoRecibido.indexOf('@', idx2 + 1);
                        if (idx1 > 0 && idx2 > idx1 && idx3 > idx2) {
                            String comando = comandoRecibido.substring(idx2 + 1, idx3);
                            if (comando.indexOf("RESP:") != -1) {
                                imprimirSerial("Mensaje recibido es una respuesta (detectado RESP:), no se procesa como comando.", 'c');
                                //mostrarMensajeRecibido("RESPUESTA", comandoRecibido);
                                lora.startReceive();
                                mostrarEstadoLoRa(String(configLora.IDLora), String(configLora.Canal), Version);
                                continue; // NO PROCESAR
                            }
                        } else {
                            imprimirSerial("Formato de comando LoRa inválido, ignorando.", 'y');
                            lora.startReceive();
                            mostrarEstadoLoRa(String(configLora.IDLora), String(configLora.Canal), Version);
                            continue;
                        }

                        // Si no es respuesta ni duplicado, procesar normalmente
                        String origen = ""; 
                        int idxOrig = msg.indexOf("ORIG:");
                        int idxPipeOrig = msg.indexOf("|", idxOrig);
                        if (idxOrig != -1 && idxPipeOrig != -1) {
                            origen = msg.substring(idxOrig + 5, idxPipeOrig);
                        }
                        //mostrarMensajeRecibido(origen, comandoRecibido); 
                        ManejoComunicacion::procesarComando(comandoRecibido, respuesta, origen); 
                        ultimoComandoRecibido = comandoRecibido;
                    } else {
                        imprimirSerial("Paquete LoRa recibido sin campo MSG: " + msg, 'y');
                    }
                } else {
                    imprimirSerial("Paquete LoRa para otro destino (" + destinoRecibido + "), ignorando.", 'y');
                }
            } else {
                imprimirSerial("Error al recibir LoRa: " + String(state), 'r');
                mostrarError("Error al recibir LoRa: " + String(state));
            }
            lora.startReceive();
            mostrarEstadoLoRa(String(configLora.IDLora), String(configLora.Canal), Version);
        }
        esp_task_wdt_reset();
        vTaskDelay(100 / portTICK_PERIOD_MS);
    }
    vTaskDelete(NULL);
}

void recibirComandosVecinal(void *pvParameters) {
  imprimirSerial("Esperando comandos por UART (Vecinal)...", 'b');
  tareaComandosVecinal = xTaskGetCurrentTaskHandle();
  String comandoVecinal = "";
  String respuesta;
  while (true) {
    comandoVecinal = ManejoComunicacion::leerVecinal();
    comandoVecinal.trim();

    if (!comandoVecinal.isEmpty()) {
      int idx1 = comandoVecinal.indexOf('@');
      int idx2 = comandoVecinal.indexOf('@', idx1 + 1);
      int idx3 = comandoVecinal.indexOf('@', idx2 + 1);

      if (idx1 > 0 && idx2 > idx1 && idx3 > idx2) {
        String destino = comandoVecinal.substring(0, idx1);
        char red = comandoVecinal.charAt(idx1 + 1);
        String comando = comandoVecinal.substring(idx2 + 1, idx3);

        if (strcmp(destino.c_str(), configLora.IDLora) == 0 || strcmp(destino.c_str(), "000") == 0) {
          ManejoComunicacion::procesarComando(comandoVecinal, respuesta, String(configLora.IDLora));
          if (!respuesta.isEmpty()) {
            imprimirSerial("Respuesta: " + respuesta, 'g');
          }
          if (strcmp(destino.c_str(), "000") == 0) {
            enviarComandoEstructurado(destino, red, comando);
          }
        } else {
          enviarComandoEstructurado(destino, red, comando);
        }
      } else {
        imprimirSerial("Formato inválido. Usa: ID@R@CMD@##", 'r');
        //mostrarInfo("Formato invalido. Usa: ID@R@CMD@##");
        mostrarEstadoLoRa(String(configLora.IDLora), String(configLora.Canal), Version);
      }
      ultimoComandoRecibido = comandoVecinal;
    }
    esp_task_wdt_reset();
    vTaskDelay(200 / portTICK_PERIOD_MS);
  }
  vTaskDelete(NULL);
}

void tareaLecturaRF(void *pvParameters) {
    imprimirSerial("Tarea de lectura RF iniciada...", 'c');
    while (true) {
        ManejoComunicacion::leerRFReceiver();
        vTaskDelay(50 / portTICK_PERIOD_MS);
    }
    vTaskDelete(NULL);
}

void setup() {
    configLora.DEBUG = true; 
    Serial.begin(9600);
    delay(1000);

    Heltec.begin(false, false, true);
    inicializarPantalla();

    Hardware::inicializar();
    ManejoComunicacion::inicializar();
    ManejoEEPROM::leerTarjetaEEPROM(); 
    configurarDisplay(configLora.Pantalla);
    pinMode(BOTON_MODO_PROG, INPUT_PULLUP);
    if (strlen(configLora.IDLora) == 0) {
        imprimirSerial("ID no encontrado en memoria, usando valor por defecto.", 'r');
        strcpy(configLora.IDLora, "001");
        ManejoEEPROM::guardarTarjetaConfigEEPROM();
    } else {
        imprimirSerial("ID cargado de memoria: " + String(configLora.IDLora), 'g');
        //mostrarInfo("ID cargado: " + String(configLora.IDLora));
    }

    if (configLora.Canal < 0 || configLora.Canal > 8) {
        imprimirSerial("Canal no válido en memoria, usando valor por defecto.", 'r');
        configLora.Canal = 0;
        ManejoEEPROM::guardarTarjetaConfigEEPROM();
    } else {
        imprimirSerial("Canal cargado de memoria: " + String(configLora.Canal) + " (" + String(canales[configLora.Canal], 1) + " MHz)", 'g');
        //mostrarInfo("Canal cargado: " + String(configLora.Canal));
    }

    if (lora.begin(canales[configLora.Canal]) != RADIOLIB_ERR_NONE) {
        imprimirSerial("LoRa init failed!", 'r'); mostrarError("LoRa init failed!"); while (true);
    }
lora.setOutputPower(17);         // Potencia máxima (hasta 22dBm, ajusta según regulaciones/región)
    lora.setSpreadingFactor(11);     // SF11 = buen alcance sin perder mucha velocidad
    lora.setBandwidth(62.5);         // 62.5kHz BW (mejor sensibilidad que 125kHz)
    lora.setCodingRate(6);           // CR 4/6 (valor 6 en RadioLib)
    lora.setSyncWord(0x12);          // Sync Word público
    lora.setPreambleLength(12);      // Preambulo largo para robustez
    lora.setCRC(true);               // Habilita CRC en RadioLib

    lora.setDio1Action(setFlag);     // Callback para notificación de paquete recibido
    lora.startReceive();            // Habilita CRC
    pinMode(LED_STATUS, OUTPUT);

    imprimirSerial("LoRa ready.", 'g');
    imprimirSerial("ID de este nodo: " + String(configLora.IDLora), 'c');
    imprimirSerial("Canal: " + String(configLora.Canal) + " (" + String(canales[configLora.Canal], 1) + " MHz)", 'c');
    imprimirSerial("Escribe en el formato: ID@R@CMD@##", 'y');
    imprimirSerial("Ejemplo: A01@L@GETID@42", 'y');
    imprimirSerial("Version:" + Version, 'm');

    mostrarEstadoLoRa(String(configLora.IDLora), String(configLora.Canal), Version);

    // --- Inicializa la cola y la tarea de transmisión LoRa ---
    loraTxQueue = xQueueCreate(LORA_TX_QUEUE_SIZE, sizeof(LoraTxMsg));
    if (loraTxQueue == NULL) {
        imprimirSerial("Error al crear la cola de transmisión LoRa.", 'r');
        while (true);
    }
    xTaskCreatePinnedToCore(
        tareaLoraTransmit,
        "LoRa TX",
        4096,
        NULL,
        1,
        &tareaLoraTx,
        1
    );

    if (!modoProgramacion && tareaComandosSerial == NULL && configLora.DEBUG) {
      imprimirSerial("Iniciando tarea de recepcion de comandos Seriales...", 'c');
      xTaskCreatePinnedToCore(
        recibirComandoSerial,
        "Comandos Seriales",
        5120,
        NULL,
        1,
        &tareaComandosSerial,
        0
      );
      imprimirSerial("Tarea de recepcion de comandos Seriales iniciada", 'c');
    }

    if (!modoProgramacion && tareaComandosLoRa == NULL) {
      imprimirSerial("Iniciando tarea de recepcion de comandos LoRa...", 'c');
      xTaskCreatePinnedToCore(
        recibirComandosLoRa,
        "Comandos LoRa",
        5120,
        NULL,
        1,
        &tareaComandosLoRa,
        0
      );
      imprimirSerial("Tarea de recepcion de comandos LoRa iniciada", 'c');
    }

    if (!modoProgramacion && tareaComandosVecinal == NULL && configLora.UART) {
      imprimirSerial("Iniciando tarea de recepcion de comandos Vecinal...", 'c');
      xTaskCreatePinnedToCore(
        recibirComandosVecinal,
        "Comandos Vecinales",
        5120,
        NULL,
        1,
        &tareaComandosVecinal,
        0
      );
      imprimirSerial("Tarea de recepcion de comandos Vecinal iniciada", 'c');
    }

    if (tareaRFReceiver == NULL) {
      imprimirSerial("Iniciando tarea de lectura RF...", 'c');
      xTaskCreatePinnedToCore(
        tareaLecturaRF,
        "Lectura RF",
        4096,
        NULL,
        1,
        &tareaRFReceiver,
        1
      );
      imprimirSerial("Tarea de lectura RF iniciada", 'c');
    }
}

void loop() {
    vTaskDelay(100 / portTICK_PERIOD_MS);
    modoprogporbotonfisico();
    ManejoComunicacion::gestionarTimersSalidas();
    /*if (io1TimerActive && (millis() - io1TimerStart >= IO_TIMEOUT_MS)) {
        digitalWrite(PIN_IO1, LOW);
        io1TimerActive = false;
        io1TimerStart = 0;
        imprimirSerial("PIN_IO1 apagado automáticamente tras 5 minutos.", 'y');
    }
    if (io2TimerActive && (millis() - io2TimerStart >= IO_TIMEOUT_MS)) {
        digitalWrite(PIN_IO2, LOW);
        io2TimerActive = false;
        io2TimerStart = 0;
        imprimirSerial("PIN_IO2 apagado automáticamente tras 5 minutos.", 'y');
    }*/
}