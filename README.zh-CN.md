# srun-cup-esp32

面向中国石油大学（北京）校园网的 ESP32 Arduino 登录项目。

## 功能

- 自动连接 CUP 校园网开放 SSID
- 自动探测或手动指定 `ac_id`
- 在 ESP32 上执行 Srun challenge / login
- 串口持续打印 Wi-Fi 状态

## 硬件与工具

- 开发板：ESP32 / ESP32-S3 系列
- 串口：`COM4`
- Arduino CLI：`arduino-cli.exe`
- 默认 FQBN：`esp32:esp32:esp32s3`

如果你的板子型号不同，请修改 `flash-com4.ps1` 里的 FQBN。

## 配置

1. 打开 [main/Config.h](main/Config.h)
2. 替换占位符：
   - `SRUN_USERNAME`
   - `SRUN_PASSWORD`
3. 如果校园网 `ac_id` 不是 1，再修改 `SRUN_AC_ID`
4. 如果账号本身带有后缀，直接把完整用户名写进 `SRUN_USERNAME`

## 编译与烧录

一键执行：

```powershell
.\flash-com4.ps1
```

脚本会依次完成：

1. 编译
2. 烧录到 `COM4`
3. 打开串口监视器，波特率 `115200`

如果只想编译烧录，不打开监视器：

```powershell
.\flash-com4.ps1 -SkipMonitor
```

## 串口命令

烧录完成后，可在串口监视器输入：

- `wifi status`
- `wifi scan`
- `wifi reconnect`
- `wifi on`
- `wifi off`

## 说明

- 账号密码只放在 `main/Config.h` 里，不要提交到仓库。
- 代码为了兼容性对 TLS 使用了 `setInsecure()`。
- 登录参数已按 CUP 的 Srun 门户做了适配，如果校园网门户变更，可能需要调整。
- 代码不会再自动尝试 operator 后缀，用户名按配置原样使用。
