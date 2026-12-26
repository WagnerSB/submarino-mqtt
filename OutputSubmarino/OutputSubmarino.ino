//  SUBMARINO — Mini jogo ESP32 + TFT 240x240
//  Controle via Serial (JSON, 115200 baud):
//  {
//    "aimDirection": 0-180,   potenciômetro → ângulo da mira no radar
//    "aimDistance":  0-100,   potenciômetro → distância da mira no radar
//    "energy":       0|1,     toggle         → chave de energia (evento apagão)
//    "shoot":        0|1,     botão          → disparo
//    "screen":       0-2,     botão/rotary   → troca de tela (0=Radar, 1=Pressão, 2=Água)
//    "waterPump":    0|1,     botão          → liga bomba d'água manualmente
//    "pressureUp":   0|1,     botão          → aumenta pressão manualmente
//    "pressureDown": 0|1,     botão          → diminui pressão manualmente
//    "repair":       0|1,     botão          → mantém pressionado para reparar
//  }

#include <TFT_eSPI.h>
#include <ArduinoJson.h>
#include <math.h>

const int BUZZER_PIN = 22;
const int RED_LED_PIN = 21;
const int BLUE_LED_PIN = 19;
const int GREEN_LED_PIN = 16;

TFT_eSPI tft = TFT_eSPI();

// Limiares e tempos dos LEDs de status
const float WATER_LED_THRESHOLD = 50.0f;  // % de água que liga o LED azul

const int SONAR_PING_FREQ = 1800;    // Hz — tom do bipe
const int SONAR_PING_DURATION = 80;  // ms — duração do bipe

// =============================================================================
//  CONSTANTES GLOBAIS
// =============================================================================

// Telas disponíveis
enum Screen {
  SCREEN_RADAR = 0,
  SCREEN_PRESSURE = 1,
  SCREEN_WATER = 2,
  SCREEN_POWER_FAILURE = 3
};

// Radar — origem na borda inferior central da tela quadrada
#define RADAR_CX 120
#define RADAR_CY 239
#define RADAR_R 100

// Pressão — limites de zona
const float PRESSURE_MIN = 0.0f;
const float PRESSURE_MAX = 100.0f;
const float RED_LOW = 15.0f;
const float YELLOW_LOW = 35.0f;
const float YELLOW_HIGH = 65.0f;
const float RED_HIGH = 85.0f;

// Barra de pressão (UI)
const int PBAR_X = 20, PBAR_Y = 110, PBAR_W = 200, PBAR_H = 30;

// Velocidade de deriva da pressão por zona
const float GREEN_DRIFT = 0.03f;
const float YELLOW_DRIFT = 0.05f;
const float RED_DRIFT = 0.07f;
const float EVENT_FORCE = 0.10f;

// Água — barra lateral
const int WBAR_X = 210, WBAR_Y = 20, WBAR_W = 20, WBAR_H = 200;

// Barra de reparo (Água)
const int WREP_X = 10, WREP_Y = 130, WREP_W = 160, WREP_H = 12;

// Barra de reparo (Pressão)
const int PREP_X = 20, PREP_Y = 195, PREP_W = 200, PREP_H = 12;

const float WATER_MAX = 100.0f;
const int MAX_BREACHES = 5;

// Radar — faixa angular de spawn de inimigos (semicírculo superior)
const float MIN_TARGET_ANGLE = 190.0f * 10.0f;
const float MAX_TARGET_ANGLE = 350.0f * 10.0f;
const int MAX_TARGETS = 5;


// Forward declarations — necessário por causa do pré-processamento do Arduino IDE
enum PressureEvent {
  PEVT_NONE,
  PEVT_LEAK,
  PEVT_OVERPRESSURE,
  PEVT_HULL_BREACH,
  PEVT_SPIKE
};

struct PressureEventConfig {
  PressureEvent type;
  const char* label;
  int chance;
  int minImpact, maxImpact;
};

void createHullBreach();

//  ESTADO GLOBAL DO JOGO
Screen currentScreen = SCREEN_RADAR;
Screen lastScreen = SCREEN_RADAR;  // controla redraw estático ao trocar de tela
bool screenNeedsRedraw = true;     // força redesenho do fundo ao trocar

bool gameOver = false;
String gameOverReason = "";

int difficulty = 1;  // 1–5, sobe automaticamente com o tempo
unsigned long gameStart = 0;

unsigned long scoreSeconds = 0;  // calculado no momento do game over

// Entrada do jogador
struct PlayerInput {
  int aimDirection = 90;      // 0–180
  int aimDistance = 50;       // 0–100
  bool energyToggle = false;  // estado atual da chave de energia
  bool shoot = false;
  int screenSelect = 0;  // 0–2
  bool waterPump = false;
  bool pressureUp = false;
  bool pressureDown = false;
  bool repair = false;
};
PlayerInput input;

