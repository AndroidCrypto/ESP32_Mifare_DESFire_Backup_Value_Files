/*
  ============================================================================
  DESFire_AC Library - Backup Data File Example 02: Serial Monitor + TFT
  ============================================================================
  Description:
    Interactive Reader & Writer for MIFARE DESFire EV1 / EV2 / EV3 Backup Data
    Files (0xCB) controlled via Serial Monitor (115200 baud) with live status
    and payload rendering on the 1.9" ST789 (170x320) TFT display (LovyanGFX).
    Demonstrates atomic shadow-buffer transactions using CommitTransaction
    (0xC7) and AbortTransaction (0xA7) across Plain (0x00), MAC (0x01), and
    Encrypted (0x02) Backup Data Files.

  Important Note:
    - Blank or foreign cards are NEVER modified automatically on tap.
      Send 'setup' first to provision Application 0x200004 and its 3 files.
    - All authentication steps in this demo use the factory default AES-128
      keys (16 x 0x00, DESFire_AC::DEFAULT_AES_KEY).

  Serial Commands:
    - setup              -> Create (or recreate) App 0x200004 & 3 Backup Files
    - w:[text] or [text] -> Stage data on tap, then wait for 'commit' or 'abort'
    - commit   (or cm)   -> Commit open transaction (0xC7) while card stays
    - abort    (or ab)   -> Abort open transaction  (0xA7) while card stays
    - wc:[text]          -> One-tap Write + immediate CommitTransaction
    - wa:[text]          -> One-tap Write + immediate AbortTransaction
    - c                  -> Cancel queued command & return to Idle screen
    - ?                  -> Print command help
  ============================================================================
*/

#include <Arduino.h>
#include <array>

const char* PROGRAM_VERSION = "DESFire_AC v1.0.1 | Backup Data File 02: Serial + TFT Display";

#if defined(CONFIG_IDF_TARGET_ESP32) || (defined(ARDUINO_ARCH_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32S2) && !defined(CONFIG_IDF_TARGET_ESP32S3) && !defined(CONFIG_IDF_TARGET_ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32C5) && !defined(CONFIG_IDF_TARGET_ESP32C6) && !defined(CONFIG_IDF_TARGET_ESP32H2))
#define TFT_BL 21
#define TFT_CS 15
#define TFT_DC 2
#define TFT_RST -1
#define TFT_MOSI 13
#define TFT_SCLK 14
#define TFT_MISO -1
#include "Lov_Esp32_CYD_ST7789_170_320.h"
const uint8_t DISPLAY_LANDSCAPE = 3;

#define NFC_SCK 32
#define NFC_MISO 33
#define NFC_MOSI 25
#define NFC_SS 26
#define NFC_IRQ 27
#define NFC_RES -1
#define PROCESSOR_NAME "ESP32"

#elif defined(CONFIG_IDF_TARGET_ESP32S3) || defined(__ESP32_S3__)
#define TFT_BL 38
#define TFT_CS 6
#define TFT_DC 7
#define TFT_RST 5
#define TFT_MOSI 9
#define TFT_SCLK 8
#define TFT_MISO -1
const uint8_t DISPLAY_LANDSCAPE = 3;
#include "Lov_Esp32_S3_ST7789_170_320.h"

#define NFC_SCK 10
#define NFC_MISO 11
#define NFC_MOSI 12
#define NFC_SS 13
#define NFC_IRQ 16
#define NFC_RES -1
#define PROCESSOR_NAME "S3"
#endif

#include "Ada_PN532.h"
#include "DESFire_AC.h"

bool COMM_DEBUG_PRINT = false;
DESFire_AC desfire(&nfc, COMM_DEBUG_PRINT);

static LGFX_Sprite bkpHeaderSprite(&tft);
static bool bkpHeaderReady = false;
static LGFX_Sprite bkpBodySprite(&tft);
static bool bkpBodyReady = false;

constexpr uint8_t BKP_LANDSCAPE_ROT = 3;
constexpr uint16_t LAND_WIDTH = 320;
constexpr uint16_t LAND_HEADER_H = 70;
constexpr uint16_t LAND_BODY_Y = 72;
constexpr uint16_t LAND_BODY_H = 98;
constexpr uint32_t RESULT_HOLD_MS = 5000;

