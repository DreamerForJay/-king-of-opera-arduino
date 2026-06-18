#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <SPI.h>

// === 燒錄不同板子時，修改這裡 ===
#define SLAVE_ADDRESS 3  // LCD1 -> 1, LCD2 -> 2, LCD3 -> 3
#define SCREEN_ID 3      // LCD1 -> 1, LCD2 -> 2, LCD3 -> 3

#define TFT_DC 10
#define TFT_CS 8
#define TFT_RST 9

#define SCREEN_W 320
#define SCREEN_H 240
#define TOTAL_W 640
#define TOTAL_H 480

// 品牌配色（沿用 final/make_pptx.js 簡報配色，讓畫面風格跟簡報一致）
#define BRAND_CYAN     ILI9341_CYAN  // 0x07FF，對應簡報的 0x00FFFF
#define BRAND_ORANGE   0xFB20        // 對應簡報的 0xFF6600
#define BRAND_BG       0x08C5        // 對應簡報的 0x0D1B2A 深海軍藍，取代純黑背景
#define BRAND_DARKLINE 0x098A        // 對應簡報的 0x0A3050，用於裝飾外框

#define PLAYER_RADIUS 12
#define ERASE_SIZE (PLAYER_RADIUS * 2 + 2) 

#define READY_CHECK 3   // 對應 master_v5.ino 的 GameState::READY_CHECK
#define MODE_SELECT 4   // 對應 master_v5.ino 的 GameState::MODE_SELECT
#define MODE_BULL 1     // 對應 master_v5.ino 的 GameMode::MODE_BULL
#define MODE_SPOTLIGHT 2 // 對應 master_v5.ino 的 GameMode::MODE_SPOTLIGHT

#define MODE_COUNT 3
const char* MODE_NAMES[MODE_COUNT] = { "CLASSIC", "BULL MODE", "SPOTLIGHT" }; // 跟 master_v5.ino 保持一致，純顯示用

#define BULL_RADIUS 16
#define BULL_ERASE_SIZE (BULL_RADIUS * 2 + 2)

#define SPOTLIGHT_RADIUS 20
#define SPOTLIGHT_COLOR 0xFFE0
#define SPOTLIGHT_ERASE_SIZE (SPOTLIGHT_RADIUS * 2 + 2)

Adafruit_ILI9341 tft = Adafruit_ILI9341(TFT_CS, TFT_DC, TFT_RST);
byte game_state = 0;

int box_left = 10;
int box_top = 10;
int last_box_left = 10;
int last_box_top = 10;
int winner_id = -1;
bool slave_game_over_drawn = false; // 【新增】防止 Slave 結算畫面重複刷新的旗標

int boot_countdown = -1;       // 開機/重置倒數秒數，-1 代表還沒收到
byte shrink_secs_left = 0;     // 下次縮圈剩餘秒數，給 HUD 用
bool countdown_needs_clear = false; // 倒數畫面畫過、但還沒在進入 PLAYING 時清掉文字殘留

byte ready_bitmask = 0;  // READY CHECK 階段收到的準備狀態（bit i = 第 i 位玩家），離開 READY_CHECK 後不會再變動
byte ready_secs_left = 0;
bool ready_repeat_round = false;

byte selected_mode = 0; // MODE_SELECT 期間會變動，離開後不會再被覆寫，PLAYING 直接沿用同一個值，不另外快取
byte mode_secs_left = 0;

int bull_x = 0, bull_y = 0;
byte bull_warning = 0;
struct LocalBullHistory { int x, y; bool has_drawn; };
LocalBullHistory last_bull;

int spotlight_x = 0, spotlight_y = 0;
struct LocalSpotlightHistory { int x, y; bool has_drawn; };
LocalSpotlightHistory last_spotlight;

struct RemotePlayer {
  int x, y;
  double theta;         
  bool alive;
};

struct LocalHistory {
  int x, y; 
  double theta;         
  bool has_drawn;
};

