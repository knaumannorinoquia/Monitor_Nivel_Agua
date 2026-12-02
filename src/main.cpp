// Proyecto: Medidor de nivel de agua con alarma y pantalla LCD
// Descripción: Mide el nivel de agua y lo muestra en una pantalla LCD, con alarma de buzzer y LEDs. Al iniciar, tres pulsadores permiten configurar las distancias vacío y lleno; GPIO 27 también silencia la alarma durante la medición.
// Autor: Klaus Naumann
// Fecha: 2/12/2026
// Version: 0.7
// Licencia: MIT License

// Funcionalidades:
// - Medición de distancia con sensor ultrasónico
// - Cálculo del nivel de agua en porcentaje
// - Visualización de la distancia y el nivel en una pantalla LCD I2C
// - Sistema de alarma con buzzer y LEDs (verde, amarillo, rojo)
// - LED verde intermitente cuando se detecta un aumento reciente del nivel
// - Configuración inicial de las distancias vacío y lleno con tres pulsadores
// - GPIO 27 acepta la configuración y silencia la alarma durante la medición
// - API HTTP por WiFi para consultar el nivel actual desde una app Android
// - Se agragaron 3 botones para configurar las distancias vacío y lleno, y un botón para aceptar la configuración. El botón de GPIO 27 silencia la alarma durante la medición.
// - El led verde parpadeará cuando se detecte un aumento reciente del nivel, indicando que el nivel está subiendo. Esto es útil para monitorear el llenado del tanque y detectar cambios en tiempo real.
// - Se agregó un botón de silenciar la alarma (GPIO 27) que permite al usuario silenciar la alarma durante la medición, evitando molestias innecesarias. Esto es útil cuando se está monitoreando el nivel y no se desea que la alarma suene constantemente.
// - Se actualizó la API HTTP para que devuelva un JSON con el nivel de agua y la distancia medida, permitiendo a las aplicaciones externas obtener información en tiempo real sobre el estado del tanque de agua.




#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <WebServer.h>
#include <stdio.h>
#include "secrets.h"

const int TRIG = 5; // GPIO 5 
const int ECHO = 18; // GPIO 4
const int LED_VERDE = 19;
const int LED_AMARILLO = 23;
const int LED_ROJO = 4;
const int BUZZER = 15;
const int BOTON_INCREMENTAR = 25;
const int BOTON_DISMINUIR = 26;
const int BOTON_ACEPTAR_SILENCIO = 27;
const float DISTANCIA_MAXIMA_CONFIG_CM = 400.0;
const float PASO_CONFIG_CM = 1.0;
float DISTANCIA_VACIO_CM = 40.0;
float DISTANCIA_LLENO_CM = 3.0;
const unsigned long INTERVALO_PARPADEO_MS = 500;
const unsigned long ANTIRREBOTE_BOTON_MS = 30;
const unsigned long TIEMPO_RETENCION_LLENADO_MS = 1500;
const float UMBRAL_INCREMENTO_NIVEL_PCT = 5.0;
const unsigned long INTERVALO_RECONEXION_WIFI_MS = 10000;

unsigned long ultimoCambioAlarma = 0;
unsigned long ultimoCambioLecturaBoton = 0;
unsigned long ultimoIncrementoNivel = 0;
unsigned long ultimoCambioLedVerde = 0;
unsigned long ultimoIntentoReconexionWifi = 0;
bool alarmaEncendida = false;
bool nivelCriticoActual = false;
bool buzzerSilenciado = false;
bool lecturaAnteriorBoton = false;
bool botonPresionado = false;
bool nivelAnteriorDisponible = false;
bool llenadoDetectado = false;
bool ledVerdeIntermitente = false;
bool servidorApiIniciado = false;
float nivelAnteriorPorcentaje = 0.0;
float nivelPorcentajeActual = 0.0;
long distanciaActualCm = 0;
bool lecturaNivelValida = false;

LiquidCrystal_I2C lcd(0x27, 16, 2);
WebServer servidor(80);

void responderNivel() {
  servidor.sendHeader("Cache-Control", "no-store");
  servidor.sendHeader("Access-Control-Allow-Origin", "*");
  if (!lecturaNivelValida) {
    servidor.send(503, "application/json",
                  "{\"valido\":false,\"nivel_porcentaje\":null,"
                  "\"distancia_cm\":null}");
    return;
  }

  char respuesta[100];
  snprintf(respuesta, sizeof(respuesta),
           "{\"valido\":true,\"nivel_porcentaje\":%.1f,"
           "\"distancia_cm\":%ld}",
           nivelPorcentajeActual, distanciaActualCm);
  servidor.send(200, "application/json", respuesta);
}