void showBackupHeaderScreen() {
  tft.setRotation(BKP_LANDSCAPE_ROT);
  tft.fillScreen(TFT_BLACK);

  if (!bkpHeaderReady) {
    bkpHeaderSprite.setColorDepth(16);
    bkpHeaderSprite.createSprite(LAND_WIDTH, LAND_HEADER_H);
    bkpHeaderReady = true;
  }

  uint16_t bgGrey = tft.color565(48, 50, 54);
  bkpHeaderSprite.fillSprite(bgGrey);
  bkpHeaderSprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_HEADER_H - 2, TFT_LIGHTGREY);

  bkpHeaderSprite.setFont(&fonts::Font0);
  bkpHeaderSprite.setTextSize(2);
  bkpHeaderSprite.setTextDatum(TC_DATUM);

  bkpHeaderSprite.setTextColor(TFT_YELLOW, bgGrey);
  bkpHeaderSprite.drawString("DESFire_AC", LAND_WIDTH / 2, 8);

  bkpHeaderSprite.setTextColor(TFT_WHITE, bgGrey);
  bkpHeaderSprite.drawString("Backup Data File", LAND_WIDTH / 2, 27);

  std::array<char, 28> verLine{};
  snprintf(verLine.data(), verLine.size(), "Version %s", DESFire_AC::getVersionString());
  bkpHeaderSprite.setTextColor(TFT_CYAN, bgGrey);
  bkpHeaderSprite.drawString(verLine.data(), LAND_WIDTH / 2, 46);

  bkpHeaderSprite.pushSprite(0, 0);
}

void showBackupIdleScreen() {
  if (!bkpBodyReady) {
    bkpBodySprite.setColorDepth(16);
    bkpBodySprite.createSprite(LAND_WIDTH, LAND_BODY_H);
    bkpBodyReady = true;
  }

  uint16_t bgDark = tft.color565(24, 26, 30);
  bkpBodySprite.fillSprite(bgDark);
  bkpBodySprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_BODY_H - 2, TFT_DARKGREY);

  bkpBodySprite.setFont(&fonts::Font0);
  bkpBodySprite.setTextSize(2);
  bkpBodySprite.setTextDatum(TC_DATUM);

  bkpBodySprite.setTextColor(TFT_ORANGE, bgDark);
  bkpBodySprite.drawString("READY - LISTENING", LAND_WIDTH / 2, 10);

  bkpBodySprite.setTextColor(TFT_LIGHTGREY, bgDark);
  bkpBodySprite.drawString("Tap card to read or", LAND_WIDTH / 2, 40);
  bkpBodySprite.drawString("send cmd via Serial", LAND_WIDTH / 2, 62);

  bkpBodySprite.pushSprite(0, LAND_BODY_Y);
}

void showBackupQueuedScreen(const char* title, const char* preview) {
  if (!bkpBodyReady) {
    bkpBodySprite.setColorDepth(16);
    bkpBodySprite.createSprite(LAND_WIDTH, LAND_BODY_H);
    bkpBodyReady = true;
  }

  uint16_t bgDark = tft.color565(34, 28, 12);
  bkpBodySprite.fillSprite(bgDark);
  bkpBodySprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_BODY_H - 2, TFT_YELLOW);

  bkpBodySprite.setFont(&fonts::Font0);
  bkpBodySprite.setTextSize(2);
  bkpBodySprite.setTextDatum(TC_DATUM);

  bkpBodySprite.setTextColor(TFT_YELLOW, bgDark);
  bkpBodySprite.drawString(title, LAND_WIDTH / 2, 10);

  bkpBodySprite.setTextColor(TFT_WHITE, bgDark);
  bkpBodySprite.drawString("Tap card now!", LAND_WIDTH / 2, 36);

  if (preview != nullptr && *preview != '\0') {
    std::array<char, 26> shortBuf{};
    snprintf(shortBuf.data(), shortBuf.size(), "%.24s", preview);
    bkpBodySprite.setTextColor(TFT_CYAN, bgDark);
    bkpBodySprite.drawString(shortBuf.data(), LAND_WIDTH / 2, 64);
  }

  bkpBodySprite.pushSprite(0, LAND_BODY_Y);
}

