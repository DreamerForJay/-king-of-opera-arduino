# King of Opera — Arduino 復刻版

多螢幕分散式對戰遊戲「歌劇之王」（致敬《King of Opera - Party Game!》by Tuokio Inc.）的 Arduino 復刻版。1 顆 Master + 3 顆 Slave Arduino，各自驅動一片 ILI9341 TFT，透過 I2C 即時同步，拼成 640×480 的虛擬大舞台，4 名玩家用單一按鈕在「持續自轉」的角色上抓準時機衝刺，把對手撞出逐漸縮小的場地。

NCUE「1142 微處理機技術」課程期末專案。

## 專案結構

| 資料夾 | 內容 |
|---|---|
| `original/` | 最初版本：Master 跑物理運算，3 個 Slave 被動繪圖 |
| `v2/` | UI 優化版：開場倒數、存活人數/縮圈倒數 HUD、結算畫面皇冠裝飾、整體配色 |
| `v3/` | 在 v2 基礎上加入 READY CHECK：開局前讓玩家自行決定要不要參賽，支援 2~4 人彈性入場 |
| `docs/` | 系統規格書（含 I2C 封包格式、狀態機、Q&A）與架構圖 |
| `操作說明.md` | 實機接線、燒錄、開機玩法、疑難排解 |

各版本中 `masterX/` 是燒錄到 Master 板的程式，`slaveX/` 是燒錄到 3 片 Slave 板的程式（同一份檔案，差異只在 `#define SLAVE_ADDRESS`/`SCREEN_ID` 改成 1/2/3）。

## 快速開始

1. 接線、材料清單、燒錄對照表：見 [`操作說明.md`](操作說明.md)
2. 系統架構、I2C 封包設計、核心演算法：見 [`docs/spec_v2.md`](docs/spec_v2.md)
3. 用 [Arduino CLI](https://arduino.github.io/arduino-cli/) 編譯（以 `v3` 為例）：
   ```
   arduino-cli compile --fqbn arduino:avr:uno v3/master_v3
   arduino-cli compile --fqbn arduino:avr:uno v3/slave1_v3
   ```

## 硬體

- 4 × Arduino Uno / Nano（ATmega328P）
- 4 × 2.2 吋 ILI9341 SPI TFT 顯示模組（320×240）
- 4 × 按鈕（全部接在 Master 板上）
- I2C 共用匯流排（SDA/SCL/GND）連接四片板子

## 依賴函式庫

- [Adafruit GFX Library](https://github.com/adafruit/Adafruit-GFX-Library)
- [Adafruit ILI9341](https://github.com/adafruit/Adafruit_ILI9341)
- `Wire`、`SPI`（Arduino 內建）
