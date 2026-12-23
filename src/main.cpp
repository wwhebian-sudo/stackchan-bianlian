// ============================================================
//  StackChan 川剧变脸 · BIAN LIAN
//  硬件：M5Stack StackChan（StackChan Core = ESP32-S3 / CoreS3 同款）
//  交互：屏幕点击 / 机身触摸 / 前后滑动 / A键  => 变脸
//        长按 => 自动连变；串口 'n' 下一张, 'a' 切自动
//  动作：变脸时甩头 + 亮相抬头，12 颗 RGB 随脸谱变色
// ============================================================
#include <M5StackChan.h>

// ------------------ 可调参数 ------------------
#define SCREEN_ROTATION   1        // 画面方向：脸躺着就改成 0/2/3
#define AUTO_INTERVAL_MS  1700     // 自动模式每张停留
#define TRANS_MS          200      // 变脸过渡时长(ms)
#define UI_BRIGHTNESS     180
#define ENABLE_HEAD       1        // 1=开舵机动作, 0=只变脸不动头
#define ENABLE_LED        1        // 1=开 RGB 灯

static M5Canvas cv(&M5.Display);
static bool canvasPsram = false;
static int W = 320, H = 240;

// 脸谱几何（setup 里按屏幕算）
static int CX, CY, FX, FY;
static int EYE_Y, EYE_DX, EYE_W, EYE_H;
static int BROW_Y, MOUTH_Y, FORE_Y, CHIN_Y;

#define D2R 0.0174533f

// ------------------ 颜色 ------------------
static inline uint16_t C(uint32_t rgb) {
  uint8_t r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
  if (cv.getColorDepth() == 8) return cv.color332(r, g, b);
  return cv.color565(r, g, b);
}

// 粗线（三角填充，避免 drawWideLine 的抗锯齿开销）
static void fatLine(M5Canvas& g, float x0, float y0, float x1, float y1,
                    float w, uint16_t col);

// 圆弧色带：分段粗线，角度范围精确可控
static void thickArc(M5Canvas& g, float cx, float cy, float r,
                     float a0, float a1, float w, uint16_t col) {
  int steps = 14;
  float ax = cx + r * cosf(a0 * D2R), ay = cy + r * sinf(a0 * D2R);
  for (int i = 1; i <= steps; i++) {
    float a = a0 + (a1 - a0) * i / steps;
    float bx = cx + r * cosf(a * D2R), by = cy + r * sinf(a * D2R);
    fatLine(g, ax, ay, bx, by, w, col);
    ax = bx; ay = by;
  }
}

static void fatLine(M5Canvas& g, float x0, float y0, float x1, float y1,
                    float w, uint16_t col) {
  float dx = x1 - x0, dy = y1 - y0;
  float len = sqrtf(dx * dx + dy * dy);
  if (len < 0.001f) return;
  float nx = -dy / len * w * 0.5f, ny = dx / len * w * 0.5f;
  g.fillTriangle(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, col);
  g.fillTriangle(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, col);
}

// ------------------ 脸谱表 ------------------
// eye:   0丹凤 1圆眼 2怒目 3眯眼 4猴眼 5鬼眼
// brow:  0卧蚕 1剑眉 2火焰 3虎斑 4淡眉
// mouth: 0含威 1怒口 2冷笑 3小口 4獠牙 5鸟喙
// fore:  0无 1月牙 2火焰 3桃心 4天眼 5八卦 6王字 7花钿
// marks: 0无 1云纹 2虎斑 3阴阳 4花瓣 5金线
struct MaskDef {
  const char* title;
  const char* role;
  uint32_t face, edge, line, accent, ring, lip;
  uint8_t eye, brow, mouth, fore, marks;
  bool beard;
};