void showBackupStagedHoldScreen(const char* preview) {
  if (!bkpBodyReady) {
    bkpBodySprite.setColorDepth(16);
    bkpBodySprite.createSprite(LAND_WIDTH, LAND_BODY_H);
    bkpBodyReady = true;
  }

  uint16_t bgDark = tft.color565(40, 26, 8);
  bkpBodySprite.fillSprite(bgDark);
  bkpBodySprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_BODY_H - 2, TFT_ORANGE);

  bkpBodySprite.setFont(&fonts::Font0);
  bkpBodySprite.setTextSize(2);
  bkpBodySprite.setTextDatum(TC_DATUM);

  bkpBodySprite.setTextColor(TFT_ORANGE, bgDark);
  bkpBodySprite.drawString("STAGED - HOLD CARD!", LAND_WIDTH / 2, 10);

  bkpBodySprite.setTextColor(TFT_WHITE, bgDark);
  bkpBodySprite.drawString("Send commit / abort", LAND_WIDTH / 2, 36);

  if (preview != nullptr && *preview != '\0') {
    std::array<char, 26> shortBuf{};
    snprintf(shortBuf.data(), shortBuf.size(), "%.24s", preview);
    bkpBodySprite.setTextColor(TFT_YELLOW, bgDark);
    bkpBodySprite.drawString(shortBuf.data(), LAND_WIDTH / 2, 64);
  }

  bkpBodySprite.pushSprite(0, LAND_BODY_Y);
}

void showBackupResultScreen(const char* headerTitle, uint16_t borderColor,
                            const char* f0Text, const char* f1Text, const char* f2Text) {
  if (!bkpBodyReady) {
    bkpBodySprite.setColorDepth(16);
    bkpBodySprite.createSprite(LAND_WIDTH, LAND_BODY_H);
    bkpBodyReady = true;
  }

  uint16_t bgDark = tft.color565(24, 26, 30);
  bkpBodySprite.fillSprite(bgDark);
  bkpBodySprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_BODY_H - 2, borderColor);

  bkpBodySprite.setFont(&fonts::Font0);
  bkpBodySprite.setTextDatum(TL_DATUM);

  bkpBodySprite.setTextSize(2);
  bkpBodySprite.setTextColor(borderColor, bgDark);
  bkpBodySprite.drawString(headerTitle, 10, 8);

  bkpBodySprite.setTextSize(1);
  bkpBodySprite.setTextColor(TFT_WHITE, bgDark);

  std::array<char, 52> lineBuf{};
  snprintf(lineBuf.data(), lineBuf.size(), "0x00 (Plain): %.34s", (f0Text && *f0Text) ? f0Text : "<empty/0x00>");
  bkpBodySprite.drawString(lineBuf.data(), 10, 34);

  snprintf(lineBuf.data(), lineBuf.size(), "0x01 (MAC)  : %.34s", (f1Text && *f1Text) ? f1Text : "<empty/0x00>");
  bkpBodySprite.drawString(lineBuf.data(), 10, 52);

  snprintf(lineBuf.data(), lineBuf.size(), "0x02 (ENC)  : %.34s", (f2Text && *f2Text) ? f2Text : "<empty/0x00>");
  bkpBodySprite.drawString(lineBuf.data(), 10, 70);

  bkpBodySprite.pushSprite(0, LAND_BODY_Y);
}

