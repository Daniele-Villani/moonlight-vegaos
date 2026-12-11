# Moonlight VegaOS

A low-latency [Moonlight](https://moonlight-stream.org) game-streaming client
for Amazon Fire TV devices running **Vega OS**. Play the games from your PC on
your TV, streamed from [Sunshine](https://github.com/LizardByte/Sunshine).

Video and audio are decoded directly by the TV's hardware decoders, for low
delay: about 5 ms to decode a video frame on a Fire TV Stick.

## Features

- Finds PCs running Sunshine on your network, or add one by its IP address
- Pairing with a PIN
- Wake-on-LAN: wakes a sleeping or turned-off PC from the TV
- Your PC's games and apps, with their cover art
- 720p, 1080p and (experimental) 4K, at 30 or 60 fps, with an adjustable bitrate
- H.264 or HEVC video: HEVC gives a sharper picture at the same bitrate
- Low-latency stereo or 5.1 surround sound
- Bluetooth headphones, with smooth sound and little added delay
- Up to 4 controllers, each its own player on the PC (Xbox or PlayStation
  layout)
- Optional on-screen statistics: frame rate, network delay, decoding time,
  sound layout and delay

## Requirements

- A Fire TV device running Vega OS 1.2 or later
- A PC running [Sunshine](https://github.com/LizardByte/Sunshine), on the same
  network as the TV
- To install the app: a free
  [Amazon Developer account](https://developer.amazon.com) and a Mac or Linux
  computer (Windows isn't supported by Amazon's tools)

## Installing

Vega OS can't install apps from a file directly, unlike older Fire TV models.
Apps outside the Appstore are installed with Amazon's developer tools, once
the TV is in Developer Mode. This takes a few minutes the first time.

1. **Install Amazon's Vega tools** on your computer, following
   [Getting started with Vega OS development](https://developer.amazon.com/apps-and-games/blogs/2026/07/guide-to-building-for-fire-tv-on-vega-os).
2. **Turn on Developer Mode on the TV**, following Amazon's
   [Enable Developer Mode](https://developer.amazon.com/docs/vega/2.0/developer-mode)
   guide. In short: on the TV, open *Settings › My Fire TV › About* and press
   the centre button of the remote seven times. Then open
   *Settings › My Fire TV › Developer Options › Developer Mode* and note the
   code shown. On the computer, run `vega devmode login`, then
   `vega devmode enable-device --code <the code>`. The TV restarts.
3. **Download the app** from the
   [latest release](../../releases/latest): `moonlight-vegaos_armv7.vpkg` for
   Fire TV sticks and most Fire TV devices, `moonlight-vegaos_aarch64.vpkg`
   for 64-bit devices. If unsure, `vega device info` shows the device's
   architecture.
4. **Install it.** Connect to the TV and install the package:

   ```sh
   vega device list
   vega device install-app --packagePath moonlight-vegaos_armv7.vpkg
   ```

   If `vega device list` doesn't show the TV, connect to it by its IP address
   (shown in *Settings › Network › (your network's name) › Network Status ›
   Advanced*):

   ```sh
   "$(vega which vda)" connect <TV IP address>:5555
   ```

The app then appears in the TV's list of apps as **Moonlight VegaOS**.

## Using it

1. Start Sunshine on the PC. Open the app on the TV: it looks for PCs on the
   network. If yours doesn't appear, choose **Add PC** and type its IP
   address.
2. Select the PC. The first time, the app shows a 4-digit PIN: open
   Sunshine's web page on the PC (`https://localhost:47990`), go to **PIN**,
   and enter it.
3. Choose a game or app to start streaming.

**To end a stream**, press **Back** on the remote, or hold
**LB + RB + Menu** (L1 + R1 + Options) on any controller. A tip says so at
the start of every stream. Whether the game also quits on the PC is set in
**Settings**.

## Waking up your PC

The app can wake a PC that is asleep or turned off (Wake-on-LAN). It learns
how once it has seen the PC on and paired. After that, if the PC is offline,
its card says **Offline · select to wake**: select it, and the card shows
**Waking up…** until the PC and Sunshine have started (up to two minutes).

Wake-on-LAN has to be allowed on the PC: turn it on in the PC's BIOS/UEFI
settings, and in Windows in the network adapter's properties (**Power
Management** and **Advanced › Wake on Magic Packet**). It works most
reliably when the PC is connected to the router by cable.

## Using HEVC

HEVC gives a sharper picture than H.264 at the same bitrate. The app uses
it automatically when both sides support it:

- **The TV:** in the app's **Settings**, **Video format** can be set to
  **Automatic** only if the TV can play HEVC.
- **The PC:** in Sunshine's web page, go to
  **Configuration › Advanced › HEVC Support**, choose the automatic
  (recommended) option, then **Save** and **Apply**.

To check, turn on **Show stream statistics**: the **Video** line ends in
**HEVC** or **H.264**.

## Using 5.1 surround sound

If your TV is connected to a surround sound system, in the app's
**Settings** set **Sound** to **5.1 surround**. Nothing needs changing on
the PC: Sunshine sends 5.1 when the app asks for it. With the TV's own
speakers or a stereo soundbar, the TV mixes the 5.1 sound down. The option
is offered only if the TV's audio output accepts 5.1.

To check, turn on **Show stream statistics**: the **Sound** line starts
with **5.1** or **Stereo**.

## Settings

| Setting | |
| --- | --- |
| Resolution | 720p, 1080p, or 4K (experimental; offered only if the device's decoder can play it) |
| Frame rate | 30 or 60 fps |
| Video format | Automatic (HEVC when the PC and the TV both support it, otherwise H.264) or H.264 only |
| Sound | Stereo, or 5.1 surround (offered only if the TV's audio output accepts it) |
| Bitrate | Auto, or 5 to 80 Mbps. Lower it if the picture stutters |
| Show stream statistics | Frame rate, network delay, decoding time, sound layout and delay |
| Quit the game on the PC when the stream ends | On by default |
| Also play sound on the PC | Off by default |

## Known limits

- No AV1 or HDR yet.
- 5.1 surround hasn't been tested on a real surround speaker system yet. No
  7.1 sound.
- Bluetooth headphones add some delay of their own, which the app can't
  remove or show in the statistics.
- Tested with one Xbox Wireless Controller. Several controllers at once, and
  PlayStation controllers, should work but are untested. With several
  controllers, player 1 is the first one used during the stream.
- The Share button can't be used: Fire TV uses it to open Alexa.
- Removing the TV from Sunshine's list of paired devices is done in
  Sunshine's web page: **Unpair** in the app only forgets the PC on the TV.

## Building from source

You need the Vega SDK and CLI (see *Installing*, step 1) and Node.js.

```sh
git clone --recurse-submodules https://github.com/Daniele-Villani/moonlight-vegaos.git
cd moonlight-vegaos
npm install
npm run build:release
```

The packages are written to `build/<architecture>-release/`. Use release
builds for playing: debug builds are much slower and add noticeable input lag.

The native streaming core (`native/MoonlightCore`) is a C++ module built on
[moonlight-common-c](https://github.com/moonlight-stream/moonlight-common-c),
[Mbed TLS](https://github.com/Mbed-TLS/mbedtls) and
[Opus](https://opus-codec.org) (all included as submodules in
`third_party/`). The app around it is React Native for Vega.

## License

Moonlight VegaOS is free software, licensed under the
[GNU General Public License version 3](LICENSE). See [NOTICE](NOTICE) for
credits and third-party components.

Moonlight VegaOS is not affiliated with Amazon, NVIDIA, LizardByte or the
Moonlight project.