//  SUBSISTEMA: RADAR
struct Target {
  int x, y;
  uint8_t life;  // brilho visual (255→0 após varredura)
  bool alive;
  unsigned long nextShot;
};

Target targets[MAX_TARGETS];
float radarAngle = 180.0f;  // ângulo da linha de varredura
float aimAngle = 270.0f;    // convertido de aimDirection
unsigned long nextSpawn = 0;
bool lastEnergyToggle = true;

// --- Helpers

float radarGetAngle(int x, int y) {
  float a = atan2(y - RADAR_CY, x - RADAR_CX) * 180.0f / PI;
  if (a < 0) a += 360.0f;
  return a;
}

float angleDiff(float a1, float a2) {
  float d = fabs(a1 - a2);
  if (d > 180.0f) d = 360.0f - d;
  return d;
}

uint16_t getTargetColor(uint8_t life) {
  return tft.color565(life, 0, 0);
}

int countAliveTargets() {
  int n = 0;
  for (int i = 0; i < MAX_TARGETS; i++)
    if (targets[i].alive) n++;
  return n;
}

// --- Geração de alvos

void generateTarget(int idx) {
  // Tabelas indexadas por difficulty-1 (índices 0–4)
  const int shotMinDelay[] = { 12, 11, 10, 9, 8 };
  const int shotMaxDelay[] = { 18, 17, 16, 15, 14 };

  float angle = random(MIN_TARGET_ANGLE, MAX_TARGET_ANGLE) / 10.0f;
  float dist = random(20, RADAR_R - 10);
  float rad = angle * PI / 180.0f;

  targets[idx].x = RADAR_CX + cos(rad) * dist;
  targets[idx].y = RADAR_CY + sin(rad) * dist;
  targets[idx].life = 0;
  targets[idx].alive = true;
  targets[idx].nextShot = millis() + random(shotMinDelay[difficulty - 1], shotMaxDelay[difficulty - 1]) * 1000UL;
}

void spawnTargets() {
  if (millis() < nextSpawn) return;

  const int spawnMinDelay[] = { 10, 9, 9, 8, 6 };
  const int spawnMaxDelay[] = { 16, 15, 14, 13, 12 };

  int alive = countAliveTargets();
  if (alive <= difficulty) {
    int spawnChance = 60 + difficulty * 10;
    if (random(100) < spawnChance) {
      for (int i = 0; i < MAX_TARGETS; i++) {
        if (!targets[i].alive) {
          generateTarget(i);
          break;
        }
      }
    }
  }

  nextSpawn = millis() + random(spawnMinDelay[difficulty - 1], spawnMaxDelay[difficulty - 1]) * 1000UL;
}

// --- Disparo do jogador

void checkShot() {
  if (!input.shoot) return;
  input.shoot = false;  // consome o disparo

  float aimRadius = (input.aimDistance / 100.0f) * RADAR_R;

  for (int i = 0; i < MAX_TARGETS; i++) {
    if (!targets[i].alive) continue;

    float targetAngle = radarGetAngle(targets[i].x, targets[i].y);
    float targetRadius = sqrt(pow(targets[i].x - RADAR_CX, 2) + pow(targets[i].y - RADAR_CY, 2));
    bool angleHit = angleDiff(aimAngle, targetAngle) < 7.5f;
    bool distanceHit = fabs(targetRadius - aimRadius) < 12.0f;

    if (angleHit && distanceHit) {
      targets[i].alive = false;
      Serial.printf("[RADAR] Alvo %d destruído\n", i);
    }
  }
}

// --- Disparo dos inimigos cria furo no casco
// (Declaração antecipada — implementação na seção de Água)
void createHullBreach();

void enemyShoot() {
  for (int i = 0; i < MAX_TARGETS; i++) {
    if (!targets[i].alive) continue;
    if (millis() < targets[i].nextShot) continue;

    int hitChance = 10 + difficulty * 3;
    if (random(100) < hitChance) {
      createHullBreach();  // torpedo acertou → furo no casco
      Serial.printf("[RADAR] Alvo %d acertou — furo criado\n", i);
    }

    targets[i].nextShot = millis() + random(10, 15) * 1000UL;
  }
}

// --- Desenho do radar

void drawArc(int radius, uint16_t color) {
  for (int a = 180; a <= 360; a++) {
    float rad = a * PI / 180.0f;
    tft.drawPixel(RADAR_CX + cos(rad) * radius,
                  RADAR_CY + sin(rad) * radius, color);
  }
}

void drawRadarGrid() {
  drawArc(25, TFT_DARKGREEN);
  drawArc(50, TFT_DARKGREEN);
  drawArc(75, TFT_DARKGREEN);
  drawArc(100, TFT_GREEN);

  for (int a = 180; a <= 360; a += 30) {
    float rad = a * PI / 180.0f;
    tft.drawLine(RADAR_CX, RADAR_CY,
                 RADAR_CX + cos(rad) * RADAR_R,
                 RADAR_CY + sin(rad) * RADAR_R,
                 TFT_DARKGREEN);
  }
}

