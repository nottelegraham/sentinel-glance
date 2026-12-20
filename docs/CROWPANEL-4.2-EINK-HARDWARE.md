# Connecting to the CrowPanel ESP32-S3 4.2" E-Ink board

How to connect a computer to the Elecrow CrowPanel ESP32 4.2" E-Paper HMI display (400x300, black and white) so you can flash and debug it. This covers the hardware side only: cable, drivers, serial port, flashing and pin details.

## 1. What is on the board

| Part | Detail |
|---|---|
| Microcontroller | ESP32-S3-WROOM-1 module (N8R8: 8 MB flash, 8 MB PSRAM), Wi-Fi and Bluetooth LE |
| USB port | USB-C, wired to a **CH340** USB-to-serial chip, not to the ESP32-S3's native USB |
| Display | 4.2" E-Ink, 400x300, black and white, SPI |
| Battery | 2-pin SH1.0 socket (BAT) with an onboard Li-Po charge circuit; charges from USB-C |
| Controls | Two side buttons, plus a roller on the side that also clicks in as a button |
| Storage | TF (microSD) slot |

Because the USB port goes through the CH340, your computer sees a plain serial port, and the ESP32 is reset and put into download mode automatically by the flashing tool.

## 2. Cable

Use a USB-C cable that carries **data**, not a charge-only cable. If no serial port appears when you plug in the board, try a different cable first. It is the most common cause.

## 3. Driver

The CH340 chip needs a driver on some systems.

- **Windows:** install the WCH CH340/CH341 driver (search "WCH CH341SER driver"). After installing, the board shows up in Device Manager under Ports as "USB-SERIAL CH340 (COMx)". Windows 10 and 11 often install it automatically.
- **macOS:** recent macOS versions include a CH340 driver. If no port appears, install the WCH driver for macOS and approve it in System Settings > Privacy & Security. The port appears as `/dev/cu.usbserial-XXXX` (or `/dev/cu.wchusbserial...`).
- **Linux:** the `ch341` driver is built into the kernel. The port appears as `/dev/ttyUSB0`. If you get "permission denied", add your user to the `dialout` group (`sudo usermod -aG dialout $USER`) and log out and in again.

USB identifiers, to check that the right device is detected: vendor ID `0x1a86`, product ID `0x7523`.

## 4. Check that it connects

Easiest test, with no software to install: open Chrome or Edge (desktop; Web Serial is not available in Safari or Firefox) and go to https://adafruit.github.io/Adafruit_WebSerial_ESPTool/ .

1. Click **Connect**.
2. Choose the CH340 port from the list (not a Bluetooth port).
3. The log should print something like `Chip is ESP32-S3`, `Features: Wi-Fi, BLE, Embedded PSRAM 8MB` and a flash ID.

If it prints those lines, the hardware, cable and driver are all fine.

If it fails to connect, close any other program using the port (Arduino serial monitor, PlatformIO, another browser tab), then try again. If it still fails, put the chip in download mode by hand: hold the **BOOT** button, tap **RESET**, release BOOT, then click Connect.

## 5. Flashing

Any of these work:

- **Web flasher (above):** pick a `.bin` file, set the offset (`0x0` for a full merged image; `0x10000` for an application-only image), click Program.
- **esptool:** `esptool.py --chip esp32s3 --port <port> --baud 460800 write_flash 0x0 firmware-full.bin`
- **Arduino IDE / PlatformIO:** see the settings below.

After flashing, unplug and replug the USB cable so the board starts fresh.

### Settings that matter (Arduino IDE or PlatformIO)

- Board: ESP32S3 Dev Module (PlatformIO: `esp32-s3-devkitc-1`).
- Flash size: 8 MB. Partition scheme: default 8 MB.
- **Flash mode: DIO, flash frequency 80 MHz.** On the units tested, the default QIO flash mode makes the board reset-loop at boot (the log repeats `rst:0x7 (TG0WDT_SYS_RST)` and `ets_loader.c 78`). If you see that, rebuild with DIO.
- **USB CDC on boot: Disabled.** Serial output goes through the CH340 (UART0), not the native USB, so with CDC on boot enabled you will see nothing in the serial monitor.
- Serial monitor speed: 115200.

## 6. Pin map

| Function | GPIO |
|---|---|
| E-Ink chip select (CS) | 45 |
| E-Ink data/command (DC) | 46 |
| E-Ink reset (RST) | 47 |
| E-Ink busy | 48 |
| SPI clock (SCK) | 12 |
| SPI data out (MOSI) | 11 |
| **E-Ink power enable** | **7** (drive HIGH before talking to the display) |
| Side button MENU | 2 |
| Side button EXIT | 1 |
| Roller up | 6 |
| Roller down | 4 |
| Roller push (click) | 5 |

Buttons pull their pin low when pressed (use the internal pull-ups). The battery voltage is readable through the ADC.

## 7. Two panel revisions: pick the right driver

Boards sold under this name use one of two E-Ink controllers, and they need different drivers. The wrong one leaves the screen blank.

- **SSD1683 panels:** common with the green-sticker version. These also need **GPIO 41 driven HIGH** along with GPIO 7. In GxEPD2: `GxEPD2_420_GYE042A87`.
- **UC8276 panels:** the version with no green sticker, as tested here. Only GPIO 7 is needed. In GxEPD2: `GxEPD2_420_SE0420NQ04`.

If the screen stays blank after a clean flash, try the other driver (and GPIO 41) before suspecting the hardware. A sweep sketch that tries each combination and labels the result on screen is the quickest way to find out which one you have.

Typical GxEPD2 setup:

```cpp
#include <SPI.h>
#include <GxEPD2_BW.h>

pinMode(7, OUTPUT); digitalWrite(7, HIGH);          // panel power
SPI.begin(12, -1, 11, 45);                          // SCK, MISO (unused), MOSI, CS
GxEPD2_BW<GxEPD2_420_SE0420NQ04, GxEPD2_420_SE0420NQ04::HEIGHT>
    display(GxEPD2_420_SE0420NQ04(45, 46, 47, 48)); // CS, DC, RST, BUSY
display.init(115200, true, 50, false);
```

The display object holds a full-screen buffer (about 15 KB), so allocate it with `new` or as a global, not on a task's stack.

## 8. Low power notes

- E-Ink keeps its picture with no power, so cut the panel supply (GPIO 7 low) and deep-sleep the ESP32-S3 between updates.
- The roller pins (GPIO 4, 5, 6) can wake the chip from deep sleep.
- Expect the CH340 chip and regulator to draw some current even when the ESP32 sleeps; measure with a meter if battery life matters.
- Check battery polarity against the BAT socket before plugging in. Cells with the same plug are sometimes wired the opposite way round, and reversed polarity can destroy the board.

## 9. Quick troubleshooting

| Symptom | Likely cause |
|---|---|
| No serial port appears | Charge-only cable, or missing CH340 driver |
| "Failed to connect" in the flasher | Another program holds the port; or put the board in download mode by hand (BOOT + RESET) |
| Boot loop with `rst:0x7` / `ets_loader.c 78` | Flash mode is QIO; reflash with DIO at 80 MHz |
| Board runs but the screen is blank | Wrong panel driver, or GPIO 7 (and on some boards GPIO 41) not driven HIGH |
| Serial monitor shows nothing | USB CDC on boot is enabled; disable it, or wrong baud rate (use 115200) |
| Screen ghosting | Normal on E-Ink; do a full refresh every so often |
