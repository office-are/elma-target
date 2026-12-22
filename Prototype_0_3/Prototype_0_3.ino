#include <NimBLEDevice.h>
#include <Wire.h>

#include <FastLED.h>

#include "qc_ctrl.h"

// nRF Blinkyが求めるServiceと、2つのCharacteristic
#define SERVICE_UUID        "00001523-1212-efde-1523-785feabcd123"
#define LED_CHAR_UUID       "00001525-1212-efde-1523-785feabcd123" // 書き込み用
#define BUTTON_CHAR_UUID    "00001524-1212-efde-1523-785feabcd123" // 通知用（ダミー）
#define SLIDER_CHAR_UUID    "00001526-1212-efde-1523-785feabcd123" // スライダー

#define LED_PIN   22

// ESP32-C6-DevKit C Pin config
#define CFG2_O          5     // CFG2 / SCL
#define CFG3_O          4     // CFG3 / SDA

const int sdaPin = CFG3_O;
const int sclPin = CFG2_O;

// CH224A I2Cアドレス
#define CH224A_ADDR 0x22

// CH224Aレジスタアドレス
#define REG_I2C_STATUS    0x09
#define REG_VOLTAGE_CTRL  0x0A
#define REG_CURRENT_MAX   0x50 //50mA step
#define REG_AVS_VOLTAGE_H 0x51 //100mV step
#define REG_AVS_VOLTAGE_L 0x52
#define REG_PPS_VOLTAGE   0x53 //100mV step
// 0x60-0x8F REG_SRCCAP_DATA_x

// 電圧モード
// 電圧モード
#define VOLTAGE_5V   0  // for QC
#define VOLTAGE_9V   1  // for QC
#define VOLTAGE_12V  2  // for QC
#define VOLTAGE_15V  3  // for QC
#define VOLTAGE_20V  4  // for QC
#define VOLTAGE_28V  5  // for QC
#define VOLTAGE_PPS  6
#define VOLTAGE_AVS  7

NimBLECharacteristic* pButtonChar = nullptr;
NimBLECharacteristic* pSliderChar = nullptr; // ★追加: スライダー用のポインタ
NimBLEAdvertising* pAdvertising = nullptr;

// PPS電圧設定
float currentVoltage = 5.5;
float minVoltage = 5.5;
float maxVoltage = 20.0;
float voltageStep = 0.5;

volatile static uint8_t newVoltage;

volatile static uint8_t adv_change = 0;

// PPS電圧設定
void setPPSVoltage(float voltage) {
  // 電圧を0.1V単位に変換
  uint8_t voltageRaw = (uint8_t)(voltage * 10.0 + 0.5);
  
  // PPS電圧値を設定
  Wire.beginTransmission(CH224A_ADDR);
  Wire.write(REG_PPS_VOLTAGE);
  Wire.write(voltageRaw);
  Wire.endTransmission();
  delay(50);

  // PPSモードに切り替え
  Wire.beginTransmission(CH224A_ADDR);
  Wire.write(REG_VOLTAGE_CTRL);
  Wire.write(VOLTAGE_PPS);
  Wire.endTransmission();
  delay(50);
}

// QC電圧設定
void setQCVoltageX(uint8_t voltage) {
  
  // QC 電圧値を設定
  Wire.beginTransmission(CH224A_ADDR);
  
  // PPSモードに切り替え
  Wire.beginTransmission(CH224A_ADDR);
  Wire.write(REG_VOLTAGE_CTRL);
  Wire.write(voltage);
  Wire.endTransmission();
  delay(50);
}

class LedCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo) override {
        std::string rxValue = pCharacteristic->getValue();
        if (rxValue.length() > 0) {
            adv_change = 1;
            uint8_t val = rxValue[0];
            if (val == 0x01) {
                Serial.println("Blinky App says: ON");
                qc_output_ctrl(HIGH);
            }
            else if (val == 0x00) {
                Serial.println("Blinky App says: OFF");
                qc_output_ctrl(LOW);
            }
        }
    }
};

