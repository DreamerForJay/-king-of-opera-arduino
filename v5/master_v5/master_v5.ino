#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <SPI.h>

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

// 玩家半徑 12
#define PLAYER_RADIUS 12
#define ERASE_SIZE (PLAYER_RADIUS * 2 + 2) 

#define ROTATE_SPEED 0.08  
#define DASH_SPEED 12      

const int BTN_PINS[4] = {2, 3, 4, 5};

enum GameState { PLAYING, GAME_OVER, RESET_GAME, READY_CHECK, MODE_SELECT }; // 0,1,2,3,4
byte current_state = READY_CHECK;
bool game_over_screen_drawn = false; // 【新增】防止 Game Over 畫面重複刷新的旗標

// --- READY CHECK（準備確認）用的狀態 ---
bool ready[4] = {false, false, false, false};      // 每位玩家是否已按下準備
bool lastBtn[4] = {HIGH, HIGH, HIGH, HIGH};         // 上一輪按鈕讀值，用來偵測「剛按下」
unsigned long lastToggleTime[4] = {0, 0, 0, 0};     // 每顆按鈕上次切換時間，做簡單防彈跳
unsigned long ready_phase_start = 0;                // 這一輪 READY 倒數開始的時間
bool repeat_round = false;                          // 上一輪準備人數不足，這輪要顯示「還需要更多人」

// --- MODE_SELECT（選遊戲模式）用的狀態：架構刻意設計成可擴充，加新模式只需要改 MODE_COUNT/MODE_NAMES ---
#define MODE_COUNT 3
enum GameMode { MODE_CLASSIC = 0, MODE_BULL = 1, MODE_SPOTLIGHT = 2 };
const char* MODE_NAMES[MODE_COUNT] = { "CLASSIC", "BULL MODE", "SPOTLIGHT" };
byte selected_mode = MODE_CLASSIC;          // 選模式期間會變動；離開後不會再被改寫，PLAYING 直接沿用同一個變數
unsigned long mode_select_start = 0;

// --- 3‧2‧1‧GO 倒數用的狀態（從原本 setup() 裡的 blocking 迴圈改成非阻塞）---
unsigned long countdown_phase_start = 0;

// --- 公牛 NPC（只在 selected_mode==MODE_BULL 時生效）---
#define BULL_RADIUS 16
#define BULL_SPEED 10
#define BULL_IDLE_MS 1000
#define BULL_TELEGRAPH_MS 500
enum BullState { BULL_IDLE, BULL_TELEGRAPH, BULL_CHARGING };
struct Bull {
  double x, y;
  double vx, vy;
  double target_x, target_y; // 鎖定目標的「座標快照」，不是玩家編號
  byte state;
  unsigned long phase_start;
};
Bull bull;
struct LocalBullHistory { int x, y; bool has_drawn; };
LocalBullHistory last_bull;

// --- Spotlight（聚光燈計分，只在 selected_mode==MODE_SPOTLIGHT 時生效）---
#define SPOTLIGHT_RADIUS 20
#define SPOTLIGHT_COLOR 0xFFE0   // 亮黃色，跟玩家空心圓、公牛的白/橘危險圓明顯不同
#define SPOTLIGHT_MATCH_MS 60000UL // 比賽時長，預設 60 秒，之後可調
double spotlight_x, spotlight_y;
struct LocalSpotlightHistory { int x, y; bool has_drawn; };
LocalSpotlightHistory last_spotlight;
int score[4] = {0, 0, 0, 0};
unsigned long spotlight_match_start = 0;

int box_left = 10;
int box_right = TOTAL_W - 10;
int box_top = 10;
int box_bottom = TOTAL_H - 10;

int last_box_left = 10;
int last_box_top = 10;

unsigned long last_shrink_time = 0;
const unsigned long SHRINK_INTERVAL = 10000; // 10秒
const int SHRINK_AMOUNT = 15;                

int8_t winner_id = -1;

struct Player {
  double x, y;
  double theta;         
  bool is_dash;
  bool alive;
  double vx, vy;        
  uint16_t color;
};