RemotePlayer players[4];
LocalHistory last_players[4];
uint16_t colors[4] = {ILI9341_RED, ILI9341_BLUE, ILI9341_GREEN, ILI9341_YELLOW};

volatile bool data_received = false;

void setup() {
  Wire.begin(SLAVE_ADDRESS);
  Wire.onReceive(receiveEvent);

  tft.begin();
  if (SCREEN_ID == 1) {
    tft.setRotation(3); 
  } else if (SCREEN_ID == 2 || SCREEN_ID == 3) {
    tft.setRotation(1);
  }

  tft.fillScreen(BRAND_BG);
  tft.drawRect(0, 0, SCREEN_W, SCREEN_H, BRAND_DARKLINE); // 裝飾外框，跟縮圈用的遊戲邊界線區分
  resetLocalMemory();

  last_box_left = box_left;
  last_box_top = box_top;
  drawStaticBounds(ILI9341_WHITE);
}

void resetLocalMemory() {
  for(int i = 0; i < 4; i++) {
    last_players[i].x = 0;
    last_players[i].y = 0;
    last_players[i].theta = 0.0;
    last_players[i].has_drawn = false;
  }
  last_bull.has_drawn = false;
  last_spotlight.has_drawn = false;
}

void loop() {
  if (data_received) {
    data_received = false;
    
    if (game_state == 0) { // PLAYING
      if (countdown_needs_clear) {
        countdown_needs_clear = false;
        tft.fillRect(100, 80, 140, 80, BRAND_BG); // 清除倒數畫面留下的「GO」文字殘留
      }

      // 階段 零：縮圈舊邊界抹黑
      if (box_left != last_box_left || box_top != last_box_top) {
        drawStaticBounds(BRAND_BG);
      }

      // 階段 一：集體黑矩形玩家擦除
      for (int i = 0; i < 4; i++) {
        if (last_players[i].has_drawn) {
          int start_x = last_players[i].x - PLAYER_RADIUS - 1;
          int start_y = last_players[i].y - PLAYER_RADIUS - 1;
          tft.fillRect(start_x, start_y, ERASE_SIZE, ERASE_SIZE, BRAND_BG);
        }
      }
      if (selected_mode == MODE_BULL && last_bull.has_drawn) {
        int start_x = last_bull.x - BULL_RADIUS - 1;
        int start_y = last_bull.y - BULL_RADIUS - 1;
        tft.fillRect(start_x, start_y, BULL_ERASE_SIZE, BULL_ERASE_SIZE, BRAND_BG);
      }
      if (selected_mode == MODE_SPOTLIGHT && last_spotlight.has_drawn) {
        int start_x = last_spotlight.x - SPOTLIGHT_RADIUS - 1;
        int start_y = last_spotlight.y - SPOTLIGHT_RADIUS - 1;
        tft.fillRect(start_x, start_y, SPOTLIGHT_ERASE_SIZE, SPOTLIGHT_ERASE_SIZE, BRAND_BG);
      }

      // 階段 二：拉出新收縮邊界的白色邊線
      drawStaticBounds(ILI9341_WHITE);
      
      last_box_left = box_left;
      last_box_top = box_top;

      // 階段 三：集體重繪玩家
      for (int i = 0; i < 4; i++) {
        if (players[i].alive) {
          int local_x = -100;
          int local_y = -100;

          switch (SCREEN_ID) {
            case 1: local_x = players[i].x;                    local_y = players[i].y - SCREEN_H; break;
            case 2: local_x = players[i].x - SCREEN_W;          local_y = players[i].y;             break;
            case 3: local_x = players[i].x - SCREEN_W;          local_y = players[i].y - SCREEN_H; break;
          }

          if (local_x >= -PLAYER_RADIUS && local_x < SCREEN_W + PLAYER_RADIUS &&
              local_y >= -PLAYER_RADIUS && local_y < SCREEN_H + PLAYER_RADIUS) {
            
            drawPlayerRaw(local_x, local_y, players[i].theta, colors[i]);
            last_players[i].x = local_x;
            last_players[i].y = local_y;
            last_players[i].theta = players[i].theta;
            last_players[i].has_drawn = true;
          } else {
            last_players[i].has_drawn = false;
          }
        } else {
          last_players[i].x = 0;
          last_players[i].y = 0; last_players[i].theta = 0.0;
          last_players[i].has_drawn = false;
        }
      }

      if (selected_mode == MODE_BULL) {
        int local_bull_x = -1000, local_bull_y = -1000;
        switch (SCREEN_ID) {
          case 1: local_bull_x = bull_x;            local_bull_y = bull_y - SCREEN_H; break;
          case 2: local_bull_x = bull_x - SCREEN_W;  local_bull_y = bull_y;            break;
          case 3: local_bull_x = bull_x - SCREEN_W;  local_bull_y = bull_y - SCREEN_H; break;
        }
        if (local_bull_x >= -BULL_RADIUS && local_bull_x < SCREEN_W + BULL_RADIUS &&
            local_bull_y >= -BULL_RADIUS && local_bull_y < SCREEN_H + BULL_RADIUS) {
          uint16_t bull_color = bull_warning ? BRAND_ORANGE : ILI9341_WHITE;
          drawBullRaw(local_bull_x, local_bull_y, bull_color);
          last_bull.x = local_bull_x;
          last_bull.y = local_bull_y;
          last_bull.has_drawn = true;
        } else {
          last_bull.has_drawn = false;
        }
      } else {
        last_bull.has_drawn = false;
      }

      if (selected_mode == MODE_SPOTLIGHT) {
        int local_spot_x = -1000, local_spot_y = -1000;
        switch (SCREEN_ID) {
          case 1: local_spot_x = spotlight_x;            local_spot_y = spotlight_y - SCREEN_H; break;
          case 2: local_spot_x = spotlight_x - SCREEN_W;  local_spot_y = spotlight_y;            break;
          case 3: local_spot_x = spotlight_x - SCREEN_W;  local_spot_y = spotlight_y - SCREEN_H; break;
        }
        if (local_spot_x >= -SPOTLIGHT_RADIUS && local_spot_x < SCREEN_W + SPOTLIGHT_RADIUS &&
            local_spot_y >= -SPOTLIGHT_RADIUS && local_spot_y < SCREEN_H + SPOTLIGHT_RADIUS) {
          drawSpotlightRaw(local_spot_x, local_spot_y, SPOTLIGHT_COLOR);
          last_spotlight.x = local_spot_x;
          last_spotlight.y = local_spot_y;
          last_spotlight.has_drawn = true;
        } else {
          last_spotlight.has_drawn = false;
        }
      } else {
        last_spotlight.has_drawn = false;
      }

      // 階段 四：HUD（存活人數、下次縮圈倒數秒數），跟 Master 畫面位置一致
      int alive_count = 0;
      for (int i = 0; i < 4; i++) {
        if (players[i].alive) alive_count++;
      }
      drawAliveHUD(alive_count);
      drawShrinkHUD(shrink_secs_left);
    }
    else if (game_state == READY_CHECK) {
      bool my_ready = (ready_bitmask >> SCREEN_ID) & 1; // SCREEN_ID 剛好等於這片螢幕負責的 player index
      drawReadyStatusRemote(my_ready, ready_secs_left, ready_repeat_round);
    }
    else if (game_state == MODE_SELECT) {
      // 跟 READY_CHECK 不同：選模式是大家共同的選擇，四片螢幕顯示同一個畫面內容
      drawModeSelectRemote(selected_mode, mode_secs_left);
    }
    // 【核心優化】任何時候收到狀態碼 2 (RESET_GAME) 都可以無條件觸發！即便上一局剛結束也沒問題
    else if (game_state == 2) {
      // 開機/重置期間 Master 會用同一個倒數值連送 10 次，這裡只在倒數值真的變化時才整頁重畫，避免閃爍
      static int last_drawn_countdown = -99;
      if (boot_countdown != last_drawn_countdown) {
        last_drawn_countdown = boot_countdown;
        tft.fillScreen(BRAND_BG);
        tft.drawRect(0, 0, SCREEN_W, SCREEN_H, BRAND_DARKLINE);
        resetLocalMemory();
        box_left = 10;
        box_top = 10;
        last_box_left = 10;
        last_box_top = 10;
        slave_game_over_drawn = false; // 重置結算畫面旗標
        drawStaticBounds(ILI9341_WHITE);
        drawCountdownLocal(boot_countdown);
        countdown_needs_clear = true;
      }
    }
    else if (game_state == 1) { // GAME_OVER
      // 【修改】移除 while(1)，改用旗標控制只畫一次，釋放 loop 讓 I2C 能夠時刻接收 Master 的 Reset 命令！
      if (!slave_game_over_drawn) {
        slave_game_over_drawn = true;
        tft.fillScreen(BRAND_BG);
        tft.drawRect(0, 0, SCREEN_W, SCREEN_H, BRAND_DARKLINE);
        tft.setTextSize(5);
        tft.setCursor(80, 100);

        if (winner_id == SCREEN_ID) {
          drawCrown(85, 50, BRAND_ORANGE); // 贏家畫面才畫皇冠
          tft.setTextColor(BRAND_CYAN);
          tft.print("WIN");
        } else {
          tft.setTextColor(ILI9341_RED);
          tft.print("LOSE");
        }
      }
    }
  }
}

