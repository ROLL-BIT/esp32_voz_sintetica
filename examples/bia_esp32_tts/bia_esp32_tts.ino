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
  // Parametros identicos ao teste V6 que rodou no PC
  vozBia.setVelocidade(1.00f);
  vozBia.setPausaPalavrasMs(0);
  vozBia.setVolume(0.85f);
  vozBia.setTomMult(1.00f);

  Serial.println("====================================================");
  Serial.println("  BIA V6 TEXTO LIVRE PRONTA");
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
