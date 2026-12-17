# Atomic Transactions on MIFARE DESFire EVx Cards: Backup and Value Files with an ESP32
**A Hands-On Guide to Crash-Safe Data Storage and Electronic Purses Using CommitTransaction, AbortTransaction, and an ST7789 TFT Display**

When building real-world NFC applications—such as electronic purses, prepaid ticketing, access counters, or tamper-evident configuration storage—a sudden RF field loss (tearing the card away mid-write) can corrupt plain files. MIFARE DESFire EV1, EV2, and EV3 smartcards solve this hardware-level challenge with **atomic transactions**, backed by two specialized file types: **Backup Data Files (`0xCB`)** and **Value Files (`0xCC`)**.

In this tutorial, you will learn how both file types use an internal **shadow buffer** together with `CommitTransaction` (`0xC7`) and `AbortTransaction` (`0xA7`), and how to test them interactively on an ESP32 or ESP32-S3 via Serial Monitor and an ST7789 TFT display.

> **Part of the Series:** This article belongs to the **Mastering MIFARE DESFire EVx on ESP32** series on Medium. If you are new to DESFire fundamentals or AES-128 key authentication, please read **Mastering AES Authentication on MIFARE DESFire EVx NFC Cards with an ESP32** first—in this guide, AES authentication is used as an established security building block.

---

## Hardware and Software Used

### Hardware & SPI Pin Mapping

```text
+----------------------+---------------+---------------+
| Signal               | ESP32 Classic | ESP32-S3      |
+----------------------+---------------+---------------+
| PN532 SCK            | GPIO 32       | GPIO 10       |
| PN532 MISO           | GPIO 33       | GPIO 11       |
| PN532 MOSI           | GPIO 25       | GPIO 12       |
| PN532 SS (CS)        | GPIO 26       | GPIO 13       |
| PN532 IRQ            | GPIO 27       | GPIO 16       |
+----------------------+---------------+---------------+
| TFT BL               | GPIO 21       | GPIO 38       |
| TFT CS               | GPIO 15       | GPIO 6        |
| TFT DC               | GPIO 2        | GPIO 7        |
| TFT RST              | -1            | GPIO 5        |
| TFT MOSI             | GPIO 13       | GPIO 9        |
| TFT SCLK             | GPIO 14       | GPIO 8        |
+----------------------+---------------+---------------+
```

### Software Environment
- **Arduino IDE:** `v2.3.11` (macOS)
- **ESP32 Board Package:** `v3.3.13` (set *Tools -> USB CDC On Boot -> Enabled* on ESP32-S3)
- **`DESFire_AC` Library (`v1.0.1`):** Available on GitHub (`AndroidCrypto/DESFire_AC`) or via the Arduino Library Manager
- **`LovyanGFX`:** SPI graphics driver for the `170 x 320 px` ST7789 display
- **`Adafruit_PN532` (`v1.3.4`, modified):** Packet buffer increased to `128` bytes (`#define PN532_PACKBUFFSIZ 128`)

---

## Why Atomic Transactions Matter on DESFire Cards

With a **Standard Data File (`0xCD`)**, a `WriteData` (`0x3D`) command immediately overwrites the target bytes in EEPROM. If the user pulls the card away halfway through a multi-byte write, the file is left half-old and half-new.

**Backup Data Files** and **Value Files** prevent partial updates using a hardware **two-phase commit mechanism**:

1. **Staging Phase (Shadow Buffer):** When you call `writeData()`, `credit()`, or `debit()`, the card writes the new state into a temporary **shadow buffer** in non-volatile memory—leaving the previously committed data untouched.
2. **Commit or Abort Phase:**
   - **`CommitTransaction` (`0xC7`):** Atomically swaps the shadow buffer into active storage. Either all pending changes across all modified files in the application succeed together, or none do.
   - **`AbortTransaction` (`0xA7`):** Discards all pending changes in the shadow buffer and restores the last committed state.
   - **Automatic Tearing Protection:** If the card leaves the RF field before `CommitTransaction` is executed, the card automatically discards the shadow buffer on its next power-up.

