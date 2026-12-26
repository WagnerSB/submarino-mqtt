#include <ArduinoJson.h>

// Constantes
const int POTENCIOMETER_MAX_VALUE = 1023;  //1023 ou 4095

// Potenciometer
const int AIM_DISTANCE_INPUT = A1;
const int AIM_DIRECTION_INPUT = A2;

// Toggles
const int ENERGY_INPUT = 6;

// Buttons
const int WATER_PUMP_INPUT = 8;
const int SCREEN_SWITCH_INPUT = 9;
const int SHOOT_INPUT = 10;
const int REPAIR_BUTTON_INPUT = 11;
const int PRESSURE_BUTTON_INPUT = 12;
const int PRESSURE_DOWN_INPUT = 13;

bool energyToggle = true;
int screen = 0;

void setup() {
  Serial.begin(9600);

  pinMode(ENERGY_INPUT, INPUT_PULLUP);

  pinMode(PRESSURE_DOWN_INPUT, INPUT_PULLUP);
  pinMode(SHOOT_INPUT, INPUT_PULLUP);
  pinMode(SCREEN_SWITCH_INPUT, INPUT_PULLUP);
  pinMode(WATER_PUMP_INPUT, INPUT_PULLUP);
  pinMode(PRESSURE_BUTTON_INPUT, INPUT_PULLUP);
  pinMode(REPAIR_BUTTON_INPUT, INPUT_PULLUP);
}

void loop() {
  JsonDocument doc;

  // Potenciometer
  int aimDirection = map(analogRead(AIM_DIRECTION_INPUT), 0, POTENCIOMETER_MAX_VALUE, 0, 180);
  int aimDistance = map(analogRead(AIM_DISTANCE_INPUT), 0, POTENCIOMETER_MAX_VALUE, 0, 100);

  // Toggles
  // Inverte o valor do toggle se o botão for pressionado
  if (digitalRead(ENERGY_INPUT) == LOW) {
    energyToggle = !energyToggle;
  }

  // Trocar a tela ao pressionar botão (max 2)
  if (digitalRead(SCREEN_SWITCH_INPUT) == LOW)
  {
    screen += 1;
    screen = screen % 3;
  }

  // Buttons
  bool shootButton = digitalRead(SHOOT_INPUT) == LOW;
  bool waterPumpButton = digitalRead(WATER_PUMP_INPUT) == LOW;
  bool pressureUpButton = digitalRead(PRESSURE_BUTTON_INPUT) == LOW;
  bool repairButton = digitalRead(REPAIR_BUTTON_INPUT) == LOW;
  bool pressureDown = digitalRead(PRESSURE_DOWN_INPUT) == LOW;

  doc["aimDirection"] = aimDirection;
  doc["aimDistance"] = aimDistance;

  doc["energy"] = energyToggle;

  doc["shoot"] = shootButton;
  doc["screen"] = screen;
  doc["waterPump"] = waterPumpButton;
  doc["pressureUp"] = pressureUpButton;
  doc["repair"] = repairButton;
  doc["pressureDown"] = pressureDown;

  serializeJson(doc, Serial);
  Serial.println();

  delay(200);
}
