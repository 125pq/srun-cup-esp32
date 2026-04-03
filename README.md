# srun-cup-esp32

Arduino ESP32 project for CUP campus network login using the Srun portal.

## What it does

- Connects to CUP open campus Wi-Fi SSIDs
- Detects or uses the configured `ac_id`
- Performs Srun challenge/login with the ESP32
- Prints Wi-Fi status over Serial for continuous monitoring

## Hardware and Tooling

- Board: ESP32 / ESP32-S3 family
- Serial port: `COM4`
- Arduino CLI: `arduino-cli.exe`
- FQBN used by default: `esp32:esp32:esp32s3`

If your board variant differs, change the FQBN in `flash-com4.ps1`.

## Setup

1. Open `main/Config.h`.
2. Replace the placeholder credentials:
   - `SRUN_USERNAME`
   - `SRUN_PASSWORD`
3. If your campus uses a different `ac_id`, change `SRUN_AC_ID`.
4. If your account already contains a suffix, put the full username in `SRUN_USERNAME`.

## Build and Flash

Use the one-step script:

```powershell
.\flash-com4.ps1
```

This will:

1. Compile the sketch
2. Upload it to `COM4`
3. Open the serial monitor at `115200`

To skip the monitor step:

```powershell
.\flash-com4.ps1 -SkipMonitor
```

## Serial Commands

After upload, you can send these commands in Serial Monitor:

- `wifi status`
- `wifi scan`
- `wifi reconnect`
- `wifi on`
- `wifi off`

## Notes

- Credentials are stored only in `main/Config.h` and are not pushed by default unless you commit them.
- The sketch uses `setInsecure()` for TLS compatibility on ESP32.
- Login parameters are tuned for CUP's Srun portal and may need adjustment if the campus portal changes.
- The sketch uses the username exactly as configured and does not auto-guess operator suffixes.
