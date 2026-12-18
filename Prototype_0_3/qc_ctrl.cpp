// #include <FastLED.h>
#include <Preferences.h>
#include "qc_ctrl.h"

// ADCの読み出し値
uint16_t DP_VAL;
uint16_t DM_VAL;

// 現在のON/OFF状態のフラグ
bool isOn = false;
// 連続モードフラグ
bool isQcVal = false;

int butStatus = 0;
int volt = 0;

// ホストポートの種類
uint8_t HOST_TYPE;

// VBUS出力設定値
uint16_t VBUS_VAL;
uint8_t QC_MODE;

Preferences preferences;

static uint8_t nowVoltage;
/**********
* ADCの検出値を電圧値に変換する
* ESP32のADCの直線性が悪い部分は折線で近似
**********/
float readVoltage(uint16_t Vread){
  float Vdc;
  // Convert the read data into voltage
  /*
  if(Vread < 5){
    Vdc = 0;
  }else if(Vread <= 1084){
    Vdc = 0.11 + (0.89 / 1084) * Vread;
  }else if(Vread <= 2303){
    Vdc = 1.0 + (1.0 / (2303 - 1084)) * (Vread - 1084);
  }else if(Vread <= 3179){
    Vdc = 2.0 + (0.7 / (3179 - 2303)) * (Vread - 2303);
  }else if(Vread <= 3659){
    Vdc = 2.7 + (0.3 / (3659 - 3179)) * (Vread - 3179);
  }else if(Vread <= 4071){
    Vdc = 3.0 + (0.2 / (4071 - 3659)) * (Vread - 3659);
  }else{
    Vdc = 3.2;
  }
  */
  // for ESP32-S3
  // https://docs.espressif.com/projects/esp-idf/en/release-v4.4/esp32s3/api-reference/peripherals/adc.html
  Vdc = 0.03 + ((float)Vread / 4096) * 3.3;
  return Vdc;
}

/**********
* D+端子への印加電圧設定
**********/
void set_DP(uint8_t state){
  if(state == QC_HIZ){
    pinMode(DP_H, INPUT);
    pinMode(DP_L, INPUT);
  }else{
    pinMode(DP_H, OUTPUT);
    pinMode(DP_L, OUTPUT);
    if(state == QC_0V){
      digitalWrite(DP_H, LOW);
      digitalWrite(DP_L, LOW);
    }else if(state == QC_600mV){
      digitalWrite(DP_H, HIGH);
      digitalWrite(DP_L, LOW);
    }else if(state == QC_3300mV){
      digitalWrite(DP_H, HIGH);
      digitalWrite(DP_L, HIGH);
    }else{
      digitalWrite(DP_H, LOW);
      digitalWrite(DP_L, LOW);
    }
  }
}

/**********
* D‐端子への印加電圧設定
**********/
void set_DM(uint8_t state){
  if(state == QC_HIZ){
    pinMode(DM_H, INPUT);
    pinMode(DM_L, INPUT);
  }else{
    pinMode(DM_H, OUTPUT);
    pinMode(DM_L, OUTPUT);
    if(state == QC_0V){
      digitalWrite(DM_H, LOW);
      digitalWrite(DM_L, LOW);
    }else if(state == QC_600mV){
      digitalWrite(DM_H, HIGH);
      digitalWrite(DM_L, LOW);
    }else if(state == QC_3300mV){
      digitalWrite(DM_H, HIGH);
      digitalWrite(DM_L, HIGH);
    }else{
      digitalWrite(DM_H, LOW);
      digitalWrite(DM_L, LOW);
    }
  }
}