// ★追加：スライダー用のコールバック
class SliderCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo) override {
        std::string rxValue = pCharacteristic->getValue();
        if (rxValue.length() > 0) {
            // TODO: ここで val を使ってアナログ出力（ledcWriteなど）やモーター制御を行います
            uint8_t val = rxValue[0]; // 0〜255の値を受け取る
            Serial.printf("Slider App says: %d\n", val);
            adv_change = 1;
            newVoltage = val;
        }
    }
};

// ★追加：サーバーへの接続・切断を検知するコールバック
class ServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo) override {
        Serial.println("Client Connected!");
    }

    void onDisconnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo, int reason) override {
        Serial.printf("Client Disconnected! Reason: %d\n", reason);
        // 切断されたら、再び見つけてもらえるようにアドバタイズを再開する
        NimBLEDevice::startAdvertising();
        Serial.println("Restarting advertising...");
    }
};

uint8_t readRegister8(uint8_t devAddr, uint8_t regAddr) {
  uint8_t data = 0;

  // 1. 読み出すレジスタアドレスを指定（送信処理）
  Wire.beginTransmission(devAddr);
  Wire.write(regAddr);              // レジスタアドレスをキューに送る
  Wire.endTransmission(false);      // falseを指定してリスタート（SR）を送信し、バスを解放しない

  // 2. 指定したアドレスから1バイト要求（受信処理）
  Wire.requestFrom(devAddr, (uint8_t)1); 
  if (Wire.available()) {
    data = Wire.read();             // 1バイト読み出し
  }
  
  return data;
}

void updateAdvData() {
    if (pAdvertising == nullptr) return; // 初期化前なら抜ける

    // 1. アドバタイズを一時停止
    pAdvertising->stop();

    // 2. メインパケットの設定
    NimBLEAdvertisementData advData;
    advData.setFlags(0x06); // General Discoverable (0x02) | BR/EDR Not Supported (0x04)
    advData.setCompleteServices(NimBLEUUID(SERVICE_UUID));

    // 最新のデータ状態を取得して 8bit データを作成
    uint8_t myData8bit = get_volt();
    myData8bit |= get_output() << 7;
    Serial.printf("Updated myData8bit:%02x\n", myData8bit);

    uint16_t companyId = 0xFFFF;
    std::string mData;
    mData.push_back(companyId & 0xFF);
    mData.push_back((companyId >> 8) & 0xFF);
    mData.push_back(myData8bit);
    advData.setManufacturerData(mData);

    // スキャンレスポンスパケットの設定
    uint64_t chipId = ESP.getEfuseMac(); // 48ビットの固有IDを取得
    char name[9];
    sprintf(name, "lCtrl-%c", (chipId % 26) + 0x41);
    NimBLEAdvertisementData scanResponseData;
    scanResponseData.setName(name);

    // 3. データを再設定
    pAdvertising->setAdvertisementData(advData);
    pAdvertising->setScanResponseData(scanResponseData);

    // 4. アドバタイズを再開
    pAdvertising->start();
}