static const MaskDef MASKS[] = {
  {"红脸", "关羽",   0xC1121F, 0x6E0A14, 0x14060A, 0xF0C040, 0xF4E3C0, 0x8C0F1C, 0, 0, 0, 0, 0, true},
  {"黑脸", "包公",   0x1C1A1F, 0x0B0A0D, 0xF2EDE3, 0xE8C25A, 0xF2EDE3, 0x7A1420, 2, 1, 1, 1, 0, false},
  {"白脸", "曹操",   0xF1E9DC, 0xCBBFA9, 0x2A2420, 0xC9A227, 0x8E1B26, 0x8E1B26, 3, 4, 2, 0, 0, true},
  {"金脸", "猴王",   0xE0A82A, 0xA9761A, 0x2B1A08, 0xC1121F, 0xF6E4B0, 0x9C1220, 4, 2, 2, 3, 4, false},
  {"蓝脸", "窦尔敦", 0x1D5AA8, 0x123A6E, 0x0A1020, 0xF2EDE3, 0xF2EDE3, 0x8E1B26, 2, 1, 1, 0, 2, false},
  {"绿脸", "单雄信", 0x1B7A46, 0x0E4B2A, 0x06170E, 0xF0C040, 0xF4E3C0, 0x7A1420, 2, 1, 0, 0, 2, true},
  {"紫脸", "常遇春", 0x5E2A85, 0x3A1854, 0x120516, 0xE8C25A, 0xF2EDE3, 0x8E1B26, 0, 0, 0, 0, 1, true},
  {"黄脸", "典韦",   0xD19A22, 0x96690F, 0x231603, 0x3A1E08, 0xF6E4B0, 0x8E1B26, 2, 3, 1, 6, 2, false},
  {"银脸", "二郎神", 0xDCE3EA, 0xA8B4BE, 0x1E2A34, 0xE8C25A, 0xE8C25A, 0x8E1B26, 1, 1, 0, 4, 5, false},
  {"阴阳", "无常",   0xEFEADD, 0xB9B3A4, 0x14121A, 0xF0C040, 0x14121A, 0x7A1420, 5, 2, 4, 0, 3, false},
  {"花脸", "霸王",   0xC1121F, 0x6E0A14, 0x0E0708, 0xF2EDE3, 0xF2EDE3, 0x8E1B26, 2, 1, 1, 0, 2, true},
  {"鬼脸", "判官",   0x14110F, 0x000000, 0xE8C25A, 0xC1121F, 0xE8C25A, 0xC1121F, 5, 2, 4, 2, 0, false},
  {"青脸", "雷公",   0x178E8E, 0x0C5B5B, 0x071414, 0xF0C040, 0xF6E4B0, 0x8E1B26, 1, 2, 5, 2, 5, false},
  {"粉脸", "貂蝉",   0xF3C7CE, 0xD79AA5, 0x5A2230, 0xC9A227, 0xC1121F, 0xC1121F, 0, 4, 3, 7, 4, false},
  {"火脸", "火神",   0xB3141C, 0x6E0A14, 0x2A0A06, 0xF0A020, 0xF6C86A, 0x8E1B26, 2, 2, 4, 2, 1, true},
  {"金线", "大圣",   0xD9A122, 0x8F6612, 0x24180A, 0xC1121F, 0xF6E4B0, 0x9C1220, 4, 1, 0, 3, 5, true},
};
static const int MASK_N = sizeof(MASKS) / sizeof(MASKS[0]);

// ------------------ 绘制 ------------------
static void drawEye(M5Canvas& g, const MaskDef& m, int x, int y, int dir,
                    bool blink, float gaze) {
  uint16_t ring = C(m.ring), line = C(m.line), wht = C(0xF7F2E6);
  int w = EYE_W, h = EYE_H;
  if (blink) {
    thickArc(g, x, y + h * 0.15f, w * 0.55f, 205, 335, 3, line);
    return;
  }
  int px = x + (int)(gaze * 5) + dir * (int)(w * 0.06f);

  switch (m.eye) {
    case 0:  // 丹凤眼：细长上挑
      g.fillEllipse(x, y, w * 0.66f, h * 0.46f, ring);
      g.fillEllipse(x, y, w * 0.50f, h * 0.30f, wht);
      g.fillCircle(px, y, h * 0.20f, line);
      fatLine(g, x - dir * w * 0.60f, y + h * 0.12f,
              x + dir * w * 0.60f, y - h * 0.30f, 3, line);
      break;
    case 1:  // 圆眼
      g.fillCircle(x, y, h * 0.62f, ring);
      g.fillCircle(px, y, h * 0.44f, wht);
      g.fillCircle(px, y, h * 0.23f, line);
      break;
    case 2:  // 怒目：外角上吊
      g.fillTriangle(x - dir * w * 0.62f, y + h * 0.30f,
                     x + dir * w * 0.62f, y - h * 0.38f,
                     x + dir * w * 0.62f, y + h * 0.30f, ring);
      g.fillCircle(px, y + h * 0.04f, h * 0.23f, line);
      fatLine(g, x - dir * w * 0.64f, y + h * 0.32f,
              x + dir * w * 0.64f, y - h * 0.40f, 3, line);
      break;
    case 3:  // 眯眼
      g.fillEllipse(x, y, w * 0.60f, h * 0.18f, wht);
      fatLine(g, x - dir * w * 0.58f, y - h * 0.20f,
              x + dir * w * 0.58f, y - h * 0.34f, 3, line);
      g.fillCircle(px, y + 2, h * 0.12f, line);
      break;
    case 4:  // 猴眼：金圈红心
      g.fillCircle(x, y, h * 0.64f, C(0xF6D67A));
      g.fillCircle(x, y, h * 0.48f, C(0xC1121F));
      g.fillCircle(px, y, h * 0.25f, line);
      g.fillCircle(px - 3, y - 4, h * 0.08f, wht);
      break;
    case 5:  // 鬼眼：竖直亮缝
      g.fillEllipse(x, y, w * 0.38f, h * 0.60f, C(0x120606));
      g.fillEllipse(x, y, w * 0.28f, h * 0.50f, C(0xE8452A));
      g.fillEllipse(x, y, w * 0.14f, h * 0.36f, C(0xFFE08A));
      break;
  }
}