/**********
* VBUS出力電圧設定
**********/
bool set_VBUS(uint8_t mode){
  if(HOST_TYPE != QC3){
    return false;
  }
  QC_MODE = mode;
  switch(mode){
  case QC_5V:
    set_DP(QC_600mV);
    set_DM(QC_0V);
    VBUS_VAL = 5000;
    break;
  case QC_9V:
    set_DP(QC_3300mV);
    set_DM(QC_600mV);
    VBUS_VAL = 9000;
    break;
  case QC_12V:
    set_DP(QC_600mV);
    set_DM(QC_600mV);
    VBUS_VAL = 12000;
    break;
  case QC_20V:
    set_DP(QC_3300mV);
    set_DM(QC_3300mV);
    VBUS_VAL = 20000;
    break;
  case QC_VAR:
    set_DP(QC_600mV);
    set_DM(QC_3300mV);
    break;
  default:
    set_DP(QC_600mV);
    set_DM(QC_0V);
    VBUS_VAL = 5000;
    break;
 }
  return true;
}

/**********
* 連続動作モード
**********/
void var_inc(){
  static uint8_t cnt = 1;
  if(QC_MODE != QC_VAR){
    return;
  }
  Serial.printf("inc1 %d\n", cnt);
  uint16_t QC3_VAR_MAX;
#ifdef QC3_Class_B
  QC3_VAR_MAX = QC3B_VAR_MAX;
#else
  QC3_VAR_MAX = QC3A_VAR_MAX;
#endif

  VBUS_VAL = VBUS_VAL + 200;
  if(VBUS_VAL > QC3_VAR_MAX){
    VBUS_VAL = QC3_VAR_MAX;
  }else{
    Serial.printf("inc2 %d\n", cnt);
    set_DP(QC_3300mV);
    delayMicroseconds(200);  // 100-200μs
    set_DP(QC_600mV);
    delay(10); // < 2ms
  }
  cnt++;
}

void var_dec(){
  if(QC_MODE != QC_VAR){
    return;
  }
  Serial.printf("dec\n");

  VBUS_VAL = VBUS_VAL - 200;

  if(VBUS_VAL < QC3_VAR_MIN){
    VBUS_VAL = QC3_VAR_MIN;
   }else{
    set_DM(QC_600mV);
    delayMicroseconds(200);
    set_DM(QC_3300mV);
    delay(10);
   }
}

/**********
* 接続されたポートの検出
**********/
uint8_t detect_Charger(){
  set_DP(QC_HIZ);
  set_DM(QC_HIZ);

  //stage 1:check BC1.2 DCP
  set_DM(QC_0V);
  // ADC to Voltage(mV)
  DP_VAL = readVoltage(analogRead(DP_H)) * 1000;
   // ADC to Voltage(mV)
  //Serial.print("DP Voltage: ");
  //Serial.println(DP_VAL);
  if(DP_VAL >= 325){
    set_DM(QC_HIZ);
    return BC_NA;
  }else{
  //stage 2: set host to QC3
    set_DM(QC_HIZ);
    set_DP(QC_600mV);
    delay(1500);

   // ADC to Voltage(mV)
    DM_VAL = readVoltage(analogRead(DM_H)) * 1000;
    Serial.print("DM Voltage: ");
    Serial.println(DM_VAL);

  //stage 3: set devide to QC3
    int timeout = 20000;
    while(true){
      DM_VAL = readVoltage(analogRead(DM_H)) * 1000; // ADC to Voltage(mV)
      if(DM_VAL < 325){
        Serial.println("DM Pull-Down is detected");
        break;
      }
      delayMicroseconds(100);
      timeout--;
      if(timeout <= 0){
        Serial.println("Time Out!");
        return BC_DCP;
        break;
      }
    }
  }
  return QC3;
}

void  set_volt(uint16_t volt) {
  preferences.begin("myapp", false);
  Serial.printf("書き込み電圧: %d\n", volt);
  preferences.putUInt("volt", volt);
  preferences.end();
}
uint8_t  get_volt(void) {
  uint16_t volt;
  preferences.begin("myapp", false);
  volt = preferences.getUInt("volt", 0);
  if (volt < VOLT_MIN) {
    volt = VOLT_DEFAULT;
  }
  preferences.end();
  Serial.printf("読出し電圧: %d\n", volt);
  return volt;
}