void drawSweep(float angle) {
  // Rastro com fade de 8 linhas atrás
  for (int i = 8; i >= 0; i--) {
    float a = angle - (i * 2.0f);
    if (a < 180.0f) continue;

    float rad = a * PI / 180.0f;
    uint16_t col;
    if (i == 0) col = TFT_GREEN;
    else if (i < 3) col = TFT_GREEN;
    else if (i < 6) col = TFT_DARKGREEN;
    else col = tft.color565(0, 25, 0);

    tft.drawLine(RADAR_CX, RADAR_CY,
                 RADAR_CX + cos(rad) * RADAR_R,
                 RADAR_CY + sin(rad) * RADAR_R, col);
  }

  // Acende alvos varridos pela linha
  for (int i = 0; i < MAX_TARGETS; i++) {
    if (!targets[i].alive) continue;
    if (angleDiff(angle, radarGetAngle(targets[i].x, targets[i].y)) < 2.0f) {
      // Piscar o LED
      if (targets[i].life == 0) {
        triggerRadarPing();
      }
      targets[i].life = 255;
    }
  }
}

void drawTargets() {
  for (int i = 0; i < MAX_TARGETS; i++) {
    if (!targets[i].alive || targets[i].life == 0) continue;
    tft.fillCircle(targets[i].x, targets[i].y, 4, getTargetColor(targets[i].life));
  }
}

void drawAim() {
  float radius = (input.aimDistance / 100.0f) * RADAR_R;
  float rad = aimAngle * PI / 180.0f;
  int x = RADAR_CX + cos(rad) * radius;
  int y = RADAR_CY + sin(rad) * radius;

  tft.drawCircle(x, y, 8, TFT_WHITE);
  tft.drawLine(x - 6, y, x + 6, y, TFT_WHITE);
  tft.drawLine(x, y - 6, x, y + 6, TFT_WHITE);
}

void drawRadar() {
  tft.fillScreen(TFT_BLACK);
  drawRadarGrid();
  drawTargets();
  drawAim();
  drawSweep(radarAngle);
}

void updateRadarLogic() {
  spawnTargets();
  enemyShoot();
  checkShot();

  radarAngle += 4.0f;
  if (radarAngle > 360.0f) radarAngle = 180.0f;

  for (int i = 0; i < MAX_TARGETS; i++)
    if (targets[i].life > 0) targets[i].life = max(0, targets[i].life - 10);
}

void drawRadarFrame() {
  tft.fillScreen(TFT_BLACK);
  drawRadarGrid();
  drawTargets();
  drawAim();
  drawSweep(radarAngle);
}

//  SUBSISTEMA: PRESSÃO
const PressureEventConfig PRESSURE_EVENTS[] = {
  { PEVT_LEAK, "VAZAMENTO", 20, 5, 10 },
  { PEVT_OVERPRESSURE, "VALVULA", 20, 5, 10 },
  { PEVT_HULL_BREACH, "FALHA CASCO", 10, 15, 25 },
  { PEVT_SPIKE, "PICO PRESSAO", 10, 15, 25 },
};
const int NUM_PRESSURE_EVENTS = 4;
const int PRESSURE_EVENT_BASE_CHANCE = 50;

// --- Estado
float pressure = 50.0f;
PressureEvent currentPressureEvent = PEVT_NONE;
String pressureEventText = "ESTAVEL";
String lastPressureEventText = "";
unsigned long nextPressureEvent = 0;
unsigned long lastPressureUpdate = 0;

float pressureRepairProgress = 0.0f;
int pressureRepairTargetMs = 0;
unsigned long lastPressureRepairUpdate = 0;

int lastPressurePointerX = -1;
int lastPressureDifficulty = -1;

// --- Helpers

const PressureEventConfig* getPressureEventConfig(PressureEvent type) {
  for (int i = 0; i < NUM_PRESSURE_EVENTS; i++)
    if (PRESSURE_EVENTS[i].type == type) return &PRESSURE_EVENTS[i];
  return nullptr;
}

uint16_t getPressureBarColor(int px) {
  int redLowPx = map(RED_LOW, PRESSURE_MIN, PRESSURE_MAX, PBAR_X, PBAR_X + PBAR_W);
  int yellowLowPx = map(YELLOW_LOW, PRESSURE_MIN, PRESSURE_MAX, PBAR_X, PBAR_X + PBAR_W);
  int yellowHiPx = map(YELLOW_HIGH, PRESSURE_MIN, PRESSURE_MAX, PBAR_X, PBAR_X + PBAR_W);
  int redHighPx = map(RED_HIGH, PRESSURE_MIN, PRESSURE_MAX, PBAR_X, PBAR_X + PBAR_W);

  if (px < redLowPx) return TFT_RED;
  if (px < yellowLowPx) return TFT_YELLOW;
  if (px < yellowHiPx) return TFT_GREEN;
  if (px < redHighPx) return TFT_YELLOW;
  return TFT_RED;
}