void showBackupErrorScreen(const char* errTitle, const char* errMsg) {
  if (!bkpBodyReady) {
    bkpBodySprite.setColorDepth(16);
    bkpBodySprite.createSprite(LAND_WIDTH, LAND_BODY_H);
    bkpBodyReady = true;
  }

  uint16_t bgDark = tft.color565(24, 26, 30);
  bkpBodySprite.fillSprite(bgDark);
  bkpBodySprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_BODY_H - 2, TFT_RED);

  bkpBodySprite.setFont(&fonts::Font0);
  bkpBodySprite.setTextSize(2);
  bkpBodySprite.setTextDatum(TC_DATUM);

  bkpBodySprite.setTextColor(TFT_RED, bgDark);
  bkpBodySprite.drawString(errTitle, LAND_WIDTH / 2, 12);

  bkpBodySprite.setTextSize(1);
  bkpBodySprite.setTextColor(TFT_WHITE, bgDark);
  std::array<char, 52> shortErr{};
  snprintf(shortErr.data(), shortErr.size(), "%.48s", errMsg ? errMsg : "Unknown error");
  bkpBodySprite.drawString(shortErr.data(), LAND_WIDTH / 2, 48);

  bkpBodySprite.pushSprite(0, LAND_BODY_Y);
}

constexpr uint32_t DEMO_APP_ID = 0x200004;
constexpr uint16_t DEMO_AR = 0x2314;
constexpr uint32_t FILE_SIZE = 32;