Player players[4] = {
  {240, 160, 0.0, false, true, 0, 0, ILI9341_RED},
  {240, 320, 0.0, false, true, 0, 0, ILI9341_BLUE},
  {400, 160, 0.0, false, true, 0, 0, ILI9341_GREEN},
  {400, 320, 0.0, false, true, 0, 0, ILI9341_YELLOW}
};

struct LocalMasterHistory {
  int x, y;
  double theta;
  bool has_drawn;
};
LocalMasterHistory last_players[4];

Adafruit_ILI9341 tft = Adafruit_ILI9341(TFT_CS, TFT_DC, TFT_RST);

void setup() {
  Serial.begin(9600);
  Wire.begin();
  randomSeed(analogRead(A0)); // Spotlight 重生/玩家傳送用得到 random()，用未接線的類比腳位取亂數種子，否則每次開機序列都一樣

  for (int i = 0; i < 4; i++) {
    pinMode(BTN_PINS[i], INPUT_PULLUP);
    last_players[i].x = 0;
    last_players[i].y = 0;
    last_players[i].theta = 0.0;
    last_players[i].has_drawn = false;
  }

  tft.begin();
  tft.setRotation(3);
  tft.fillScreen(BRAND_BG);
  tft.drawRect(0, 0, SCREEN_W, SCREEN_H, BRAND_DARKLINE); // 裝飾外框，跟縮圈用的遊戲邊界線區分

  last_box_left = box_left;
  last_box_top = box_top;
  drawStaticBounds(0, ILI9341_WHITE); 

  last_shrink_time = millis();

  // 進入 READY CHECK：開局前給玩家一段時間決定要不要參賽，按鈕讀取在 loop() 裡非阻塞進行
  ready_phase_start = millis();
}