// --- Reparo de pressão

void configurePressureRepair() {
  const float diffMultiplier = 0.20f;
  if (currentPressureEvent == PEVT_LEAK || currentPressureEvent == PEVT_OVERPRESSURE)
    pressureRepairTargetMs = 2500;
  else
    pressureRepairTargetMs = 5000;

  pressureRepairTargetMs *= (1 + difficulty * diffMultiplier);
  pressureRepairProgress = 0.0f;
}

void updatePressureRepair() {
  if (currentPressureEvent == PEVT_NONE) return;

  unsigned long now = millis();
  if (lastPressureRepairUpdate == 0) lastPressureRepairUpdate = now;
  unsigned long dt = now - lastPressureRepairUpdate;
  lastPressureRepairUpdate = now;

  if (input.repair) pressureRepairProgress += dt;
  else pressureRepairProgress -= dt * 0.1f;

  pressureRepairProgress = constrain(pressureRepairProgress, 0, pressureRepairTargetMs);

  if (pressureRepairProgress >= pressureRepairTargetMs) {
    currentPressureEvent = PEVT_NONE;
    pressureRepairProgress = 0.0f;
    pressureEventText = "ESTAVEL";
  }
}

// --- Eventos de pressão

void applyPressureEvent(PressureEvent type) {
  const PressureEventConfig* cfg = getPressureEventConfig(type);
  if (!cfg) return;

  currentPressureEvent = type;
  pressureEventText = String(cfg->label);

  int impact = random(cfg->minImpact, cfg->maxImpact + 1);
  if (type == PEVT_LEAK || type == PEVT_HULL_BREACH) pressure -= impact;
  else pressure += impact;

  pressure = constrain(pressure, PRESSURE_MIN, PRESSURE_MAX);
  configurePressureRepair();
}

void schedulePressureEvent() {
  const int minDelay[] = { 14, 13, 12, 11, 10 };
  const int maxDelay[] = { 20, 19, 18, 17, 16 };
  nextPressureEvent = millis() + random(minDelay[difficulty - 1], maxDelay[difficulty - 1]) * 1000UL;
}

void createRandomPressureEvent() {
  // Eventos fortes bloqueiam novos até serem reparados
  if (currentPressureEvent == PEVT_HULL_BREACH || currentPressureEvent == PEVT_SPIKE) return;

  // Eventos fracos podem evoluir para fortes
  if (currentPressureEvent == PEVT_LEAK) {
    if (random(100) < 20) applyPressureEvent(PEVT_HULL_BREACH);
    return;
  }
  if (currentPressureEvent == PEVT_OVERPRESSURE) {
    if (random(100) < 20) applyPressureEvent(PEVT_SPIKE);
    return;
  }

  // Sem evento ativo — rola chance de gerar um novo
  int chance = PRESSURE_EVENT_BASE_CHANCE + (difficulty - 1) * 2;
  if (random(1, 101) > chance) return;

  int totalChance = 0;
  for (int i = 0; i < NUM_PRESSURE_EVENTS; i++) totalChance += PRESSURE_EVENTS[i].chance;

  int roll = random(totalChance), accumulated = 0;
  for (int i = 0; i < NUM_PRESSURE_EVENTS; i++) {
    accumulated += PRESSURE_EVENTS[i].chance;
    if (roll < accumulated) {
      applyPressureEvent(PRESSURE_EVENTS[i].type);
      break;
    }
  }
}

// --- Física e lógica de pressão

