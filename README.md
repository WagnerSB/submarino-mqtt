# Submarino MQTT 🚢

**Simulador Interativo de Submarino: Sistema Distribuído via MQTT**

Protótipo interativo que simula as operações e emergências de um submarino,
inspirado no jogo *My Rust Submarine*. O sistema usa uma arquitetura distribuída
com uma placa **Arduino** (painel de controle) e um **ESP32** (lógica, interface
visual e atuadores) conectados por **MQTT**, demonstrando a aplicação de IoT em
um cenário de controle e monitoramento em tempo real.

<p align="center">
  <img src="images/fig5-display-radar.jpg" width="320" alt="Display ST7789 exibindo a tela de Radar de Inimigos">
</p>

## Arquitetura

```
┌─────────────────────┐  Serial (9600)   ┌──────────────────────────┐
│  InputSubmarino     │ ───────────────▶ │ input_submarino.py       │
│  Arduino (controles)│  JSON por linha  │ Serial → MQTT publish    │
└─────────────────────┘                  └────────────┬─────────────┘
                                                      │ MQTT topic: "submarine"
                                           ┌──────────▼──────────┐
                                           │  Broker MQTT        │
                                           │  Mosquitto          │
                                           │  localhost:1883     │
                                           └──────────┬──────────┘
                                                      │ MQTT topic: "submarine"
┌─────────────────────┐  Serial (115200) ┌───────────▼─────────────┐
│  OutputSubmarino    │ ◀─────────────── │ output_submarino.py     │
│  ESP32 + TFT ST7789 │  JSON por linha  │ MQTT subscribe → Serial │
└─────────────────────┘                  └─────────────────────────┘
```

O fluxo de dados funciona em quatro etapas:

1. **Coleta (Arduino)** — lê o estado dos botões, chaves e potenciômetros e
   envia as informações em JSON pela porta Serial.
2. **Ponte de publicação (Python)** — `input_submarino.py` lê o JSON da Serial e
   publica no broker MQTT, no tópico `submarine`.
3. **Broker MQTT (Mosquitto)** — centraliza e roteia as mensagens em JSON com
   baixa latência.
4. **Consumo e exibição (Python + ESP32)** — `output_submarino.py` assina o
   tópico e repassa as mensagens via Serial ao ESP32, que processa o JSON,
   atualiza o display ST7789 e aciona os LEDs e o buzzer.

## Estrutura do repositório

| Caminho                                   | Descrição                                                                 |
| ----------------------------------------- | ------------------------------------------------------------------------- |
| `InputSubmarino/InputSubmarino.ino`       | Firmware do Arduino: lê potenciômetros/botões e envia JSON pela Serial (9600 baud) |
| `OutputSubmarino/OutputSubmarino.ino`     | Firmware do ESP32: lógica do jogo, interface no display e atuadores (115200 baud) |
| `Python/input_submarino.py`               | Bridge serial → MQTT (publica o estado dos controles)                     |
| `Python/output_submarino.py`              | Bridge MQTT → serial (envia o estado ao ESP32)                            |
| `images/`                                 | Figuras do projeto (simulações no Tinkercad, protótipo montado e execução)|

## Hardware

### Placas e visualização

- **Arduino Mega** — lê os botões, chaves e potenciômetros. *(A simulação no
  Tinkercad usa um Arduino Uno, pois o modelo do Mega não estava disponível.)*
- **ESP32** — processa a lógica do jogo, a interface visual e os atuadores.
- **Display ST7789 (TFT 240×240)** — conectado ao ESP32 via `TFT_eSPI`, exibe as
  telas de Radar, Pressão, Nível de Água e Emergência.
- **Protoboards, jumpers e resistores** — montagem dos circuitos.

### Sensores e atuadores

- **2 potenciômetros** — ajustam a mira no radar em ângulo (0°–180°) e
  distância (0%–100%).
- **Botões e chave toggle** — disparam a arma, acionam a bomba d'água, regulam
  a pressão para cima/baixo, reparam vazamentos, trocam de tela e controlam a
  chave de energia.
