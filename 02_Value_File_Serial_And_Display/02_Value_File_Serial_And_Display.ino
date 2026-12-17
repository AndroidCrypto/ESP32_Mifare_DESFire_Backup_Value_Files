/*
  ============================================================================
  DESFire_AC Library - Value File Example 02: Serial Monitor + TFT Display
  ============================================================================
  Description:
    Interactive Reader & Writer for MIFARE DESFire EV1 / EV2 / EV3 Value Files
    (0xCC) controlled via Serial Monitor (115200 baud) with live status and
    balance rendering on the 1.9" ST789 (170x320) TFT display (LovyanGFX).
    Demonstrates atomic transactions using Credit (0x0C), Debit (0xDC),
    GetValue (0x6C), CommitTransaction (0xC7), and AbortTransaction (0xA7)
    across Plain (0x00), MAC (0x01), and Encrypted (0x02) Value Files.

  Security & Key Note:
    All authentication steps in this example use the factory default zero
    AES-128 key (16 x 0x00) for all key slots (#0..#4).

  Safety Note:
    Empty or foreign cards are NOT modified automatically on tap. You must
    send the 'setup' command first to create AID 0x200005 and the Value Files.

  Serial Commands:
    - setup         -> Create / reset App 0x200005 & 3 Value Files (Init = 500)
    - cr:<amount>   -> Stage Credit (+amount) on tap, then wait for commit/abort
    - db:<amount>   -> Stage Debit  (-amount) on tap, then wait for commit/abort
    - commit (cm)   -> Commit open transaction (0xC7) while card stays
    - abort  (ab)   -> Abort open transaction  (0xA7) while card stays
    - crc:<amount>  -> One-tap Credit (+amount) + immediate CommitTransaction
    - dbc:<amount>  -> One-tap Debit  (-amount) + immediate CommitTransaction
    - c             -> Cancel queued command & return to Idle screen
    - ?             -> Print command help

  Required Project Headers:
    - Lov_Esp32_CYD_ST789_170_320.h / Lov_Esp32_S3_ST789_170_320.h
    - Ada_PN532.h, DESFire_AC.h
  ============================================================================
*/

#include <Arduino.h>
#include <array>

// ============================================================================
// Program & Version Metadata
// ============================================================================
const char* PROGRAM_VERSION = "DESFire_AC v1.0.1 | Value File 02: Serial + TFT Display";

// ============================================================================
// Board-Specific Display & SPI Pin Configuration (ESP32 vs. ESP32-S3)
// ============================================================================
#if defined(CONFIG_IDF_TARGET_ESP32) || (defined(ARDUINO_ARCH_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32S2) && !defined(CONFIG_IDF_TARGET_ESP32S3) && !defined(CONFIG_IDF_TARGET_ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32C5) && !defined(CONFIG_IDF_TARGET_ESP32C6) && !defined(CONFIG_IDF_TARGET_ESP32H2))
#define TFT_BL 21
#define TFT_CS 15
#define TFT_DC 2
#define TFT_RST -1
#define TFT_MOSI 13
#define TFT_SCLK 14
#define TFT_MISO -1
#include "Lov_Esp32_CYD_ST789_170_320.h"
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

bool COMM_DEBUG_PRINT = false;  // Set to true for raw ISO 7816-4 APDU hex dumps
DESFire_AC desfire(&nfc, COMM_DEBUG_PRINT);

// ============================================================================
// Landscape Display Sprites (320 x 70 Header + 320 x 98 Body)
// ============================================================================
static LGFX_Sprite valHeaderSprite(&tft);
static bool valHeaderReady = false;

static LGFX_Sprite valBodySprite(&tft);
static bool valBodyReady = false;

constexpr uint8_t VAL_LANDSCAPE_ROT = 3;
constexpr uint16_t LAND_WIDTH = 320;
constexpr uint16_t LAND_HEADER_H = 70;
constexpr uint16_t LAND_BODY_Y = 72;
constexpr uint16_t LAND_BODY_H = 98;
constexpr uint32_t RESULT_HOLD_MS = 5000;