void updatePressurePhysics() {
  if (millis() - lastPressureUpdate < 100) return;
  lastPressureUpdate = millis();

  if (millis() >= nextPressureEvent) {
    createRandomPressureEvent();
    schedulePressureEvent();
  }

  // Botões do jogador ajustam pressão manualmente
  if (input.pressureUp) {
    pressure += 3.0f;
    input.pressureUp = false;
  }
  if (input.pressureDown) {
    pressure -= 3.0f;
    input.pressureDown = false;
  }

  // Multiplicador de deriva por zona de risco
  float zoneMultiplier = 1.0f;
  if (pressure < RED_LOW || pressure > RED_HIGH) zoneMultiplier = 1.10f;
  else if (pressure < YELLOW_LOW || pressure > YELLOW_HIGH) zoneMultiplier = 1.05f;

  // Empuxo contínuo dos eventos ativos
  switch (currentPressureEvent) {
    case PEVT_LEAK: pressure -= EVENT_FORCE * (difficulty / 2.0f) * 0.9f * zoneMultiplier; break;
    case PEVT_OVERPRESSURE: pressure += EVENT_FORCE * (difficulty / 2.0f) * 0.9f * zoneMultiplier; break;
    case PEVT_HULL_BREACH: pressure -= EVENT_FORCE * 1.2f * (difficulty / 2.0f) * zoneMultiplier; break;
    case PEVT_SPIKE: pressure += EVENT_FORCE * 1.2f * (difficulty / 2.0f) * zoneMultiplier; break;
    default: break;
  }

  // Ruído natural (aumenta em zonas de risco)
  float flickStrength = GREEN_DRIFT;
  if (pressure < RED_LOW || pressure > RED_HIGH) flickStrength = RED_DRIFT;
  else if (pressure < YELLOW_LOW || pressure > YELLOW_HIGH) flickStrength = YELLOW_DRIFT;

  pressure += random(-2, 3) * flickStrength;
  pressure = constrain(pressure, PRESSURE_MIN, PRESSURE_MAX);

  // Condição de derrota
  if (pressure <= PRESSURE_MIN) {
    gameOverReason = "FALTA DE PRESSAO";
    scoreSeconds = (millis() - gameStart) / 1000;
    gameOver = true;
  } else if (pressure >= PRESSURE_MAX) {
    gameOverReason = "EXCESSO DE PRESSAO";
    scoreSeconds = (millis() - gameStart) / 1000;
    gameOver = true;
  }
}

// --- Desenho de pressão (parcial — dirty-rect)

void drawPressureStatic() {
  tft.fillScreen(TFT_BLACK);

  // Barra colorida por zonas
  int redLowPx = map(RED_LOW, PRESSURE_MIN, PRESSURE_MAX, PBAR_X, PBAR_X + PBAR_W);
  int yellowLowPx = map(YELLOW_LOW, PRESSURE_MIN, PRESSURE_MAX, PBAR_X, PBAR_X + PBAR_W);
  int yellowHiPx = map(YELLOW_HIGH, PRESSURE_MIN, PRESSURE_MAX, PBAR_X, PBAR_X + PBAR_W);
  int redHighPx = map(RED_HIGH, PRESSURE_MIN, PRESSURE_MAX, PBAR_X, PBAR_X + PBAR_W);

  tft.fillRect(PBAR_X, PBAR_Y, redLowPx - PBAR_X, PBAR_H, TFT_RED);
  tft.fillRect(redLowPx, PBAR_Y, yellowLowPx - redLowPx, PBAR_H, TFT_YELLOW);
  tft.fillRect(yellowLowPx, PBAR_Y, yellowHiPx - yellowLowPx, PBAR_H, TFT_GREEN);
  tft.fillRect(yellowHiPx, PBAR_Y, redHighPx - yellowHiPx, PBAR_H, TFT_YELLOW);
  tft.fillRect(redHighPx, PBAR_Y, (PBAR_X + PBAR_W) - redHighPx, PBAR_H, TFT_RED);
  tft.drawRect(PBAR_X, PBAR_Y, PBAR_W, PBAR_H, TFT_WHITE);

  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextSize(2);
  tft.setCursor(55, 25);
  tft.print("PRESSAO");

  lastPressurePointerX = -1;
  lastPressureDifficulty = -1;
  lastPressureEventText = "";
}

void updatePressurePointer() {
  int px = map(pressure, PRESSURE_MIN, PRESSURE_MAX, PBAR_X, PBAR_X + PBAR_W);
  if (px == lastPressurePointerX) return;

  if (lastPressurePointerX >= 0) {
    uint16_t bgColor = getPressureBarColor(lastPressurePointerX);
    tft.drawLine(lastPressurePointerX, PBAR_Y - 8, lastPressurePointerX, PBAR_Y - 1, TFT_BLACK);
    tft.drawLine(lastPressurePointerX, PBAR_Y, lastPressurePointerX, PBAR_Y + PBAR_H, bgColor);
    tft.drawLine(lastPressurePointerX, PBAR_Y + PBAR_H, lastPressurePointerX, PBAR_Y + PBAR_H + 8, TFT_BLACK);
    tft.drawPixel(lastPressurePointerX, PBAR_Y, TFT_WHITE);
    tft.drawPixel(lastPressurePointerX, PBAR_Y + PBAR_H - 1, TFT_WHITE);
  }

  tft.drawLine(px, PBAR_Y - 8, px, PBAR_Y + PBAR_H + 8, TFT_WHITE);
  lastPressurePointerX = px;
}