void drawBullRaw(int local_x, int local_y, uint16_t color) {
  tft.fillCircle(local_x, local_y, BULL_RADIUS, color); // 實心圓，跟玩家的空心圓明顯不同
}

void drawSpotlightRaw(int local_x, int local_y, uint16_t color) {
  tft.fillCircle(local_x, local_y, SPOTLIGHT_RADIUS, color);
}

void drawModeSelectRemote(byte mode, int secsLeft) {
  static int last_mode = -1;
  static int last_secs = -1;
  if (mode == last_mode && secsLeft == last_secs) return;
  last_mode = mode;
  last_secs = secsLeft;

  tft.fillRect(20, 50, 280, 150, BRAND_BG);

  tft.setTextSize(3);
  tft.setTextColor(BRAND_CYAN);
  tft.setCursor(40, 70);
  tft.print(MODE_NAMES[mode]);

  tft.setTextSize(2);
  tft.setTextColor(BRAND_ORANGE);
  tft.setCursor(40, 160);
  tft.print(secsLeft);
  tft.print("s left");
}

void drawCrown(int x, int y, uint16_t color) {
  tft.fillRect(x, y + 28, 81, 8, color); // 皇冠底座
  tft.fillTriangle(x,      y + 28, x + 27, y + 28, x + 13, y,     color); // 左尖角
  tft.fillTriangle(x + 27, y + 28, x + 54, y + 28, x + 40, y - 5, color); // 中尖角（略高）
  tft.fillTriangle(x + 54, y + 28, x + 81, y + 28, x + 67, y,     color); // 右尖角
}

