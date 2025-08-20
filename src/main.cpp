#include <Arduino.h>
#include "driver/rtc_io.h"
#include "TerminalColors.h"
#include <WiFi.h>
#include <esp_now.h>
#include "esp_wifi.h"
#include <esp_sleep.h>
#include <Preferences.h> //nvs

Preferences prefs;

// ← CAMBIA ESTA MAC POR LA DEL ESP32 MASTER
uint8_t masterAddress[] = {0x14, 0x33, 0x5C, 0x53, 0xAA, 0x50}; // Ejemplo

// MAC del CLIENTE ESP32
// uint8_t clientAddress[] = {0x84, 0x0D, 0x8E, 0xE7, 0xC4, 0x10}; //

// Pines de interrupción
#define PIN_SENSOR GPIO_NUM_12 // EXT0: Sensor (activo en HIGH)
#define PIN_BOTON GPIO_NUM_13  // EXT1: Botón (activo en LOW)
#define ACTION_PIN GPIO_NUM_25 // Pin que se activa al recibir ACK
#define pinled 2

// Bandera para saber si se recibió un paquete
volatile bool packetReceived = false;
String lastMessage = "";

void disableUnusedPins()
{
  for (gpio_num_t pin = GPIO_NUM_0; pin <= GPIO_NUM_39; pin = (gpio_num_t)(pin + 1))
  {
    // Excluir los pines que sí usas activamente
    if (pin == PIN_SENSOR || pin == PIN_BOTON || pin == ACTION_PIN || pin == pinled)
      continue;

    // Excluir los pines de UART0
    if (pin >= GPIO_NUM_0 && pin <= GPIO_NUM_3)
      continue;

    // Evita pines de SPI flash (si estás usando el modo flash por default)
    if (pin >= GPIO_NUM_6 && pin <= GPIO_NUM_11)
      continue;

    if (pin >= 24 && pin <= 31)
      continue;

    if (pin == 37 || pin == 38)
      continue;

    // Evita pines reservados internamente en modulos
    if (pin == 16 || pin == 17 || pin == GPIO_NUM_20 || pin == GPIO_NUM_28 || pin == GPIO_NUM_29)
      continue;

    // Si el pin es válido para RTC, lo desactivas también ahí
    if (rtc_gpio_is_valid_gpio(pin))
    {
      Serial.print("Deshabilitando pin rtc: ");
      Serial.println(pin);
      // Deshabilita pullups/pulldowns y lo deja inactivo
      rtc_gpio_pullup_dis(pin);
      rtc_gpio_pulldown_dis(pin);

      // Intenta ponerlo como deshabilitado
      rtc_gpio_set_direction(pin, RTC_GPIO_MODE_DISABLED);
    }

    // Aun si no es RTC, desactívalo como GPIO regular
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_DISABLE);
    Serial.print("Deshabilitando pin digital: ");
    Serial.println(pin);
  }
}

// Callback al recibir paquete
void onReceive(const uint8_t *mac_addr, const uint8_t *data, int len)
{
  Serial.print("📩 Paquete recibido del Master: ");
  for (int i = 0; i < 6; i++)
  {
    Serial.printf("%02X", mac_addr[i]);
    if (i < 5)
      Serial.print(":");
  }

  lastMessage = String((char *)data, len);
  Serial.print(" → ");
  Serial.println(lastMessage);

  packetReceived = true;
}

// Enviar respuesta al MASTER
void sendMessage()
{
  const char *ackMsg = "ACK: recibido";
  esp_err_t result = esp_now_send(masterAddress, (uint8_t *)ackMsg, strlen(ackMsg));
  if (result == ESP_OK)
  {
    Serial.println("📤 Respuesta enviada al MASTER");
    digitalWrite(pinled, HIGH);
    delay(300);
    digitalWrite(pinled, LOW);
    delay(300);
  }
  else
  {
    Serial.printf("❌ Error al enviar ACK: %d\n", result);
  }
}

void enterLightSleep()
{
  Serial.println("Entrando en Light Sleep...");
  Serial.flush();
  esp_light_sleep_start(); // Se suspende hasta evento WiFi
  Serial.println("🌞 Despertado por evento WiFi");
}