void iniciarWifiApi() {
  servidor.on("/api/nivel", HTTP_GET, responderNivel);
  servidor.on("/", HTTP_GET, responderNivel);
  servidor.onNotFound([]() {
    servidor.send(404, "application/json", "{\"error\":\"no_encontrado\"}");
  });

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.println("Conectando a WiFi...");

  unsigned long inicioConexion = millis();
  while (WiFi.status() != WL_CONNECTED &&
         millis() - inicioConexion < 12000) {
    delay(250);
  }

  if (WiFi.status() == WL_CONNECTED) {
    servidor.begin();
    servidorApiIniciado = true;
    Serial.print("API lista: http://");
    Serial.print(WiFi.localIP());
    Serial.println("/api/nivel");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("WiFi conectado");
    lcd.setCursor(0, 1);
    lcd.print(WiFi.localIP());
    delay(2000);
    lcd.clear();
  } else {
    Serial.println("No se pudo conectar a WiFi; se reintentara.");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("WiFi sin conexion");
    delay(1500);
    lcd.clear();
  }
  ultimoIntentoReconexionWifi = millis();
}

void actualizarWifiApi() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!servidorApiIniciado) {
      servidor.begin();
      servidorApiIniciado = true;
      Serial.print("API lista: http://");
      Serial.print(WiFi.localIP());
      Serial.println("/api/nivel");
    }
    return;
  }

  unsigned long ahora = millis();
  if (ahora - ultimoIntentoReconexionWifi >=
      INTERVALO_RECONEXION_WIFI_MS) {
    ultimoIntentoReconexionWifi = ahora;
    Serial.println("WiFi desconectado; intentando reconectar.");
    WiFi.reconnect();
  }
}

void actualizarBotonSilencio() {
  bool lecturaBoton = digitalRead(BOTON_ACEPTAR_SILENCIO) == LOW;
  unsigned long ahora = millis();

  if (lecturaBoton != lecturaAnteriorBoton) {
    lecturaAnteriorBoton = lecturaBoton;
    ultimoCambioLecturaBoton = ahora;
  }

  if (ahora - ultimoCambioLecturaBoton >= ANTIRREBOTE_BOTON_MS &&
      lecturaBoton != botonPresionado) {
    botonPresionado = lecturaBoton;
    if (botonPresionado) {
      Serial.println("Pulsador GPIO 27 activado");
      if (nivelCriticoActual && !buzzerSilenciado) {
        buzzerSilenciado = true;
        noTone(BUZZER);
        Serial.println("Buzzer silenciado");
      }
    }
  }
}

bool detectarPulsacion(int pin) {
  if (digitalRead(pin) != LOW) {
    return false;
  }

  delay(ANTIRREBOTE_BOTON_MS);
  if (digitalRead(pin) != LOW) {
    return false;
  }

  while (digitalRead(pin) == LOW) {
    delay(10);
  }
  delay(ANTIRREBOTE_BOTON_MS);
  return true;
}

void mostrarConfiguracion(bool editarVacio) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(editarVacio ? "Configurar VACIO" : "Configurar LLENO");
  lcd.setCursor(0, 1);
  lcd.print(editarVacio ? DISTANCIA_VACIO_CM : DISTANCIA_LLENO_CM, 1);
  lcd.print(" cm +/- OK");
}

void configurarDistancias() {
  bool editarVacio = true;
  mostrarConfiguracion(editarVacio);
  Serial.println("Configuracion de distancias:");
  Serial.println("GPIO25: incrementar, GPIO26: disminuir, GPIO27: aceptar");

  while (true) {
    if (detectarPulsacion(BOTON_INCREMENTAR)) {
      if (editarVacio &&
          DISTANCIA_VACIO_CM < DISTANCIA_MAXIMA_CONFIG_CM) {
        DISTANCIA_VACIO_CM += PASO_CONFIG_CM;
      } else if (!editarVacio &&
                 DISTANCIA_LLENO_CM < DISTANCIA_VACIO_CM - PASO_CONFIG_CM) {
        DISTANCIA_LLENO_CM += PASO_CONFIG_CM;
      }
      mostrarConfiguracion(editarVacio);
    } else if (detectarPulsacion(BOTON_DISMINUIR)) {
      if (editarVacio &&
          DISTANCIA_VACIO_CM > DISTANCIA_LLENO_CM + PASO_CONFIG_CM) {
        DISTANCIA_VACIO_CM -= PASO_CONFIG_CM;
      } else if (!editarVacio && DISTANCIA_LLENO_CM > PASO_CONFIG_CM) {
        DISTANCIA_LLENO_CM -= PASO_CONFIG_CM;
      }
      mostrarConfiguracion(editarVacio);
    } else if (detectarPulsacion(BOTON_ACEPTAR_SILENCIO)) {
      if (editarVacio) {
        editarVacio = false;
        mostrarConfiguracion(editarVacio);
      } else {
        Serial.print("Distancia vacio aceptada: ");
        Serial.print(DISTANCIA_VACIO_CM, 1);
        Serial.println(" cm");
        Serial.print("Distancia lleno aceptada: ");
        Serial.print(DISTANCIA_LLENO_CM, 1);
        Serial.println(" cm");
        lcd.clear();
        return;
      }
    }
    delay(10);
  }
}