static void drawBrow(M5Canvas& g, const MaskDef& m, int x, int y, int dir) {
  uint16_t col = C(m.line);
  int w = EYE_W;
  switch (m.brow) {
    case 0:  // 卧蚕眉
      g.fillEllipse(x - dir * w * 0.18f, y + 4, w * 0.46f, 5, col);
      g.fillEllipse(x + dir * w * 0.10f, y - 1, w * 0.36f, 5, col);
      g.fillEllipse(x + dir * w * 0.34f, y - 8, w * 0.24f, 4, col);
      break;
    case 1:  // 剑眉：内低外高
      fatLine(g, x - dir * w * 0.58f, y + 7, x + dir * w * 0.58f, y - 13, 8, col);
      break;
    case 2:  // 火焰眉
      for (int i = 0; i < 3; i++) {
        float bx = x - dir * w * 0.42f + dir * i * w * 0.30f;
        g.fillTriangle(bx, y + 8, bx + dir * w * 0.20f, y + 8,
                       bx + dir * w * 0.07f, y - 9 - i * 4, col);
      }
      break;
    case 3:  // 虎斑眉
      for (int i = 0; i < 3; i++)
        fatLine(g, x - dir * w * 0.50f, y - 6 + i * 5,
                x + dir * w * 0.20f, y + 6 + i * 5, 3, col);
      break;
    case 4:  // 淡眉
      fatLine(g, x - dir * w * 0.50f, y + 2, x + dir * w * 0.50f, y - 6, 2, col);
      break;
  }
}

static void drawMouth(M5Canvas& g, const MaskDef& m) {
  int y = MOUTH_Y;
  uint16_t lip = C(m.lip), line = C(m.line), wht = C(0xF7F2E6);
  switch (m.mouth) {
    case 0:  // 含威
      g.fillEllipse(CX, y, 30, 9, lip);
      fatLine(g, CX - 33, y - 6, CX + 33, y - 6, 3, line);
      break;
    case 1:  // 怒口
      g.fillRoundRect(CX - 30, y - 11, 60, 24, 8, C(0x2A0808));
      g.fillRect(CX - 24, y - 9, 48, 6, wht);
      g.fillTriangle(CX - 21, y + 11, CX - 14, y + 11, CX - 17, y + 21, wht);
      g.fillTriangle(CX + 14, y + 11, CX + 21, y + 11, CX + 17, y + 21, wht);
      break;
    case 2:  // 冷笑
      fatLine(g, CX - 28, y - 2, CX + 12, y - 8, 4, lip);
      fatLine(g, CX + 12, y - 8, CX + 30, y - 1, 4, lip);
      g.fillTriangle(CX + 20, y - 13, CX + 30, y - 15, CX + 25, y - 5, wht);
      break;
    case 3:  // 小口
      g.fillEllipse(CX, y, 11, 8, lip);
      fatLine(g, CX - 13, y - 9, CX + 13, y - 9, 2, line);
      break;
    case 4:  // 獠牙
      g.fillRoundRect(CX - 34, y - 10, 68, 26, 10, C(0x1C0505));
      g.fillTriangle(CX - 26, y - 8, CX - 18, y - 8, CX - 22, y + 9, wht);
      g.fillTriangle(CX + 18, y - 8, CX + 26, y - 8, CX + 22, y + 9, wht);
      g.fillRect(CX - 16, y - 8, 32, 5, lip);
      break;
    case 5:  // 鸟喙
      g.fillTriangle(CX - 26, y - 8, CX + 26, y - 8, CX, y + 26, C(0xE8C25A));
      fatLine(g, CX - 26, y - 8, CX, y + 26, 2, line);
      fatLine(g, CX + 26, y - 8, CX, y + 26, 2, line);
      break;
  }
}