void loop() {
  if (current_state == READY_CHECK) {
    // 邊緣偵測：按下那一瞬間才切換 ready[]，按住不放也只算一次；50ms 內的重複觸發視為彈跳，忽略
    for (int i = 0; i < 4; i++) {
      bool reading = digitalRead(BTN_PINS[i]);
      if (reading == LOW && lastBtn[i] == HIGH && millis() - lastToggleTime[i] > 50) {
        ready[i] = !ready[i];
        lastToggleTime[i] = millis();
      }
      lastBtn[i] = reading;
    }

    int secs_left = 10 - (int)((millis() - ready_phase_start) / 1000);
    if (secs_left < 0) secs_left = 0;

    byte ready_bitmask = 0;
    for (int i = 0; i < 4; i++) {
      if (ready[i]) ready_bitmask |= (1 << i);
    }

    // 廣播 READY CHECK 封包（沿用既有 17 bytes 信封：state + bitmask + 剩餘秒數 + repeat旗標 + 補零）
    for (byte address = 1; address <= 3; address++) {
      Wire.beginTransmission(address);
      Wire.write(READY_CHECK);
      Wire.write(ready_bitmask);
      Wire.write((byte)secs_left);
      Wire.write(repeat_round ? 1 : 0);
      for (int i = 0; i < 13; i++) Wire.write(0);
      Wire.endTransmission();
    }

    drawReadyStatusLocal(ready[0], secs_left, repeat_round);

    if (millis() - ready_phase_start >= 10000UL) {
      int ready_count = 0;
      for (int i = 0; i < 4; i++) {
        if (ready[i]) ready_count++;
      }

      if (ready_count >= 2) {
        for (int i = 0; i < 4; i++) players[i].alive = ready[i];
        tft.fillRect(20, 50, 280, 150, BRAND_BG); // 清掉 READY 畫面殘留，countdown 的清除矩形比這個小，蓋不到
        current_state = MODE_SELECT;
        mode_select_start = millis();
      } else {
        repeat_round = true;        // 人數不足，畫面改顯示「還需要更多人」
        ready_phase_start = millis(); // 只重設時間，ready[] 保持原樣
      }
    }
  }
  else if (current_state == MODE_SELECT) {
    // 只有準備好要參賽的玩家按鈕才能切換模式，邊緣偵測+防彈跳跟 READY_CHECK 同一套
    for (int i = 0; i < 4; i++) {
      bool reading = digitalRead(BTN_PINS[i]);
      if (ready[i] && reading == LOW && lastBtn[i] == HIGH && millis() - lastToggleTime[i] > 50) {
        selected_mode = (selected_mode + 1) % MODE_COUNT;
        lastToggleTime[i] = millis();
      }
      lastBtn[i] = reading;
    }

    int secs_left = 5 - (int)((millis() - mode_select_start) / 1000);
    if (secs_left < 0) secs_left = 0;

    // 廣播選模式封包（沿用既有 17 bytes 信封：state + selected_mode + 剩餘秒數 + 補零）
    for (byte address = 1; address <= 3; address++) {
      Wire.beginTransmission(address);
      Wire.write(MODE_SELECT);
      Wire.write(selected_mode);
      Wire.write((byte)secs_left);
      for (int i = 0; i < 14; i++) Wire.write(0);
      Wire.endTransmission();
    }

    drawModeSelectLocal(selected_mode, secs_left);

    if (millis() - mode_select_start >= 5000UL) {
      tft.fillRect(20, 50, 280, 150, BRAND_BG); // 清掉選模式畫面殘留，倒數的清除矩形比這個小，蓋不到
      current_state = RESET_GAME;
      countdown_phase_start = millis();
    }
  }
  else if (current_state == RESET_GAME) {
    // 非阻塞版「3‧2‧1‧GO」：用經過的時間算現在該顯示哪個數字，每個數字停留約 700ms
    unsigned long elapsed = millis() - countdown_phase_start;
    int step = elapsed / 700;
    int digit = 3 - step;
    if (digit < 0) digit = 0;

    drawCountdownLocal(digit);

    for (byte address = 1; address <= 3; address++) {
      Wire.beginTransmission(address);
      Wire.write(RESET_GAME);
      Wire.write((byte)digit);
      for (int i = 0; i < 15; i++) Wire.write(0);
      Wire.endTransmission();
    }

    if (step >= 4) { // GO 已經顯示完一輪 700ms，正式進入遊戲
      tft.fillRect(100, 80, 140, 80, BRAND_BG); // 清除「GO」文字殘留，避免疊在遊戲畫面上
      current_state = PLAYING;
      game_over_screen_drawn = false; // 重置結算畫面旗標
      last_shrink_time = millis();

      // 公牛重生到場地中心，跟模式無關——Classic 模式下面的 AI/碰撞邏輯不會被執行，公牛就只是靜止不動
      bull.x = (box_left + box_right) / 2.0;
      bull.y = (box_top + box_bottom) / 2.0;
      bull.vx = 0; bull.vy = 0;
      bull.state = BULL_IDLE;
      bull.phase_start = millis();
      last_bull.has_drawn = false;

      // Spotlight 重生到場地中心、分數清零，跟模式無關——Classic/Bull 模式下面的計分邏輯不會被執行
      spotlight_x = (box_left + box_right) / 2.0;
      spotlight_y = (box_top + box_bottom) / 2.0;
      last_spotlight.has_drawn = false;
      for (int i = 0; i < 4; i++) score[i] = 0;
      spotlight_match_start = millis();
    }
  }
  else if (current_state == PLAYING) {
    // 每 10 秒自動縮圈
    if (millis() - last_shrink_time >= SHRINK_INTERVAL) {
      last_shrink_time = millis();
      
      drawStaticBounds(0, BRAND_BG);
      
      box_left += SHRINK_AMOUNT;
      box_right -= SHRINK_AMOUNT;
      box_top += SHRINK_AMOUNT;
      box_bottom -= SHRINK_AMOUNT;
      
      if (box_left >= box_right) box_left = box_right - 20;
      if (box_top >= box_bottom) box_top = box_bottom - 20;
    }

    // 1. 核心物理邏輯
    for (int i = 0; i < 4; i++) {
      if (!players[i].alive) continue;

      if (digitalRead(BTN_PINS[i]) == LOW && !players[i].is_dash) {
        players[i].is_dash = true;
        players[i].vx = DASH_SPEED * cos(players[i].theta);
        players[i].vy = DASH_SPEED * sin(players[i].theta);
      }

      if (players[i].is_dash) {
        players[i].x += players[i].vx;
        players[i].y += players[i].vy;
        players[i].vx *= 0.88; 
        players[i].vy *= 0.88;
        if (abs(players[i].vx) < 0.8 && abs(players[i].vy) < 0.8) {
          players[i].is_dash = false;
        }
      } else {
        players[i].theta += ROTATE_SPEED;
        if (players[i].theta > 2 * M_PI) players[i].theta -= 2 * M_PI;
      }

      // 出局判定：玩家圓圈「邊緣（圓周）」碰到或超出邊界就死（Spotlight 模式例外：傳送回場內，不淘汰）
      if ((players[i].x - PLAYER_RADIUS) <= box_left || (players[i].x + PLAYER_RADIUS) >= box_right ||
          (players[i].y - PLAYER_RADIUS) <= box_top  || (players[i].y + PLAYER_RADIUS) >= box_bottom) {
        if (selected_mode == MODE_SPOTLIGHT) {
          players[i].x = random(box_left + PLAYER_RADIUS, box_right - PLAYER_RADIUS);
          players[i].y = random(box_top + PLAYER_RADIUS, box_bottom - PLAYER_RADIUS);
          players[i].vx = 0; players[i].vy = 0;
          players[i].is_dash = false;
        } else {
          players[i].alive = false;
        }
      }
    }

    // 1b. 公牛 AI 邏輯（只有 Bull Mode 才跑；放在玩家移動之後，這樣公牛跟玩家才是「同一個 tick 的位置」再做碰撞判定）
    if (selected_mode == MODE_BULL) {
      unsigned long bull_elapsed = millis() - bull.phase_start;

      if (bull.state == BULL_IDLE) {
        if (bull_elapsed >= BULL_IDLE_MS) {
          int nearest = -1;
          double best_d2 = 1e18;
          for (int i = 0; i < 4; i++) {
            if (!players[i].alive) continue;
            double dx = players[i].x - bull.x;
            double dy = players[i].y - bull.y;
            double d2 = dx * dx + dy * dy;
            if (d2 < best_d2) { best_d2 = d2; nearest = i; }
          }
          if (nearest != -1) {
            bull.target_x = players[nearest].x; // 存座標快照，不是存玩家編號
            bull.target_y = players[nearest].y;
            bull.state = BULL_TELEGRAPH;
            bull.phase_start = millis();
          }
        }
      } else if (bull.state == BULL_TELEGRAPH) {
        if (bull_elapsed >= BULL_TELEGRAPH_MS) {
          double dx = bull.target_x - bull.x;
          double dy = bull.target_y - bull.y;
          double dist = sqrt(dx * dx + dy * dy);
          if (dist < 0.001) dist = 0.001; // 防除以 0
          bull.vx = BULL_SPEED * (dx / dist);
          bull.vy = BULL_SPEED * (dy / dist);
          bull.state = BULL_CHARGING;
          bull.phase_start = millis();
        }
      } else if (bull.state == BULL_CHARGING) {
        bull.x += bull.vx;
        bull.y += bull.vy;
        bull.vx *= 0.88;
        bull.vy *= 0.88;

        // 反彈用即時的場地邊界（會隨縮圈變動），不要用固定值
        if (bull.x - BULL_RADIUS <= box_left)   { bull.x = box_left + BULL_RADIUS;   bull.vx = -bull.vx; }
        if (bull.x + BULL_RADIUS >= box_right)  { bull.x = box_right - BULL_RADIUS;  bull.vx = -bull.vx; }
        if (bull.y - BULL_RADIUS <= box_top)    { bull.y = box_top + BULL_RADIUS;    bull.vy = -bull.vy; }
        if (bull.y + BULL_RADIUS >= box_bottom) { bull.y = box_bottom - BULL_RADIUS; bull.vy = -bull.vy; }

        if (abs(bull.vx) < 0.8 && abs(bull.vy) < 0.8) {
          bull.state = BULL_IDLE;
          bull.phase_start = millis();
        }
      }
    }

    // 2. 碰撞判定
    for (int i = 0; i < 4; i++) {
      for (int j = i + 1; j < 4; j++) {
        if (!players[i].alive || !players[j].alive) continue;
        double dx = players[j].x - players[i].x;
        double dy = players[j].y - players[i].y;
        double dist = sqrt(dx*dx + dy*dy);
        double minDist = PLAYER_RADIUS * 2;

        if (dist < minDist) {
          double overlap = minDist - dist;
          double nx = dx / dist;
          double ny = dy / dist;

          players[i].x -= nx * (overlap / 2.0);
          players[i].y -= ny * (overlap / 2.0);
          players[j].x += nx * (overlap / 2.0);
          players[j].y += ny * (overlap / 2.0);

          players[i].vx = -nx * DASH_SPEED * 0.8;
          players[i].vy = -ny * DASH_SPEED * 0.8;
          players[j].vx = nx * DASH_SPEED * 0.8;
          players[j].vy = ny * DASH_SPEED * 0.8;
          
          players[i].is_dash = true;
          players[j].is_dash = true;
        }
      }
    }

    // 2b. 公牛碰撞判定（只有 Bull Mode 才跑；只負責設 alive=false，不動 alive_count/winner_id 的計算）
    if (selected_mode == MODE_BULL) {
      for (int i = 0; i < 4; i++) {
        if (!players[i].alive) continue;
        double dx = players[i].x - bull.x;
        double dy = players[i].y - bull.y;
        double dist = sqrt(dx * dx + dy * dy);
        if (dist < (PLAYER_RADIUS + BULL_RADIUS)) {
          players[i].alive = false;
        }
      }
    }

    // 1c. Spotlight 計分判定（只有 Spotlight Mode 才跑；搶第一個碰到的人得分，之後立刻換新位置）
    if (selected_mode == MODE_SPOTLIGHT) {
      for (int i = 0; i < 4; i++) {
        if (!ready[i]) continue;
        double dx = players[i].x - spotlight_x;
        double dy = players[i].y - spotlight_y;
        double dist = sqrt(dx * dx + dy * dy);
        if (dist < (PLAYER_RADIUS + SPOTLIGHT_RADIUS)) {
          score[i]++;
          spotlight_x = random(box_left + SPOTLIGHT_RADIUS, box_right - SPOTLIGHT_RADIUS);
          spotlight_y = random(box_top + SPOTLIGHT_RADIUS, box_bottom - SPOTLIGHT_RADIUS);
          break; // 同一個 tick 只給第一個碰到的人加分
        }
      }
    }

    int alive_count = 0;
    int last_alive_index = -1;
    for (int i = 0; i < 4; i++) {
      if (players[i].alive) {
        alive_count++;
        last_alive_index = i;
      }
    }
    
    if (alive_count <= 1) {
      current_state = GAME_OVER;
      winner_id = last_alive_index;
    }

    // Spotlight 模式的時間到判定：分數最高的人贏（只看 ready[] 裡的參賽者）
    if (selected_mode == MODE_SPOTLIGHT && millis() - spotlight_match_start >= SPOTLIGHT_MATCH_MS) {
      int best_score = -1, best_i = -1;
      for (int i = 0; i < 4; i++) {
        if (!ready[i]) continue;
        if (score[i] > best_score) { best_score = score[i]; best_i = i; }
      }
      current_state = GAME_OVER;
      winner_id = best_i;
    }

    // 3. I2C 廣播 (27 Bytes：22 Bytes 尾端多 5 bytes 公牛座標/警示旗標 + Spotlight 座標)
    long shrink_ms_left = (long)SHRINK_INTERVAL - (long)(millis() - last_shrink_time);
    if (shrink_ms_left < 0) shrink_ms_left = 0;
    byte shrink_secs_left = (byte)(shrink_ms_left / 1000);

    byte bull_warning = (bull.state != BULL_IDLE) ? 1 : 0; // 預告中或衝刺中都算警示色，不分辨兩者
    byte sendBullX = (byte)(bull.x / 2.6);
    byte sendBullY = (byte)(bull.y / 2.6);
    byte sendSpotlightX = (byte)(spotlight_x / 2.6);
    byte sendSpotlightY = (byte)(spotlight_y / 2.6);

    for (byte address = 1; address <= 3; address++) {
      Wire.beginTransmission(address);
      Wire.write(current_state);

      Wire.write((byte)(box_left >> 8));    Wire.write((byte)(box_left & 0xFF));
      Wire.write((byte)(box_top >> 8));     Wire.write((byte)(box_top & 0xFF));

      for (int i = 0; i < 4; i++) {
        byte sendX = (byte)(players[i].x / 2.6);
        byte sendY = (byte)(players[i].y / 2.6);
        byte sendTheta = (byte)((players[i].theta / (2.0 * M_PI)) * 255.0);

        byte statusByte = 0;
        if (current_state == GAME_OVER) {
          statusByte = (byte)winner_id;
        } else {
          statusByte = players[i].alive ? 1 : 0;
        }

        Wire.write(sendX);
        Wire.write(sendY);
        Wire.write(sendTheta);
        Wire.write(statusByte);
      }

      Wire.write(shrink_secs_left); // 縮圈倒數秒數，給 HUD 用
      Wire.write(sendBullX);
      Wire.write(sendBullY);
      Wire.write(bull_warning);
      Wire.write(sendSpotlightX);
      Wire.write(sendSpotlightY);
      Wire.endTransmission();
    }

    // 4. Master 渲染自身 LCD 0
    renderLocalScreen(0);

    // 5. HUD：存活人數（右上角）、下次縮圈倒數秒數（左上角）
    drawAliveHUD(alive_count);
    drawShrinkHUD(shrink_secs_left);
  }
  else if (current_state == GAME_OVER) {
    // 【修改】移除 while(1)，改用旗標只畫一次，讓 loop 保持運作，以便下次 Reset 時能重新運作
    if (!game_over_screen_drawn) {
      game_over_screen_drawn = true;
      tft.fillScreen(BRAND_BG);
      tft.drawRect(0, 0, SCREEN_W, SCREEN_H, BRAND_DARKLINE);
      tft.setTextSize(5);
      tft.setCursor(80, 100);
      
      if (winner_id == 0) {
        drawCrown(85, 50, BRAND_ORANGE); // 贏家畫面才畫皇冠
        tft.setTextColor(BRAND_CYAN);
        tft.print("WIN");
      } else {
        tft.setTextColor(ILI9341_RED);
        tft.print("LOSE");
      }
    }
    
    // 【新增】在遊戲結束期間，依然高頻向 Slave 發送當前 GAME_OVER 狀態，防丟包
    for (byte address = 1; address <= 3; address++) {
      Wire.beginTransmission(address);
      Wire.write(current_state);
      Wire.write(0); Wire.write(0); Wire.write(0); Wire.write(0); // 縮圈補零
      for (int i = 0; i < 4; i++) {
        Wire.write(0); Wire.write(0); Wire.write(0); Wire.write((byte)winner_id);
      }
      Wire.write(0); Wire.write(0); Wire.write(0); Wire.write(0); Wire.write(0); Wire.write(0); // 補齊跟 PLAYING 一樣的 27 bytes（縮圈倒數+公牛座標/警示旗標+Spotlight座標，結算時都不需要）
      Wire.endTransmission();
    }
  }
  delay(10);
}