void actualizarAlarma(bool nivelCritico, bool ledRojoFijo) {
  unsigned long ahora = millis();
  nivelCriticoActual = nivelCritico;
  if (!nivelCritico) {
    if (alarmaEncendida) {
      noTone(BUZZER);
      alarmaEncendida = false;
    }
    buzzerSilenciado = false;
    ultimoCambioAlarma = ahora;
    digitalWrite(LED_ROJO, ledRojoFijo ? HIGH : LOW);
    return;
  }

  if (ahora - ultimoCambioAlarma >= INTERVALO_PARPADEO_MS) {
    ultimoCambioAlarma = ahora;
    alarmaEncendida = !alarmaEncendida;
    if (alarmaEncendida && !buzzerSilenciado) {
      tone(BUZZER, 2000);
    } else {
      noTone(BUZZER);
    }
  }
  digitalWrite(LED_ROJO, alarmaEncendida ? HIGH : LOW);
}

void actualizarLedVerde(float nivelPorcentaje) {
  unsigned long ahora = millis();
  bool aumentoDetectado =
      nivelAnteriorDisponible &&
      nivelPorcentaje > nivelAnteriorPorcentaje + UMBRAL_INCREMENTO_NIVEL_PCT;

  if (aumentoDetectado) {
    ultimoIncrementoNivel = ahora;
    if (!llenadoDetectado) {
      llenadoDetectado = true;
      ledVerdeIntermitente = true;
      ultimoCambioLedVerde = ahora;
    }
  }

  nivelAnteriorPorcentaje = nivelPorcentaje;
  nivelAnteriorDisponible = true;

  if (llenadoDetectado &&
      ahora - ultimoIncrementoNivel > TIEMPO_RETENCION_LLENADO_MS) {
    llenadoDetectado = false;
  }

  if (llenadoDetectado) {
    if (ahora - ultimoCambioLedVerde >= INTERVALO_PARPADEO_MS) {
      ultimoCambioLedVerde = ahora;
      ledVerdeIntermitente = !ledVerdeIntermitente;
    }
    digitalWrite(LED_VERDE, ledVerdeIntermitente ? HIGH : LOW);
  } else {
    ledVerdeIntermitente = nivelPorcentaje >= 70.0;
    digitalWrite(LED_VERDE, ledVerdeIntermitente ? HIGH : LOW);
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(TRIG, OUTPUT);
  pinMode(ECHO, INPUT);
  pinMode(LED_VERDE, OUTPUT);
  pinMode(LED_AMARILLO, OUTPUT);
  pinMode(LED_ROJO, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  pinMode(BOTON_INCREMENTAR, INPUT_PULLUP);
  pinMode(BOTON_DISMINUIR, INPUT_PULLUP);
  pinMode(BOTON_ACEPTAR_SILENCIO, INPUT_PULLUP);
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  configurarDistancias();
  iniciarWifiApi();
  lcd.setCursor(0, 0);
  lcd.print("Dist: -- cm");
  lcd.setCursor(0, 1);
  lcd.print("Nivel: ---%");
}

void loop() {
  actualizarWifiApi();
  digitalWrite(TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG, LOW);
  long duracion = pulseIn(ECHO, HIGH, 30000);
  long distancia = duracion / 58;
  Serial.print("Distancia: ");
  Serial.print(distancia);
  Serial.println(" cm");

  lcd.setCursor(0, 0);
  lcd.print("                ");
  lcd.setCursor(0, 1);
  lcd.print("                ");
  if (duracion == 0) {
    lecturaNivelValida = false;
    lcd.setCursor(0, 0);
    lcd.print("Sin lectura");
    lcd.setCursor(0, 1);
    lcd.print("Nivel: ---%");
    nivelAnteriorDisponible = false;
    llenadoDetectado = false;
    digitalWrite(LED_VERDE, LOW);
    digitalWrite(LED_AMARILLO, LOW);
    actualizarAlarma(false, false);
  } else {
    float nivelPorcentaje =
        (DISTANCIA_VACIO_CM - distancia) * 100.0 /
        (DISTANCIA_VACIO_CM - DISTANCIA_LLENO_CM);
    if (nivelPorcentaje < 0.0) {
      nivelPorcentaje = 0.0;
    } else if (nivelPorcentaje > 100.0) {
      nivelPorcentaje = 100.0;
    }
    distanciaActualCm = distancia;
    nivelPorcentajeActual = nivelPorcentaje;
    lecturaNivelValida = true;

    lcd.setCursor(0, 0);
    lcd.print("Dist: ");
    lcd.print(distancia);
    lcd.print(" cm");
    lcd.setCursor(0, 1);
    lcd.print("Nivel: ");
    lcd.print(nivelPorcentaje, 1);
    lcd.print("%");

    actualizarLedVerde(nivelPorcentaje);
    digitalWrite(LED_AMARILLO,
                 nivelPorcentaje >= 25.0 && nivelPorcentaje < 70.0 ? HIGH : LOW);
    Serial.print("Nivel: ");
    Serial.print(nivelPorcentaje, 1);
    Serial.println("%");
    actualizarAlarma(nivelPorcentaje < 10.0, nivelPorcentaje < 25.0);
  }

  for (int i = 0; i < 50; i++) {
    actualizarBotonSilencio();
    if (WiFi.status() == WL_CONNECTED && servidorApiIniciado) {
      servidor.handleClient();
    }
    delay(10);
  }
}