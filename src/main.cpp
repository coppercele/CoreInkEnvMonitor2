
#include <Arduino.h>
#include <M5CoreInk.h>
#include <M5GFX.h>
#include <SensirionI2CScd4x.h>
#include <Wire.h>

// センサー温度オフセット（工場出荷時は 4.0℃。実測より表示が高い場合は値を増やす）
constexpr float kTemperatureOffsetC = 4.0f;

SensirionI2CScd4x scd4x;

struct beans {
  uint16_t co2 = 0;
  float temperature = 0;
  float humidity = 0;
} data;


static M5Canvas sprite(&M5.M5Ink);

static bool isPanelM09 = true;

void waitEpdBusyPin(bool busyLevel, uint32_t timeoutMs = 3000) {
  delay(30);
  uint32_t start = millis();
  while ((digitalRead(INK_SPI_BUSY) == (busyLevel ? HIGH : LOW)) &&
         (millis() - start < timeoutMs)) {
    delay(5);
  }
}

void setFullWindowD67() {
  M5.M5Ink.writeCommand(0x44);
  M5.M5Ink.writeData(0x00);
  M5.M5Ink.writeData(24);
  M5.M5Ink.writeCommand(0x45);
  M5.M5Ink.writeData(0x00);
  M5.M5Ink.writeData(0x00);
  M5.M5Ink.writeData(199);
  M5.M5Ink.writeData(0x00);
  M5.M5Ink.writeCommand(0x4E);
  M5.M5Ink.writeData(0x00);
  M5.M5Ink.writeCommand(0x4F);
  M5.M5Ink.writeData(0x00);
  M5.M5Ink.writeData(0x00);
}

void writeCmdDataM09(uint8_t cmd, const uint8_t *buf, size_t len) {
  M5.M5Ink.startWrite();
  M5.M5Ink.writeCommand(cmd);
  for (size_t i = 0; i < len; i++) {
    M5.M5Ink.writeData(buf[i]);
  }
  M5.M5Ink.endWrite();
}

void clearScreenBlackWhite() {
  M5.M5Ink.waitDisplay();

  if (isPanelM09) {
    // GDEW0154M09 (WFT0154CZB3 / UC8151D):
    // OTPフルリフレッシュLUTへ切り替え、M5GFX自身のfillScreenで全黒→全白転送を行う
    static constexpr uint8_t kOtpLutMode[] = {0xDF, 0x0E};
    static constexpr uint8_t kRegLutMode[] = {0xFF, 0x0E};

    M5.M5Ink.setAutoDisplay(true);
    writeCmdDataM09(0x00, kOtpLutMode, sizeof(kOtpLutMode));

    M5.M5Ink.fillScreen(TFT_BLACK);
    waitEpdBusyPin(false, 3000);
    delay(200);

    M5.M5Ink.fillScreen(TFT_WHITE);
    waitEpdBusyPin(false, 3000);

    // 高速レジスタLUTに戻してからspriteを描画
    writeCmdDataM09(0x00, kRegLutMode, sizeof(kRegLutMode));
  } else {
    constexpr int kPanelBytes = (200 * 200) / 8; // 5000 bytes
    // M5GFX内部バッファを画面更新なしで白に同期しておく
    M5.M5Ink.setAutoDisplay(false);
    M5.M5Ink.fillScreen(TFT_WHITE);
    // GDEW0154D67 (SSD1681): Mode 1 フルリフレッシュで全黒→全白駆動
    M5.M5Ink.startWrite();
    setFullWindowD67();
    M5.M5Ink.writeCommand(0x24);
    for (int i = 0; i < kPanelBytes; i++) {
      M5.M5Ink.writeData(0x00);
    }
    M5.M5Ink.writeCommand(0x22);
    M5.M5Ink.writeData(0x14); // DISPLAY Mode 1 (full refresh -> 全黒)
    M5.M5Ink.writeCommand(0x20);
    M5.M5Ink.endWrite();
    waitEpdBusyPin(true, 3000);
    delay(300);

    M5.M5Ink.startWrite();
    setFullWindowD67();
    M5.M5Ink.writeCommand(0x24);
    for (int i = 0; i < kPanelBytes; i++) {
      M5.M5Ink.writeData(0xFF);
    }
    M5.M5Ink.writeCommand(0x22);
    M5.M5Ink.writeData(0x14); // DISPLAY Mode 1 (full refresh -> 全白)
    M5.M5Ink.writeCommand(0x20);
    M5.M5Ink.endWrite();
    waitEpdBusyPin(true, 3000);

    // Mode 2(0x1C)のピンポン両バッファを全白(0xFF)に同期させる（白→白なので画面変化なし）
    for (int pass = 0; pass < 2; pass++) {
      M5.M5Ink.startWrite();
      setFullWindowD67();
      M5.M5Ink.writeCommand(0x24);
      for (int i = 0; i < kPanelBytes; i++) {
        M5.M5Ink.writeData(0xFF);
      }
      M5.M5Ink.writeCommand(0x22);
      M5.M5Ink.writeData(0x1C);
      M5.M5Ink.writeCommand(0x20);
      M5.M5Ink.endWrite();
      waitEpdBusyPin(true, 3000);
    }
  }

  M5.M5Ink.setAutoDisplay(true);
}