void updatePressureEventText() {
  if (pressureEventText == lastPressureEventText) return;
  tft.fillRect(0, 170, 240, 30, TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextSize(2);
  tft.setCursor(20, 180);
  tft.print(pressureEventText);
  lastPressureEventText = pressureEventText;
}

void updatePressureDifficultyText() {
  if (difficulty == lastPressureDifficulty) return;
  tft.fillRect(0, 210, 240, 20, TFT_BLACK);
  tft.setTextSize(1);
  tft.setCursor(10, 220);
  tft.print("Nivel ");
  tft.print(difficulty);
  lastPressureDifficulty = difficulty;
}

void drawPressureRepairBar() {
  if (currentPressureEvent == PEVT_NONE) {
    tft.fillRect(PREP_X, PREP_Y, PREP_W + 1, PREP_H + 1, TFT_BLACK);
    return;
  }
  tft.drawRect(PREP_X, PREP_Y, PREP_W, PREP_H, TFT_WHITE);
  int fillW = map(pressureRepairProgress, 0, pressureRepairTargetMs, 0, PREP_W - 2);
  tft.fillRect(PREP_X + 1, PREP_Y + 1, fillW, PREP_H - 2, TFT_CYAN);
  tft.fillRect(PREP_X + 1 + fillW, PREP_Y + 1, (PREP_W - 2) - fillW, PREP_H - 2, TFT_BLACK);
}

void updatePressureLogic() {
  updatePressurePhysics();
  updatePressureRepair();
}

void drawPressureFrame() {
  updatePressurePointer();
  updatePressureEventText();
  updatePressureDifficultyText();
  drawPressureRepairBar();
}


//  SUBSISTEMA: ÁGUA

float waterLevel = 0.0f;
int hullBreaches = 0;
bool waterPump = false;

int lastHullBreaches = -1;
int lastWaterPixels = -1;
int lastWaterDifficulty = -1;
String lastHullStatus = "";

float waterRepairProgress = 0.0f;
unsigned long lastWaterRepairUpdate = 0;
unsigned long lastWaterUpdate = 0;

const int WATER_REPAIR_TIME_MS = 3000;


void readSerial() {
  if (!Serial.available()) return;

  String msg = Serial.readStringUntil('\n');
  JsonDocument doc;
  if (deserializeJson(doc, msg)) return;

  input.aimDirection = constrain((int)doc["aimDirection"], 0, 180);
  input.aimDistance = constrain((int)doc["aimDistance"], 0, 100);
  input.energyToggle = doc["energy"];
  input.shoot = doc["shoot"];
  input.screenSelect = constrain((int)doc["screen"], 0, 2);
  input.waterPump = doc["waterPump"];
  input.pressureUp = doc["pressureUp"];
  input.pressureDown = doc["pressureDown"];
  input.repair = doc["repair"];

  aimAngle = 180.0f + input.aimDirection;
  switchScreen((Screen)input.screenSelect);
}

// --- Lógica

void createHullBreach() {
  hullBreaches = constrain(hullBreaches + 1, 0, MAX_BREACHES);
}

void updateWaterPhysics() {
  if (millis() - lastWaterUpdate < 100) return;
  lastWaterUpdate = millis();

  waterLevel += hullBreaches * difficulty * 0.07f;
  if (input.waterPump) waterLevel -= 0.7f;

  waterLevel = constrain(waterLevel, 0.0f, WATER_MAX);

  if (waterLevel >= WATER_MAX) {
    gameOverReason = "INUNDACAO";
    scoreSeconds = (millis() - gameStart) / 1000;
    gameOver = true;
  }
}

void updateWaterRepair() {
  if (hullBreaches <= 0) {
    waterRepairProgress = 0.0f;
    return;
  }

  unsigned long now = millis();
  if (lastWaterRepairUpdate == 0) lastWaterRepairUpdate = now;
  unsigned long dt = now - lastWaterRepairUpdate;
  lastWaterRepairUpdate = now;

  if (input.repair) waterRepairProgress += dt;
  else waterRepairProgress -= dt * 0.2f;

  waterRepairProgress = constrain(waterRepairProgress, 0, WATER_REPAIR_TIME_MS);

  if (waterRepairProgress >= WATER_REPAIR_TIME_MS) {
    hullBreaches--;
    waterRepairProgress = 0.0f;
  }
}

// --- Desenho (parcial — dirty-rect)

void drawWaterStatic() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextSize(2);
  tft.setCursor(10, 20);
  tft.print("AGUA");
  tft.setCursor(10, 60);
  tft.print("Furos:");
  tft.setCursor(10, 90);
  tft.print("Casco:");
  tft.drawRect(WBAR_X, WBAR_Y, WBAR_W, WBAR_H, TFT_WHITE);

  lastHullBreaches = -1;
  lastWaterPixels = -1;
  lastWaterDifficulty = -1;
  lastHullStatus = "";
}

