<div align="center">

# Cubo

**New firmware for the GeekMagic Cube-Max: a living pixel art reef, iPhone notifications and the music on your Mac.**

<img src="docs/recife.gif" width="360" alt="Pixel art fish swimming around a reef while seaweed and corals sway">

[Install](#install) · [Use](#use) · [Hardware](#hardware) · [Português](README.md)

</div>

The Cube-Max is a desk cube with a 240x240 screen under a prism: black turns clear, and anything bright seems to float. This project replaces the whole factory program with one made for that. It needs no vendor cloud, no phone app and no program on the computer.

## What it does

<table>
<tr>
<td width="33%"><img src="docs/aviso.png" alt="WhatsApp notification card"></td>
<td width="33%"><img src="docs/musica.png" alt="Cover, title and artist of a song"></td>
<td width="33%"><img src="docs/letra.png" alt="Lyrics over the darkened cover"></td>
</tr>
<tr>
<td><b>iPhone notifications</b><br>They arrive over Bluetooth. You choose the apps and how long a card stays.</td>
<td><b>Music on the Mac</b><br>Cover and progress of what the Music app plays. Touches pause and change songs.</td>
<td><b>Synced lyrics</b><br>From <a href="https://lrclib.net">LRCLIB</a>, one line at a time, in step with the song.</td>
</tr>
</table>

When nothing happens, there is the **reef**. It is not a video: the cube simulates the life of the tank on every frame. Fish get hungry, grow, age and give way to others. One touch on top drops food.

There is also a web panel with a password, night brightness, two saved Wi-Fi networks, updates over the network, and [a door for notifications from other projects](docs/avisos.md) (in Portuguese).

*These pictures come from the firmware's own drawing code, with made-up data.*

## Before you install

> [!WARNING]
> Installing can brick the cube. Its USB port only supplies power: if the firmware hangs at startup, recovery means opening the device and using a 3.3 V serial adapter. There is no public copy of the original firmware.

| | |
|---|---|
| **Tested on** | a single unit, which came with firmware `H2-V3.3.51EN` |
| **Other models** | not tested. Check the chip and the [pins](#hardware) first |
| **QR code setup** | not yet tested on a real device |
| **Language** | screens and panel are in Portuguese only |

## Install

**1. Prepare the tools.** Install [ESP-IDF 5.4.2](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32/get-started/) in `~/esp/esp-idf-v5.4.2`, with Python 3.11. `build.sh` relies on that path.

**2. Choose the password.** It protects the setup network and is the first password of the panel.

```bash
cp main/secret.example.h main/secret.h
```

Edit `main/secret.h` and replace the example value with 8 to 63 letters and digits.

**3. Generate the fonts and the QR code.** Download [Montserrat](https://fonts.google.com/specimen/Montserrat) and use the Medium file:

```bash
pip install segno Pillow
```

```bash
python3 tools/gen_assets.py Montserrat-Medium.ttf main/secret.h main/assets.h
```

**4. Build.**

```bash
bash build.sh
```

**5. Send.** With the original firmware on your network, open `http://CUBE-IP/update` and choose `build/sonda.bin`.

**6. Set up Wi-Fi.** After 20 seconds without a network, the cube creates the network `Cubo` and shows a QR code. Join it with your phone and choose your Wi-Fi on the page that opens.

The new firmware only becomes permanent once it joins your Wi-Fi. Until then, turning the cube off and on brings back the previous one. The original is gone after your first update.

### Update

From the panel, or with a command:

```bash
curl -u cubo -H "X-Cubo: 1" --data-binary @build/sonda.bin http://CUBE-IP/update
```

## Use

The top of the cube senses touch.

| Touch | On the reef | On notifications | On music |
|---|---|---|---|
| **1** | feeds the fish | back to the reef | pause or resume |
| **2** | opens notifications | next | next song |
| **3** | shows the network | previous | previous song |
| **Hold** | adds an iPhone | clears them all | from cover to lyrics, then to notifications |

**Add the iPhone:** hold the top while the reef is showing. On the iPhone, open Settings, Bluetooth, tap **Cubo**, type the code and allow notifications.

**Add the Mac:** the cube shows up in the Music app as a remote. Click **Cubo** and type the code on the screen.

**Panel:** open `http://CUBE-IP` in a browser on the same network.

**From any program on your network:** one line each for app, title and text.

```bash
printf 'Backup\nDone\nEverything saved' | curl -u cubo -H "X-Cubo: 1" --data-binary @- http://CUBE-IP/notify
```

## Hardware

Pins and values found on this unit. The vendor does not document them.

| Part | Detail |
|---|---|
| Chip | classic ESP32, `GM32-N16` module, 16 MB flash, no PSRAM in use |
| Screen | ST7789, 240x240, SPI at 40 MHz, mode 3 |
| Screen pins | SCLK 18, MOSI 23, CS 15, DC 2, RST 4 |
| Orientation | `MADCTL 0x48`: mirrored for the prism, blue first |
| Backlight | GPIO 25, lit when low |
| Touch | GPIO 16, high while touched |

Memory is the scarce resource: Wi-Fi, Bluetooth, web server and screen share the internal RAM. So the picture is built in strips of 8 rows and never stored whole. The reef runs at about 26 frames per second.

## Security

- The panel uses plain HTTP. Keep the cube on your home network and do not expose it to the internet.
- `main/secret.h` and `main/assets.h` stay out of Git because both hold the password. The second one has it inside the QR code.
- Do not publish your `sonda.bin`: the password is in there too.
- The Wi-Fi password is stored only in the cube, unencrypted.

## Credits and license

The reef comes from [HoloCubic Cyber Aquarium](https://github.com/6xdax/holocubic-cyber-aquarium) by 6xdax. The changes are listed at the top of [`reef.cpp`](main/reef/reef.cpp). Screen text uses the Montserrat font (SIL Open Font License).

This project is released under the [GPL-3.0](LICENSE), the same license as the reef. It is not affiliated with GeekMagic or Apple.