void drawAliveHUD(int count) {
  byte total = 0; // 實際參賽人數：離開 READY_CHECK 後 ready_bitmask 不會再被覆寫，現場數 bit 就好，不用額外快取
  for (int i = 0; i < 4; i++) {
    if ((ready_bitmask >> i) & 1) total++;
  }

  static int last_drawn_count = -1;
  static int last_drawn_total = -1;
  if (count == last_drawn_count && total == last_drawn_total) return; // 數值沒變就不重畫，避免閃爍與多餘 SPI 流量
  last_drawn_count = count;
  last_drawn_total = total;
  tft.fillRect(255, 2, 63, 20, BRAND_BG);
  tft.setTextSize(2);
  tft.setTextColor(BRAND_CYAN);
  tft.setCursor(257, 4);
  tft.print(count);
  tft.print("/");
  tft.print(total);
}

void drawShrinkHUD(int secs) {
  static int last_drawn = -1;
  if (secs == last_drawn) return;
  last_drawn = secs;
  tft.fillRect(2, 2, 45, 20, BRAND_BG);
  tft.setTextSize(2);
  tft.setTextColor(BRAND_ORANGE);
  tft.setCursor(4, 4);
  tft.print(secs);
  tft.print("s");
}

void drawCountdownLocal(int sec) {
  tft.fillRect(100, 80, 140, 80, BRAND_BG); // 蓋掉上一次倒數文字
  tft.setTextSize(6);
  tft.setTextColor(ILI9341_WHITE);
  if (sec > 0) {
    tft.setCursor(142, 96);
    tft.print(sec);
  } else {
    tft.setCursor(124, 96);
    tft.print("GO");
  }
}