- **3 LEDs indicadores**:
  - 🔴 **Vermelho** — há pelo menos um inimigo vivo no radar.
  - 🔵 **Azul** — nível de água acima de 50% (valor configurável em
    `WATER_LED_THRESHOLD`).
  - 🟢 **Verde** — pressão dentro da faixa segura (apaga quando há evento de
    pressão ativo ou a pressão sai da zona verde).
- **Buzzer/sirene** — emite sons para eventos, como o ping do sonar ao varrer
  um inimigo.

### Pinagem

**InputSubmarino (Arduino)**

| Pino | Componente                           |
| ---- | ------------------------------------ |
| A1   | Potenciômetro de distância da mira   |
| A2   | Potenciômetro de direção da mira     |
| D6   | Toggle de energia                    |
| D8   | Botão da bomba d'água                |
| D9   | Botão de troca de tela               |
| D10  | Botão de disparo                     |
| D11  | Botão de reparo                      |
| D12  | Botão de aumento de pressão          |
| D13  | Botão de diminuição de pressão       |

**OutputSubmarino (ESP32 + TFT ST7789)**

| Pino | Componente        |
| ---- | ----------------- |
| 22   | Buzzer (sonar)    |
| 21   | LED vermelho      |
| 19   | LED azul          |
| 16   | LED verde         |
| —    | Display TFT via `TFT_eSPI` |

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

| Campo           | Faixa   | Descrição                                                            |
| --------------- | ------- | -------------------------------------------------------------------- |
| `aimDirection`  | 0–180   | Ângulo da mira no radar (potenciômetro)                              |
| `aimDistance`   | 0–100   | Distância da mira no radar (potenciômetro)                           |
| `energy`        | `0`/`1` | Chave de energia (usada no evento de falha de energia)               |
| `shoot`         | `0`/`1` | Dispara contra o alvo na mira                                        |
| `screen`        | 0–2     | Tela ativa: `0` = Radar, `1` = Pressão, `2` = Água                   |
| `waterPump`     | `0`/`1` | Liga a bomba d'água manualmente                                      |
| `pressureUp`    | `0`/`1` | Aumenta a pressão manualmente                                        |
| `pressureDown`  | `0`/`1` | Diminui a pressão manualmente                                        |
| `repair`        | `0`/`1` | Segure para reparar o evento/furo ativo                              |

## Funcionamento do jogo

O protótipo é dividido em **7 subsistemas principais**:

### 1. Radar de inimigos

Inimigos surgem periodicamente em posições aleatórias no radar, com frequência
e velocidade de ataque que aumentam conforme a dificuldade. Uma linha de
varredura (sonar) gira continuamente pela tela; ao passar sobre um inimigo, ela
o ilumina e emite um ping pelo buzzer. O jogador ajusta a mira com os dois
potenciômetros (ângulo 0°–180° e distância 0%–100%) e dispara com um botão,
destruindo o alvo quando ângulo e distância coincidem. Inimigos não destruídos a
tempo atiram no casco com uma chance de acerto que cresce com a dificuldade,
criando um furo.

### 2. Controle de pressão

A pressão interna aparece em uma barra dividida em zonas de risco (vermelho,
amarelo e verde). O jogador pode aumentá-la ou aliviá-la manualmente com dois
botões. Periodicamente, eventos aleatórios (**Vazamento**, **Sobrepressão/
Válvula**, **Falha no Casco** e **Pico de Pressão**) empurram a pressão para
fora da faixa segura. Para resolver um evento, mantenha pressionado o botão de
reparo até completar a barra de progresso — o tempo varia com a gravidade do
evento e a dificuldade. Eventos leves (Vazamento e Sobrepressão) podem evoluir
para eventos graves (Falha no Casco e Pico de Pressão) se não forem reparados.
Se a pressão atingir 0% ou 100%, é **Game Over**.

### 3. Água no submarino

Cada furo no casco faz o nível de água subir gradualmente, na proporção do
número de furos e da dificuldade. Para reparar, mantenha pressionado o botão de
reparo até reduzir um furo por vez. Para esvaziar a água acumulada, mantenha
pressionado o botão da bomba d'água. Se o nível de água atingir 100%, é **Game
Over** (`INUNDACAO`).

