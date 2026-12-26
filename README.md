# Submarino MQTT 🚢

Mini-jogo de submarino para **Arduino + ESP32 com display TFT 240×240**, com os
controles e a tela comunicando-se por **MQTT** através de dois bridges em Python.

O jogador controla a mira no radar, gerencia a pressão interna, repara furos no
casco e lida com quedas de energia enquanto tenta sobreviver o máximo possível.

## Arquitetura

```
┌─────────────────────┐  Serial (9600)   ┌──────────────────────────┐
│  InputSubmarino     │ ───────────────▶ │ input_submarino.py       │
│  Arduino (controles)│  JSON por linha  │ Serial → MQTT publish    │
└─────────────────────┘                  └────────────┬─────────────┘
                                                      │ MQTT topic: "submarine"
                                           ┌──────────▼──────────┐
                                           │  Broker MQTT        │
                                           │  localhost:1883     │
                                           └──────────┬──────────┘
                                                      │ MQTT topic: "submarine"
┌─────────────────────┐  Serial (115200) ┌───────────▼─────────────┐
│  OutputSubmarino    │ ◀─────────────── │ output_submarino.py     │
│  ESP32 + TFT 240x240│  JSON por linha  │ MQTT subscribe → Serial │
└─────────────────────┘                  └─────────────────────────┘
```

## Estrutura do repositório

| Caminho                         | Descrição                                                        |
| ------------------------------- | ---------------------------------------------------------------- |
| `InputSubmarino/InputSubmarino.ino` | Firmware Arduino que lê potenciômetros/botões e envia JSON pela serial |
| `OutputSubmarino/OutputSubmarino.ino` | Firmware ESP32 que roda o jogo e desenha no display TFT      |
| `Python/input_submarino.py`     | Bridge serial → MQTT (publica o estado dos controles)            |
| `Python/output_submarino.py`    | Bridge MQTT → serial (envia o estado ao ESP32)                   |

## Protocolo JSON

Ambos os firmwares trafegam um JSON de uma linha por vez:

```json
{
  "aimDirection": 90,
  "aimDistance": 50,
  "energy": true,
  "shoot": false,
  "screen": 0,
  "waterPump": false,
  "pressureUp": false,
  "pressureDown": false,
  "repair": false
}
```

| Campo           | Faixa     | Descrição                                             |
| --------------- | --------- | ----------------------------------------------------- |
| `aimDirection`  | 0–180     | Ângulo da mira no radar (potenciômetro)               |
| `aimDistance`   | 0–100     | Distância da mira no radar (potenciômetro)            |
| `energy`        | `0`/`1`   | Chave de energia (usada no evento de apagão)          |
| `shoot`         | `0`/`1`   | Dispara contra o alvo na mira                         |
| `screen`        | 0–2       | Tela ativa: `0` = Radar, `1` = Pressão, `2` = Água    |
| `waterPump`     | `0`/`1`   | Liga a bomba d'água manualmente                       |
| `pressureUp`    | `0`/`1`   | Aumenta a pressão manualmente                         |
| `pressureDown`  | `0`/`1`   | Diminui a pressão manualmente                         |
| `repair`        | `0`/`1`   | Segure para reparar o evento ativo                    |

## Hardware

### InputSubmarino (Arduino)

| Pino | Componente                       |
| ---- | -------------------------------- |
| A1   | Potenciômetro de distância da mira |
| A2   | Potenciômetro de direção da mira |
| D6   | Toggle de energia                |
| D8   | Botão da bomba d'água            |
| D9   | Botão de troca de tela           |
| D10  | Botão de disparo                 |
| D11  | Botão de reparo                  |
| D12  | Botão de aumento de pressão      |
| D13  | Botão de diminuição de pressão   |

### OutputSubmarino (ESP32 + TFT 240×240)

| Pino | Componente        |
| ---- | ----------------- |
| 22   | Buzzer (sonar)    |
| 21   | LED vermelho      |
| 19   | LED azul          |
| 16   | LED verde         |
| —    | Display TFT via `TFT_eSPI` |

LEDs de status: vermelho indica alvos ativos no radar, azul indica nível de água
acima de 50%, verde indica pressão em zona segura e sem evento ativo.

## Mecânicas do jogo

- **Radar** — alvos aparecem no semicírculo e são revelados pela varredura do
  sonar (bipe no buzzer). Mire com os potenciômetros e dispare para destruí-los.
  Inimigos que acertam o casco criam furos.
- **Pressão** — mantenha a pressão entre 35% e 65%. Eventos aleatórios
  (vazamento, válvula, falha de casco, pico de pressão) empurram o valor para
  fora da zona segura; segure `repair` para resolvê-los. Sair de 0–100% encerra
  o jogo.
- **Água** — cada furo faz o nível subir; ligue a bomba d'água e repare o casco
  segurando `repair`. Chegar a 100% encerra o jogo.
- **Falha de energia** — periodicamente a tela entra em apagão; desligue a chave
  de energia e aguarde a barra de progresso encher para restaurar o sistema.
- **Dificuldade** — sobe automaticamente de 1 a 5 a cada ~35 segundos,
  aumentando a frequência e o impacto dos eventos.
- **Game over** — exibe o motivo (`FALTA DE PRESSAO`, `EXCESSO DE PRESSAO` ou
  `INUNDACAO`), o tempo sobrevivido e o nível alcançado.

## Como executar

### 1. Preparar o broker MQTT

Suba um broker local (ex.: [Mosquitto](https://mosquitto.org/)) acessível em
`localhost:1883`. O tópico utilizado é `submarine`.

### 2. Gravar os firmwares

- **InputSubmarino** — compile e envie para o Arduino usando a biblioteca
  [`ArduinoJson`](https://arduinojson.org/). A serial usa **9600 baud**.
- **OutputSubmarino** — compile e envie para o ESP32 com as bibliotecas
  `TFT_eSPI` (configurada para o display 240×240) e `ArduinoJson`. A serial usa
  **115200 baud**.

### 3. Instalar as dependências Python

```bash
pip install paho-mqtt pyserial
```

### 4. Ajustar portas e configurações

Edite as constantes no topo dos scripts conforme o seu ambiente:

- `Python/input_submarino.py`: `serial_port = 'COM10'`, `baud_rate = 9600`,
  `MQTT_BROKER = "localhost"`, `MQTT_TOPIC = "submarine"`.
- `Python/output_submarino.py`: `serial_port = 'COM5'`, `baud_rate = 115200`,
  `MQTT_BROKER = "localhost"`, `MQTT_TOPIC = "submarine"`.

### 5. Rodar os bridges

```bash
python Python/input_submarino.py
python Python/output_submarino.py
```

## Observações

- Os bridges são **específicos para Windows** no exemplo pois usam portas
  `COMx`; em Linux/macOS altere para `/dev/ttyUSB0` ou equivalente.
- A taxa de transmissão do Arduino (9600) e do ESP32 (115200) é diferente, por
  isso cada script tem seu próprio `baud_rate`.
- Em `output_submarino.py`, o `client.loop_forever()` bloqueia a execução; o
  código de timeout após essa chamada não é alcançado no estado atual.