void showValueHeaderScreen() {
  tft.setRotation(VAL_LANDSCAPE_ROT);
  tft.fillScreen(TFT_BLACK);

  if (!valHeaderReady) {
    valHeaderSprite.setColorDepth(16);
    valHeaderSprite.createSprite(LAND_WIDTH, LAND_HEADER_H);
    valHeaderReady = true;
  }

  uint16_t bgGrey = tft.color565(48, 50, 54);
  valHeaderSprite.fillSprite(bgGrey);
  valHeaderSprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_HEADER_H - 2, TFT_LIGHTGREY);

  valHeaderSprite.setFont(&fonts::Font0);
  valHeaderSprite.setTextSize(2);
  valHeaderSprite.setTextDatum(TC_DATUM);

  valHeaderSprite.setTextColor(TFT_YELLOW, bgGrey);
  valHeaderSprite.drawString("DESFire_AC", LAND_WIDTH / 2, 8);

  valHeaderSprite.setTextColor(TFT_WHITE, bgGrey);
  valHeaderSprite.drawString("Value File Demo", LAND_WIDTH / 2, 27);

  std::array<char, 28> verLine{};
  snprintf(verLine.data(), verLine.size(), "Version %s", DESFire_AC::getVersionString());
  valHeaderSprite.setTextColor(TFT_CYAN, bgGrey);
  valHeaderSprite.drawString(verLine.data(), LAND_WIDTH / 2, 46);

  valHeaderSprite.pushSprite(0, 0);
}

void showValueIdleScreen() {
  if (!valBodyReady) {
    valBodySprite.setColorDepth(16);
    valBodySprite.createSprite(LAND_WIDTH, LAND_BODY_H);
    valBodyReady = true;
  }

  uint16_t bgDark = tft.color565(24, 26, 30);
  valBodySprite.fillSprite(bgDark);
  valBodySprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_BODY_H - 2, TFT_DARKGREY);

  valBodySprite.setFont(&fonts::Font0);
  valBodySprite.setTextSize(2);
  valBodySprite.setTextDatum(TC_DATUM);

  valBodySprite.setTextColor(TFT_ORANGE, bgDark);
  valBodySprite.drawString("READY - LISTENING", LAND_WIDTH / 2, 10);

  valBodySprite.setTextColor(TFT_LIGHTGREY, bgDark);
  valBodySprite.drawString("Tap card to read or", LAND_WIDTH / 2, 40);
  valBodySprite.drawString("send cmd via Serial", LAND_WIDTH / 2, 62);

  valBodySprite.pushSprite(0, LAND_BODY_Y);
}

void showValueQueuedScreen(const char* title, const char* detail) {
  if (!valBodyReady) {
    valBodySprite.setColorDepth(16);
    valBodySprite.createSprite(LAND_WIDTH, LAND_BODY_H);
    valBodyReady = true;
  }

  uint16_t bgDark = tft.color565(34, 28, 12);
  valBodySprite.fillSprite(bgDark);
  valBodySprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_BODY_H - 2, TFT_YELLOW);

  valBodySprite.setFont(&fonts::Font0);
  valBodySprite.setTextSize(2);
  valBodySprite.setTextDatum(TC_DATUM);

  valBodySprite.setTextColor(TFT_YELLOW, bgDark);
  valBodySprite.drawString(title, LAND_WIDTH / 2, 10);

  valBodySprite.setTextColor(TFT_WHITE, bgDark);
  valBodySprite.drawString("Tap card to execute!", LAND_WIDTH / 2, 36);

  if (detail != nullptr && *detail != '\0') {
    valBodySprite.setTextColor(TFT_CYAN, bgDark);
    valBodySprite.drawString(detail, LAND_WIDTH / 2, 64);
  }

  valBodySprite.pushSprite(0, LAND_BODY_Y);
}