void setup()
{
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n🔋 ESP32 Cliente iniciando...");

  // Acción tras recibir respuesta
  pinMode(ACTION_PIN, OUTPUT);
  digitalWrite(ACTION_PIN, LOW);

  // Led de notificacion ESPNOW
  pinMode(pinled, OUTPUT);

  disableUnusedPins(); // Desactivar pines innecesarios

  prefs.begin("estado", false); // Abrir namespace

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  Serial.print("⚡ Wakeup cause: ");
  Serial.println(cause);

  // Si despertó por el SENSOR (EXT1)
  if (cause == ESP_SLEEP_WAKEUP_EXT1)
  {
    Serial.println("🟢 Despertado por SENSOR (EXT1)");

    // Guardar bandera en NVS
    prefs.putBool("ext1_flag", true);
    Serial.println("📌 Bandera EXT1 registrada en NVS");

    // Inicializar WiFi y ESPNOW
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();

    esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE);

    if (esp_now_init() != ESP_OK)
    {
      Serial.println("❌ Error al iniciar ESPNOW");
      return;
    }

    esp_now_register_recv_cb(onReceive);

    // Registrar al MASTER
    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, masterAddress, 6);
    peerInfo.channel = 0;
    peerInfo.encrypt = false;

    if (!esp_now_is_peer_exist(masterAddress))
    {
      if (esp_now_add_peer(&peerInfo) != ESP_OK)
      {
        Serial.println("❌ No se pudo agregar peer");
        return;
      }
    }

    // Habilitar ahorro de energía por WiFi y preparar wakeup por recepcion de mensaje ESPNOW
    esp_sleep_enable_wifi_wakeup();
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM); //  WiFi.setSleep(true);

    while (!packetReceived)
    {
      // Light Sleep hasta recibir ACK
      packetReceived = false;
      // enterLightSleep();

      Serial.println("⚠️ No se recibió ACK o fue inválido");

      // Dormir de nuevo
      Serial.println("😴 Volviendo a Deep Sleep...");
      delay(2500);
    }

    // enterLightSleep();

    if (packetReceived && lastMessage == "Hola desde MASTER")
    {
      Serial.println("✅ Mensaje del Master válido recibido. Activando pin...");
      digitalWrite(ACTION_PIN, HIGH);
      delay(2000);
      digitalWrite(ACTION_PIN, LOW);

      // Limpiar bandera de EXT1 en NVS
      prefs.putBool("ext1_flag", false);
      Serial.println("🚫 Bandera EXT1 borrada en NVS");

      digitalWrite(pinled, HIGH);
      delay(300);
      digitalWrite(pinled, LOW);
      delay(300);
      digitalWrite(pinled, HIGH);
      delay(300);
      digitalWrite(pinled, LOW);
      delay(300);

      lastMessage = "";

      // Enviar mensaje
      sendMessage();
    }
  }

  // Si despertó por el BOTÓN (EXT0)
  else if (cause == ESP_SLEEP_WAKEUP_EXT0)
  {
    Serial.println("🔵 Despertado por BOTÓN (EXT0)");

    // Leer contador actual
    uint32_t count = prefs.getUInt("ext0_count", 0);
    count++;
    prefs.putUInt("ext0_count", count);
    Serial.printf("🔁 Contador EXT0 incrementado: %u\n", count);

    Serial.println("😴 Volviendo a Deep Sleep...");
    delay(500);
  }
  else
  {
    Serial.println("[INFO] Encendido normal o por otra causa");
  }

  // Configurar wakeup EXT0: boton activo en HIGH
  esp_sleep_enable_ext0_wakeup(PIN_BOTON, 1);

  // Configurar wakeup EXT1: sensor activo en LOW
  esp_sleep_enable_ext1_wakeup(1ULL << PIN_SENSOR, ESP_EXT1_WAKEUP_ANY_HIGH);

  prefs.end(); // Cerrar NVS

  delay(200);
  Serial.println("😴 Entrando a Deep Sleep...");
  esp_deep_sleep_start();
}

void loop()
{
  // No se usa
}