void drawReadyStatusRemote(bool isReady, int secsLeft, bool repeatRound) {
  static int last_ready = -1;
  static int last_secs = -1;
  static int last_repeat = -1;
  int readyVal = isReady ? 1 : 0;
  int repeatVal = repeatRound ? 1 : 0;
  if (readyVal == last_ready && secsLeft == last_secs && repeatVal == last_repeat) return;
  last_ready = readyVal;
  last_secs = secsLeft;
  last_repeat = repeatVal;

  tft.fillRect(20, 50, 280, 150, BRAND_BG);

  tft.setTextSize(4);
  tft.setCursor(40, 60);
  if (isReady) {
    tft.setTextColor(BRAND_CYAN);
    tft.print("READY!");
  } else {
    tft.setTextColor(ILI9341_WHITE);
    tft.print("PRESS TO");
    tft.setCursor(40, 105);
    tft.print("JOIN");
  }

  tft.setTextSize(2);
  tft.setTextColor(BRAND_ORANGE);
  tft.setCursor(40, 160);
  tft.print(secsLeft);
  tft.print("s left");

  if (repeatRound) {
    tft.setTextColor(ILI9341_RED);
    tft.setCursor(40, 180);
    tft.print("NEED 2+ PLAYERS");
  }
}

void drawStaticBounds(uint16_t color) {
  // 決定使用歷史邊界還是最新邊界
  int current_bl = (color == BRAND_BG) ? last_box_left : box_left;
  int current_bt = (color == BRAND_BG) ? last_box_top  : box_top;

  int current_br = TOTAL_W - current_bl;
  int current_bb = TOTAL_H - current_bt;

  switch (SCREEN_ID) {
    case 1: // 左下面板 (X 範疇 0~320, Y 範疇 240~480) [LCD 1]
      if (current_bl < SCREEN_W) {
        // 【核心修正】精準計算垂直線在 LCD 1 螢幕內該出現的局部 Y 起點與長度
        int local_start_y = 0;
        int local_height = SCREEN_H;

        if (current_bt < SCREEN_H) {
          // 如果縮圈頂部還在上面螢幕，線條要從本螢幕最上方(0)出發，但長度要扣除底部的縮圈厚度
          int local_bottom_y = current_bb - SCREEN_H;
          if (local_bottom_y > SCREEN_H) local_bottom_y = SCREEN_H;
          local_height = local_bottom_y - 0;
        } else {
          // 如果縮圈頂部已經縮進本螢幕，起點就要跟著往下掉，長度等於 (底部局部Y - 頂部局部Y)
          local_start_y = current_bt - SCREEN_H;
          int local_bottom_y = current_bb - SCREEN_H;
          local_height = local_bottom_y - local_start_y;
        }

        // 只有長度合法才進行繪製或擦除，絕不越界
        if (local_height > 0 && local_start_y < SCREEN_H) {
          tft.drawFastVLine(current_bl, local_start_y, local_height, color);
        }
      }
      
      // 水平底線判定保持
      if (current_bb >= SCREEN_H && current_bb < TOTAL_H) {
        tft.drawFastHLine(current_bl, current_bb - SCREEN_H, SCREEN_W - current_bl, color);
      }
      break;

    case 2: // 右上面板 (X 範疇 320~640, Y 範疇 0~240) [LCD 2]
      if (current_bt < SCREEN_H) {
        tft.drawFastHLine(0, current_bt, current_br - SCREEN_W, color);
      }
      if (current_br >= SCREEN_W) {
        tft.drawFastVLine(current_br - SCREEN_W, current_bt, SCREEN_H - current_bt, color);
      }
      break;

    case 3: // 右下面板 (X 範疇 320~640, Y 範疇 240~480) [LCD 3]
      if (current_br >= SCREEN_W) {
        tft.drawFastVLine(current_br - SCREEN_W, 0, current_bb - SCREEN_H, color);
      }
      if (current_bb >= SCREEN_H) {
        tft.drawFastHLine(0, current_bb - SCREEN_H, current_br - SCREEN_W, color);
      }
      break;
  }
}