void showValueStagedHoldScreen(const char* opDetail) {
  if (!valBodyReady) {
    valBodySprite.setColorDepth(16);
    valBodySprite.createSprite(LAND_WIDTH, LAND_BODY_H);
    valBodyReady = true;
  }

  uint16_t bgDark = tft.color565(40, 26, 8);
  valBodySprite.fillSprite(bgDark);
  valBodySprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_BODY_H - 2, TFT_ORANGE);

  valBodySprite.setFont(&fonts::Font0);
  valBodySprite.setTextSize(2);
  valBodySprite.setTextDatum(TC_DATUM);

  valBodySprite.setTextColor(TFT_ORANGE, bgDark);
  valBodySprite.drawString("STAGED - HOLD CARD!", LAND_WIDTH / 2, 10);

  valBodySprite.setTextColor(TFT_WHITE, bgDark);
  valBodySprite.drawString("Send commit / abort", LAND_WIDTH / 2, 36);

  if (opDetail != nullptr && *opDetail != '\0') {
    valBodySprite.setTextColor(TFT_YELLOW, bgDark);
    valBodySprite.drawString(opDetail, LAND_WIDTH / 2, 64);
  }

  valBodySprite.pushSprite(0, LAND_BODY_Y);
}

void showValueResultScreen(const char* headerTitle, uint16_t borderColor,
                           int32_t v0, int32_t v1, int32_t v2) {
  if (!valBodyReady) {
    valBodySprite.setColorDepth(16);
    valBodySprite.createSprite(LAND_WIDTH, LAND_BODY_H);
    valBodyReady = true;
  }

  uint16_t bgDark = tft.color565(24, 26, 30);
  valBodySprite.fillSprite(bgDark);
  valBodySprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_BODY_H - 2, borderColor);

  valBodySprite.setFont(&fonts::Font0);
  valBodySprite.setTextDatum(TL_DATUM);

  valBodySprite.setTextSize(2);
  valBodySprite.setTextColor(borderColor, bgDark);
  valBodySprite.drawString(headerTitle, 10, 8);

  valBodySprite.setTextSize(1);
  valBodySprite.setTextColor(TFT_WHITE, bgDark);

  std::array<char, 48> lineBuf{};
  snprintf(lineBuf.data(), lineBuf.size(), "0x00 (Plain) Balance : %ld", (long)v0);
  valBodySprite.drawString(lineBuf.data(), 10, 34);

  snprintf(lineBuf.data(), lineBuf.size(), "0x01 (MAC)   Balance : %ld", (long)v1);
  valBodySprite.drawString(lineBuf.data(), 10, 52);

  snprintf(lineBuf.data(), lineBuf.size(), "0x02 (ENC)   Balance : %ld", (long)v2);
  valBodySprite.drawString(lineBuf.data(), 10, 70);

  valBodySprite.pushSprite(0, LAND_BODY_Y);
}

