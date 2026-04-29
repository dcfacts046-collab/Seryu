#include <R2S15902FP.h>  // Daacwave R2S15902FP library
#include <LiquidCrystal.h>
#include <IRremote.h>  // v2.0 style API
#include <string.h>
#include <EEPROM.h>

// ---------------- Hardware pins ----------------
#define ENCODER_PIN_A 12
#define ENCODER_PIN_B 13
#define ENCODER_BTN   10
#define IR_PIN        11
#define USB_CTRL_5V   A1
#define USB_CTRL_IR   A2
#define FT003_PIN_A   A3
#define FT003_PIN_B   A4
#define FT003_PIN_SW  A5
#define ENCODER_DEBOUNCE_MS 50
#define ENCODER_LONGPRESS_MS 1200
#define AUTO_MASTER_TIMEOUT 5000
#define EEPROM_COMMIT_DELAY_MS 1500
#define IR_LEARN_HOLD_MS 2000
#define IR_REPEAT_CODE 0xFFFFFFFF
#define IR_HOLD_STEP 1
#define IR_REPEAT_INTERVAL_MS 120

// LCD pins (non-I2C): RS, EN, D4, D5, D6, D7
LiquidCrystal lcd(4, 5, 6, 7, 8, 9);

// Audio processor control pins
R2S15902FP audioIc(2, 3);  // (Data Pin, Clock Pin)
IRrecv irrecv(IR_PIN);
decode_results irResults;

byte custom_num[8][8] = {
  {B00111, B01111, B11111, B11111, B11111, B11111, B11111, B11111},
  {B11111, B11111, B11111, B00000, B00000, B00000, B00000, B00000},
  {B11100, B11110, B11111, B11111, B11111, B11111, B11111, B11111},
  {B11111, B11111, B11111, B11111, B11111, B11111, B01111, B00111},
  {B00000, B00000, B00000, B00000, B00000, B11111, B11111, B11111},
  {B11111, B11111, B11111, B11111, B11111, B11111, B11110, B11100},
  {B11111, B11111, B11111, B00000, B00000, B00000, B11111, B11111},
  {B11111, B11111, B11111, B11111, B11111, B11111, B11111, B11111}
};

const int digit_width = 3;
const char custom_num_top[10][digit_width] = {
  {0, 1, 2}, {1, 2, 32}, {6, 6, 2}, {6, 6, 2}, {3, 4, 7},
  {7, 6, 6}, {0, 6, 6}, {1, 1, 2}, {0, 6, 2}, {0, 6, 2}
};
const char custom_num_bot[10][digit_width] = {
  {3, 4, 5}, {4, 7, 4}, {7, 4, 4}, {4, 4, 5}, {32, 32, 7},
  {4, 4, 5}, {3, 4, 5}, {32, 32, 7}, {3, 4, 5}, {4, 4, 5}
};

// ---------------- IR key map ----------------
#define IR_STANDBY     0x807F827D
#define IR_MUTE        0x807F42BD
#define IR_DVD_6CH     0x807F02FD
#define IR_USB         0x807F629D
#define IR_AUX1        0x807FA25D
#define IR_AUX2        0x807F22DD
#define IR_AUX3        0x807F20DF
#define IR_GAIN_PLUS   0x807F926D
#define IR_GAIN_MINUS  0x807FB04F
#define IR_GAIN_SETTINGS 0x807F52AD
#define IR_ESC         0x807FF00F
#define IR_NUM_7       0x807F6A95
#define IR_NUM_8       0x807FAA55
#define IR_MODE_21_51  0x807F30CF
#define IR_SURROUND_MODE 0x807F18E7
#define IR_USB_PREV    0x807F728D
#define IR_USB_NEXT    0x807F32CD
#define IR_USB_PLAY_PAUSE 0x807FB24D
#define IR_USB_EQ      0x807FD827
#define IR_USB_MODE    0x807F58A7
#define IR_FT003_INPUT_SELECT 0x807F12ED
#define IR_RESET       0x807F1AE5
#define IR_FRONT_MINUS 0x807FC03F
#define IR_FRONT_PLUS  0x807F40BF
#define IR_REAR_MINUS  0x807F807F
#define IR_REAR_PLUS   0x807F00FF
#define IR_SURR_EFFECT_PLUS  0x807F4AB5
#define IR_SURR_EFFECT_MINUS 0x807F8A75
#define IR_SUB_MINUS   0x807FD02F
#define IR_SUB_PLUS    0x807FE01F
#define IR_CENTER_MINUS 0x807F50AF
#define IR_CENTER_PLUS  0x807F609F
#define IR_MASTER_MINUS 0x807F906F
#define IR_MASTER_PLUS  0x807FA05F
#define IR_BASS_MINUS   0x807FC837
#define IR_BASS_PLUS    0x807F48B7
#define IR_TREBLE_MINUS 0x807F8877
#define IR_TREBLE_PLUS  0x807F08F7

// ---------------- Input labels ----------------
enum InputMode {
  INPUT_USB = 1,
  INPUT_AUX1 = 2,
  INPUT_AUX2 = 3,
  INPUT_AUX3 = 4,
  INPUT_DVD6CH = 5
};

// ---------------- Audio state ----------------
int ctrlMenu = 0;
bool muted = true;
bool standbyMode = true;
bool mode51 = true;
bool loginEnabled = true;
unsigned long loginMessageUntilMs = 0;
unsigned long lastActivityMs = 0;
const unsigned long autoMasterTimeoutMs = AUTO_MASTER_TIMEOUT;
bool settingsDirty = false;
unsigned long lastDirtyMs = 0;
const unsigned long eepromCommitDelayMs = EEPROM_COMMIT_DELAY_MS;

int inSel = INPUT_USB;
int bass = 7, treble = 7, inGain = 0;
int lchVol = 50, rchVol = 50, cchVol = 50, swchVol = 50, slchVol = 50, srchVol = 50;
int masterVol = 50;
int lchGain = 0, rchGain = 0, cchGain = 0, swchGain = 0, slchGain = 0, srchGain = 0;
uint8_t surroundMode = 0;
uint8_t ftInputSel = 0;
bool ftInputActive = false;
bool usbPowerOn = false;
unsigned long lastIrEventMs = 0;
unsigned long lastIrKey = 0;
bool forceLcdFullRefresh = true;

enum GainAdminState { GAIN_ADMIN_NONE = 0, GAIN_ADMIN_PROMPT = 1, GAIN_ADMIN_INPUT = 2, GAIN_ADMIN_OUTPUT = 3 };
uint8_t gainAdminState = GAIN_ADMIN_NONE;
uint8_t gainOutTarget = 0;

struct SettingsBlob {
  uint8_t signature;
  uint8_t version;
  uint8_t inSel;
  uint8_t bass;
  uint8_t treble;
  uint8_t inGain;
  uint8_t lchGain, rchGain, cchGain, swchGain, slchGain, srchGain;
  uint8_t lchVol, rchVol, cchVol, swchVol, slchVol, srchVol, masterVol;
  uint8_t muted;
  uint8_t standbyMode;
  uint8_t mode51;
  uint8_t surroundMode;
  uint8_t ftInputSel;
  uint8_t ftInputActive;
  uint8_t usbPowerOn;
  uint8_t loginEnabled;
};

const uint8_t SETTINGS_SIGNATURE = 0xA5;
const uint8_t SETTINGS_VERSION = 6;
void applyFt003Outputs();
void showStatusMessage(const char* line, int ms);
// ... (remaining original code preserved in repository version)
