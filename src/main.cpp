// Proyecto: Medidor de nivel de agua con alarma y pantalla LCD
// Descripción: Este proyecto utiliza un sensor ultrasónico para medir el nivel de agua en un tanque y muestra la distancia y el nivel en porcentaje en una pantalla LCD. Además, tiene un sistema de alarma con un buzzer y LEDs que indican el nivel de agua. Un botón permite silenciar la alarma temporalmente.
// Autor: Klaus Naumann
// Fecha: 2024-06-15
// Version: 0.3
// Licencia: MIT License

// Funcionalidades:
// - Medición de distancia con sensor ultrasónico
// - Cálculo del nivel de agua en porcentaje
// - Visualización de la distancia y el nivel en una pantalla LCD I2C
// - Sistema de alarma con buzzer y LEDs (verde, amarillo, rojo)
// - Botón para silenciar la alarma temporalmente



#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

const int TRIG = 5; // GPIO 5 
const int ECHO = 18; // GPIO 4
const int LED_VERDE = 19;
const int LED_AMARILLO = 23;
const int LED_ROJO = 4;
const int BUZZER = 15;
const int BOTON_SILENCIO = 27;
const float DISTANCIA_VACIO_CM = 40.0;
const float DISTANCIA_LLENO_CM = 3.0;
const unsigned long INTERVALO_PARPADEO_MS = 500;
const unsigned long ANTIRREBOTE_BOTON_MS = 30;

unsigned long ultimoCambioAlarma = 0;
unsigned long ultimoCambioLecturaBoton = 0;
bool alarmaEncendida = false;
bool nivelCriticoActual = false;
bool buzzerSilenciado = false;
bool lecturaAnteriorBoton = false;
bool botonPresionado = false;

LiquidCrystal_I2C lcd(0x27, 16, 2);

void actualizarBotonSilencio() {
  bool lecturaBoton = digitalRead(BOTON_SILENCIO) == LOW;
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

void setup() {
  Serial.begin(115200);
  pinMode(TRIG, OUTPUT);
  pinMode(ECHO, INPUT);
  pinMode(LED_VERDE, OUTPUT);
  pinMode(LED_AMARILLO, OUTPUT);
  pinMode(LED_ROJO, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  pinMode(BOTON_SILENCIO, INPUT_PULLUP);
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Dist: -- cm");
  lcd.setCursor(0, 1);
  lcd.print("Nivel: ---%");
}

void loop() {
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
    lcd.setCursor(0, 0);
    lcd.print("Sin lectura");
    lcd.setCursor(0, 1);
    lcd.print("Nivel: ---%");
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

    lcd.setCursor(0, 0);
    lcd.print("Dist: ");
    lcd.print(distancia);
    lcd.print(" cm");
    lcd.setCursor(0, 1);
    lcd.print("Nivel: ");
    lcd.print(nivelPorcentaje, 1);
    lcd.print("%");

    digitalWrite(LED_VERDE, nivelPorcentaje >= 70.0 ? HIGH : LOW);
    digitalWrite(LED_AMARILLO,
                 nivelPorcentaje >= 25.0 && nivelPorcentaje < 70.0 ? HIGH : LOW);
    Serial.print("Nivel: ");
    Serial.print(nivelPorcentaje, 1);
    Serial.println("%");
    actualizarAlarma(nivelPorcentaje < 10.0, nivelPorcentaje < 25.0);
  }

  for (int i = 0; i < 50; i++) {
    actualizarBotonSilencio();
    delay(10);
  }
}