static void drawFore(M5Canvas& g, const MaskDef& m) {
  int x = CX, y = FORE_Y;
  uint16_t ac = C(m.accent), line = C(m.line), face = C(m.face);
  switch (m.fore) {
    case 1:  // 月牙
      g.fillCircle(x, y, 20, ac);
      g.fillCircle(x + 7, y - 9, 20, face);
      break;
    case 2:  // 火焰
      g.fillTriangle(x - 18, y + 14, x - 5, y - 18, x + 2, y + 14, ac);
      g.fillTriangle(x - 2, y + 14, x + 8, y - 22, x + 18, y + 14, ac);
      g.fillCircle(x, y + 12, 8, ac);
      break;
    case 3:  // 桃心
      g.fillCircle(x - 8, y - 4, 9, C(0xC1121F));
      g.fillCircle(x + 8, y - 4, 9, C(0xC1121F));
      g.fillTriangle(x - 16, y - 1, x + 16, y - 1, x, y + 19, C(0xC1121F));
      break;
    case 4:  // 天眼
      g.fillEllipse(x, y, 12, 18, line);
      g.fillEllipse(x, y, 7, 12, C(0xF7F2E6));
      g.fillCircle(x, y, 4, C(0xC1121F));
      break;
    case 5:  // 八卦
      g.fillCircle(x, y, 17, C(0xF7F2E6));
      g.fillCircle(x, y - 8, 8, line);
      g.fillCircle(x, y + 8, 8, C(0xF7F2E6));
      g.fillCircle(x, y - 8, 3, C(0xF7F2E6));
      g.fillCircle(x, y + 8, 3, line);
      break;
    case 6:  // 王字
      g.fillRect(x - 14, y - 14, 28, 5, line);
      g.fillRect(x - 10, y - 5, 20, 5, line);
      g.fillRect(x - 14, y + 4, 28, 5, line);
      break;
    case 7:  // 花钿
      for (int i = -1; i <= 1; i++) {
        g.fillCircle(x + i * 13, y + 3, 5, C(0xC1121F));
        g.fillCircle(x + i * 13, y - 5, 4, ac);
      }
      break;
  }
}

static void drawMarks(M5Canvas& g, const MaskDef& m) {
  uint16_t ac = C(m.accent);
  switch (m.marks) {
    case 1:  // 云纹
      for (int s = -1; s <= 1; s += 2)
        for (int i = 0; i < 3; i++) {
          float bx = CX + s * FX * 0.60f;
          float a0 = (s > 0) ? 110 : 250, a1 = (s > 0) ? 250 : 390;
          thickArc(g, bx, CY - 20 + i * 22, 9 + i * 3, a0, a1, 4, ac);
        }
      break;
    case 2:  // 虎斑
      for (int s = -1; s <= 1; s += 2)
        for (int i = 0; i < 3; i++)
          fatLine(g, CX + s * (FX * 0.38f + i * 7), CY + 6 + i * 9,
                         CX + s * (FX * 0.84f + i * 3), CY + 28 + i * 9, 5, ac);
      break;
    case 3:  // 阴阳
      g.fillRect(CX - 2, CY - FY + 10, 4, (int)(FY * 1.7f), C(0xF0C040));
      g.fillCircle(CX + (int)(FX * 0.50f), CY - (int)(FY * 0.42f), 12, C(0xF7F2E6));
      break;
    case 4:  // 花瓣
      for (int s = -1; s <= 1; s += 2)
        for (int i = 0; i < 4; i++) {
          float a = i * 90 * D2R;
          g.fillCircle(CX + s * FX * 0.66f + cosf(a) * 9, CY + 18 + sinf(a) * 9, 5, ac);
        }
      break;
    case 5:  // 金线
      for (int s = -1; s <= 1; s += 2)
        for (int i = 0; i < 3; i++)
          fatLine(g, CX + s * FX * 0.52f, CY + 2 + i * 10,
                         CX + s * FX * 0.88f, CY - 12 + i * 10, 2, ac);
      break;
  }
}

static void drawBeard(M5Canvas& g, const MaskDef& m) {
  if (!m.beard) return;
  uint16_t col = C(m.line);
  // 八字胡
  fatLine(g, CX - 18, MOUTH_Y + 9, CX - 36, MOUTH_Y + 22, 5, col);
  fatLine(g, CX + 18, MOUTH_Y + 9, CX + 36, MOUTH_Y + 22, 5, col);
  // 髯口：下巴上的一片 + 中间垂缕
  int top = CHIN_Y - 12;
  g.fillEllipse(CX, top + 10, 30, 12, col);
  g.fillTriangle(CX - 24, top, CX + 24, top, CX, CHIN_Y + 22, col);
  g.fillTriangle(CX - 40, top + 4, CX - 18, top + 4, CX - 26, CHIN_Y + 12, col);
  g.fillTriangle(CX + 18, top + 4, CX + 40, top + 4, CX + 26, CHIN_Y + 12, col);
  // 分缕亮线
  for (int i = -1; i <= 1; i++)
    fatLine(g, CX + i * 13, top + 2, CX + i * 15, CHIN_Y + 8, 2, C(m.face));
}

