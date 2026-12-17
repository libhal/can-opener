# 🥫🔓 Can Opener

Can Opener is open source firmware that turns a microcontroller into a USB to
CAN adapter. It speaks the
[Lawicel slcan (Serial CANBUS) protocol](https://www.canusb.com/files/canusb_manual.pdf),
the same protocol as the CANUSB adapter, and is built with libhal.

It runs on both versions of the CanOpener device and on the SparkFun MicroMod
STM32F1 processor boards:

| Firmware         | Runs on                                              |
| ---------------- | ---------------------------------------------------- |
| `stm32f103c8`    | CanOpener v4 and v5                                  |
| `mod-stm32f1-v4` | MicroMod STM32F1 V4, on a carrier with a transceiver |
| `mod-stm32f1-v5` | MicroMod STM32F1 V5, on a carrier with a transceiver |
| `mod-stm32f1-p7` | MicroMod STM32F1 P7, on a carrier with a transceiver |

The `mod-stm32f1-v4` firmware runs from the chip's internal oscillator,
because V4 boards were made with two different crystals. The oscillator is only
accurate to about 1% at room temperature, which may be too far off for a fast
or long CAN bus.

## 📡 Supported commands

Each command ends with a carriage return (`\r`). The firmware answers a
command that succeeds with `\r`, after any text it returns, and one that
fails or isn't supported with a bell (`\a`).

| Command           | When           | Does                                                   |
| ----------------- | -------------- | ------------------------------------------------------ |
| `Sn`              | Channel closed | Set a standard baud rate, `0` (10 kHz) to `8` (1 MHz)  |
| `sxxyy`           | Channel closed | Set the baud rate from SJA1000 BTR0 and BTR1 registers |
| `Mxxxxxxxx`       | Channel closed | Set the acceptance code                                |
| `mxxxxxxxx`       | Channel closed | Set the acceptance mask                                |
| `O`               | Channel closed | Open the channel, rejoining the bus after bus-off      |
| `C`               | Channel open   | Close the channel                                      |
| `F`               | Channel open   | Return the status flags, always `F00`                  |
| `tiiildd...`      | Channel open   | Send a standard data frame                             |
| `Tiiiiiiiildd...` | Channel open   | Send an extended data frame                            |
| `riiil`           | Channel open   | Send a standard remote frame                           |
| `Riiiiiiiil`      | Channel open   | Send an extended remote frame                          |
| `V`               | Any time       | Return the version as `V00Mm` (firmware M.m)           |

While the channel is open, each message received is sent to the host in the
same frame format, for example `t1232AABB\r`.

A frame from the host is answered with `\r` once the firmware has queued it,
as a CANUSB does. A frame that then fails to send, because no node
acknowledges it or the bus is off, is dropped. Close and open the channel to
rejoin the bus after bus-off.

The acceptance filter differs from the SJA1000's: a message is reported when
`(id & mask) == (code & mask)`, so a set mask bit means "must match". The
default mask, 0, reports every message.

## 🚀 Installing firmware from a release

Each release has a prebuilt binary for each board in the table above, named
`can-opener-<firmware>.bin`. The steps below use the CanOpener device's,
`can-opener-stm32f103c8.bin`.

1. Connect the CanOpener device to your computer with a USB cable.
2. Download `can-opener-stm32f103c8.bin` from the
   [latest release](https://github.com/libhal/can-opener/releases/latest).
3. Program the device with the
   [stm-serial-flasher](https://gamadril.github.io/stm-serial-flasher/)
   website:
   1. Click "Select Port".
   2. Click "Pair New Port" and look for the serial port for your device. It
      has a name like `COM8`, `/dev/ttyUSB2`, `/dev/ttyACM1`, or
      `/dev/tty.usbserial-1100`.
   3. Click the "x" to close the window.
   4. Click "Connect".
   5. Click "Open File" and select the file you downloaded.
   6. Click "Flash" and wait for the board to be flashed.
   7. Click "Disconnect".
4. Go to the [CanOpener](https://libhal.github.io/web-tools/can/) website and
   connect your device to it.

> [!WARNING]
> If you are using your own board instead of a CanOpener board, make sure a
> CAN transceiver is connected. Without one, messages are never acknowledged,
> and sending them fails.

## 🏗️ Building the firmware

The firmware is built with Conan and LLVM. Install Conan, then install the
libhal Conan configuration and set it up:

```bash
conan config install https://github.com/libhal/conan-config2.git
conan hal setup
```

Build it for the STM32F103C8:

```bash
conan build . -pr:a hal/tc/llvm-23 -pr hal/mcu/stm32f103c8 --build=missing
```

The binary is
`build/stm32f103c8-clang-23/MinSizeRel/can_opener.bin`.

Build it for a MicroMod board with that board's profile:

```bash
conan build . -pr:a hal/tc/llvm-23 -pr:h hal/bsp/mod-stm32f1-v5 -s:h build_type=MinSizeRel --build=missing
```

The P7 board has no profile yet. Use the V5 one and add
`-o:h "*:micromod_board=mod-stm32f1-p7"`.

The firmware's version, which `V` returns, is the latest git tag. To set a
different one, add `--version <major>.<minor>.<patch>` to the build command.

## 💾 Flashing your board from the command line

Install [stm32loader](https://github.com/florisla/stm32loader), then replace
`/dev/tty.usbserial-100` with your device's serial port.

For the v5 CanOpener board, whose BOOT0 line is active low:

```bash
stm32loader -p /dev/tty.usbserial-100 -e -w -v -B build/stm32f103c8-clang-23/MinSizeRel/can_opener.bin
```

For the v4 CanOpener board:

```bash
stm32loader -p /dev/tty.usbserial-100 -e -w -v build/stm32f103c8-clang-23/MinSizeRel/can_opener.bin
```