void showValueErrorScreen(const char* errMsg) {
  if (!valBodyReady) {
    valBodySprite.setColorDepth(16);
    valBodySprite.createSprite(LAND_WIDTH, LAND_BODY_H);
    valBodyReady = true;
  }

  uint16_t bgDark = tft.color565(24, 26, 30);
  valBodySprite.fillSprite(bgDark);
  valBodySprite.drawRect(1, 1, LAND_WIDTH - 2, LAND_BODY_H - 2, TFT_RED);

  valBodySprite.setFont(&fonts::Font0);
  valBodySprite.setTextSize(2);
  valBodySprite.setTextDatum(TC_DATUM);
  valBodySprite.setTextColor(TFT_RED, bgDark);
  valBodySprite.drawString("VALUE FILE ERROR", LAND_WIDTH / 2, 12);
  valBodySprite.setTextSize(1);
  valBodySprite.setTextColor(TFT_WHITE, bgDark);
  std::array<char, 52> shortErr{};
  snprintf(shortErr.data(), shortErr.size(), "%.48s", errMsg ? errMsg : "Unknown error");
  valBodySprite.drawString(shortErr.data(), LAND_WIDTH / 2, 48);
  valBodySprite.pushSprite(0, LAND_BODY_Y);
}
// ============================================================================
// Demo Application & Value File Operations
// ============================================================================
constexpr uint32_t DEMO_APP_ID = 0x200005;
constexpr uint16_t DEMO_AR = 0x2314;  // Read=Key2, Write=Key3, R&W=Key1, Change=Key4
constexpr int32_t LOWER_LIMIT = 0;
constexpr int32_t UPPER_LIMIT = 10000;
constexpr int32_t INITIAL_VALUE = 500;
enum QueuedValueAction : uint8_t {
  VAL_ACTION_READ_ONLY = 0,
  VAL_ACTION_SETUP_DEMO = 1,
  VAL_ACTION_STAGE_CREDIT = 2,
  VAL_ACTION_STAGE_DEBIT = 3,
  VAL_ACTION_CREDIT_AND_COMMIT = 4,
  VAL_ACTION_DEBIT_AND_COMMIT = 5
};
static QueuedValueAction queuedAction = VAL_ACTION_READ_ONLY;
static bool transactionStaged = false;
static bool showingResult = false;
static uint32_t resultUntilMs = 0;
static int32_t pendingAmount = 0;
bool checkStatus(const char* stepLabel, DF_StatusCode status) {
  if (status == DF_STATUS_OK) {
    Serial.printf("[OK]   %s\n", stepLabel);
    return true;
  }
  Serial.printf("[FAIL] %s -> %s\n", stepLabel, desfire.getStatusMessage(status));
  return false;
}
bool ensureOrSetupValueDemoApp(DESFire_AC& df, bool createIfRequested) {
  const std::array<DF_CommMode, 3> modes = { { DF_COMM_PLAIN, DF_COMM_MAC, DF_COMM_ENC } };
  const std::array<const char*, 3> names = { { "Plain", "MAC", "ENC" } };
  df.resetSession();
  df.plainSelectApplication(0x000000);
  bool appExists = false;
  if (df.plainGetApplicationIDs() == DF_STATUS_OK) {
    for (uint8_t i = 0; i < df.appList.count; i++) {
      if (*(df.appList.appIDs + i) == DEMO_APP_ID) {
        appExists = true;
        break;
      }
    }
  }
  if (!createIfRequested) {
    if (!appExists) {
      Serial.println("[INFO] Demo App 0x200005 not found on card -> send 'setup' first to initialize.");
      showValueErrorScreen("App missing -> send setup");
      return false;
    }
    return (df.plainSelectApplication(DEMO_APP_ID) == DF_STATUS_OK);
  }
  if (appExists) {
    Serial.println("[SETUP] Removing existing demo application 0x200005...");
    if (df.authenticateIsoDes(0x00, DESFire_AC::DEFAULT_DES_KEY) != DF_STATUS_OK) {
      df.authenticateAES(0x00, DESFire_AC::DEFAULT_AES_KEY);
    }
    if (!checkStatus("Delete old App 0x200005", df.plainDeleteApplication(DEMO_APP_ID))) {
      showValueErrorScreen("Delete App 0x200005 failed");
      return false;
    }
  }
  Serial.println("[SETUP] Creating Application 0x200005 & 3 Value Files (Init = 500)...");
  if (!checkStatus("Create App 0x200005 (5 AES keys)", df.plainCreateApplication(DEMO_APP_ID, 0x0F, 5, DF_KEY_AES))) {
    showValueErrorScreen("Create App 0x200005 failed");
    return false;
  }
  if (!checkStatus("Select App 0x200005", df.plainSelectApplication(DEMO_APP_ID))) {
    showValueErrorScreen("Select App 0x200005 failed");
    return false;
  }
  for (uint8_t m = 0; m < 3; m++) {
    std::array<char, 64> label{};
    snprintf(label.data(), label.size(), "Create Value File 0x%02X (%s, 0..10000, Init=500)", m, names[m]);
    if (!checkStatus(label.data(),
                     df.plainCreateValueFile(m, modes[m], DEMO_AR, LOWER_LIMIT, UPPER_LIMIT, INITIAL_VALUE, false))) {
      showValueErrorScreen("Create Value File failed");
      return false;
    }
  }
  return true;
}
void readAllValueFilesAndShowTft(DESFire_AC& df, const char* tftTitle, uint16_t tftColor) {
  const std::array<const char*, 3> names = { { "Plain", "MAC", "ENC" } };
  std::array<int32_t, 3> vals = { { 0, 0, 0 } };
  Serial.println("\n--- READING COMMITTED BALANCES OF VALUE FILES (0x00..0x02) ---");
  if (!checkStatus("Select App 0x200005", df.plainSelectApplication(DEMO_APP_ID))) {
    showValueErrorScreen("Select App 0x200005 failed");
    showingResult = true;
    resultUntilMs = millis() + RESULT_HOLD_MS;
    return;
  }
  if (!checkStatus("Auth Read Key #2 (Default AES)", df.authenticateAES(0x02, DESFire_AC::DEFAULT_AES_KEY))) {
    showValueErrorScreen("Auth Read Key #2 failed");
    showingResult = true;
    resultUntilMs = millis() + RESULT_HOLD_MS;
    return;
  }
  for (uint8_t m = 0; m < 3; m++) {
    std::array<char, 32> label{};
    snprintf(label.data(), label.size(), "GetValue 0x%02X (%s)", m, names[m]);
    if (checkStatus(label.data(), df.getValue(m, &vals[m]))) {
      std::array<char, 10> modeTag{};
      snprintf(modeTag.data(), modeTag.size(), "(%s)", names[m]);
      Serial.printf("       BALANCE 0x%02X %-7s : %ld\n", m, modeTag.data(), (long)vals[m]);
    }
  }
  showValueResultScreen(tftTitle, tftColor, vals[0], vals[1], vals[2]);
  showingResult = true;
  resultUntilMs = millis() + RESULT_HOLD_MS;
}
bool stageValueOperation(DESFire_AC& df, bool isCredit, int32_t amount) {
  const std::array<const char*, 3> names = { { "Plain", "MAC", "ENC" } };
  if (!ensureOrSetupValueDemoApp(df, false)) {
    return false;
  }
  Serial.printf("\n--- STAGING %s (%c%ld) ON VALUE FILES (0x00..0x02) ---\n",
                isCredit ? "CREDIT" : "DEBIT", isCredit ? '+' : '-', (long)amount);
  if (!checkStatus("Auth R&W Key #1 (Default AES)", df.authenticateAES(0x01, DESFire_AC::DEFAULT_AES_KEY))) {
    showValueErrorScreen("Auth R&W Key #1 failed");
    return false;
  }
  for (uint8_t m = 0; m < 3; m++) {
    std::array<char, 48> label{};
    snprintf(label.data(), label.size(), "%s (%c%ld) File 0x%02X (%s)",
             isCredit ? "Credit" : "Debit", isCredit ? '+' : '-', (long)amount, m, names[m]);
    DF_StatusCode st = isCredit ? df.credit(m, amount) : df.debit(m, amount);
    if (!checkStatus(label.data(), st)) {
      showValueErrorScreen(df.getStatusMessage(st));
      return false;
    }
  }
  return true;
}
// ============================================================================
// Serial Monitor Command Menu & Parser
// ============================================================================
void printSerialHelp() {
  Serial.println("\n+------------------------------------------------------------------------------+");
  delay(10);
  Serial.println("| VALUE FILE SERIAL COMMANDS (WITH TFT STATUS DISPLAY)                         |");
  delay(10);
  Serial.println("+------------------------------------------------------------------------------+");
  delay(10);
  Serial.println("| setup         -> Create / reset App 0x200005 & 3 Value Files (Init = 500)    |");
  delay(10);
  Serial.println("| cr:[amount]   -> Stage Credit (+amount) on tap, then wait for commit / abort |");
  delay(10);
  Serial.println("| db:[amount]   -> Stage Debit  (-amount) on tap, then wait for commit / abort |");
  delay(10);
  Serial.println("| commit  (cm)  -> Commit open transaction (0xC7) while card stays             |");
  delay(10);
  Serial.println("| abort   (ab)  -> Abort open transaction  (0xA7) while card stays             |");
  delay(10);
  Serial.println("| crc:[amount]  -> One-tap Credit (+amount) + immediate CommitTransaction      |");
  delay(10);
  Serial.println("| dbc:[amount]  -> One-tap Debit  (-amount) + immediate CommitTransaction      |");
  delay(10);
  Serial.println("| c             -> Cancel queued command & return to Idle screen               |");
  delay(10);
  Serial.println("| ?             -> Show this help                                              |");
  delay(10);
  Serial.println("+------------------------------------------------------------------------------+");
  delay(10);
}
int32_t parsePositiveAmount(const String& str) {
  long val = str.toInt();
  if (val <= 0 || val > UPPER_LIMIT) return -1;
  return (int32_t)val;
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
      Serial.println("[WARN] No active transaction staged! Queue 'cr:' or 'db:' first.");
      return;
    }
    Serial.println("\n--- EXECUTING COMMIT TRANSACTION (0xC7) ---");
    DF_StatusCode st = desfire.commitTransaction();
    transactionStaged = false;
    if (checkStatus("CommitTransaction (0xC7)", st)) {
      readAllValueFilesAndShowTft(desfire, "COMMITTED BALANCE:", TFT_GREEN);
    } else {
      showValueErrorScreen("Commit failed (card lifted?)");
      showingResult = true;
      resultUntilMs = millis() + RESULT_HOLD_MS;
    }
    Serial.println("\n>> Please remove the card from the reader...");
    return;
  }
  if (line.equalsIgnoreCase("abort") || line.equalsIgnoreCase("ab")) {
    if (!transactionStaged) {
      Serial.println("[WARN] No active transaction staged! Queue 'cr:' or 'db:' first.");
      return;
    }
    Serial.println("\n--- EXECUTING ABORT TRANSACTION (0xA7) ---");
    DF_StatusCode st = desfire.abortTransaction();
    transactionStaged = false;
    if (checkStatus("AbortTransaction (0xA7)", st)) {
      readAllValueFilesAndShowTft(desfire, "ABORTED (OLD BAL):", TFT_YELLOW);
    } else {
      showValueErrorScreen("Abort failed (card lifted?)");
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
    queuedAction = VAL_ACTION_READ_ONLY;
    pendingAmount = 0;
    showingResult = false;
    showValueIdleScreen();
    Serial.println("[CANCEL] Queued action cleared -> Read-only mode active.");
    return;
  }
  if (line.equalsIgnoreCase("setup")) {
    queuedAction = VAL_ACTION_SETUP_DEMO;
    showingResult = false;
    showValueQueuedScreen("SETUP QUEUED", "Reset 0x200005 -> 500");
    Serial.println("[QUEUED] Create / reset App 0x200005 & 3 Value Files (Init = 500) -> Hold card!");
    return;
  }
  std::array<char, 28> detailBuf{};
  if (line.startsWith("crc:") || line.startsWith("CRC:")) {
    int32_t amt = parsePositiveAmount(line.substring(4));
    if (amt <= 0) {
      Serial.println("[ERROR] Invalid amount (use 1 .. 10000).");
      return;
    }
    pendingAmount = amt;
    queuedAction = VAL_ACTION_CREDIT_AND_COMMIT;
    showingResult = false;
    snprintf(detailBuf.data(), detailBuf.size(), "Credit +%ld + Commit", (long)pendingAmount);
    showValueQueuedScreen("CREDIT+COMMIT", detailBuf.data());
    Serial.printf("[QUEUED] One-tap Credit (+%ld) + Commit -> Hold card to reader!\n", (long)pendingAmount);
    return;
  }
  if (line.startsWith("dbc:") || line.startsWith("DBC:")) {
    int32_t amt = parsePositiveAmount(line.substring(4));
    if (amt <= 0) {
      Serial.println("[ERROR] Invalid amount (use 1 .. 10000).");
      return;
    }
    pendingAmount = amt;
    queuedAction = VAL_ACTION_DEBIT_AND_COMMIT;
    showingResult = false;
    snprintf(detailBuf.data(), detailBuf.size(), "Debit -%ld + Commit", (long)pendingAmount);
    showValueQueuedScreen("DEBIT+COMMIT", detailBuf.data());
    Serial.printf("[QUEUED] One-tap Debit (-%ld) + Commit -> Hold card to reader!\n", (long)pendingAmount);
    return;
  }
  if (line.startsWith("cr:") || line.startsWith("CR:")) {
    int32_t amt = parsePositiveAmount(line.substring(3));
    if (amt <= 0) {
      Serial.println("[ERROR] Invalid amount (use 1 .. 10000).");
      return;
    }
    pendingAmount = amt;
    queuedAction = VAL_ACTION_STAGE_CREDIT;
    showingResult = false;
    snprintf(detailBuf.data(), detailBuf.size(), "Credit +%ld (Stage)", (long)pendingAmount);
    showValueQueuedScreen("CREDIT QUEUED", detailBuf.data());
    Serial.printf("[QUEUED] Interactive Stage Credit (+%ld) -> Hold card (keep on reader for commit/abort)!\n",
                  (long)pendingAmount);
    return;
  }
  if (line.startsWith("db:") || line.startsWith("DB:")) {
    int32_t amt = parsePositiveAmount(line.substring(3));
    if (amt <= 0) {
      Serial.println("[ERROR] Invalid amount (use 1 .. 10000).");
      return;
    }
    pendingAmount = amt;
    queuedAction = VAL_ACTION_STAGE_DEBIT;
    showingResult = false;
    snprintf(detailBuf.data(), detailBuf.size(), "Debit -%ld (Stage)", (long)pendingAmount);
    showValueQueuedScreen("DEBIT QUEUED", detailBuf.data());
    Serial.printf("[QUEUED] Interactive Stage Debit (-%ld) -> Hold card (keep on reader for commit/abort)!\n",
                  (long)pendingAmount);
    return;
  }
  Serial.println("[WARN] Unknown command. Type '?' for available Value File commands.");
}
// ============================================================================
// Arduino Setup & Main Loop
// ============================================================================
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
  showValueHeaderScreen();
  showValueIdleScreen();
  printSerialHelp();
  Serial.println("\n[READY] Place a DESFire card on the reader (send 'setup' first on a blank card)...");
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
    showValueIdleScreen();
  }
  if (millis() - lastNfcPollMs >= 150) {
    lastNfcPollMs = millis();
    if (nfc.inListPassiveTarget()) {
      Serial.println("\n========================================");
      Serial.println(" Found a DESFire card!");
      Serial.println("========================================");
      switch (queuedAction) {
        case VAL_ACTION_SETUP_DEMO:
          if (ensureOrSetupValueDemoApp(desfire, true)) {
            readAllValueFilesAndShowTft(desfire, "VALUE RESET (500):", TFT_CYAN);
          } else {
            showingResult = true;
            resultUntilMs = millis() + RESULT_HOLD_MS;
          }
          queuedAction = VAL_ACTION_READ_ONLY;
          waitForCardRemoval = true;
          Serial.println("\n>> Please remove the card from the reader...");
          break;
        case VAL_ACTION_STAGE_CREDIT:
        case VAL_ACTION_STAGE_DEBIT:
          {
            bool isCredit = (queuedAction == VAL_ACTION_STAGE_CREDIT);
            if (stageValueOperation(desfire, isCredit, pendingAmount)) {
              transactionStaged = true;
              queuedAction = VAL_ACTION_READ_ONLY;
              std::array<char, 28> opBuf{};
              snprintf(opBuf.data(), opBuf.size(), "%s %c%ld",
                       isCredit ? "Credit" : "Debit", isCredit ? '+' : '-', (long)pendingAmount);
              showValueStagedHoldScreen(opBuf.data());
              Serial.println("\n================================================================================");
              Serial.println(" [HOLD CARD ON READER] Value operation staged! Type 'commit' or 'abort' now...");
              Serial.println("================================================================================");
            } else {
              queuedAction = VAL_ACTION_READ_ONLY;
              waitForCardRemoval = true;
              showingResult = true;
              resultUntilMs = millis() + RESULT_HOLD_MS;
              Serial.println("\n>> Please remove the card from the reader...");
            }
            break;
          }
        case VAL_ACTION_CREDIT_AND_COMMIT:
        case VAL_ACTION_DEBIT_AND_COMMIT:
          {
            bool isCredit = (queuedAction == VAL_ACTION_CREDIT_AND_COMMIT);
            if (stageValueOperation(desfire, isCredit, pendingAmount)) {
              if (checkStatus("CommitTransaction (0xC7)", desfire.commitTransaction())) {
                readAllValueFilesAndShowTft(desfire, "COMMITTED BALANCE:", TFT_GREEN);
              } else {
                showValueErrorScreen("CommitTransaction failed");
                showingResult = true;
                resultUntilMs = millis() + RESULT_HOLD_MS;
              }
            } else {
              showingResult = true;
              resultUntilMs = millis() + RESULT_HOLD_MS;
            }
            queuedAction = VAL_ACTION_READ_ONLY;
            waitForCardRemoval = true;
            Serial.println("\n>> Please remove the card from the reader...");
            break;
          }
        case VAL_ACTION_READ_ONLY:
        default:
          if (ensureOrSetupValueDemoApp(desfire, false)) {
            readAllValueFilesAndShowTft(desfire, "VALUE BALANCES:", TFT_GREEN);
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