float g_tA = 0, g_tB = 0, g_tC = 0, g_tD = 0;
static void drawMask(M5Canvas& g, const MaskDef& m, bool blink, float gaze) {
  uint32_t t0 = micros();
  g.fillSprite(C(0x090910));
  g.fillEllipse(CX, CY + 4, FX + 60, FY + 50, C(0x141020));
  g.fillEllipse(CX, CY + 4, FX + 32, FY + 24, C(0x24101C));
  uint32_t t1 = micros();

  // 包头 / 头箍（压在额头上）
  const int CR = FY - 6;
  thickArc(g, CX, CY, CR, 198, 342, 17, C(m.accent));
  thickArc(g, CX, CY - 7, CR, 198, 342, 4, C(m.edge));
  for (int a = 206; a <= 334; a += 21) {
    float x = CX + CR * cosf(a * D2R);
    float y = CY + CR * sinf(a * D2R);
    g.fillCircle(x, y, 4, C(m.ring));
    g.fillCircle(x, y, 2, C(m.edge));
  }
  uint32_t t2 = micros();

  // 脸型
  g.fillEllipse(CX, CY + 2, FX + 5, FY + 5, C(m.edge));
  g.fillEllipse(CX, CY, FX, FY, C(m.face));
  g.fillTriangle(CX - FX * 0.60f, CY + FY * 0.45f, CX + FX * 0.60f, CY + FY * 0.45f,
                 CX, CY + FY + 10, C(m.face));
  g.fillEllipse(CX, CY + FY * 0.60f, FX * 0.52f, FY * 0.42f, C(m.face));
  uint32_t t3 = micros();

  drawMarks(g, m);
  drawFore(g, m);
  for (int s = -1; s <= 1; s += 2) {
    int ex = CX + s * EYE_DX;
    drawBrow(g, m, ex, BROW_Y, s);
    drawEye(g, m, ex, EYE_Y, s, blink, gaze);
  }
  // 鼻
  fatLine(g, CX, EYE_Y + 10, CX - 5, MOUTH_Y - 18, 3, C(m.line));
  fatLine(g, CX, EYE_Y + 10, CX + 5, MOUTH_Y - 18, 3, C(m.line));
  g.fillCircle(CX - 7, MOUTH_Y - 16, 2, C(m.line));
  g.fillCircle(CX + 7, MOUTH_Y - 16, 2, C(m.line));
  drawMouth(g, m);
  drawBeard(g, m);
  uint32_t t4 = micros();
  g_tA = g_tA * 0.8f + (t1 - t0) / 1000.0f * 0.2f;
  g_tB = g_tB * 0.8f + (t2 - t1) / 1000.0f * 0.2f;
  g_tC = g_tC * 0.8f + (t3 - t2) / 1000.0f * 0.2f;
  g_tD = g_tD * 0.8f + (t4 - t3) / 1000.0f * 0.2f;
}

static void drawHud(int idx, bool autoMode) {
  cv.setFont(&fonts::efontCN_16);
  cv.setTextSize(1);
  cv.setTextDatum(top_left);
  cv.setTextColor(C(0xF0C040));
  cv.drawString("川剧变脸", 10, 8);

  char buf[40];
  cv.setTextDatum(top_right);
  cv.setTextColor(C(0xB9AE96));
  snprintf(buf, sizeof(buf), "第 %d / %d 变", idx + 1, MASK_N);
  cv.drawString(buf, W - 10, 8);

  cv.setTextDatum(middle_center);
  cv.setTextColor(C(0xF6E9C8));
  snprintf(buf, sizeof(buf), "%s · %s", MASKS[idx].title, MASKS[idx].role);
  cv.drawString(buf, CX, H - 14);

  if (autoMode) {
    cv.setTextDatum(top_left);
    cv.setTextColor(C(0x8CCF8C));
    cv.drawString("AUTO", 10, H - 24);
  }
}

// 金色扇影横扫
static void drawSweepBand(int bx) {
  const int core = 10, mid = 24, outer = 16;
  cv.fillRect(bx - outer - mid, 0, outer, H, C(0x8E1B26));
  cv.fillRect(bx - mid, 0, mid, H, C(0xE8C25A));
  cv.fillRect(bx - core / 2, 0, core, H, C(0xFFFDF2));
  cv.fillRect(bx + core / 2, 0, mid, H, C(0xE8C25A));
  cv.fillRect(bx + core / 2 + mid, 0, outer, H, C(0x8E1B26));
}

