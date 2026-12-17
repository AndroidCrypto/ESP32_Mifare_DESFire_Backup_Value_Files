# ESP32 Mifare DESFire Backup & Value Files

This repository accompanies the article **Atomic Transactions on MIFARE DESFire EVx Cards: Backup and Value Files with an ESP32** published on Medium: https://medium.com/@androidcrypto/atomic-transactions-on-mifare-desfire-evx-cards-backup-and-value-files-with-an-esp32-c1fe043e5d32?sharedUserId=androidcrypto

The full tutorial is also available directly in this repository as a Markdown Version: `Mifare_DESFire_EVx_Backup_And_Value_Files_Tutorial_EN.md`.

## Prerequisites & Related Repositories

- **Core Library:** Requires the [DESFire_AC Library](https://github.com/AndroidCrypto/DESFire_AC) (`v1.0.1` or newer, also available via the Arduino Library Manager).
- **Hardware Wiring & AES Basics:** For SPI pin mappings, display setup, and AES authentication fundamentals, see the [AES Authentication Repository](https://github.com/AndroidCrypto/ESP32_Mifare_DESFire_AES_Authentication) and its [Medium Tutorial](https://medium.com/@androidcrypto/mastering-aes-authentication-on-mifare-desfire-evx-nfc-cards-with-an-esp32-79757e18031e).

> [!IMPORTANT]
> **Modified `Adafruit_PN532` Library Required**
> Copy the included `Adafruit_PN532_modified/` folder into your Arduino `libraries` directory (replacing the stock version) so `PN532_PACKBUFFSIZ` is set to `128` bytes.

## Repository Contents

- **`01_Backup_File_Serial_Only/`**: Backup Data File (`0xCB`) reader & writer controlled via Serial Monitor (`115200` baud).
- **`02_Backup_File_Serial_And_Display/`**: Adds live transaction status and data rendering on a `170x320` ST7789 TFT display (LovyanGFX).
- **`01_Value_File_Serial_Only/`**: Value File (`0xCC`) reader & writer (`Credit`, `Debit`, `GetValue`) via Serial Monitor.
- **`02_Value_File_Serial_And_Display/`**: Adds live balance and staged-transaction feedback on the ST7789 TFT display.
- **`Adafruit_PN532_modified/`**: Pre-configured PN532 driver (`v1.3.4`).
- **`Mifare_DESFire_EVx_Backup_And_Value_Files_Tutorial_EN.md`**: Complete English tutorial in Markdown format.

## Quick Usage (Serial Commands)

Blank or foreign cards are **not** modified automatically on tap — always send **`setup`** first to initialize the demo application (`AID 0x200004` for Backup Files, `AID 0x200005` for Value Files) with default zero AES-128 keys.

### Backup Data Files (`01` & `02_Backup_File_*`)
- **`setup`**: Creates / resets `AID 0x200004` and 3 Backup Data Files (`0x00` Plain, `0x01` MAC, `0x02` ENC, 32 B each).
- **`w:<text>`** (or `<text>`): Stages text into the shadow buffer on card tap and keeps the session open for `commit` or `abort`.
- **`commit`** (`cm`) / **`abort`** (`ab`): Commits (`0xC7`) or discards (`0xA7`) the staged transaction while the card stays on the reader.
- **`wc:<text>`** / **`wa:<text>`**: One-tap Write + immediate Commit or Abort.

### Value Files (`01` & `02_Value_File_*`)
- **`setup`**: Creates / resets `AID 0x200005` and 3 Value Files (`0x00` Plain, `0x01` MAC, `0x02` ENC, limits `0..10000`, initial value `500`).
- **`cr:<amount>`** / **`db:<amount>`**: Stages Credit (`+`) or Debit (`-`) on tap and holds the card session for `commit` or `abort`.
- **`commit`** (`cm`) / **`abort`** (`ab`): Commits (`0xC7`) or aborts (`0xA7`) the staged balance change.
- **`crc:<amount>`** / **`dbc:<amount>`**: One-tap Credit or Debit + immediate Commit.

## Tested Environment

- **Arduino IDE:** `2.3.11` (macOS)
- **ESP32 Board Package:** `3.3.13` (enable *USB CDC On Boot* for ESP32-S3)
- **DESFire_AC:** `1.0.1`
- **Adafruit_PN532:** `1.3.4` (modified)