void updateWaterBar() {
  int currentPixels = map(waterLevel, 0, 100, 0, WBAR_H - 2);
  if (currentPixels == lastWaterPixels) return;

  // Apaga interior inteiro e repinta com a altura correta
  int innerY = WBAR_Y + 1;
  int innerH = WBAR_H - 2;
  int waterY = innerY + innerH - currentPixels;


  tft.fillRect(WBAR_X + 1, innerY, WBAR_W - 2, innerH - currentPixels, TFT_BLACK);
  if (currentPixels > 0)
    tft.fillRect(WBAR_X + 1, waterY, WBAR_W - 2, currentPixels, TFT_BLUE);

  lastWaterPixels = currentPixels;
}

void updateHullBreachesText() {
  if (hullBreaches == lastHullBreaches) return;
  tft.fillRect(90, 60, 60, 20, TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextSize(2);
  tft.setCursor(90, 60);
  tft.print(hullBreaches);
  lastHullBreaches = hullBreaches;
}

void updateHullStatusText() {
  String status = (hullBreaches == 0) ? "OK" : "REPARO";
  if (status == lastHullStatus) return;

  tft.fillRect(90, 90, 120, 20, TFT_BLACK);
  tft.setTextSize(2);
  tft.setCursor(90, 90);
  tft.setTextColor(hullBreaches == 0 ? TFT_GREEN : TFT_RED, TFT_BLACK);
  tft.print(status);
  lastHullStatus = status;
}

void drawWaterRepairBar() {
  if (hullBreaches == 0) {
    tft.fillRect(WREP_X, WREP_Y, WREP_W + 2, WREP_H + 2, TFT_BLACK);
    return;
  }
  tft.drawRect(WREP_X, WREP_Y, WREP_W, WREP_H, TFT_WHITE);
  int fillW = map(waterRepairProgress, 0, WATER_REPAIR_TIME_MS, 0, WREP_W - 2);
  tft.fillRect(WREP_X + 1, WREP_Y + 1, fillW, WREP_H - 2, TFT_CYAN);
  tft.fillRect(WREP_X + 1 + fillW, WREP_Y + 1, (WREP_W - 2) - fillW, WREP_H - 2, TFT_BLACK);
}

void updateWaterDifficultyText() {
  if (difficulty == lastWaterDifficulty) return;
  tft.fillRect(0, 210, WBAR_X, 20, TFT_BLACK);
  tft.setTextSize(1);
  tft.setCursor(10, 220);
  tft.print("Nivel ");
  tft.print(difficulty);
  lastWaterDifficulty = difficulty;
}

void updateWaterLogic() {
  updateWaterPhysics();
  updateWaterRepair();
}

void drawWaterFrame() {
  updateWaterBar();
  updateHullBreachesText();
  updateHullStatusText();
  drawWaterRepairBar();
  updateWaterDifficultyText();
}


//  SUBSISTEMA: EVENTO DE FALTA DE ENERGIA

bool powerFailureActive = false;
unsigned long powerFailureStart = 0;
unsigned long powerOffRequired = 0;  // sorteado entre 3-5s

void tryTriggerPowerFailure() {
  int chance = 15 + (difficulty - 1) * 3;
  if (random(100) < chance) {
    powerFailureActive = true;
    powerOffRequired = random(3000, 5001) + (1000 * difficulty);
    powerFailureStart = millis();
    screenNeedsRedraw = true;
    currentScreen = SCREEN_POWER_FAILURE;
  }
}

void drawEnergyStatus() {
  if (input.energyToggle == lastEnergyToggle) return;
  tft.fillScreen(TFT_BLACK);
  tft.setTextSize(2);
  if (input.energyToggle) {
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.setCursor(10, 130);
    tft.print("ENERGIA: LIGADA");
  } else {
    tft.setTextColor(TFT_GREEN, TFT_BLACK);
    tft.setCursor(10, 130);
    tft.print("ENERGIA: DESLIG.");
  }
  lastEnergyToggle = input.energyToggle;
}

void drawPowerFailureScreen() {
  if (screenNeedsRedraw) {
    tft.fillScreen(TFT_BLACK);
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.setTextSize(3);
    tft.setCursor(10, 50);
    tft.print("FALHA DE");
    tft.setCursor(10, 90);
    tft.print("ENERGIA");
    tft.setTextSize(2);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(10, 140);
    tft.print("Desligue a chave");
    tft.setCursor(10, 165);
    tft.print("e aguarde...");

    // Borda da barra
    tft.drawRect(20, 210, 200, 16, TFT_WHITE);
    screenNeedsRedraw = false;
  }

  // Barra de progresso (só avança com energia desligada)
  static int lastBarWidth = -1;
  unsigned long elapsed = input.energyToggle ? 0 : (millis() - powerFailureStart);
  elapsed = constrain(elapsed, 0, powerOffRequired);
  int barWidth = map(elapsed, 0, powerOffRequired, 0, 198);

  if (barWidth != lastBarWidth) {
    tft.fillRect(21, 211, barWidth, 14, TFT_GREEN);
    tft.fillRect(21 + barWidth, 211, 198 - barWidth, 14, TFT_BLACK);
    lastBarWidth = barWidth;
  }
}


void updatePowerFailure() {
  if (!powerFailureActive) return;
  if (!input.energyToggle) {
    if (millis() - powerFailureStart >= powerOffRequired) {
      powerFailureActive = false;
      screenNeedsRedraw = true;
      currentScreen = SCREEN_RADAR;
    }
  } else {
    powerFailureStart = millis();
  }
}

//  SUBSISTEMA: LEDS DE STATUS
// Pressão "com problema": fora da zona segura OU evento ativo
bool pressureInDanger() {
  return (currentPressureEvent != PEVT_NONE) || (pressure < YELLOW_LOW || pressure > YELLOW_HIGH);
}

// Chamado quando o sonar varre por cima de um inimigo
void triggerRadarPing() {
  tone(BUZZER_PIN, SONAR_PING_FREQ, SONAR_PING_DURATION);
}

void updateLeds() {
  bool blueOn = waterLevel > WATER_LED_THRESHOLD;
  bool greenOn = !pressureInDanger();
  bool redOn = countAliveTargets() > 0;

  digitalWrite(BLUE_LED_PIN, blueOn ? HIGH : LOW);
  digitalWrite(RED_LED_PIN, redOn ? HIGH : LOW);
  digitalWrite(GREEN_LED_PIN, greenOn ? HIGH : LOW);
}

//  TELA DE GAME OVER
void drawGameOver() {
  tft.fillScreen(TFT_RED);
  tft.setTextColor(TFT_WHITE, TFT_RED);

  tft.setTextSize(3);
  tft.setCursor(50, 40);
  tft.print("GAME OVER");

  tft.setTextSize(2);
  tft.setCursor(15, 100);
  tft.print(gameOverReason);

  tft.setCursor(10, 140);
  tft.print("SCORE:");
  tft.setCursor(90, 140);
  tft.print(scoreSeconds);

  tft.setCursor(10, 180);
  tft.print("NIVEL:");
  tft.setCursor(90, 180);
  tft.print(difficulty);
}


//  SISTEMA DE DIFICULDADE
//  Sobe de 1 a 5 a cada ~35 segundos de jogo
void updateDifficulty() {
  difficulty = constrain(1 + (int)((millis() - gameStart) / 35000UL), 1, 5);
}

//  TROCA DE TELA
void switchScreen(Screen newScreen) {
  if (newScreen == currentScreen) return;
  currentScreen = newScreen;
  screenNeedsRedraw = true;
}

// Redesenha o fundo estático quando a tela é trocada
void handleScreenRedraw() {
  if (!screenNeedsRedraw) return;
  screenNeedsRedraw = false;

  switch (currentScreen) {
    case SCREEN_RADAR: tft.fillScreen(TFT_BLACK); break;
    case SCREEN_PRESSURE: drawPressureStatic(); break;
    case SCREEN_WATER: drawWaterStatic(); break;
    default: break;
  }
}

//  SETUP
void setup() {
  Serial.begin(115200);

  // LEDs
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(BLUE_LED_PIN, OUTPUT);
  pinMode(GREEN_LED_PIN, OUTPUT);

  // Buzzer
  pinMode(BUZZER_PIN, OUTPUT);

  // TFT
  tft.init();
  tft.setRotation(0);
  tft.fillScreen(TFT_BLACK);

  randomSeed(micros());
  gameStart = millis();

  // Tela inicial: radar (redraw estático)
  drawRadarFrame();
}

//  LOOP PRINCIPAL
void loop() {
  if (gameOver) {
    drawGameOver();
    delay(100);
    return;
  }

  readSerial();
  updateDifficulty();

  // Física roda SEMPRE, independente da tela
  updateRadarLogic();
  updatePressureLogic();
  updateWaterLogic();
  updateLeds();

  // Queda de energia
  if (powerFailureActive) {
    drawPowerFailureScreen();
    updatePowerFailure();
    delay(20);
    return;  // bloqueia tudo enquanto estiver sem energia
  }

  // Tenta disparar evento — chance baixa por tick
  if (random(1000) < 1) {
    tryTriggerPowerFailure();
    return;
  }

  // Apenas essa tela se energia desligada
  if (!input.energyToggle) {
    drawEnergyStatus();
    delay(20);
    return;
  }

  // Desenho só da tela ativa
  handleScreenRedraw();
  switch (currentScreen) {
    case SCREEN_RADAR: drawRadarFrame(); break;
    case SCREEN_PRESSURE: drawPressureFrame(); break;
    case SCREEN_WATER: drawWaterFrame(); break;
  }

  delay(20);
}

// updateRadar();
// updatePressureScreen();
// updateWaterScreen();