// ------------------ 声音 / 灯 / 头 ------------------
static void playBian() {
  M5.Speaker.tone(1180, 90, 0, true);
  M5.Speaker.tone(1770, 90, 1, true);
  M5.Speaker.tone(96, 70, 2, true);
}
static void playDrum() {
  M5.Speaker.tone(150, 60, 0, true);
}

static uint8_t lum(uint32_t rgb) {
  return (uint8_t)((((rgb >> 16) & 0xFF) * 3 + ((rgb >> 8) & 0xFF) * 6 + (rgb & 0xFF)) / 10);
}

static void ledSet(uint32_t rgb, uint8_t scale = 255) {
#if ENABLE_LED
  uint8_t r = ((rgb >> 16) & 0xFF) * scale / 255;
  uint8_t g = ((rgb >> 8) & 0xFF) * scale / 255;
  uint8_t b = (rgb & 0xFF) * scale / 255;
  M5StackChan.showRgbColor(r, g, b);
#endif
}

static void ledMask(const MaskDef& m) {
  // 脸太暗就用金饰色，保证灯有颜色
  ledSet(lum(m.face) < 70 ? m.accent : m.face);
}

// 变脸时的甩头 + 亮相
struct HeadKey { uint16_t t; int16_t yaw; int16_t pitch; uint16_t speed; };
static const HeadKey SWING[] = {
  {0,   -450, 150, 950},
  {70,   450, 220, 950},
  {140, -380, 220, 950},
  {210,    0, 340, 900},
  {560,    0, 120, 550},
  {900,    0,   0, 400},
};
static const int SWING_N = sizeof(SWING) / sizeof(SWING[0]);
static int swingIdx = 0;
static uint32_t swingT0 = 0;

static void headStart() {
  swingIdx = 0;
  swingT0 = millis();
}

static void headUpdate() {
#if ENABLE_HEAD
  while (swingIdx < SWING_N && millis() - swingT0 >= SWING[swingIdx].t) {
    M5StackChan.Motion.move(SWING[swingIdx].yaw, SWING[swingIdx].pitch, SWING[swingIdx].speed);
    swingIdx++;
  }
#endif
}


// 把画布抽样成 ASCII 灰度图（串口命令 'd'），用于远程检查画面
static void dumpAscii() {
  if (!cv.getBuffer()) { Serial.println("no buffer"); return; }
  const char* ramp = " .:-=+*#%@";
  const int cols = 64, rows = 30;
  Serial.printf("--- canvas %dx%d depth %d ---\n", W, H, cv.getColorDepth());
  for (int r = 0; r < rows; r++) {
    char line[cols + 1];
    int y = r * H / rows;
    for (int c2 = 0; c2 < cols; c2++) {
      int x = c2 * W / cols;
      uint16_t p = (uint16_t)cv.readPixelValue(x, y);
      int R = (p >> 11) & 0x1F, G = (p >> 5) & 0x3F, B = p & 0x1F;
      int lum = (R * 255 / 31) * 3 / 10 + (G * 255 / 63) * 6 / 10 + (B * 255 / 31) / 10;
      line[c2] = ramp[lum * 9 / 255];
    }
    line[cols] = 0;
    Serial.println(line);
  }
}


// 串口命令 'p'：把画布按 1/2 抽样成 RGB565 原始像素流，用于远程看图
static void dumpImage(int step) {
  if (!cv.getBuffer()) { Serial.println("no buffer"); return; }
  const int w2 = W / step, h2 = H / step;
  Serial.printf("IMG %d %d\n", w2, h2);
  static uint8_t row[400 * 2];
  for (int y = 0; y < h2; y++) {
    for (int x = 0; x < w2; x++) {
      uint16_t px = (uint16_t)cv.readPixelValue(x * step, y * step);
      row[x * 2] = px & 0xFF;
      row[x * 2 + 1] = px >> 8;
    }
    Serial.write(row, w2 * 2);
  }
  Serial.flush();
  Serial.println("\nENDIMG");
}

// ------------------ 状态 ------------------
static int idx = 0;
static int pending = -1;
static bool transitioning = false;
static uint32_t transStart = 0;
static bool autoMode = true;
static uint32_t lastChange = 0;
static uint32_t nextBlink = 0;
static bool blinking = false;
static uint32_t blinkEnd = 0;
static float gaze = 0, gazeTarget = 0;
static uint32_t nextGaze = 0;
static uint32_t nextIdleLook = 0;

