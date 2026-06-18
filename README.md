# King of Opera — Arduino 復刻版

多螢幕分散式對戰遊戲「歌劇之王」（致敬《King of Opera - Party Game!》by Tuokio Inc.）的 Arduino 復刻版。1 顆 Master + 3 顆 Slave Arduino，各自驅動一片 ILI9341 TFT，透過 I2C 即時同步，拼成 640×480 的虛擬大舞台，4 名玩家用單一按鈕在「持續自轉」的角色上抓準時機衝刺，把對手撞出逐漸縮小的場地。

NCUE「1142 微處理機技術」課程期末專案。

## 專案結構

| 資料夾 | 內容 |
|---|---|
| `original/` | 最初版本：Master 跑物理運算，3 個 Slave 被動繪圖 |
| `v2/` | UI 優化版：開場倒數、存活人數/縮圈倒數 HUD、結算畫面皇冠裝飾、整體配色 |
| `v3/` | 在 v2 基礎上加入 READY CHECK：開局前讓玩家自行決定要不要參賽，支援 2~4 人彈性入場 |
| `v4/` | 在 v3 基礎上加入可選遊戲模式（Classic / Bull Mode）與公牛 NPC：鎖定最近玩家、閃爍預告後衝刺，碰到即淘汰 |
| `v5/` | 在 v4 基礎上加入第三種模式 Spotlight：場上的聚光燈搶到 +1 分並立刻換新位置，玩家出界改成傳送回場內、不淘汰，時間到分數最高者勝 |

各版本中 `masterX/` 是燒錄到 Master 板的程式，`slaveX/` 是燒錄到 3 片 Slave 板的程式（同一份檔案，差異只在 `#define SLAVE_ADDRESS`/`SCREEN_ID` 改成 1/2/3）。

> 注意：`original`/`v2`/`v3` 在 `main` 分支上；`v4` 起的每個版本都各自開一個獨立 branch（不 merge 回 main）。這個 branch 是 `v5-spotlight-mode`，從 `v4` 分支接出去。

## 快速開始

用 [Arduino CLI](https://arduino.github.io/arduino-cli/) 編譯（以 `v3` 為例）：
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
