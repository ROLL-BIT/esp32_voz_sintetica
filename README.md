# Documentação Técnica — Biblioteca de Síntese de Voz Offline (`BiaVozCompletaV5.h`)

**Projeto:** Think — Assistente de Voz Offline para Sistemas Embarcados  
**Plataforma Alvo:** ESP32-S3 N16R8 (16 MB Flash / 8 MB OPI PSRAM)  
**Saída de Áudio:** I2S (Amplificador MAX98357A, 16 kHz, 16-bit PCM)  
**Versão da Biblioteca:** V5 (Arquitetura Neural V7 BiGRU + Calibração Acústica em Hardware)

---

## 1. Visão Geral

Este documento detalha a metodologia, as tecnologias e o fluxo de engenharia desenvolvidos pela **Think** para criar um motor de síntese de voz (*Text-to-Speech* — TTS) de texto livre em português brasileiro, operando **100% offline** em um microcontrolador ESP32-S3.

O objetivo principal foi atingir alta inteligibilidade, ritmo natural e timbre equilibrado em alto-falantes compactos, ocupando uma fração mínima da memória do dispositivo para permitir a execução simultânea de outras tarefas do robô (Wi-Fi, sensores, visão computacional e controle de motores).

### Resumo das Especificações Finais (`BiaVozCompletaV5.h`)

| Parâmetro | Valor Final |
| :--- | :--- |
| **Tamanho Total na Flash (`PROGMEM`)** | $336,5\text{ KB}$ ($317,4\text{ KB}$ pesos `int8` + $19,2\text{ KB}$ escalas/DSP) |
| **Uso de SRAM Interna em Repouso** | $\approx 4\text{ KB}$ |
| **Alocação Temporária durante a Fala** | $\approx 220\text{ KB}$ (alocados automaticamente na **PSRAM** de 8 MB) |
| **Taxa de Amostragem** | $16.000\text{ Hz}$ (Mono, 16-bit) |
| **Base de Dados de Treinamento** | 400 frases em PT-BR (dados sintéticos) |
| **Precisão de Quantização (`int8`)** | Erro médio absoluto de $0,00086$ |
| **Erro Espectral Final (Ouvido Mel)** | $5,08\text{ dB}$ |

---

## 2. Construção da Base de Dados Sintéticos

Para treinar o modelo acústico com consistência de estúdio e sem depender de longas sessões de gravação humana, a Think utilizou uma **inteligência artificial geradora de voz** para produzir um conjunto de **dados sintéticos de alta fidelidade**.

* **Volume do Dataset:** Foram geradas **400 frases** distintas em português brasileiro (iniciando com uma base de 120 frases e expandindo em mais 280 sentenças para máxima cobertura fonética).
* **Cobertura Fonética e Prosódica:** O roteiro foi projetado para abranger todos os 35 fonemas mapeados do português brasileiro, com atenção especial a:
  * Encontros consonantais complexos (`gr`, `tr`, `pr`, `br`, `cr`, `pl`, `bl`, `cl`, `fl`);
  * Dígrafos e sons nasais (`lh`, `nh`, `ch`, `ão`, `ões`, `ãe`, `em`);
  * Variações contextuais do fonema `x` (`/sh/`, `/z/`, `/s/`, `/ks/`);
  * Números, abreviações comuns e entonações variadas (afirmações, pausas de vírgula, exclamações e subida tonal em perguntas).
* **Padronização de Áudio:** Todos os arquivos foram convertidos e normalizados para formato WAV mono, $16\text{ kHz}$, 16-bit.

---

## 3. Processamento de Sinais (DSP) e Alinhamento Forçado

Antes do treinamento da rede neural, os 400 áudios passaram por uma etapa de extração de parâmetros acústicos (*DNA acústico*) em quadros de $10\text{ ms}$ (salto de 160 amostras):

1. **Pré-ênfase e Análise LPC (Ordem 18):** Aplicação de filtro de pré-ênfase ($\alpha = 0,92$) seguida de extração de coeficientes LPC convertidos para **LSFs (*Line Spectral Frequencies*)**, que garantem estabilidade matemática na interpolação do trato vocal.
2. **Excitação MELP em 4 Bandas:** Extração de energia de sonoridade (*voicing*) dividida em 4 bandas de frequência, permitindo misturar com naturalidade a vibração glótica e o ruído de sopro (essencial para fricativas como `s`, `z`, `f`, `v`, `ch`).
3. **Pulso Glótico Real e Frequência Fundamental ($F_0$):** Extração da curva de entonação ($F_0$, com base média em $269,0\text{ Hz}$) e de um pulso glótico real de 64 amostras extraído da própria voz de referência, eliminando o aspecto robótico de pulsos artificiais.
4. **Alinhamento Forçado via HSMM:** Um modelo **HSMM (*Hidden Semi-Markov Model*)** executou 7 rodadas iterativas sobre as 400 frases para alinhar com precisão milimétrica cada fonema do texto aos seus respectivos quadros de áudio, gerando também a tabela de durações-base.

---