void receiveEvent(int howMany) {
  if (howMany >= 27) {
    // 完整 PLAYING / GAME_OVER 封包（22 bytes 原始欄位 + 3 bytes 公牛座標/警示旗標 + 2 bytes Spotlight 座標）
    game_state = Wire.read();

    uint16_t bl_msb = Wire.read(); uint16_t bl_lsb = Wire.read();
    box_left = (int)((bl_msb << 8) | bl_lsb);

    uint16_t bt_msb = Wire.read(); uint16_t bt_lsb = Wire.read();
    box_top = (int)((bt_msb << 8) | bt_lsb);

    for (int i = 0; i < 4; i++) {
      byte rawX = Wire.read();
      byte rawY = Wire.read();
      byte rawTheta = Wire.read();
      byte statusByte = Wire.read();

      players[i].x = (int)(rawX * 2.6);
      players[i].y = (int)(rawY * 2.6);
      players[i].theta = ((double)rawTheta / 255.0) * (2.0 * M_PI);

      if (game_state == 1) {
        winner_id = (int8_t)statusByte; // 結算模式下，讀取 Winner ID
        players[i].alive = false;
      } else {
        players[i].alive = (statusByte == 1);
      }
    }

    shrink_secs_left = Wire.read(); // 縮圈倒數秒數
    byte rawBullX = Wire.read();
    byte rawBullY = Wire.read();
    bull_warning = Wire.read();
    bull_x = (int)(rawBullX * 2.6); // 跟玩家座標同一套解壓縮
    bull_y = (int)(rawBullY * 2.6);
    byte rawSpotlightX = Wire.read();
    byte rawSpotlightY = Wire.read();
    spotlight_x = (int)(rawSpotlightX * 2.6);
    spotlight_y = (int)(rawSpotlightY * 2.6);
    data_received = true;
  } else if (howMany == 17) {
    // 沿用同一個 17-byte 信封，依 state 決定剩下的 bytes 怎麼解讀
    game_state = Wire.read();
    if (game_state == READY_CHECK) {
      ready_bitmask = Wire.read();
      ready_secs_left = Wire.read();
      ready_repeat_round = Wire.read();
    } else if (game_state == MODE_SELECT) {
      selected_mode = Wire.read();
      mode_secs_left = Wire.read();
    } else {
      // RESET_GAME（=2）：開機/重置倒數封包，byte1 = 倒數秒數
      boot_countdown = Wire.read();
    }
    while (Wire.available() > 0) Wire.read();
    data_received = true;
  } else {
    if (howMany > 0) {
      byte first_byte = Wire.read();
      if (first_byte == 2) { // 隨時攔截 Master Reset 指令 (代碼 2)
        game_state = 2;
        data_received = true;
      }
    }
    while(Wire.available() > 0) Wire.read();
  }
}

void drawPlayerRaw(int local_x, int local_y, double theta, uint16_t color) {
  tft.drawCircle(local_x, local_y, PLAYER_RADIUS, color);
  int line_x = local_x + PLAYER_RADIUS * cos(theta);
  int line_y = local_y + PLAYER_RADIUS * sin(theta);
  tft.drawLine(local_x, local_y, line_x, line_y, color);
}