enum QueuedAction : uint8_t {
  ACTION_READ_ONLY = 0,
  ACTION_SETUP_DEMO = 1,
  ACTION_STAGE_INTERACTIVE = 2,
  ACTION_WRITE_AND_COMMIT = 3,
  ACTION_WRITE_AND_ABORT = 4
};
static QueuedAction queuedAction = ACTION_READ_ONLY;
static bool transactionStaged = false;
static bool showingResult = false;
static uint32_t resultUntilMs = 0;
static std::array<char, FILE_SIZE> pendingText{};
bool checkStatus(const char* stepLabel, DF_StatusCode status) {
  if (status == DF_STATUS_OK) {
    Serial.printf("[OK]   %s\n", stepLabel);
    return true;
  }
  Serial.printf("[FAIL] %s -> %s\n", stepLabel, desfire.getStatusMessage(status));
  return false;
}
void printBufferHexAndAscii(const char* label, const byte* buf, size_t len) {
  Serial.printf("       %-10s HEX : ", label);
  for (size_t i = 0; i < len; i++) {
    Serial.printf("%02X ", *(buf + i));
  }
  Serial.println();
Serial.printf("       %-10s STR : ", label);
for (size_t i = 0; i < len; i++) {
    byte b = *(buf + i);
    if (b == 0x00) break;
    Serial.print((b >= 0x20 && b <= 0x7E) ? (char)b : '.');
}
Serial.println("");
}
bool verifyBackupDemoAppExists(DESFire_AC& df) {
  df.resetSession();
  if (df.plainSelectApplication(DEMO_APP_ID) != DF_STATUS_OK) {
    Serial.println("[INFO] Demo App 0x200004 not found on this card.");
    Serial.println("       Send 'setup' in Serial Monitor and tap the card to initialize it.");
    showBackupErrorScreen("NOT INITIALIZED", "Send 'setup' via Serial first");
    return false;
  }
  if (df.plainGetFileIDs() != DF_STATUS_OK || df.fileList.count < 3) {
    Serial.println("[INFO] App 0x200004 found, but Backup Files 0x00..0x02 are missing.");
    showBackupErrorScreen("FILES MISSING", "Send 'setup' via Serial first");
    return false;
  }
  return true;
}
bool createBackupDemoApp(DESFire_AC& df) {
  const std::array<DF_CommMode, 3> modes = { { DF_COMM_PLAIN, DF_COMM_MAC, DF_COMM_ENC } };
  const std::array<const char*, 3> names = { { "Plain", "MAC", "ENC" } };
  df.resetSession();
  df.plainSelectApplication(0x000000);
  if (df.plainGetApplicationIDs() == DF_STATUS_OK) {
    for (uint8_t i = 0; i < df.appList.count; i++) {
      if (*(df.appList.appIDs + i) == DEMO_APP_ID) {
        Serial.println("[SETUP] Removing existing demo application 0x200004...");
        if (df.authenticateIsoDes(0x00, DESFire_AC::DEFAULT_DES_KEY) != DF_STATUS_OK) {
          df.authenticateAES(0x00, DESFire_AC::DEFAULT_AES_KEY);
        }
        if (!checkStatus("Delete old App 0x200004", df.plainDeleteApplication(DEMO_APP_ID))) {
          showBackupErrorScreen("SETUP ERROR", "Delete old App failed");
          return false;
        }
        break;
      }
    }
  }
  Serial.println("[SETUP] Creating Application 0x200004 & 3 Backup Data Files (32B)...");
  if (!checkStatus("Create App 0x200004 (5 AES keys)", df.plainCreateApplication(DEMO_APP_ID, 0x0F, 5, DF_KEY_AES))) {
    showBackupErrorScreen("SETUP ERROR", "Create App 0x200004 failed");
    return false;
  }
  if (!checkStatus("Select App 0x200004", df.plainSelectApplication(DEMO_APP_ID))) {
    showBackupErrorScreen("SETUP ERROR", "Select App 0x200004 failed");
    return false;
  }
  for (uint8_t m = 0; m < 3; m++) {
    std::array<char, 56> label{};
    snprintf(label.data(), label.size(), "Create Backup File 0x%02X (%s, 32B, AR 0x2314)", m, names[m]);
    if (!checkStatus(label.data(), df.plainCreateBackupDataFile(m, modes[m], DEMO_AR, FILE_SIZE))) {
      showBackupErrorScreen("SETUP ERROR", "Create Backup File failed");
      return false;
    }
  }
  return true;
}
void readAllBackupFilesAndShowTft(DESFire_AC& df, const char* tftTitle, uint16_t tftColor) {
  const std::array<const char*, 3> names = { { "Plain", "MAC", "ENC" } };
  std::array<std::array<char, FILE_SIZE + 1>, 3> asciiLines{};
  Serial.println("\n--- READING COMMITTED CONTENT OF BACKUP FILES (0x00..0x02) ---");
  if (!checkStatus("Select App 0x200004", df.plainSelectApplication(DEMO_APP_ID))) {
    showBackupErrorScreen("READ ERROR", "Select App 0x200004 failed");
    showingResult = true;
    resultUntilMs = millis() + RESULT_HOLD_MS;
    return;
  }
  if (!checkStatus("Auth Read Key #2 (Default AES)", df.authenticateAES(0x02, DESFire_AC::DEFAULT_AES_KEY))) {
    showBackupErrorScreen("AUTH ERROR", "Auth Read Key #2 failed");
    showingResult = true;
    resultUntilMs = millis() + RESULT_HOLD_MS;
    return;
  }
  for (uint8_t m = 0; m < 3; m++) {
    std::array<byte, FILE_SIZE> rxData{};
    uint32_t bytesRead = 0;
    std::array<char, 32> label{};
    snprintf(label.data(), label.size(), "Read File 0x%02X (%s)", m, names[m]);
    if (checkStatus(label.data(), df.readData(m, 0, FILE_SIZE, rxData.data(), &bytesRead))) {
      printBufferHexAndAscii("COMMITTED", rxData.data(), bytesRead);
      for (size_t i = 0; i < bytesRead && i < FILE_SIZE; i++) {
        byte b = *(rxData.data() + i);
        if (b == 0x00) break;
        *(asciiLines[m].data() + i) = (b >= 0x20 && b <= 0x7E) ? (char)b : '.';
      }
    }
  }
  showBackupResultScreen(tftTitle, tftColor,
                         asciiLines[0].data(), asciiLines[1].data(), asciiLines[2].data());
  showingResult = true;
  resultUntilMs = millis() + RESULT_HOLD_MS;
}
bool stageWriteToAllBackupFiles(DESFire_AC& df, const char* text) {
  const std::array<const char*, 3> names = { { "Plain", "MAC", "ENC" } };
  if (!verifyBackupDemoAppExists(df)) {
    return false;
  }
  Serial.println("\n--- STAGING DATA INTO SHADOW BUFFER (FILES 0x00..0x02) ---");
  if (!checkStatus("Auth Write Key #3 (Default AES)", df.authenticateAES(0x03, DESFire_AC::DEFAULT_AES_KEY))) {
    showBackupErrorScreen("AUTH ERROR", "Auth Write Key #3 failed");
    return false;
  }
  for (uint8_t m = 0; m < 3; m++) {
    std::array<byte, FILE_SIZE> txData{};
    snprintf((char*)txData.data(), txData.size(), "[%s] %s", names[m], text);
    std::array<char, 48> label{};
    snprintf(label.data(), label.size(), "Stage Write File 0x%02X (%s)", m, names[m]);
    if (!checkStatus(label.data(), df.writeData(m, 0, FILE_SIZE, txData.data()))) {
      showBackupErrorScreen("WRITE ERROR", "Stage write failed");
      return false;
    }
    printBufferHexAndAscii("STAGED", txData.data(), FILE_SIZE);
  }
  return true;
}
void printSerialHelp() {
  Serial.println("\n+------------------------------------------------------------------------------+");
  delay(10);
  Serial.println("| BACKUP DATA FILE SERIAL COMMANDS (DEFAULT AES KEYS, WITH TFT DISPLAY)        |");
  delay(10);
  Serial.println("+------------------------------------------------------------------------------+");
  delay(10);
  Serial.println("| setup              -> Create / recreate App 0x200004 & 3 Backup Files on tap |");
  delay(10);
  Serial.println("| w:[text] or [text] -> Stage data on tap, then wait for 'commit' or 'abort'   |");
  delay(10);
  Serial.println("| commit   (or cm)   -> Commit open transaction (0xC7) while card stays        |");
  delay(10);
  Serial.println("| abort    (or ab)   -> Abort open transaction  (0xA7) while card stays        |");
  delay(10);
  Serial.println("| wc:[text]          -> One-tap Write + immediate CommitTransaction            |");
  delay(10);
  Serial.println("| wa:[text]          -> One-tap Write + immediate AbortTransaction             |");
  delay(10);
  Serial.println("| c                  -> Cancel queued command & return to Idle screen          |");
  delay(10);
  Serial.println("| ?                  -> Show this help                                         |");
  delay(10);
  Serial.println("+------------------------------------------------------------------------------+");
  delay(10);
}
void processSerialInput() {
  if (Serial.available() <= 0) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  if (line.length() == 0) return;
  if (line == "?") {
    printSerialHelp();
    return;
  }
  if (line.equalsIgnoreCase("commit") || line.equalsIgnoreCase("cm")) {
    if (!transactionStaged) {
      Serial.println("[WARN] No active transaction staged! Queue 'w:[text]' and tap a card first.");
      return;
    }
    Serial.println("\n--- EXECUTING COMMIT TRANSACTION (0xC7) ---");
    DF_StatusCode st = desfire.commitTransaction();
    transactionStaged = false;
    if (checkStatus("CommitTransaction (0xC7)", st)) {
      readAllBackupFilesAndShowTft(desfire, "COMMITTED DATA:", TFT_GREEN);
    } else {
      showBackupErrorScreen("COMMIT ERROR", "Commit failed (card lifted?)");
      showingResult = true;
      resultUntilMs = millis() + RESULT_HOLD_MS;
    }
    Serial.println("\n>> Please remove the card from the reader...");
    return;
  }
  if (line.equalsIgnoreCase("abort") || line.equalsIgnoreCase("ab")) {
    if (!transactionStaged) {
      Serial.println("[WARN] No active transaction staged! Queue 'w:[text]' and tap a card first.");
      return;
    }
    Serial.println("\n--- EXECUTING ABORT TRANSACTION (0xA7) ---");
    DF_StatusCode st = desfire.abortTransaction();
    transactionStaged = false;
    if (checkStatus("AbortTransaction (0xA7)", st)) {
      readAllBackupFilesAndShowTft(desfire, "ABORTED (OLD DATA):", TFT_YELLOW);
    } else {
      showBackupErrorScreen("ABORT ERROR", "Abort failed (card lifted?)");
      showingResult = true;
      resultUntilMs = millis() + RESULT_HOLD_MS;
    }
    Serial.println("\n>> Please remove the card from the reader...");
    return;
  }
  if (transactionStaged) {
    Serial.println("[WARN] A transaction is currently open on the reader! Send 'commit' or 'abort' first.");
    return;
  }
  if (line.equalsIgnoreCase("c")) {
    queuedAction = ACTION_READ_ONLY;
    pendingText.fill(0);
    showingResult = false;
    showBackupIdleScreen();
    Serial.println("[CANCEL] Queued action cleared -> Read-only mode active.");
    return;
  }
  if (line.equalsIgnoreCase("setup")) {
    queuedAction = ACTION_SETUP_DEMO;
    showingResult = false;
    showBackupQueuedScreen("SETUP QUEUED", "Create App 0x200004");
    Serial.println("[QUEUED] Create/recreate App 0x200004 & 3 Backup Files -> Hold card to reader!");
    return;
  }
  if (line.startsWith("wc:") || line.startsWith("WC:")) {
    String txt = line.substring(3);
    txt.trim();
    if (txt.length() == 0) return;
    snprintf(pendingText.data(), pendingText.size(), "%s", txt.c_str());
    queuedAction = ACTION_WRITE_AND_COMMIT;
    showingResult = false;
    showBackupQueuedScreen("WRITE+COMMIT QUEUED", pendingText.data());
    Serial.printf("[QUEUED] One-tap Write + Commit: %s -> Hold card to reader!\n", pendingText.data());
    return;
  }
  if (line.startsWith("wa:") || line.startsWith("WA:")) {
    String txt = line.substring(3);
    txt.trim();
    if (txt.length() == 0) return;
    snprintf(pendingText.data(), pendingText.size(), "%s", txt.c_str());
    queuedAction = ACTION_WRITE_AND_ABORT;
    showingResult = false;
    showBackupQueuedScreen("WRITE+ABORT QUEUED", pendingText.data());
    Serial.printf("[QUEUED] One-tap Write + Abort: %s -> Hold card to reader!\n", pendingText.data());
    return;
  }
  String payload = line;
  if (line.startsWith("w:") || line.startsWith("W:")) {
    payload = line.substring(2);
    payload.trim();
  }
  if (payload.length() == 0) return;
  snprintf(pendingText.data(), pendingText.size(), "%s", payload.c_str());
  queuedAction = ACTION_STAGE_INTERACTIVE;
  showingResult = false;
  showBackupQueuedScreen("STAGE WRITE QUEUED", pendingText.data());
  Serial.printf("[QUEUED] Interactive Stage Write: %s \n", pendingText.data());
  Serial.println(">> Hold card to reader to stage data (keep card on reader for commit/abort)!");
}
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println(PROGRAM_VERSION);
  Serial.printf("This sketch is running on platform %s\n", PROCESSOR_NAME);
  pinMode(NFC_IRQ, INPUT_PULLUP);
  if (initDisplay()) {
    Serial.println("Display is initialized.");
  } else {
    Serial.println("ERROR: Display initialization failed");
  }
  setOrientation(DISPLAY_ORIENTATION_BOTTOM);
  setBrightness(120);
  setTextColor(COLOR_WHITE, COLOR_BLACK);
  if (!initNfc()) {
    Serial.println("ERROR: NFC Reader initialization failed. System halting.");
    while (1)
      ;
  }
  Serial.printf("DESFire_AC Library v%s (Major: %u, Minor: %u, Build: %u)\n",
                desfire.getVersionString(),
                desfire.getVersionMajor(),
                desfire.getVersionMinor(),
                desfire.getVersionBuild());
  showBackupHeaderScreen();
  showBackupIdleScreen();
  printSerialHelp();
  Serial.println("\n[READY] Place a DESFire card on the reader (send 'setup' first on blank cards)...");
}
void loop() {
  processSerialInput();
  static uint32_t lastNfcPollMs = 0;
  static bool waitForCardRemoval = false;
  if (transactionStaged) {
    return;
  }
  if (waitForCardRemoval) {
    if (millis() - lastNfcPollMs >= 200) {
      lastNfcPollMs = millis();
      if (desfire.plainGetVersion() != DF_STATUS_OK) {
        waitForCardRemoval = false;
        desfire.resetSession();
        resultUntilMs = millis() + RESULT_HOLD_MS;
        Serial.println("\n[READY] Card removed. Place a DESFire card on the reader...");
      }
    }
    return;
  }
  if (showingResult && (int32_t)(millis() - resultUntilMs) >= 0) {
    showingResult = false;
    showBackupIdleScreen();
  }
  if (millis() - lastNfcPollMs >= 150) {
    lastNfcPollMs = millis();
    if (nfc.inListPassiveTarget()) {
      Serial.println("\n========================================");
      Serial.println(" Found a DESFire card!");
      Serial.println("========================================");
      switch (queuedAction) {
        case ACTION_SETUP_DEMO:
          if (createBackupDemoApp(desfire)) {
            showBackupResultScreen("SETUP COMPLETE:", TFT_CYAN, "0x00 Plain Ready", "0x01 MAC Ready", "0x02 ENC Ready");
          }
          showingResult = true;
          resultUntilMs = millis() + RESULT_HOLD_MS;
          queuedAction = ACTION_READ_ONLY;
          waitForCardRemoval = true;
          Serial.println("\n>> Please remove the card from the reader...");
          break;
        case ACTION_STAGE_INTERACTIVE:
          if (stageWriteToAllBackupFiles(desfire, pendingText.data())) {
            transactionStaged = true;
            queuedAction = ACTION_READ_ONLY;
            showBackupStagedHoldScreen(pendingText.data());
            Serial.println("\n================================================================================");
            Serial.println(" [HOLD CARD ON READER] Shadow buffer staged! Type 'commit' or 'abort' now...");
            Serial.println("================================================================================");
          } else {
            queuedAction = ACTION_READ_ONLY;
            waitForCardRemoval = true;
            showingResult = true;
            resultUntilMs = millis() + RESULT_HOLD_MS;
            Serial.println("\n>> Please remove the card from the reader...");
          }
          break;
        case ACTION_WRITE_AND_COMMIT:
          if (stageWriteToAllBackupFiles(desfire, pendingText.data())) {
            if (checkStatus("CommitTransaction (0xC7)", desfire.commitTransaction())) {
              readAllBackupFilesAndShowTft(desfire, "COMMITTED DATA:", TFT_GREEN);
            } else {
              showBackupErrorScreen("COMMIT ERROR", "CommitTransaction failed");
              showingResult = true;
              resultUntilMs = millis() + RESULT_HOLD_MS;
            }
          } else {
            showingResult = true;
            resultUntilMs = millis() + RESULT_HOLD_MS;
          }
          queuedAction = ACTION_READ_ONLY;
          waitForCardRemoval = true;
          Serial.println("\n>> Please remove the card from the reader...");
          break;
        case ACTION_WRITE_AND_ABORT:
          if (stageWriteToAllBackupFiles(desfire, pendingText.data())) {
            if (checkStatus("AbortTransaction (0xA7)", desfire.abortTransaction())) {
              readAllBackupFilesAndShowTft(desfire, "ABORTED (OLD DATA):", TFT_YELLOW);
            } else {
              showBackupErrorScreen("ABORT ERROR", "AbortTransaction failed");
              showingResult = true;
              resultUntilMs = millis() + RESULT_HOLD_MS;
            }
          } else {
            showingResult = true;
            resultUntilMs = millis() + RESULT_HOLD_MS;
          }
          queuedAction = ACTION_READ_ONLY;
          waitForCardRemoval = true;
          Serial.println("\n>> Please remove the card from the reader...");
          break;
        case ACTION_READ_ONLY:
        default:
          if (verifyBackupDemoAppExists(desfire)) {
            readAllBackupFilesAndShowTft(desfire, "BACKUP FILE DATA:", TFT_GREEN);
          } else {
            showingResult = true;
            resultUntilMs = millis() + RESULT_HOLD_MS;
          }
          waitForCardRemoval = true;
          Serial.println("\n>> Please remove the card from the reader...");
          break;
      }
    }
  }
}