## 4. Arquitetura Neural (V7) e Treinamento em Malha Fechada

O treinamento foi realizado em **Python** utilizando **PyTorch** (em CPU). Para superar as limitações de redes neurais compactas tradicionais, a Think adotou duas inovações centrais:

### 4.1. Arquitetura Híbrida BiGRU + Post-Net Dilatada

* **Conversor Texto-para-Fonema (G2P):** Implementado nativamente em C++ dentro da biblioteca, converte qualquer frase inédita em português (incluindo números e abreviações) em uma sequência de estados fonéticos com marcação de sílaba tônica, proximidade de pausa e pontuação.
* **Codificador BiGRU (Frase Inteira):** Uma camada de *Embedding* ($46 \rightarrow 96$) alimenta uma rede **BiGRU** (*Bidirectional Gated Recurrent Unit*, $128$ unidades por direção, totalizando $256$ canais de contexto). Por ler a frase de frente para trás e de trás para frente, a rede compreende o contexto global da sentença antes de definir a entonação ($F_0$) e a duração de cada fonema.
* **Decodificador Residual + Post-Net de 4 Camadas:** Um decodificador MLP residual ($160 \rightarrow 160 \rightarrow 24$) prevê os parâmetros quadro a quadro, que são refinados por uma **Post-Net convolucional 1D dilatada de 4 camadas** (dilatações $d = 1, 2, 4, 1$ com $72$ canais e campo receptivo de $370\text{ ms}$), suavizando transições entre sílabas e preservando o ataque seco das consoantes.

### 4.2. Treinamento em Malha Fechada ("Ouvido Espectral Diferenciável")

Em vez de treinar a rede apenas comparando números abstratos (LSFs) em malha aberta, foi desenvolvido um **Ouvido Espectral Diferenciável** dentro do loop de treinamento:

1. A rede gera os 18 LSFs, ganho e 4 bandas MELP.
2. O simulador calcula a resposta em frequência exata do filtro vocal $1/A(z)$, a excitação nas 4 bandas e o filtro de de-ênfase, convertendo o resultado em um **espectrograma Log-Mel (64 bandas)**.
3. A função de perda compara o espectro gerado diretamente com o espectrograma Log-Mel dos áudios originais de referência, avaliando tanto a amplitude quanto a velocidade de transição entre quadros (**Delta-Mel**).
4. O gradiente atravessa o filtro matemático do vocoder e corrige os pesos da rede neural para maximizar a fidelidade perceptual real.

---

## 5. Calibração Acústica em Hardware Real (ESP32-S3)

Alto-falantes compactos embarcados possuem limitações físicas severas (atenuação de graves e picos de ressonância nos agudos). Para resolver isso sem distorcer o áudio com equalizadores genéricos, a Think executou uma **calibração em malha fechada com o hardware físico**:

1. **Reprodução e Captura:** O modelo treinado foi embarcado no ESP32-S3 e reproduziu uma frase foneticamente balanceada no alto-falante real do robô. O áudio emitido foi gravado externamente com pausas silenciosas no início e no fim.
2. **Subtração de Ruído e Medição Espectral:** Um script de análise decodificou o áudio gravado (`.ogg` para $16\text{ kHz}$ mono), estimou o ruído constante do ambiente pelas pausas silenciosas e o descontou do sinal de fala. Em seguida, comparou o espectro captado com o espectro limpo de referência, revelando a assinatura física do alto-falante:
   * **Graves ($250\text{–}600\text{ Hz}$):** $-4,0\text{ dB}$
   * **Médios ($600\text{–}2000\text{ Hz}$):** $-1,0\text{ dB}$
   * **Médio-Agudos ($2000\text{–}4000\text{ Hz}$):** $+1,9\text{ dB}$
   * **Agudos ($4000\text{–}7000\text{ Hz}$):** $+5,2\text{ dB}$
3. **Ajuste Fino (*Fine-Tuning*) Pré-Compensado:** A curva medida ($H_{\text{spk}}^2$) foi injetada diretamente dentro do **Ouvido Espectral Diferenciável**. A rede V7 passou por um ajuste fino de **25 épocas** sobre as 400 frases com reforço no peso de *Delta-Mel*. Assim, a própria rede neural aprendeu a pré-compensar a acústica da caixinha física, reduzindo o erro espectral para $5,08\text{ dB}$ e o erro de duração para $0,0848$.

---

## 6. Quantização, Vocoder C++ e Gerenciamento de Memória

Para rodar com folga e alta velocidade no ESP32-S3, o modelo calibrado foi exportado como uma biblioteca C++ *header-only* (`BiaVozCompletaV5.h`):

