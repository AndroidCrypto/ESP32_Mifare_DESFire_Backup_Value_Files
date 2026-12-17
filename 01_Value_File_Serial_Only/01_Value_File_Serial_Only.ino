/*
  ============================================================================
  DESFire_AC Library - Value File Example 01: Serial Monitor Only
  ============================================================================
  Description:
    Standalone interactive Reader & Writer for MIFARE DESFire EV1 / EV2 / EV3
    Value Files (0xCC) controlled exclusively via the Serial Monitor (115200
    baud). Demonstrates atomic transactions using Credit (0x0C), Debit (0xDC),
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
    - c             -> Cancel queued command & return to read-only mode
    - ?             -> Print command help

  Hardware Wiring (PN532 in SPI Mode):
    - ESP32 Classic : SCK=32, MISO=33, MOSI=25, SS=26, IRQ=27
    - ESP32-S3      : SCK=10, MISO=11, MOSI=12, SS=13, IRQ=16
  ============================================================================
*/

#include <Arduino.h>
#include <array>

// ============================================================================
// Program & Version Metadata
// ============================================================================
const char* PROGRAM_VERSION = "DESFire_AC v1.0.1 | Value File 01: Serial Monitor Only";

// ============================================================================
// Board-Specific SPI Pin Configuration (ESP32 vs. ESP32-S3)
// ============================================================================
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

bool COMM_DEBUG_PRINT = false;  // Set to true for raw ISO 7816-4 APDU hex dumps
DESFire_AC desfire(&nfc, COMM_DEBUG_PRINT);

// ============================================================================
// Demo Application & Value File Constants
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
static int32_t pendingAmount = 0;

// ============================================================================
// Helpers: Status Check & Value Operations
// ============================================================================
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
      return false;
    }
  }

  Serial.println("[SETUP] Creating Application 0x200005 & 3 Value Files (Init = 500)...");
  if (!checkStatus("Create App 0x200005 (5 AES keys)", df.plainCreateApplication(DEMO_APP_ID, 0x0F, 5, DF_KEY_AES))) {
    return false;
  }
  if (!checkStatus("Select App 0x200005", df.plainSelectApplication(DEMO_APP_ID))) {
    return false;
  }

  for (uint8_t m = 0; m < 3; m++) {
    std::array<char, 64> label{};
    snprintf(label.data(), label.size(), "Create Value File 0x%02X (%s, 0..10000, Init=500)", m, names[m]);
    if (!checkStatus(label.data(),
                     df.plainCreateValueFile(m, modes[m], DEMO_AR, LOWER_LIMIT, UPPER_LIMIT, INITIAL_VALUE, false))) {
      return false;
    }
  }
  return true;
}

void readAllValueFiles(DESFire_AC& df) {
  const std::array<const char*, 3> names = { { "Plain", "MAC", "ENC" } };

  Serial.println("\n--- READING COMMITTED BALANCES OF VALUE FILES (0x00..0x02) ---");
  if (!checkStatus("Select App 0x200005", df.plainSelectApplication(DEMO_APP_ID))) {
    return;
  }
  if (!checkStatus("Auth Read Key #2 (Default AES)", df.authenticateAES(0x02, DESFire_AC::DEFAULT_AES_KEY))) {
    return;
  }

  for (uint8_t m = 0; m < 3; m++) {
    int32_t val = 0;
    std::array<char, 32> label{};
    snprintf(label.data(), label.size(), "GetValue 0x%02X (%s)", m, names[m]);

    if (checkStatus(label.data(), df.getValue(m, &val))) {
      std::array<char, 10> modeTag{};
      snprintf(modeTag.data(), modeTag.size(), "(%s)", names[m]);
      Serial.printf("       BALANCE 0x%02X %-7s : %ld\n", m, modeTag.data(), (long)val);
    }
  }
}

bool stageValueOperation(DESFire_AC& df, bool isCredit, int32_t amount) {
  const std::array<const char*, 3> names = { { "Plain", "MAC", "ENC" } };

  if (!ensureOrSetupValueDemoApp(df, false)) {
    return false;
  }

  Serial.printf("\n--- STAGING %s (%c%ld) ON VALUE FILES (0x00..0x02) ---\n",
                isCredit ? "CREDIT" : "DEBIT", isCredit ? '+' : '-', (long)amount);

  if (!checkStatus("Auth R&W Key #1 (Default AES)", df.authenticateAES(0x01, DESFire_AC::DEFAULT_AES_KEY))) {
    return false;
  }

  for (uint8_t m = 0; m < 3; m++) {
    std::array<char, 48> label{};
    snprintf(label.data(), label.size(), "%s (%c%ld) File 0x%02X (%s)",
             isCredit ? "Credit" : "Debit", isCredit ? '+' : '-', (long)amount, m, names[m]);

    DF_StatusCode st = isCredit ? df.credit(m, amount) : df.debit(m, amount);
    if (!checkStatus(label.data(), st)) {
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
  Serial.println("| VALUE FILE SERIAL COMMANDS (LIMITS: 0 .. 10000, INITIAL VALUE: 500)          |");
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
  Serial.println("| c             -> Cancel queued command & return to read-only mode            |");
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
      readAllValueFiles(desfire);
    } else {
      Serial.println("[INFO] Was the card removed before commit? RF loss discards uncommitted changes.");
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
      readAllValueFiles(desfire);
    } else {
      Serial.println("[INFO] Card already left RF field -> uncommitted changes were already discarded.");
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
    Serial.println("[CANCEL] Queued action cleared -> Read-only mode active.");
    return;
  }
  if (line.equalsIgnoreCase("setup")) {
    queuedAction = VAL_ACTION_SETUP_DEMO;
    Serial.println("[QUEUED] Create / reset App 0x200005 & 3 Value Files (Init = 500) -> Hold card!");
    return;
  }
  if (line.startsWith("crc:") || line.startsWith("CRC:")) {
    int32_t amt = parsePositiveAmount(line.substring(4));
    if (amt <= 0) {
      Serial.println("[ERROR] Invalid amount (use 1 .. 10000).");
      return;
    }
    pendingAmount = amt;
    queuedAction = VAL_ACTION_CREDIT_AND_COMMIT;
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
        case VAL_ACTION_SETUP_DEMO:
          if (ensureOrSetupValueDemoApp(desfire, true)) {
            readAllValueFiles(desfire);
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
              Serial.println("\n================================================================================");
              Serial.println(" [HOLD CARD ON READER] Value operation staged! Type 'commit' or 'abort' now...");
              Serial.println("================================================================================");
            } else {
              queuedAction = VAL_ACTION_READ_ONLY;
              waitForCardRemoval = true;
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
                readAllValueFiles(desfire);
              }
            }
            queuedAction = VAL_ACTION_READ_ONLY;
            waitForCardRemoval = true;
            Serial.println("\n>> Please remove the card from the reader...");
            break;
          }
        case VAL_ACTION_READ_ONLY:
        default:
          if (ensureOrSetupValueDemoApp(desfire, false)) {
            readAllValueFiles(desfire);
          }
          waitForCardRemoval = true;
          Serial.println("\n>> Please remove the card from the reader...");
          break;
      }
    }
  }
}