void updateDisplay() {
  M5.M5Ink.waitDisplay();
  sprite.pushSprite(0, 0);
  delay(30);
  M5.M5Ink.waitDisplay();
}

void showErrorMessage(const char *msg) {
  clearScreenBlackWhite();
  sprite.clear(TFT_WHITE);
  sprite.setCursor(0, 0);
  sprite.setFont(&fonts::lgfxJapanGothicP_20);
  sprite.setTextSize(1);
  sprite.setTextColor(TFT_BLACK, TFT_WHITE);
  sprite.print(msg);
  updateDisplay();
}

void makeSprite() {
  clearScreenBlackWhite();
  sprite.clear(TFT_WHITE);
  // 二酸化炭素表示
  sprite.setCursor(0, 0);
  sprite.setTextColor(TFT_BLACK, TFT_WHITE);
  sprite.setFont(&fonts::Font7);
  sprite.setTextSize(1.5);
  if (9999 < data.co2) {
    data.co2 = 9999;
  }
  sprite.printf("%4d", data.co2);

  sprite.setFont(&fonts::lgfxJapanGothicP_20);
  sprite.setTextSize(1.5);
  sprite.setCursor(130, 70);
  sprite.print("ppm");
  sprite.setCursor(0, 100);
  sprite.printf("気温%2.0f℃\n湿度%2.0f％\n", data.temperature, data.humidity);

  if (1000 < data.co2) {
    sprite.setCursor(0, 170);
    sprite.setTextColor(TFT_WHITE, TFT_BLACK);
    sprite.setTextSize(1.2);
    sprite.print("換気してください\n");
    sprite.setTextColor(TFT_BLACK, TFT_WHITE);
  }

  updateDisplay();
}

static TaskHandle_t task1Handle = nullptr;
static volatile bool shutdownRequested = false;

void task1(void *pvParameters) {
  (void)pvParameters;
  int consecutiveErrors = 0;
  bool errorDisplayed = false;

  while (true) {
    if (shutdownRequested) {
      M5.M5Ink.waitDisplay();
      scd4x.stopPeriodicMeasurement();
      M5.shutdown();
    }

    uint16_t error;
    char errorMessage[256];

    // Read Measurement
    bool isDataReady = false;
    error = scd4x.getDataReadyFlag(isDataReady);
    if (error) {
      Serial.print("Error trying to execute getDataReadyFlag(): ");
      errorToString(error, errorMessage, 256);
      Serial.println(errorMessage);
      consecutiveErrors++;
      if (consecutiveErrors >= 5 && !errorDisplayed) {
        showErrorMessage("センサーエラー\n接続を確認してください");
        errorDisplayed = true;
      }
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
      continue;
    }
    if (!isDataReady) {
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
      continue;
    }
    error = scd4x.readMeasurement(data.co2, data.temperature, data.humidity);
    if (error) {
      Serial.print("Error trying to execute readMeasurement(): ");
      errorToString(error, errorMessage, 256);
      Serial.println(errorMessage);
      consecutiveErrors++;
      if (consecutiveErrors >= 5 && !errorDisplayed) {
        showErrorMessage("センサーエラー\n読み取りに失敗しました");
        errorDisplayed = true;
      }
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
      continue;
    }
    if (data.co2 == 0) {
      Serial.println("Invalid sample detected, skipping.");
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
      continue;
    }

    consecutiveErrors = 0;
    errorDisplayed = false;
    makeSprite();
    if (!shutdownRequested) {
      // 描画中に届いた通知をクリアしてから5分待機（ダイヤル上操作・電源ボタンで即時起床）
      ulTaskNotifyTake(pdTRUE, 0);
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5 * 60 * 1000));
    }
  }
}

