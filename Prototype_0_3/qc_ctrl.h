// elma 基板 0.0 対応

#ifndef QC_CTRL_H
#define QC_CTRL_H

/********************
 * LED設定
 ********************/
#define LED_PIN 22

/********************
 * QC3設定
 ********************/
// 使用するピン番号
/* ATOM S3 */
#define DP_H  21  //GPIO21, 10k
#define DP_L  20  //GPIO20, 2.2k
#define DM_H  19  //GPIO19, 10k
#define DM_L  18  //GPIO18, 2.2k
#define OUT_EN 38

// D+/D-の設定状態
#define QC_HIZ     0x00
#define QC_0V      0x01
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
#define VOLT_DEFAULT  50   //  9V
#define VOLT_MAX     120   // 12V
#define VOLT_MIN      80   //  8V

extern volatile bool output_status;

extern uint8_t setup_qc_ctrl(void);
extern void qc_output_ctrl(uint8_t state);
extern void setQCVoltage(uint8_t voltage);
extern void set_DM(uint8_t state);
extern void set_DP(uint8_t state);

extern uint8_t get_volt(void);
extern uint8_t get_output(void);
#endif
