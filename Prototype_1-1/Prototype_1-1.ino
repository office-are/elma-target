#include <NimBLEDevice.h>
#include <Wire.h>


// nRF Blinkyが求めるServiceと、2つのCharacteristic
#define SERVICE_UUID        "00001523-1212-efde-1523-785feabcd123"
#define LED_CHAR_UUID       "00001525-1212-efde-1523-785feabcd123" // 書き込み用
#define BUTTON_CHAR_UUID    "00001524-1212-efde-1523-785feabcd123" // 通知用（ダミー）
#define SLIDER_CHAR_UUID    "00001526-1212-efde-1523-785feabcd123" // スライダー

#define LED_PIN   8   // ESP32-C6-DevKitCのオンボードRGB LEDはGPIO8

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

// PPS電圧設定
float currentVoltage = 5.5;
float minVoltage = 5.5;
float maxVoltage = 20.0;
float voltageStep = 0.5;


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
void setQCVoltage(uint8_t voltage) {
  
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
            uint8_t val = rxValue[0];
            if (val == 0x01) {
                Serial.println("Blinky App says: ON");
                neopixelWrite(LED_PIN, 64, 0, 0);
            }
            else if (val == 0x00) {
                Serial.println("Blinky App says: OFF");
                neopixelWrite(LED_PIN, 0, 0, 0);
            }
        }
    }
};

// ★追加：スライダー用のコールバック
class SliderCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo) override {
        std::string rxValue = pCharacteristic->getValue();
        if (rxValue.length() > 0) {
            uint8_t val = rxValue[0]; // 0〜255の値を受け取る
            Serial.printf("Slider App says: %d\n", val);
            neopixelWrite(LED_PIN, 64, val, 0);
            setPPSVoltage(8.0f + (val / 64.0f));
            // TODO: ここで val を使ってアナログ出力（ledcWriteなど）やモーター制御を行います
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

void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("Starting BLE Server...");

    // I2C初期化
    Wire.begin(sdaPin, sclPin);

    uint8_t singleData = readRegister8(CH224A_ADDR, REG_I2C_STATUS);
    Serial.printf("protocol status: %02x\n", singleData);

    setQCVoltage(VOLTAGE_9V);

    // 1. 初期化
    NimBLEDevice::init("PD-Ctrl");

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

    Serial.println("Waiting for client connection...");
}

void loop() {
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
    #if 0
    if (false == ledState) {
      ledState = true;
      neopixelWrite(LED_PIN, 64, 0, 0);
    } else {
      ledState = false;
      neopixelWrite(LED_PIN, 0, 0, 0);
    }
    delay(500);
    #endif
    uint8_t singleData = readRegister8(CH224A_ADDR, REG_I2C_STATUS);
    Serial.printf("protocol status: %02x\n", singleData);
    delay(2000);
}