void drawBullRaw(int local_x, int local_y, uint16_t color) {
  tft.fillCircle(local_x, local_y, BULL_RADIUS, color); // 實心圓，跟玩家的空心圓明顯不同
}

void drawSpotlightRaw(int local_x, int local_y, uint16_t color) {
  tft.fillCircle(local_x, local_y, SPOTLIGHT_RADIUS, color);
}

void drawModeSelectLocal(byte mode, int secsLeft) {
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
  int total = 0; // 實際參賽人數：READY_CHECK 結束後 ready[] 不會再被改動，現場算就好，不用額外快取
  for (int i = 0; i < 4; i++) {
    if (ready[i]) total++;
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

void drawReadyStatusLocal(bool isReady, int secsLeft, bool repeatRound) {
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

void drawStaticBounds(int id, uint16_t color) {
  if (id == 0) { 
    int draw_left = (color == BRAND_BG) ? last_box_left : box_left;
    int draw_top  = (color == BRAND_BG) ? last_box_top  : box_top;

    if (draw_left < SCREEN_W) {
      tft.drawFastVLine(draw_left, draw_top, SCREEN_H - draw_top, color);
    }
    if (draw_top < SCREEN_H) {
      tft.drawFastHLine(draw_left, draw_top, SCREEN_W - draw_left, color);
    }
  }
}

void renderLocalScreen(int id) {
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
    tft.fillRect(start_x, start_y, BULL_RADIUS * 2 + 2, BULL_RADIUS * 2 + 2, BRAND_BG);
  }
  if (selected_mode == MODE_SPOTLIGHT && last_spotlight.has_drawn) {
    int start_x = last_spotlight.x - SPOTLIGHT_RADIUS - 1;
    int start_y = last_spotlight.y - SPOTLIGHT_RADIUS - 1;
    tft.fillRect(start_x, start_y, SPOTLIGHT_RADIUS * 2 + 2, SPOTLIGHT_RADIUS * 2 + 2, BRAND_BG);
  }

  drawStaticBounds(id, ILI9341_WHITE);
  
  last_box_left = box_left;
  last_box_top = box_top;

  for (int i = 0; i < 4; i++) {
    if (players[i].alive) {
      if (players[i].x >= -PLAYER_RADIUS && players[i].x < SCREEN_W + PLAYER_RADIUS &&
          players[i].y >= -PLAYER_RADIUS && players[i].y < SCREEN_H + PLAYER_RADIUS) {
        
        drawPlayerRaw((int)players[i].x, (int)players[i].y, players[i].theta, players[i].color);
        
        last_players[i].x = (int)players[i].x;
        last_players[i].y = (int)players[i].y;
        last_players[i].theta = players[i].theta;
        last_players[i].has_drawn = true;
      } else {
        last_players[i].has_drawn = false;
      }
    } else {
      last_players[i].x = 0; last_players[i].y = 0; last_players[i].theta = 0.0;
      last_players[i].has_drawn = false;
    }
  }

  if (selected_mode == MODE_BULL &&
      bull.x >= -BULL_RADIUS && bull.x < SCREEN_W + BULL_RADIUS &&
      bull.y >= -BULL_RADIUS && bull.y < SCREEN_H + BULL_RADIUS) {
    uint16_t bull_color = (bull.state != BULL_IDLE) ? BRAND_ORANGE : ILI9341_WHITE;
    drawBullRaw((int)bull.x, (int)bull.y, bull_color);
    last_bull.x = (int)bull.x;
    last_bull.y = (int)bull.y;
    last_bull.has_drawn = true;
  } else {
    last_bull.has_drawn = false;
  }

  if (selected_mode == MODE_SPOTLIGHT &&
      spotlight_x >= -SPOTLIGHT_RADIUS && spotlight_x < SCREEN_W + SPOTLIGHT_RADIUS &&
      spotlight_y >= -SPOTLIGHT_RADIUS && spotlight_y < SCREEN_H + SPOTLIGHT_RADIUS) {
    drawSpotlightRaw((int)spotlight_x, (int)spotlight_y, SPOTLIGHT_COLOR);
    last_spotlight.x = (int)spotlight_x;
    last_spotlight.y = (int)spotlight_y;
    last_spotlight.has_drawn = true;
  } else {
    last_spotlight.has_drawn = false;
  }
}

void drawPlayerRaw(int local_x, int local_y, double theta, uint16_t color) {
  tft.drawCircle(local_x, local_y, PLAYER_RADIUS, color);
  int line_x = local_x + PLAYER_RADIUS * cos(theta);
  int line_y = local_y + PLAYER_RADIUS * sin(theta);
  tft.drawLine(local_x, local_y, line_x, line_y, color);
}