```text
+============================================================================+
|              MIFARE DESFIRE ATOMIC TRANSACTION LIFECYCLE                   |
+============================================================================+
|  [Committed EEPROM]  <----  readData() / getValue() always reads here      |
|         ^                                                                  |
|         |  CommitTransaction (0xC7)  --> Atomically activates new state    |
|         |                                                                  |
|  [Shadow Buffer]     <----  writeData() / credit() / debit() stage here    |
|         |                                                                  |
|         +--> AbortTransaction (0xA7) or RF Field Loss --> Discarded!       |
+============================================================================+
```

### Security & Role-Separated Keys Used in Our Sketches
Both demo applications (`AID 0x200004` for Backup Files and `AID 0x200005` for Value Files) are configured with **5 AES-128 keys** (using the factory default `16 x 0x00` key value) and `AccessRights = 0x2314`:

```text
+------------------+---------+------------------------------------------------+
| Access Right     | Key No. | Permitted Operations                           |
+------------------+---------+------------------------------------------------+
| Read Access      | Key #2  | readData() (Backup) / getValue() (Value)       |
| Write Access     | Key #3  | writeData() (Backup)                           |
| Read & Write     | Key #1  | credit() & debit() (Value) + Read/Write        |
| Change Access    | Key #4  | changeFileSettings()                           |
+------------------+---------+------------------------------------------------+
```

---

## Part 1: Backup Data Files (`0xCB`)

A **Backup Data File** behaves structurally like a Standard Data File (fixed byte length, byte-offset read/write), except every write goes into the shadow buffer first.

In **`02_Backup_File_Serial_And_Display.ino`**, sending the `setup` command creates `AID 0x200004` with three **32-byte Backup Data Files** covering all three DESFire communication modes:

```text
+---------+---------------+----------+----------------------------------------+
| File ID | CommMode      | Size     | Protection Level                       |
+---------+---------------+----------+----------------------------------------+
| 0x00    | Plain         | 32 Bytes | Authenticated access, plaintext APDU   |
| 0x01    | MAC           | 32 Bytes | 8-byte AES-CMAC integrity protection   |
| 0x02    | Encrypted     | 32 Bytes | Full AES-CBC encryption + CRC32        |
+---------+---------------+----------+----------------------------------------+
```

### Staging, Committing & Rolling Back (`02_Backup_File_Serial_And_Display.ino`)

```cpp
// 1. Authenticate with Write Key #3 and stage 32 bytes into the shadow buffer
df.authenticateAES(0x03, DESFire_AC::DEFAULT_AES_KEY);
df.writeData(fileId, 0, 32, txData.data());

// 2. While the card remains on the reader, either persist or roll back:
df.commitTransaction();  // 0xC7 -> Permanently saves all 3 staged files
// OR:
df.abortTransaction();   // 0xA7 -> Discards staged changes, keeps old data

// 3. Authenticate with Read Key #2 to verify the committed EEPROM content
df.authenticateAES(0x02, DESFire_AC::DEFAULT_AES_KEY);
df.readData(fileId, 0, 32, rxData.data(), &bytesRead);
```

---

## Part 2: Value Files (`0xCC`)

While Backup Data Files store arbitrary byte arrays, a **Value File** stores a **signed 32-bit integer** (`int32_t`, Little-Endian) managed directly by the card's internal arithmetic engine. Instead of reading a balance, adding a number on the ESP32, and writing it back, you send atomic **`Credit` (`0x0C`)** or **`Debit` (`0xDC`)** commands—and the card enforces configured boundaries in hardware.

In **`02_Value_File_Serial_And_Display.ino`**, sending `setup` creates `AID 0x200005` with three Value Files (`0x00` Plain, `0x01` MAC, `0x02` ENC):

