#ifndef QC_CTRL_H
#define QC_CTRL_H

/********************
 * LED設定
 ********************/
#define NUM_LEDS 1
// ATOMS3
#define LED_DATA_PIN 35

/********************
 * QC3設定
 ********************/
// 使用するピン番号
/* ATOM S3 */
#define DP_H  5  //GPIO5, ADC1_CH4, 10k
#define DP_L  6  //GPIO6, 2.2k
#define DM_H  7  //GPIO7, ADC1_CH6, 10k
#define DM_L  39 //GPIO39, 2.2k
#define VBUS_DET  8 //GPIO8, ADC1_CH7
#define USER_BUT 41
#define OUT_EN 38

// D+/D-の設定状態
#define QC_HIZ     0x00
#define QC_0V     0x01
#define QC_600mV   0x02
#define QC_3300mV  0x03

#define BC_NA   0x00
#define BC_DCP  0x01
#define QC3     0x02

// VBUS出力設定値
#define QC_5V   0x00
#define QC_9V   0x01
#define QC_12V  0x02
#define QC_20V  0x03
#define QC_VAR  0x04

// VBUS可変範囲
#define QC3_Class_A

#define QC3_VAR_MIN   5000    //for ATOMS3
#define QC3A_VAR_MAX  12000    //QC3.0 Class A
#define QC3B_VAR_MAX  20000    //QC3.0 Class B

/********************
 * 出力電圧設定
 ********************/
#define VOLT_DEFAULT  90   //  9V
#define VOLT_MAX     120   // 12V
#define VOLT_MIN      80   //  8V

extern uint8_t setup_qc_ctrl(void);
extern void qc_output_ctrl(uint8_t state);
extern void setQCVoltage(uint8_t voltage);

extern uint8_t get_volt(void);
extern uint8_t get_output(void);
#endif