void setup() {
  M5.begin(true, true, false);
  M5.update();
  setCpuFrequencyMhz(80);
  // M5.begin()内のpinMode(1, OUTPUT)やクロック変更の影響を避けるためUART0を再初期化
  Serial.flush();
  Serial.end();
  Serial.begin(115200, SERIAL_8N1, RX, TX);
  // M09/D67どちらのパネルでも自動反転を無効にし、黒→白塗りつぶしをそのまま反映させる
  M5.M5Ink.setEpdMode(epd_mode_t::epd_fastest);
  M5.M5Ink.invertDisplay(false);
  delay(1000);
  M5.M5Ink.waitDisplay();
  while (M5.M5Ink.displayBusy()) {
    delay(10);
  }
  isPanelM09 = (digitalRead(INK_SPI_BUSY) == HIGH);
  // スプライト作成
  sprite.setColorDepth(1);
  sprite.createSprite(200, 200);

  sprite.clear(TFT_WHITE);
  sprite.setFont(&fonts::lgfxJapanGothicP_20);
  sprite.setTextSize(1);
  sprite.setTextColor(TFT_BLACK, TFT_WHITE);

  uint16_t error;
  char errorMessage[256];

  scd4x.begin(Wire);

  // stop potentially previously started measurement
  error = scd4x.stopPeriodicMeasurement();
  if (error) {
    Serial.print("Error trying to execute stopPeriodicMeasurement(): ");
    errorToString(error, errorMessage, 256);
    Serial.println(errorMessage);
  }

  // アイドル状態のうちに温度オフセットを設定
  error = scd4x.setTemperatureOffset(kTemperatureOffsetC);
  if (error) {
    Serial.print("Error trying to execute setTemperatureOffset(): ");
    errorToString(error, errorMessage, 256);
    Serial.println(errorMessage);
  }

  if (M5.BtnMID.isPressed()) {
    // calibration start
    uint16_t correction = 0xFFFF;
    const uint16_t FRC = 420; // FRCのターゲット値 (ppm)
    Serial.println("calibration start");
    clearScreenBlackWhite();
    sprite.clear(TFT_WHITE);
    sprite.setCursor(0, 0);
    sprite.setFont(&fonts::lgfxJapanGothicP_20);
    sprite.setTextSize(1);
    sprite.setTextColor(TFT_BLACK, TFT_WHITE);
    sprite.printf("キャリブレーション中\n外気(420ppm)に\n約3分半放置してください");
    updateDisplay();

    // 3分超(3分20秒)通常測定で安定させてから停止する
    error = scd4x.startPeriodicMeasurement();
    if (error) {
      Serial.print("Error trying to execute startPeriodicMeasurement(): ");
      errorToString(error, errorMessage, 256);
      Serial.println(errorMessage);
    }
    delay(200UL * 1000UL);

    error = scd4x.stopPeriodicMeasurement(); // ライブラリ内で500ms待機
    if (error) {
      Serial.print("Error trying to execute stopPeriodicMeasurement(): ");
      errorToString(error, errorMessage, 256);
      Serial.println(errorMessage);
    }

    // FRC実行（失敗時はerror!=0またはcorrection==0xFFFF）
    error = scd4x.performForcedRecalibration(FRC, correction);
    clearScreenBlackWhite();
    sprite.clear(TFT_WHITE);
    sprite.setCursor(0, 0);
    sprite.setFont(&fonts::lgfxJapanGothicP_20);
    sprite.setTextSize(1);
    sprite.setTextColor(TFT_BLACK, TFT_WHITE);
    if (error || correction == 0xFFFF) {
      Serial.print("FRC failed: ");
      if (error) {
        errorToString(error, errorMessage, 256);
        Serial.println(errorMessage);
      } else {
        Serial.println("returned 0xFFFF");
      }
      sprite.printf("キャリブレーション\n失敗しました");
    } else {
      int32_t frcDiff = static_cast<int32_t>(correction) - 0x8000;
      Serial.printf("FRC completed. diff: %+ld ppm\n",
                    static_cast<long>(frcDiff));
      sprite.printf("キャリブレーション\n完了しました\n補正: %+ld ppm",
                    static_cast<long>(frcDiff));
    }
    updateDisplay();

    // アイドル状態のままASCをONに確定（OFFだった場合のみEEPROMへ保存）
    uint16_t asc = 0;
    error = scd4x.getAutomaticSelfCalibration(asc);
    if (!error && asc != 1) {
      scd4x.setAutomaticSelfCalibration(1);
      scd4x.persistSettings();
    } else if (error) {
      scd4x.setAutomaticSelfCalibration(1);
    }
    scd4x.getAutomaticSelfCalibration(asc);
    Serial.printf("SCD4x ASC: %s\n", asc == 0 ? "OFF" : "ON");

    delay(3000);
  }

  // Start Periodic Measurement (5秒周期: ダイヤル上操作時の待ち時間を最大5秒に短縮)
  for (int i = 0; i < 5; i++) {
    error = scd4x.startPeriodicMeasurement();
    if (error == 0) {
      break;
    }
    Serial.print("Error trying to execute startPeriodicMeasurement(): ");
    errorToString(error, errorMessage, 256);
    Serial.println(errorMessage);
    delay(200);
  }

  // loop()内でdelay()を使うとボタンなどが効かなくなるのでマルチタスクで測定する
  xTaskCreateUniversal(task1, "task1", 8192, NULL, 1, &task1Handle, APP_CPU_NUM);
}

void loop() {
  M5.update();

  if (M5.BtnUP.wasPressed()) {
    if (task1Handle != nullptr) {
      xTaskNotifyGive(task1Handle);
    }
  }
  if (M5.BtnPWR.wasPressed()) {
    shutdownRequested = true;
    if (task1Handle != nullptr) {
      xTaskNotifyGive(task1Handle);
    } else {
      M5.shutdown();
    }
  }
  if (M5.BtnEXT.wasPressed()) {
    esp_restart();
  }

  delay(10);
}