```text
+------------------+------------+----------------------------------------------+
| Parameter        | Value      | Description                                  |
+------------------+------------+----------------------------------------------+
| Lower Limit      | 0          | Minimum allowed balance (prevents overdraft) |
| Upper Limit      | 10000      | Maximum allowed balance                      |
| Initial Value    | 500        | Starting balance immediately after creation  |
| Limited Credit   | Disabled   | Standard Credit (Key #1) & Debit (Key #1)    |
+------------------+------------+----------------------------------------------+
```

### Performing `Credit`, `Debit` & `GetValue` (`02_Value_File_Serial_And_Display.ino`)

```cpp
// 1. Authenticate with Read & Write Key #1 to stage a Credit (+250) or Debit (-100)
df.authenticateAES(0x01, DESFire_AC::DEFAULT_AES_KEY);
df.credit(fileId, 250);       // 0x0C -> Stages +250 in shadow buffer
// or: df.debit(fileId, 100); // 0xDC -> Stages -100 in shadow buffer

// 2. Commit (or Abort) the transaction atomically
df.commitTransaction();       // 0xC7 -> Balance updates from 500 to 750

// 3. Read the committed 32-bit balance using Read Key #2
int32_t balance = 0;
df.authenticateAES(0x02, DESFire_AC::DEFAULT_AES_KEY);
df.getValue(fileId, &balance); // 0x6C -> Returns 750
```

> **Hardware Boundary Enforcement:** Attempting to `debit` below `LowerLimit = 0` or `credit` past `UpperLimit = 10000` is immediately rejected by the card with `BOUNDARY_ERROR` (`0x91BE`).

---

## Interactive Serial Monitor & TFT Workflow

Both sketches protect blank or foreign cards by **never writing automatically on tap**—you must explicitly send `setup` first to provision `AID 0x200004` or `AID 0x200005`.

### Backup Data File Commands (`02_Backup_File_Serial_And_Display.ino`)

```text
+----------------------+------------------------------------------------------------------+
| Command              | Action                                                           |
+----------------------+------------------------------------------------------------------+
| setup                | Create / reset App 0x200004 & 3 Backup Files (32 B) on next tap  |
| w:[text] or [text]   | Stage text into shadow buffer on tap, then hold for commit/abort |
| commit   (or cm)     | Commit open transaction (0xC7) while card stays on reader        |
| abort    (or ab)     | Abort open transaction  (0xA7) while card stays on reader        |
| wc:[text]            | One-tap Write + immediate CommitTransaction                      |
| wa:[text]            | One-tap Write + immediate AbortTransaction                       |
| c                    | Cancel queued command & return to Idle screen                    |
+----------------------+------------------------------------------------------------------+
```

### Value File Commands (`02_Value_File_Serial_And_Display.ino`)

```text
+----------------------+------------------------------------------------------------------+
| Command              | Action                                                           |
+----------------------+------------------------------------------------------------------+
| setup                | Create / reset App 0x200005 & 3 Value Files (Init = 500) on tap  |
| cr:[amount]          | Stage Credit (+amount) on tap, then hold for commit / abort      |
| db:[amount]          | Stage Debit  (-amount) on tap, then hold for commit / abort      |
| commit   (or cm)     | Commit open transaction (0xC7) while card stays on reader        |
| abort    (or ab)     | Abort open transaction  (0xA7) while card stays on reader        |
| crc:[amount]         | One-tap Credit (+amount) + immediate CommitTransaction           |
| dbc:[amount]         | One-tap Debit  (-amount) + immediate CommitTransaction           |
| c                    | Cancel queued command & return to Idle screen                    |
+----------------------+------------------------------------------------------------------+
```

---

## Summary & Source Code

Together, **Backup Data Files (`0xCB`)** and **Value Files (`0xCC`)** give your ESP32 projects true smartcard-grade transaction safety—ensuring that multi-file updates and prepaid balance changes either complete atomically via `CommitTransaction` (`0xC7`) or roll back cleanly via `AbortTransaction` (`0xA7`).

- **Tutorial Series on Medium:** *Mastering MIFARE DESFire EVx on ESP32* (`https://medium.com`)
- **Tutorial Repository:** `https://github.com`
- **`DESFire_AC` Library (`v1.0.1`):** `https://github.com`