unsigned long currentMillis;
uint8_t led_state;
void setup() {
    Serial.begin(115200);
    // ESP32-C6 の USB 端子を HI-Z に
    pinMode(13, INPUT);
    pinMode(12, INPUT);

    // Continuous Mode (可変モード)への移行シーケンス、1.5s の wait が必要なので最初にやる
    set_DM(QC_HIZ);
    set_DP(QC_600mV);
    delay(1500);

    // LED を接続したポートを出力モードに設定
    pinMode(LED_PIN, OUTPUT);
    currentMillis = millis();
    led_state = HIGH;

    // 電圧系設定
    newVoltage = setup_qc_ctrl();
    Serial.printf("newVoltage:%d\n", newVoltage);

    // BLE 処理
    Serial.println("Starting BLE Server...");
    // 1. 初期化
    NimBLEDevice::init("PD-Ctrl");

    // 全体（接続中・スキャン等）の送信出力を最大化
    // NimBLEDevice::setPower(ESP_PWR_LVL_P9);

    NimBLEServer* pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(new ServerCallbacks());
    NimBLEService* pService = pServer->createService(SERVICE_UUID);
    
    // LED特性（書き込み）の作成
    NimBLECharacteristic* pLedChar = pService->createCharacteristic(
        LED_CHAR_UUID,
        NIMBLE_PROPERTY::WRITE
    );
    pLedChar->setCallbacks(new LedCallbacks());

    // 【対策】Button特性（通知・ダミー）の作成（これでアプリの審査をパスする）
    pButtonChar = pService->createCharacteristic(
        BUTTON_CHAR_UUID,
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY
    );

    // ★追加：スライダー特性（読み取り / 書き込み）の作成
    pSliderChar = pService->createCharacteristic(
        SLIDER_CHAR_UUID,
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE
    );
    pSliderChar->setCallbacks(new SliderCallbacks()); // コールバックをセット

    // アプリが接続した瞬間に Read して初期表示させるため、初期値(0)をセットしておく
    uint8_t initSliderVal[1] = {0};
    pSliderChar->setValue(initSliderVal, 1);

    pService->start();
#if 0
    // 2. 【対策】アドバタイズデータを手動で厳密に組み立てる
    NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
    
    // メインパケット（31バイト枠）の設定
    NimBLEAdvertisementData advData;
    advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP); // 末尾を _UNSUP に変更
    advData.setCompleteServices(NimBLEUUID(SERVICE_UUID));
    pAdvertising->setAdvertisementData(advData);

    // スキャンレスポンスパケット（名前用枠）の設定
    NimBLEAdvertisementData scanResponseData;
    scanResponseData.setName("PD-Ctrl"); // 明示的に名前を載せる
    pAdvertising->setScanResponseData(scanResponseData);

    pAdvertising->enableScanResponse(true); 
    pAdvertising->start();
#endif
    // 2. アドバタイズデータを組み立てる（v2.x系）
#if 0
    NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();

    // メインパケットの設定
    NimBLEAdvertisementData advData;
    advData.setFlags(0x06); // General Discoverable (0x02) | BR/EDR Not Supported (0x04)
    advData.setCompleteServices(NimBLEUUID(SERVICE_UUID));

    // 8bit データのセット (Manufacturer Data)
    uint8_t myData8bit = get_volt();
    myData8bit |= get_output() << 7;
    Serial.printf("myData8bit:%02x\n", myData8bit);
    uint16_t companyId = 0xFFFF;
    std::string mData;
    mData.push_back(companyId & 0xFF);
    mData.push_back((companyId >> 8) & 0xFF);
    mData.push_back(myData8bit);
    advData.setManufacturerData(mData);

    // スキャンレスポンスパケットの設定
    NimBLEAdvertisementData scanResponseData;
    scanResponseData.setName("PD-Ctrl");

    // データを設定（これでスキャンレスポンスも自動で有効になります）
    pAdvertising->setAdvertisementData(advData);
    pAdvertising->setScanResponseData(scanResponseData);

    pAdvertising->start();

    Serial.println("Waiting for client connection...");
#endif
    pAdvertising = NimBLEDevice::getAdvertising();
    updateAdvData(); // ★ここで初回のアドバタイズデータを構築＆スタート

    Serial.println("Waiting for client connection...");
}

void loop() {

    if (millis() > currentMillis + 1000) {
        currentMillis = millis();
        if (led_state == HIGH) {
            led_state = LOW;
            digitalWrite(LED_PIN, LOW);
//            Serial.printf("Led OFF");
        } else {
            led_state = HIGH;
            digitalWrite(LED_PIN, HIGH);
//            Serial.printf("Led ON");
        }
    }

    if (output_status == HIGH) {
        setQCVoltage(newVoltage);
    }
    if (0 != adv_change) {
        adv_change = 0;
        updateAdvData();
    }
#if 0
  static bool ledState = false;
    // 接続されているときだけ処理する（NimBLEの便利な機能です）
    if (0 && (NimBLEDevice::getServer()->getConnectedCount() > 0)) {
        
        static bool buttonState = false;
        buttonState = !buttonState; // true と false を交互に切り替える

        // 送信する1バイトのデータ配列を用意
        uint8_t txValue[1];
        txValue[0] = buttonState ? 0x01 : 0x00;

        // 1. 窓口に値をセットして
        pButtonChar->setValue(txValue, 1);
        
        // 2. スマホに向かってビーム（通知）を撃つ！
        pButtonChar->notify();

        Serial.printf("Simulating Button: %s\n", buttonState ? "PRESSED" : "RELEASED");
    }
#endif
}