static void requestChange(bool sound = true) {
  if (transitioning) return;
  pending = (idx + 1) % MASK_N;
  transitioning = true;
  transStart = millis();
  lastChange = millis();
  if (sound) playBian();
  headStart();
  ledSet(0xFFF0C8);  // 变脸瞬间打闪
  if (Serial) Serial.printf("[BIAN] -> %s %s\n", MASKS[pending].title, MASKS[pending].role);
}

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\n[BOOT] bianlian start");
  M5StackChan.begin();          // 内部已做 M5.begin() + 舵机/IO扩展/触摸初始化
  Serial.println("[BOOT] bsp ok");

  M5.Display.setRotation(SCREEN_ROTATION);
  W = M5.Display.width();
  H = M5.Display.height();
  M5.Display.setBrightness(UI_BRIGHTNESS);
  M5.Display.fillScreen(TFT_BLACK);

  CX = W / 2;
  CY = (int)(H * 0.46f);
  FX = (int)(W * 0.256f);
  FY = (int)(H * 0.350f);
  EYE_Y = CY - (int)(H * 0.042f);
  EYE_DX = (int)(FX * 0.45f);
  EYE_W = (int)(FX * 0.46f);
  EYE_H = (int)(H * 0.120f);
  BROW_Y = EYE_Y - (int)(EYE_H * 0.85f);
  MOUTH_Y = CY + (int)(FY * 0.55f);
  FORE_Y = CY - (int)(FY * 0.62f);
  CHIN_Y = CY + FY;

  // 优先用内部 RAM（DMA 快），不够再退 PSRAM，再不够降 8bit
  cv.setColorDepth(16);
  cv.setPsram(false);
  bool ok = cv.createSprite(W, H);
  canvasPsram = false;
  if (!ok) {
    cv.setPsram(true);
    ok = cv.createSprite(W, H);
    canvasPsram = true;
  }
  if (!ok) {
    cv.setColorDepth(8);
    cv.setPsram(false);
    ok = cv.createSprite(W, H);
  }
  if (!ok) {
    M5.Display.fillScreen(TFT_RED);
    M5.Display.setCursor(10, 10);
    M5.Display.print("canvas alloc failed");
    while (true) delay(1000);
  }

  M5.Speaker.setVolume(110);
  ledSet(0x400000);
  Serial.printf("[BOOT] panel %dx%d rot=%d canvas=%dx%d depth=%d heap=%u psram=%u\n",
                W, H, SCREEN_ROTATION, cv.width(), cv.height(), cv.getColorDepth(),
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getPsramSize());

  // 开场：金框标题
  cv.fillSprite(C(0x090910));
  cv.fillRect(0, 0, W, 5, C(0x8E1B26));
  cv.fillRect(0, H - 5, W, 5, C(0x8E1B26));
  cv.setFont(&fonts::efontCN_16);
  cv.setTextDatum(middle_center);
  cv.setTextSize(2);
  cv.setTextColor(C(0xF0C040));
  cv.drawString("川 剧 变 脸", CX, (int)(H * 0.32f));
  cv.setTextSize(1);
  cv.setTextColor(C(0xE8D9B0));
  cv.drawString("BIAN  LIAN", CX, (int)(H * 0.46f));
  cv.setTextColor(C(0x9A9A9A));
  cv.drawString("点屏幕/摸头 变脸   长按 自动", CX, (int)(H * 0.64f));
  cv.pushSprite(0, 0);

  M5.Speaker.tone(660, 90, 0, true);  delay(110);
  M5.Speaker.tone(880, 90, 0, true);  delay(110);
  M5.Speaker.tone(1320, 180, 0, true);
  delay(900);

  ledMask(MASKS[idx]);
  nextBlink = millis() + 1500;
  nextGaze = millis() + 1200;
  nextIdleLook = millis() + 6000;
  lastChange = millis();
  if (Serial) Serial.println("[BOOT] stackchan bianlian ready");
}

