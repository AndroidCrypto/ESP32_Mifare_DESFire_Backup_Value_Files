/*
  ============================================================================
  DESFire_AC Library - Backup Data File Example 01: Serial Monitor Only
  ============================================================================
  Description:
    Standalone interactive Reader & Writer for MIFARE DESFire EV1 / EV2 / EV3
    Backup Data Files (0xCB) controlled exclusively via the Serial Monitor
    (115200 baud). Demonstrates atomic shadow-buffer transactions using
    CommitTransaction (0xC7) and AbortTransaction (0xA7) across Plain (0x00),
    MAC (0x01), and Encrypted (0x02) Backup Data Files.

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
    - c                  -> Cancel queued command & return to read-only mode
    - ?                  -> Print command help

  Hardware Wiring (PN532 in SPI Mode):
    - ESP32 Classic : SCK=32, MISO=33, MOSI=25, SS=26, IRQ=27
    - ESP32-S3      : SCK=10, MISO=11, MOSI=12, SS=13, IRQ=16
  ============================================================================
*/

#include <Arduino.h>
#include <array>

const char* PROGRAM_VERSION = "DESFire_AC v1.0.1 | Backup Data File 01: Serial Monitor Only";

#if defined(CONFIG_IDF_TARGET_ESP32) || (defined(ARDUINO_ARCH_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32S2) && !defined(CONFIG_IDF_TARGET_ESP32S3) && !defined(CONFIG_IDF_TARGET_ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32C5) && !defined(CONFIG_IDF_TARGET_ESP32C6) && !defined(CONFIG_IDF_TARGET_ESP32H2))
#define NFC_SCK 32
#define NFC_MISO 33
#define NFC_MOSI 25
#define NFC_SS 26
#define NFC_IRQ 27
#define NFC_RES -1
#define PROCESSOR_NAME "ESP32"
#elif defined(CONFIG_IDF_TARGET_ESP32S3) || defined(__ESP32_S3__)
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

constexpr uint32_t DEMO_APP_ID = 0x200004;
constexpr uint16_t DEMO_AR = 0x2314;  // Read=Key2, Write=Key3, R&W=Key1, Change=Key4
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

  Serial.printf("       %-10s STR : \"", label);
  for (size_t i = 0; i < len; i++) {
    byte b = *(buf + i);
    if (b == 0x00) break;
    Serial.print((b >= 0x20 && b <= 0x7E) ? (char)b : '.');
  }
  Serial.println("\"");
}

// Check only if App 0x200004 and Backup Files 0x00..0x02 already exist (never modifies card)
bool verifyBackupDemoAppExists(DESFire_AC& df) {
  df.resetSession();
  if (df.plainSelectApplication(DEMO_APP_ID) != DF_STATUS_OK) {
    Serial.println("[INFO] Demo App 0x200004 not found on this card.");
    Serial.println("       Send 'setup' in Serial Monitor and tap the card to initialize it.");
    return false;
  }
  if (df.plainGetFileIDs() != DF_STATUS_OK || df.fileList.count < 3) {
    Serial.println("[INFO] App 0x200004 found, but Backup Files 0x00..0x02 are missing.");
    Serial.println("       Send 'setup' in Serial Monitor to recreate the demo files.");
    return false;
  }
  return true;
}

// Explicit provisioning triggered only by 'setup' command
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
          return false;
        }
        break;
      }
    }
  }

  Serial.println("[SETUP] Creating Application 0x200004 & 3 Backup Data Files (32B)...");
  if (!checkStatus("Create App 0x200004 (5 AES keys)", df.plainCreateApplication(DEMO_APP_ID, 0x0F, 5, DF_KEY_AES))) {
    return false;
  }
  if (!checkStatus("Select App 0x200004", df.plainSelectApplication(DEMO_APP_ID))) {
    return false;
  }

  for (uint8_t m = 0; m < 3; m++) {
    std::array<char, 56> label{};
    snprintf(label.data(), label.size(), "Create Backup File 0x%02X (%s, 32B, AR 0x2314)", m, names[m]);
    if (!checkStatus(label.data(), df.plainCreateBackupDataFile(m, modes[m], DEMO_AR, FILE_SIZE))) {
      return false;
    }
  }
  return true;
}

void readAllBackupFiles(DESFire_AC& df) {
  const std::array<const char*, 3> names = { { "Plain", "MAC", "ENC" } };

  Serial.println("\n--- READING COMMITTED CONTENT OF BACKUP FILES (0x00..0x02) ---");
  if (!checkStatus("Select App 0x200004", df.plainSelectApplication(DEMO_APP_ID))) {
    return;
  }
  if (!checkStatus("Auth Read Key #2 (Default AES)", df.authenticateAES(0x02, DESFire_AC::DEFAULT_AES_KEY))) {
    return;
  }

  for (uint8_t m = 0; m < 3; m++) {
    std::array<byte, FILE_SIZE> rxData{};
    uint32_t bytesRead = 0;
    std::array<char, 32> label{};
    snprintf(label.data(), label.size(), "Read File 0x%02X (%s)", m, names[m]);

    if (checkStatus(label.data(), df.readData(m, 0, FILE_SIZE, rxData.data(), &bytesRead))) {
      printBufferHexAndAscii("COMMITTED", rxData.data(), bytesRead);
    }
  }
}