void set_output(uint8_t on)
{
  preferences.begin("myapp", false);
  Serial.printf("書き込み：出力状態: %s\n", on == 0 ? "OFF" : "ON");
  preferences.putUInt("output", on);
  preferences.end();
}

uint8_t get_output(void)
{
  uint8_t on;
  preferences.begin("myapp", false);
  on = preferences.getUInt("output", 0);
  preferences.end();
  Serial.printf("読み出し：出力状態: %s\n", on == 0 ? "OFF" : "ON");
  return on;
}

// 初期電圧の設定
// ここを呼び出す時点の電圧は VOLT_DEFAULT であること
uint8_t setup3() {
  int i;

  volt = get_volt();

  Serial.printf("初期設定電圧: %d\n", volt);
  if (volt < VOLT_DEFAULT) {
    for (i = 0; i < (VOLT_DEFAULT - volt) / 2; i++) {
      var_dec();
    }
  }
  else if (volt > VOLT_DEFAULT) {
    for (i = 0; i < (volt - VOLT_DEFAULT) / 2; i++) {
      var_inc();
    }
  }
  nowVoltage = volt;
  return volt;
}

void  setup2() {
  set_VBUS(QC_9V);
  delay(100);
  set_VBUS(QC_VAR);
  delay(100);
}

//
// QC の setup
//  serial は初期化してあること
//
uint8_t setup_qc_ctrl(void) {
  Serial.println("Starting QC...");

  pinMode(13, INPUT);
  pinMode(12, INPUT);



  // VBUS OUTPUTをOFFにする
//  pinMode(OUT_EN, OUTPUT);
  qc_output_ctrl(LOW);

  // Chargerの種類を検出する
//  HOST_TYPE = detect_Charger();
  HOST_TYPE = QC3;
  Serial.print("Charger type: ");

  switch(HOST_TYPE){
  case BC_NA:
    Serial.println("No charging port");
    // NAの時はLEDを黄色にする
//    FastLED.show();
    delay(100);
    break;
  case BC_DCP:
    Serial.println("USB BC1.2 DCP");
    // BC_DCPの時はLEDを橙色にする
//    FastLED.show();
    delay(100);
    break;
  case QC3:
    Serial.println("QC3.0");
    // 以下、Continuous Mode (可変モード)への移行シーケンス)
    pinMode(DM_H, INPUT);
    pinMode(DM_L, INPUT);
    set_DP(QC_600mV);
    delay(1500);
    pinMode(DM_H, OUTPUT);
    pinMode(DM_L, OUTPUT);
    set_DM(QC_3300mV);
    delay(100);
    VBUS_VAL = 5000;
  /*
    // 初期値は5Vに設定
    set_VBUS(QC_5V);
    delay(100);
  */
    break;
  default:
    Serial.println("Unknown");
    // 不明の時はLEDを黄色にする
//    FastLED.show();
    delay(10);
    break;
  }
  setup2();
  VBUS_VAL = 5000;
  uint8_t result = setup3();
  qc_output_ctrl(HIGH);
  return result;
}

void  qc_output_ctrl(uint8_t state)
{
  set_output(state);
//  digitalWrite(OUT_EN, state);
}

void setQCVoltage(uint8_t voltage)
{

  if (nowVoltage != voltage) {
    Serial.printf("Now:New %d:%d\n", nowVoltage, voltage);
    set_volt(voltage);
    int i;
    if (voltage < nowVoltage) {
      for (i = 0; i < (nowVoltage - voltage) / 2; i++) {
        var_dec();
      }
      Serial.printf("%d down\n", i);
    }
    else if (voltage > nowVoltage) {
      for (i = 0; i < (voltage - nowVoltage) / 2; i++) {
        var_inc();
      }
      Serial.printf("%d up\n", i);
    }
    nowVoltage = voltage;
  } else {
    delay(200);
  }
}