void loop() {
  static float accUpd = 0, accTap = 0;
  uint32_t tU0 = micros();
  M5StackChan.update();          // M5.update() + 触摸面板更新
  uint32_t tU1 = micros();

  bool change = false;
  bool toggleAuto = false;

  // 屏幕点击
  if (M5.Touch.getCount() > 0) {
    auto t = M5.Touch.getDetail(0);
    if (t.wasClicked()) change = true;
  }
  // 机身触摸 / 滑动
  if (M5StackChan.TouchSensor.wasClicked()) change = true;
  if (M5StackChan.TouchSensor.wasSwipedForward()) change = true;
  if (M5StackChan.TouchSensor.wasHold()) toggleAuto = true;
  // 按键
  if (M5.BtnA.wasClicked()) change = true;
  if (M5.BtnA.wasHold()) toggleAuto = true;

  uint32_t tU2 = micros();
  accUpd = accUpd * 0.8f + (tU1 - tU0) / 1000.0f * 0.2f;
  accTap = accTap * 0.8f + (tU2 - tU1) / 1000.0f * 0.2f;

  // 串口命令
  while (Serial.available()) {
    int c = Serial.read();
    if (c == 'n' || c == 'N') change = true;
    if (c == 'a' || c == 'A') toggleAuto = true;
    if (c == 'd' || c == 'D') dumpAscii();
    if (c == 'h' || c == 'H')
      if (Serial) Serial.printf("[HEAD] yaw=%d pitch=%d\n",
                                M5StackChan.Motion.getCurrentYawAngle(),
                                M5StackChan.Motion.getCurrentPitchAngle());
    if (c == 'p') dumpImage(2);
    if (c == 'P') dumpImage(1);
  }

  if (toggleAuto) {
    autoMode = !autoMode;
    lastChange = millis();
    playDrum();
  }
  if (change) {
    if (autoMode) autoMode = false;   // 手动优先
    requestChange();
  }

  // 自动模式
  if (autoMode && !transitioning && millis() - lastChange > AUTO_INTERVAL_MS) requestChange();

  uint32_t now = millis();

  // 眨眼
  if (!blinking && now > nextBlink) { blinking = true; blinkEnd = now + 110; }
  if (blinking && now > blinkEnd) { blinking = false; nextBlink = now + random(2200, 5200); }
  // 眼神
  if (now > nextGaze) {
    gazeTarget = (random(-10, 11)) / 10.0f;
    nextGaze = now + random(900, 2400);
  }
  gaze += (gazeTarget - gaze) * 0.25f;

  // 闲时东张西望
  if (now > nextIdleLook) {
#if ENABLE_HEAD
    if (!transitioning && swingIdx >= SWING_N)
      M5StackChan.Motion.move(random(-200, 201), random(0, 200), 350);
#endif
    nextIdleLook = now + random(7000, 14000);
  }

  headUpdate();

  // 过渡推进
  if (transitioning && now - transStart >= TRANS_MS) {
    idx = pending;
    pending = -1;
    transitioning = false;
    lastChange = now;
    ledMask(MASKS[idx]);
  }

  // 渲染
  static uint32_t lastFrame = 0;
  static uint32_t fpsT = 0;
  static uint32_t frames = 0;
  static uint32_t accDraw = 0, accPush = 0;
  static float accMask = 0, accHud = 0;
  frames++;
  if (now - fpsT > 5000) {
    if (Serial) Serial.printf("[FPS] %.1f  upd=%.1f tap=%.1f draw=%.1f push=%.1f ms depth=%d psram=%d\n",
                  frames * 1000.0f / (now - fpsT), accUpd, accTap,
                  (float)accDraw, (float)accPush,
                  cv.getColorDepth(), (int)canvasPsram);
    if (Serial) Serial.printf("[TIM] hud=%.1f  bg=%.1f crown=%.1f face=%.1f feat=%.1f\n", accHud, g_tA, g_tB, g_tC, g_tD);
    frames = 0; accDraw = 0; accPush = 0; fpsT = now;
  }
  if (now - lastFrame < 33) return;
  lastFrame = now;

  const MaskDef& m = MASKS[transitioning ? pending : idx];
  uint32_t tDraw = micros();
  drawMask(cv, m, blinking, gaze);
  uint32_t tD1 = micros();
  drawHud(transitioning ? pending : idx, autoMode);
  uint32_t tPush = micros();
  accMask = accMask * 0.8f + (tD1 - tDraw) / 1000.0f * 0.2f;
  accHud = accHud * 0.8f + (tPush - tD1) / 1000.0f * 0.2f;

  if (transitioning) {
    float p = (now - transStart) / (float)TRANS_MS;
    if (p < 0.16f) {
      cv.fillRect(0, 0, W, H, C(0xFFF6DF));
    } else {
      int bx = (int)((p - 0.16f) / 0.84f * (W + 120)) - 60;
      drawSweepBand(bx);
    }
    int shake = (p < 0.55f) ? (int)(sinf(p * 90) * 3) : 0;
    cv.pushSprite(shake, 0);
  } else {
    cv.pushSprite(0, 0);
  }
  accDraw = accDraw * 0.8f + (tPush - tDraw) / 1000.0f * 0.2f;
  accPush = accPush * 0.8f + (micros() - tPush) / 1000.0f * 0.2f;
}
