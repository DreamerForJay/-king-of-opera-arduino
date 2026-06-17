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

// 玩家半徑 12
#define PLAYER_RADIUS 12
#define ERASE_SIZE (PLAYER_RADIUS * 2 + 2) 

#define ROTATE_SPEED 0.08  
#define DASH_SPEED 12      

const int BTN_PINS[4] = {2, 3, 4, 5};

enum GameState { PLAYING, GAME_OVER, RESET_GAME };
byte current_state = RESET_GAME; 
int reset_hold_counter = 0; 
bool game_over_screen_drawn = false; // 【新增】防止 Game Over 畫面重複刷新的旗標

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

  for (int i = 0; i < 4; i++) {
    pinMode(BTN_PINS[i], INPUT_PULLUP);
    last_players[i].x = 0;
    last_players[i].y = 0;
    last_players[i].theta = 0.0;
    last_players[i].has_drawn = false;
  }

  tft.begin();
  tft.setRotation(3); 
  tft.fillScreen(ILI9341_BLACK);
  
  last_box_left = box_left;
  last_box_top = box_top;
  drawStaticBounds(0, ILI9341_WHITE); 

  last_shrink_time = millis();

  // Master 初始化/Reset 時，連續發送 10 次 RESET 指令，強迫所有 Slave 絕對同步
  for (int retry = 0; retry < 10; retry++) {
    for (byte address = 1; address <= 3; address++) {
      Wire.beginTransmission(address);
      Wire.write(RESET_GAME); 
      for (int i = 0; i < 16; i++) Wire.write(0);
      Wire.endTransmission();
    }
    delay(15); 
  }
}

void loop() {
  if (current_state == RESET_GAME) {
    reset_hold_counter++;
    if (reset_hold_counter > 5) {
      current_state = PLAYING;
      game_over_screen_drawn = false; // 重置結算畫面旗標
      last_shrink_time = millis(); 
    }
  }

  if (current_state == PLAYING) {
    // 每 10 秒自動縮圈
    if (millis() - last_shrink_time >= SHRINK_INTERVAL) {
      last_shrink_time = millis();
      
      drawStaticBounds(0, ILI9341_BLACK);
      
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

      // 出局判定：玩家圓圈「邊緣（圓周）」碰到或超出邊界就死
      if ((players[i].x - PLAYER_RADIUS) <= box_left || (players[i].x + PLAYER_RADIUS) >= box_right ||
          (players[i].y - PLAYER_RADIUS) <= box_top  || (players[i].y + PLAYER_RADIUS) >= box_bottom) {
        players[i].alive = false;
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

    // 3. I2C 廣播 (21 Bytes)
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
      Wire.endTransmission();
    }

    // 4. Master 渲染自身 LCD 0
    renderLocalScreen(0);
  } 
  else if (current_state == GAME_OVER) {
    // 【修改】移除 while(1)，改用旗標只畫一次，讓 loop 保持運作，以便下次 Reset 時能重新運作
    if (!game_over_screen_drawn) {
      game_over_screen_drawn = true;
      tft.fillScreen(ILI9341_BLACK);
      tft.setTextSize(5);
      tft.setCursor(80, 100);
      
      if (winner_id == 0) {
        tft.setTextColor(ILI9341_GREEN);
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
      Wire.endTransmission();
    }
  }
  delay(10);
}

void drawStaticBounds(int id, uint16_t color) {
  if (id == 0) { 
    int draw_left = (color == ILI9341_BLACK) ? last_box_left : box_left;
    int draw_top  = (color == ILI9341_BLACK) ? last_box_top  : box_top;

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
      tft.fillRect(start_x, start_y, ERASE_SIZE, ERASE_SIZE, ILI9341_BLACK);
    }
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
}

void drawPlayerRaw(int local_x, int local_y, double theta, uint16_t color) {
  tft.drawCircle(local_x, local_y, PLAYER_RADIUS, color);
  int line_x = local_x + PLAYER_RADIUS * cos(theta);
  int line_y = local_y + PLAYER_RADIUS * sin(theta);
  tft.drawLine(local_x, local_y, line_x, line_y, color);
}