* **Quantização `int8` por Canal:** Todas as matrizes de pesos da BiGRU, decodificador e Post-Net foram quantizadas de `float32` para `int8` com fator de escala individual por canal de saída, reduzindo o tamanho em $4\times$ com erro médio desprezível ($0,00086$).
* **Vocoder MELP em Tempo Real:** O sintetizador em C++ reconstrói o áudio quadro a quadro ($10\text{ ms}$ / 4 subquadros de 40 amostras) aplicando interpolação de LSFs, filtro FIR de 17 taps para mistura das 4 bandas MELP, pós-filtro perceptual de formantes, compensação de inclinação espectral (*tilt*), controle automático de ganho (AGC), de-ênfase e limitador suave (`tanhf`) com reforço de volume integrado ($2,10\times$).
* **Uso Automático de PSRAM (`SmartBuf`):** Todos os vetores intermediários da inferência são alocados via `ps_malloc()` na PSRAM de 8 MB e liberados imediatamente ao término da fala, preservando a SRAM interna do ESP32-S3 para o restante da aplicação.

---

## 7. Requisitos de Integração no ESP32-S3

Para compilar e utilizar a biblioteca `BiaVozCompletaV5.h` na Arduino IDE:

* **Placa:** ESP32-S3 Dev Module (N16R8).
* **PSRAM:** Habilitar `OPI PSRAM` no menu *Ferramentas*.
* **Esquema de Partição:** Qualquer partição com pelo menos 2 MB de APP (ex.: `16M Flash (3MB APP/9.9MB FATFS)`).
* **Conexão I2S (MAX98357A):** Configurado a $16\text{ kHz}$, 16-bit, recebendo blocos de 160 amostras via callback `AudioWriteCallback`.

---

## 8. Exemplo de Uso no ESP32-S3 (Arduino IDE)

O sketch abaixo demonstra como inicializar o amplificador I2S MAX98357A, configurar os parâmetros da voz e sintetizar qualquer frase digitada no Monitor Serial (`115200` baud, modo **Nova linha**):

```cpp
#include <Arduino.h>
#include <driver/i2s.h>
#include <esp32_voz_sintetica.h>

// Pinos do amplificador I2S (MAX98357A)
#define SPK_LRC   7
#define SPK_BCLK  15
#define SPK_DIN   16
#define SPK_PORT  I2S_NUM_0

bia::BiaVozMLP vozBia;
uint32_t i2s_buf[bia::HOP_SAMPLES];
float volumeSaida = 0.55f; // Ajuste rapido de volume (0.05 a 1.00)

void iniciarAltoFalante() {
  i2s_config_t cfg = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
    .sample_rate = bia::FS_HZ,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 8,
    .dma_buf_len = bia::HOP_SAMPLES,
    .use_apll = false,
    .tx_desc_auto_clear = true,
    .fixed_mclk = 0
  };
  i2s_driver_install(SPK_PORT, &cfg, 0, NULL);

  i2s_pin_config_t pins = {
    .mck_io_num = -1,
    .bck_io_num = SPK_BCLK,
    .ws_io_num = SPK_LRC,
    .data_out_num = SPK_DIN,
    .data_in_num = -1
  };
  i2s_set_pin(SPK_PORT, &pins);
  i2s_zero_dma_buffer(SPK_PORT);
}

void enviarAudioI2S(const int16_t* samples, size_t count) {
  if (count > bia::HOP_SAMPLES) count = bia::HOP_SAMPLES;
  for (size_t i = 0; i < count; ++i) {
    int16_t atenuado = (int16_t)((float)samples[i] * volumeSaida);
    uint32_t u = (uint16_t)atenuado;
    i2s_buf[i] = (u << 16) | u;
  }
  size_t escritos = 0;
  i2s_write(SPK_PORT, i2s_buf, count * sizeof(uint32_t), &escritos, portMAX_DELAY);
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  iniciarAltoFalante();
  vozBia.setVelocidade(1.00f);
  vozBia.setPausaPalavrasMs(0);
  vozBia.setVolume(0.85f);
  vozBia.setTomMult(1.00f);

  Serial.println("====================================================");
  Serial.println("  BIA V5 TEXTO LIVRE PRONTA (THINK TTS OFFLINE)");
  Serial.println("  Digite qualquer frase e aperte Enter para falar.");
  Serial.println("  Opcional: /vol 0.55 | /vel 1.00 | /tom 1.00");
  Serial.println("====================================================");
}

void loop() {
  if (!Serial.available()) return;

  String txt = Serial.readStringUntil('\n');
  txt.trim();
  if (txt.length() == 0) return;

  if (txt.startsWith("/vol ")) {
    volumeSaida = constrain(txt.substring(5).toFloat(), 0.05f, 1.00f);
    Serial.printf("Volume: %.0f%%\n", volumeSaida * 100.0f);
    return;
  }
  if (txt.startsWith("/vel ")) {
    vozBia.setVelocidade(txt.substring(5).toFloat());
    Serial.printf("Velocidade: %.2fx\n", vozBia.getVelocidade());
    return;
  }
  if (txt.startsWith("/tom ")) {
    float t = constrain(txt.substring(5).toFloat(), 0.70f, 1.40f);
    vozBia.setTomMult(t);
    Serial.printf("Tom: %.2fx\n", t);
    return;
  }

  Serial.println("> " + txt);
  vozBia.falar(txt.c_str(), bia::EMO_NEUTRA, enviarAudioI2S);
}

