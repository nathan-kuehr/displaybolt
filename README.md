<p align="center">
  <br/>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-green.svg?color=3F51B5&style=for-the-badge&label=License&logoColor=000000&labelColor=ececec" alt="License: MIT"></a>
  <img src="https://img.shields.io/badge/sender-macOS-black.svg?style=for-the-badge&logo=apple&labelColor=ececec&color=000000&logoColor=000000" alt="Sender: macOS">
  <img src="https://img.shields.io/badge/receiver-Linux-FCC624.svg?style=for-the-badge&logo=linux&labelColor=ececec&logoColor=000000" alt="Receiver: Linux">
  <img src="https://img.shields.io/badge/link-Thunderbolt-6E2CF2.svg?style=for-the-badge&logo=thunderbolt&labelColor=ececec&logoColor=000000" alt="Link: Thunderbolt">
  <br/>
  <br/>
</p>



<h1 align="center">⚡ DisplayBolt</h1>

<h3 align="center">Turn your old iMac into an external display for your Apple Silicon Mac - over a single Thunderbolt cable.</h3>

<p align="center">
  <a href="#-setup">Setup</a> ·
  <a href="#-usage">Usage</a> ·
  <a href="#-how-it-works">How it works</a> ·
  <a href="#-contributing">Contributing</a>
</p>

<br/>

> [!WARNING]
> This is just a hobby project, under active development. Expect bugs and breaking changes.
> The sender uses Apple's private `CGVirtualDisplay` API, which may break with any macOS update.

## 💡 Why?

Apple's *Target Display Mode* only works with Intel Macs from 2019 or earlier. That annoyed me a lot since I just upgraded to a Silicon MacBook, which is why I built DisplayBolt.

A lightweight sender on the MacBook captures the screen and streams it over a Thunderbolt network bridge to the old iMac. There, a small Linux receiver writes the pixels straight to the LCD panel via DRM/KMS - no X11, no Wayland, no compositor. The result: almost no latency, just like the old *Target Display Mode*.

## ✨ Features

| Feature | Status |
| :--- | :---: |
| **Extend** - virtual 2560×1440 display you can arrange like any monitor | ✅ |
| **Mirror** - shows the Mac's built-in screen (boxed to 16:9) | 🚧 |
| _Audio_ | ❌  |
| _Senders for Linux / Windows_ | ❌ |



##  Requirements

| | |
| :--- | :--- |
| **Sender** | Apple Silicon Mac, macOS with ScreenCaptureKit, Xcode |
| **Receiver** | iMac with Thunderbolt (tested: 27" Late 2013), Debian 13 without desktop, `libdrm` |
| **Cable** | Apple Thunderbolt 3 to Thunderbolt 2 adapter + Thunderbolt cable (this is the setup I tested) |

> [!NOTE]
> Measured throughput on the test setup: **9.66 Gbit/s** (iperf3). A raw 2560×1440 frame at 60 Hz needs about 7.1 Gbit/s - DisplayBolt currently only sends the (raw) tiles that actually changed.

## 🔧 Setup

### 1. Network over Thunderbolt

**iMac** - append to `/etc/network/interfaces`:

```
allow-hotplug thunderbolt0
iface thunderbolt0 inet static
    address 10.0.0.2/24
```

```bash
echo thunderbolt_net | sudo tee /etc/modules-load.d/thunderbolt.conf
```

**MacBook** - *System Settings → Network → Thunderbolt Bridge → Details → TCP/IP*: configure IPv4 manually, e.g. `10.0.0.1`, subnet `255.255.255.0`, no router.

Check the link:

```bash
ping 10.0.0.2
iperf3 -c 10.0.0.2      # with iperf3 -s running on the iMac
```

### 2. Receiver (iMac)

```bash
sudo apt install build-essential pkg-config libdrm-dev
cd receiver
gcc -O2 -Wall *.c -o recv $(pkg-config --cflags --libs libdrm)
```

The receiver needs to become DRM master, so no display server may be running:

```bash
sudo systemctl set-default multi-user.target   # boot into the text console
```

### 3. Sender (MacBook)

Open `main.swift` in Xcode, set the `.h` file in `sender/` as the *Objective-C Bridging Header* and build. Grant *Screen Recording* permission on first launch.

## 🚀 Usage

On the iMac, run the receiver from a local text console (not over SSH):

```bash
sudo ./recv
```

On the MacBook:

```bash
./displaybolt extend 10.0.0.2     # use the iMac as a second display
./displaybolt mirror 10.0.0.2     # mirror the built-in screen (buggy)
```

Switch modes by restarting the sender - the receiver keeps running and accepts the next connection. `Ctrl+C` on the receiver restores the console.

## ⚙️ How it works

```
 MacBook (Apple Silicon)                          iMac (Linux)
┌───────────────────────────┐   Thunderbolt    ┌──────────────────────────┐
│ virtual display / screen  │   IP bridge      │ TCP receiver             │
│   → ScreenCaptureKit      │   ~10 Gbit/s     │   → shadow buffer        │
│   → 32×32 tile diff       │ ───────────────► │   → double-buffered KMS  │
│   → raw BGRA tiles / TCP  │                  │   → page flip on vblank  │
└───────────────────────────┘                  └──────────────────────────┘
```

## 🤝 Contributing

Help is more than welcome! Some ideas:

- a sender for Linux or Windows
- automatic detection of the iMac and network setup
- audio forwarding
- fixing mirror mode

Feel free to open an issue or a pull request.

## 📄 License

[MIT](LICENSE)