bool stageWriteToAllBackupFiles(DESFire_AC& df, const char* text) {
  const std::array<const char*, 3> names = { { "Plain", "MAC", "ENC" } };

  if (!verifyBackupDemoAppExists(df)) {
    return false;
  }

  Serial.println("\n--- STAGING DATA INTO SHADOW BUFFER (FILES 0x00..0x02) ---");
  if (!checkStatus("Auth Write Key #3 (Default AES)", df.authenticateAES(0x03, DESFire_AC::DEFAULT_AES_KEY))) {
    return false;
  }

  for (uint8_t m = 0; m < 3; m++) {
    std::array<byte, FILE_SIZE> txData{};
    snprintf((char*)txData.data(), txData.size(), "[%s] %s", names[m], text);

    std::array<char, 48> label{};
    snprintf(label.data(), label.size(), "Stage Write File 0x%02X (%s)", m, names[m]);
    if (!checkStatus(label.data(), df.writeData(m, 0, FILE_SIZE, txData.data()))) {
      return false;
    }
    printBufferHexAndAscii("STAGED", txData.data(), FILE_SIZE);
  }
  return true;
}

void printSerialHelp() {
  Serial.println("\n+------------------------------------------------------------------------------+");
  delay(10);
  Serial.println("| BACKUP DATA FILE SERIAL COMMANDS (DEFAULT AES KEYS, MAX 24 CHARS PAYLOAD)    |");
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
  Serial.println("| c                  -> Cancel queued command & return to read-only mode       |");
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
      readAllBackupFiles(desfire);
    } else {
      Serial.println("[INFO] Was the card removed before commit? RF loss discards uncommitted data.");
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
      readAllBackupFiles(desfire);
    } else {
      Serial.println("[INFO] Card already left RF field -> uncommitted data was already discarded.");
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
    Serial.println("[CANCEL] Queued action cleared -> Read-only mode active.");
    return;
  }
  if (line.equalsIgnoreCase("setup")) {
    queuedAction = ACTION_SETUP_DEMO;
    Serial.println("[QUEUED] Create/recreate App 0x200004 & 3 Backup Files -> Hold card to reader!");
    return;
  }
  if (line.startsWith("wc:") || line.startsWith("WC:")) {
    String txt = line.substring(3);
    txt.trim();
    if (txt.length() == 0) return;
    snprintf(pendingText.data(), pendingText.size(), "%s", txt.c_str());
    queuedAction = ACTION_WRITE_AND_COMMIT;
    Serial.printf("[QUEUED] One-tap Write + Commit: %s -> Hold card to reader!\n", pendingText.data());
    return;
  }
  if (line.startsWith("wa:") || line.startsWith("WA:")) {
    String txt = line.substring(3);
    txt.trim();
    if (txt.length() == 0) return;
    snprintf(pendingText.data(), pendingText.size(), "%s", txt.c_str());
    queuedAction = ACTION_WRITE_AND_ABORT;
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
  Serial.printf("[QUEUED] Interactive Stage Write: %s \n", pendingText.data());
  Serial.println(">> Hold card to reader to stage data (keep card on reader for commit/abort)!");
}
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println(PROGRAM_VERSION);
  Serial.printf("This sketch is running on platform %s\n", PROCESSOR_NAME);
  pinMode(NFC_IRQ, INPUT_PULLUP);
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
        Serial.println("\n[READY] Card removed. Place a DESFire card on the reader...");
      }
    }
    return;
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
            readAllBackupFiles(desfire);
          }
          queuedAction = ACTION_READ_ONLY;
          waitForCardRemoval = true;
          Serial.println("\n>> Please remove the card from the reader...");
          break;
        case ACTION_STAGE_INTERACTIVE:
          if (stageWriteToAllBackupFiles(desfire, pendingText.data())) {
            transactionStaged = true;
            queuedAction = ACTION_READ_ONLY;
            Serial.println("\n================================================================================");
            Serial.println(" [HOLD CARD ON READER] Shadow buffer staged! Type 'commit' or 'abort' now...");
            Serial.println("================================================================================");
          } else {
            queuedAction = ACTION_READ_ONLY;
            waitForCardRemoval = true;
            Serial.println("\n>> Please remove the card from the reader...");
          }
          break;
        case ACTION_WRITE_AND_COMMIT:
          if (stageWriteToAllBackupFiles(desfire, pendingText.data())) {
            if (checkStatus("CommitTransaction (0xC7)", desfire.commitTransaction())) {
              readAllBackupFiles(desfire);
            }
          }
          queuedAction = ACTION_READ_ONLY;
          waitForCardRemoval = true;
          Serial.println("\n>> Please remove the card from the reader...");
          break;
        case ACTION_WRITE_AND_ABORT:
          if (stageWriteToAllBackupFiles(desfire, pendingText.data())) {
            if (checkStatus("AbortTransaction (0xA7)", desfire.abortTransaction())) {
              readAllBackupFiles(desfire);
            }
          }
          queuedAction = ACTION_READ_ONLY;
          waitForCardRemoval = true;
          Serial.println("\n>> Please remove the card from the reader...");
          break;
        case ACTION_READ_ONLY:
        default:
          if (verifyBackupDemoAppExists(desfire)) {
            readAllBackupFiles(desfire);
          }
          waitForCardRemoval = true;
          Serial.println("\n>> Please remove the card from the reader...");
          break;
      }
    }
  }
}