# RiasDelta

Battery, sound, EQ and microphone settings for the **ASUS ROG Delta S Wireless**
on Linux (Omarchy / Hyprland), in one small window.

<img src="docs/screenshot.png" width="440" alt="RiasDelta">

- **Battery** ring, read from the 2.4 GHz receiver.
- **Sound**: volume, mute, and making the headset the default device.
- **Equalizer**: AutoEq correction to the Harman target from measurements of
  this headset (leather or fabric pads), plus bass and treble, with a live
  frequency-response curve and automatic headroom so nothing clips.
- **Microphone**: level, live meter, RNNoise noise suppression with an
  adjustable voice gate, boost, and "hear yourself".

All processing runs inside PipeWire as filter-chain *smart filters*:
WirePlumber puts them in front of the headset only, and bypasses them when the
receiver is unplugged. Changes apply live; nothing keeps running when the
window is closed.

## Install

```sh
bin/install          # builds and installs the package with makepkg -fsi
```

The package adds two udev rules:

- `70-riasdelta.rules` lets the logged-in user read the receiver's HID
  interface (battery).
- `95-riasdelta-levels.rules` keeps the receiver's hardware volume stages at
  their maximum, so PipeWire's software volume is the only attenuation.

and `/usr/share/omarchy-platform/audio.json`, which tells the Omarchy shell to
leave the EQ and microphone filter nodes out of its device lists, so the
headset shows up once.

## Battery protocol

The receiver's vendor interface (usage page FF00, 64-byte reports without a
report ID) speaks the ROG headset protocol of the Delta II and Pelta, one byte
earlier because their 0xCC report ID is missing. Sending `12 07` is answered
with `12 07 00 00 xx LL`, where `LL` is the level in percent (0xFE: not
reported yet). `FF AA` means there is nothing to answer, as while the headset
is off. The app only ever sends that query.

The headset does not say whether it is charging: on the cable, with its
charge light on, the answer is the same, `12 08` (charging, on the Delta II)
is not answered, of `12 01` to `12 30` only `12 07` is, and nothing arrives
unasked. The level is not updated while charging either, so the app shows the
level only.

The first time the app runs it writes
`~/.config/pipewire/pipewire.conf.d/20-delta-s-eq.conf` and
`21-delta-s-mic.conf` and asks to restart the sound service once.

## Keyboard

| Key     | Action                       |
|---------|------------------------------|
| Space   | Mute sound                   |
| ↑ ↓     | Volume                       |
| M       | Mute microphone              |
| E       | EQ on or off                 |
| 1 2 3   | EQ presets                   |
| N       | Noise suppression on or off  |
| L       | Hear yourself                |
| ?       | Shortcuts                    |
| Q       | Quit                         |

## Develop

```sh
bin/build && build/riasdelta
bin/test
QT_QPA_PLATFORM=offscreen build/riasdelta --screenshot out.png 1330
```

Settings live in `~/.config/riasdelta/settings.ini`. The UI follows the
Omarchy accent and language; without an Omarchy language it is Turkish.

## Credits

EQ data: [AutoEq](https://github.com/jaakkopasanen/AutoEq), ASUS ROG Delta S
Core measurements by Filk. Noise suppression:
[noise-suppression-for-voice](https://github.com/werman/noise-suppression-for-voice)
(RNNoise). Theme and language following from the Omarchy app template.