### 4. Falha de energia (caiu a chave)

A qualquer momento há chance de falha de energia, que cresce com a dificuldade.
Quando ocorre, o sistema exibe automaticamente a tela de emergência (prioritária
sobre as demais), bloqueia as funções normais do painel e mostra uma barra de
progresso. Para resolver, desligue a chave de energia e mantenha-a desligada até
a barra completar (aproximadamente 4 a 10 segundos, dependendo do nível).
Depois, religue a chave para retomar o funcionamento normal.

### 5. Indicadores de status (LEDs)

Os três LEDs dão uma visão rápida do estado geral, independente da tela exibida:
vermelho aceso com inimigo ativo no radar, azul aceso com água acima de 50% e
verde aceso enquanto a pressão estiver segura (apagado com evento ativo ou fora
da zona segura).

### 6. Dificuldade e pontuação

A dificuldade sobe automaticamente de 1 a 5 a cada ~35 segundos de jogo,
intensificando o spawn e o ataque dos inimigos, a chance de eventos de pressão,
a velocidade de deriva da pressão e a chance de falhas de energia. O jogo acaba
quando a pressão atinge 0% ou 100%, ou a água atinge 100%, exibindo o motivo da
derrota (`FALTA DE PRESSAO`, `EXCESSO DE PRESSAO` ou `INUNDACAO`), o tempo de
sobrevivência (pontuação) e o nível de dificuldade alcançado.

### 7. Gerenciamento de telas

Há um botão dedicado para alternar a interface do ESP32 entre **Radar (0)**,
**Pressão (1)** e **Água (2)**. A tela de **falha de energia (3)** tem prioridade
e é exibida automaticamente em caso de apagão, independentemente da tela
selecionada.

## Imagens e evidências do projeto

Por limitação da ferramenta, o Tinkercad não possui o componente ST7789, por
isso o display não aparece na simulação da Figura 2, sendo representado apenas
no protótipo físico (Figuras 4 e 5).

| ![Figura 1](images/fig1-controle-tinkercad.png) | ![Figura 2](images/fig2-exibicao-tinkercad.png) |
| :---: | :---: |
| **Figura 1** — Design da placa de controle (INPUT) no Tinkercad | **Figura 2** — Design da placa de exibição (OUTPUT) no Tinkercad |

| ![Figura 3](images/fig3-controle-montado.jpg) | ![Figura 4](images/fig4-exibicao-montada.jpg) |
| :---: | :---: |
| **Figura 3** — Placa de controle (input) montada | **Figura 4** — Placa de exibição (output) montada |

| ![Figura 5](images/fig5-display-radar.jpg) | ![Figura 6](images/fig6-terminal-json.png) |
| :---: | :---: |
| **Figura 5** — Display ST7789 exibindo a tela de Radar de Inimigos | **Figura 6** — Saída do terminal exibindo as mensagens JSON (`input_submarino.py`) |

## Como executar

### 1. Preparar o broker MQTT

Suba um broker local (ex.: [Mosquitto](https://mosquitto.org/)) acessível em
`localhost:1883`. O tópico utilizado é `submarine`.

### 2. Gravar os firmwares

- **InputSubmarino** — compile e envie para o Arduino usando a biblioteca
  [`ArduinoJson`](https://arduinojson.org/). A serial usa **9600 baud**.
- **OutputSubmarino** — compile e envie para o ESP32 com as bibliotecas
  `TFT_eSPI` (configurada para o display ST7789 240×240) e `ArduinoJson`. A
  serial usa **115200 baud**.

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

- Os bridges usam portas `COMx` (Windows) no exemplo; em Linux/macOS altere para
  `/dev/ttyUSB0` ou equivalente.
- A taxa de transmissão do Arduino (9600) e do ESP32 (115200) é diferente, por
  isso cada script tem seu próprio `baud_rate`.
- Em `output_submarino.py`, o `client.loop_forever()` bloqueia a execução; o
  código de timeout após essa chamada não é alcançado no estado atual.
