/*
 * Minesweeper for the SDL3 front end (MS-DOS / FreeDOS / vmdos, Linux,
 * Windows). The rules and options are those of the GTK version (../gtk):
 * Easy 9x9 / 10, Medium 16x16 / 40, Hard 16x30 / 99 and Custom boards, a
 * first click that never hits a mine, clicking a number whose flags are all
 * placed to open its neighbours, game numbers (seeds), and the top 10 times
 * per difficulty in the same scores file (~/.minesweeper/scores.txt).
 */
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <random>
#include <sys/stat.h>

#include "appbase.h"
#include "font_data.h"

struct Score {
  std::string name;
  int time;
  std::string difficulty;
};

static const struct { int h, w, mines; const char *name; } LEVELS[3] = {
    {9, 9, 10, "Easy"}, {16, 16, 40, "Medium"}, {16, 30, 99, "Hard"}};

class Minesweeper : public AppBase {
public:
  Minesweeper() : AppBase("Minesweeper", "mines") {}

private:
  // ------------------------------------------------ game state
  int level_ = 0;                 // 0-2, 3 custom
  int w_ = 9, h_ = 9, mines_ = 10;
  int customW_ = 20, customH_ = 20, customMines_ = 60;
  std::vector<uint8_t> mine_, open_, flag_;
  bool firstMove_ = true, over_ = false, won_ = false;
  int boomX_ = -1, boomY_ = -1;
  uint32_t seed_ = 0;
  bool seeded_ = false;           // mines placed from a typed game number
  uint32_t startTicks_ = 0, elapsed_ = 0;
  bool running_ = false;
  std::vector<uint8_t> startMines_;   // for Reset Current Game
  std::string name_ = "Player";
  std::vector<Score> scores_;

  // ------------------------------------------------ layout and input state
  int cs_ = 24;                   // cell size
  Rect board_, panel_, face_, counter_, timer_;
  int pressX_ = -1, pressY_ = -1;
  bool chordPress_ = false, facePressed_ = false, leftHeld_ = false;
  int curX_ = 0, curY_ = 0;       // keyboard cursor

  bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < w_ && y < h_; }
  int at(int x, int y) const { return y * w_ + x; }
  int flags() const { int n = 0; for (uint8_t f : flag_) n += f; return n; }
  int seconds() const {
    if (running_) return (int)std::min<uint32_t>(999, (SDL_GetTicks() - startTicks_) / 1000);
    return (int)std::min<uint32_t>(999, elapsed_);
  }
  const char *levelName() const { return level_ < 3 ? LEVELS[level_].name : "Custom"; }

  int adjacent(int x, int y) const {
    int n = 0;
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx)
        if (inside(x + dx, y + dy) && mine_[at(x + dx, y + dy)]) ++n;
    return n;
  }
  int adjacentFlags(int x, int y) const {
    int n = 0;
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx)
        if (inside(x + dx, y + dy) && flag_[at(x + dx, y + dy)]) ++n;
    return n;
  }

  void setLevel(int l) {
    level_ = l;
    if (l < 3) { w_ = LEVELS[l].w; h_ = LEVELS[l].h; mines_ = LEVELS[l].mines; }
    else { w_ = customW_; h_ = customH_; mines_ = customMines_; }
    settings().setInt("level", level_);
    newGame();
  }

  void newGame() {
    mine_.assign(w_ * h_, 0);
    open_.assign(w_ * h_, 0);
    flag_.assign(w_ * h_, 0);
    firstMove_ = true;
    over_ = won_ = false;
    boomX_ = boomY_ = -1;
    seeded_ = false;
    running_ = false;
    elapsed_ = 0;
    startMines_.clear();
    curX_ = std::min(curX_, w_ - 1);
    curY_ = std::min(curY_, h_ - 1);
    layout(width(), tableTop(), tableBottom());
    redraw();
  }

  // Mines anywhere but the 3x3 around (fx, fy), from seed (same on every
  // system this front end runs on)
  void placeMines(int fx, int fy, uint32_t seed) {
    seed_ = seed;
    std::mt19937 gen(seed);
    mine_.assign(w_ * h_, 0);
    int free = 0;
    for (int y = 0; y < h_; ++y)
      for (int x = 0; x < w_; ++x)
        if (std::abs(x - fx) > 1 || std::abs(y - fy) > 1) ++free;
    int want = std::min(mines_, free);
    int placed = 0;
    while (placed < want) {
      int x = (int)(gen() % (uint32_t)w_), y = (int)(gen() % (uint32_t)h_);
      if (mine_[at(x, y)] || (std::abs(x - fx) <= 1 && std::abs(y - fy) <= 1)) continue;
      mine_[at(x, y)] = 1;
      ++placed;
    }
    startMines_ = mine_;
  }

  void startClock() {
    if (!running_ && !over_ && !won_) {
      running_ = true;
      startTicks_ = SDL_GetTicks();
    }
  }
  void stopClock() {
    if (running_) elapsed_ = (SDL_GetTicks() - startTicks_) / 1000;
    running_ = false;
  }

  void openCell(int x, int y) {
    // flood fill without deep recursion (Hard and big custom boards)
    std::vector<int> stack = {at(x, y)};
    while (!stack.empty()) {
      int i = stack.back();
      stack.pop_back();
      if (open_[i] || flag_[i]) continue;
      open_[i] = 1;
      int cx = i % w_, cy = i / w_;
      if (!mine_[i] && adjacent(cx, cy) == 0)
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx)
            if (inside(cx + dx, cy + dy) && !open_[at(cx + dx, cy + dy)]) stack.push_back(at(cx + dx, cy + dy));
    }
  }

  void lose(int x, int y) {
    over_ = true;
    boomX_ = x;
    boomY_ = y;
    stopClock();
    for (size_t i = 0; i < mine_.size(); ++i)
      if (mine_[i] && !flag_[i]) open_[i] = 1;
  }

  void checkWin() {
    for (size_t i = 0; i < mine_.size(); ++i)
      if (!mine_[i] && !open_[i]) return;
    won_ = true;
    stopClock();
    for (size_t i = 0; i < mine_.size(); ++i)
      if (mine_[i]) flag_[i] = 1;
    redraw();
    int t = (int)elapsed_;
    if (level_ < 3 && isHighScore(t, levelName())) {
      std::vector<ui::FormDialog::Field> f(1);
      f[0].label = "Name:";
      f[0].value = name_;
      f[0].digitsOnly = false;
      f[0].maxLen = 20;
      char prompt[160];
      snprintf(prompt, sizeof prompt, "A new best time for %s: %d seconds! Your name for the high scores:",
               levelName(), t);
      showDialog(new ui::FormDialog("You Won!", prompt, f, [this, t](const std::vector<std::string> &v) {
        if (!v.empty() && !v[0].empty()) name_ = v[0];
        settings().set("name", name_);
        addScore({name_, t, levelName()});
        saveSettings();
        showScores();
      }));
    } else {
      char msg[120];
      snprintf(msg, sizeof msg, "You cleared the board in %d seconds.", t);
      message("You Won!", msg);
    }
  }

  void reveal(int x, int y) {
    if (over_ || won_ || !inside(x, y)) return;
    if (firstMove_) {
      if (!seeded_) placeMines(x, y, (uint32_t)rand() ^ (SDL_GetTicks() << 12));
      firstMove_ = false;
      firstX_ = x;
      firstY_ = y;
      startClock();
    }
    int i = at(x, y);
    if (open_[i]) { chord(x, y); return; }
    if (flag_[i]) return;
    if (mine_[i]) { lose(x, y); return; }
    openCell(x, y);
    checkWin();
  }
  int firstX_ = 0, firstY_ = 0;

  // A number with all its flags placed: open the other neighbours
  void chord(int x, int y) {
    if (over_ || won_ || !inside(x, y) || !open_[at(x, y)]) return;
    if (adjacent(x, y) != adjacentFlags(x, y)) return;
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx) {
        int nx = x + dx, ny = y + dy;
        if (!inside(nx, ny)) continue;
        int i = at(nx, ny);
        if (flag_[i] || open_[i]) continue;
        if (mine_[i]) { lose(nx, ny); return; }
        openCell(nx, ny);
      }
    checkWin();
  }

  void toggleFlag(int x, int y) {
    if (over_ || won_ || !inside(x, y) || open_[at(x, y)]) return;
    flag_[at(x, y)] ^= 1;
  }

  // The same mines again, all squares closed
  void resetGame() {
    if (startMines_.empty()) { newGame(); return; }
    std::vector<uint8_t> keep = startMines_;
    uint32_t seed = seed_;
    newGame();
    mine_ = keep;
    startMines_ = keep;
    seed_ = seed;
    seeded_ = true;   // no new placement on the first click
  }

  void playSeed(uint32_t seed) {
    newGame();
    placeMines(0, 0, seed);   // as the GTK version: clear around the top left corner
    seeded_ = true;
  }

  // ------------------------------------------------ high scores
  std::string scoresFile() const {
#ifdef __DJGPP__
    return configDir() + "SCORES.TXT";
#else
    // shared with the GTK and Windows versions
#ifdef _WIN32
    const char *home = getenv("APPDATA");
    const char *sep = "\\";
#else
    const char *home = getenv("HOME");
    const char *sep = "/";
#endif
    if (!home) return configDir() + "scores.txt";
    std::string dir = std::string(home) + sep + ".minesweeper";
#ifdef _WIN32
    mkdir(dir.c_str());
#else
    mkdir(dir.c_str(), 0755);
#endif
    return dir + sep + "scores.txt";
#endif
  }

  void loadScores() {
    scores_.clear();
    FILE *f = fopen(scoresFile().c_str(), "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
      std::string l(line);
      while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
      size_t p1 = l.find('|'), p2 = l.find('|', p1 == std::string::npos ? 0 : p1 + 1);
      if (p1 == std::string::npos || p2 == std::string::npos) continue;
      scores_.push_back({l.substr(0, p1), atoi(l.substr(p1 + 1, p2 - p1 - 1).c_str()), l.substr(p2 + 1)});
    }
    fclose(f);
  }

  std::vector<Score> scoresFor(const std::string &d) const {
    std::vector<Score> v;
    for (const Score &s : scores_)
      if (s.difficulty == d) v.push_back(s);
    std::stable_sort(v.begin(), v.end(), [](const Score &a, const Score &b) { return a.time < b.time; });
    if (v.size() > 10) v.resize(10);
    return v;
  }

  bool isHighScore(int t, const std::string &d) {
    loadScores();
    std::vector<Score> v = scoresFor(d);
    return v.size() < 10 || t < v.back().time;
  }

  void addScore(const Score &s) {
    loadScores();
    scores_.push_back(s);
    // keep the best 10 of each difficulty
    std::vector<Score> keep;
    for (const char *d : {"Easy", "Medium", "Hard"})
      for (const Score &x : scoresFor(d)) keep.push_back(x);
    FILE *f = fopen(scoresFile().c_str(), "w");
    if (!f) return;
    for (const Score &x : keep) fprintf(f, "%s|%d|%s\n", x.name.c_str(), x.time, x.difficulty.c_str());
    fclose(f);
    scores_ = keep;
  }

  void showScores() {
    loadScores();
    std::string t;
    for (const char *d : {"Easy", "Medium", "Hard"}) {
      t += std::string(d) + ":\n";
      std::vector<Score> v = scoresFor(d);
      if (v.empty()) t += "(none yet)\n";
      for (size_t i = 0; i < v.size(); ++i) {
        char buf[96];
        snprintf(buf, sizeof buf, "%u. %s - %d s\n", (unsigned)i + 1, v[i].name.c_str(), v[i].time);
        t += buf;
      }
      t += "\n";
    }
    message("High Scores", t, 360);
  }

  // ------------------------------------------------ dialogs
  void askCustom() {
    std::vector<ui::FormDialog::Field> f(3);
    f[0].label = "Width (8-50):";   f[0].value = std::to_string(customW_);
    f[1].label = "Height (8-50):";  f[1].value = std::to_string(customH_);
    f[2].label = "Mines:";          f[2].value = std::to_string(customMines_);
    showDialog(new ui::FormDialog("Custom Board", "", f, [this](const std::vector<std::string> &v) {
      int w = atoi(v[0].c_str()), h = atoi(v[1].c_str()), m = atoi(v[2].c_str());
      if (w < 8 || w > 50 || h < 8 || h > 50) {
        message("Custom Board", "The width and height must be between 8 and 50.");
        return;
      }
      if (m < 1 || m > w * h - 9) {
        message("Custom Board", "The number of mines must be between 1 and " + std::to_string(w * h - 9) +
                                    " for that size (the first click needs room).");
        return;
      }
      customW_ = w; customH_ = h; customMines_ = m;
      settings().setInt("customw", w);
      settings().setInt("customh", h);
      settings().setInt("custommines", m);
      setLevel(3);
      saveSettings();
    }));
  }

  void askSeed() {
    showDialog(new ui::NumberDialog("Game Number", "Play game number (the mines come from it):",
                                    std::to_string(seed_), [this](const std::string &v) {
                                      if (!v.empty()) playSeed((uint32_t)strtoul(v.c_str(), nullptr, 10));
                                    }));
  }

  // ------------------------------------------------ AppBase
  int shownSeconds_ = -1;
  void idle() override {
    if (seconds() != shownSeconds_) { shownSeconds_ = seconds(); redraw(); }
  }

  void start(int argc, char **argv) override {
    (void)argc; (void)argv;
    setLevel(level_);
  }

  void loadOptions(const Settings &s) override {
    customW_ = std::max(8, std::min(50, s.getInt("customw", 20)));
    customH_ = std::max(8, std::min(50, s.getInt("customh", 20)));
    customMines_ = std::max(1, std::min(customW_ * customH_ - 9, s.getInt("custommines", 60)));
    level_ = std::max(0, std::min(3, s.getInt("level", 0)));
    name_ = s.get("name", "Player");
  }

  void saveOptions(Settings &s) override {
    s.setInt("level", level_);
    s.set("name", name_);
  }

  void buildMenus(std::vector<ui::Menu> &menus) override {
    auto item = [](const std::string &l, const std::string &sc, std::function<void()> a) {
      ui::MenuItem m;
      m.label = l; m.shortcut = sc; m.action = std::move(a);
      return m;
    };
    ui::Menu game;
    game.title = "Game";
    game.items.push_back(item("New Game", "N", [this] { newGame(); }));
    game.items.push_back(item("Reset Current Game", "Ctrl+R", [this] { resetGame(); }));
    game.items.push_back(item("Game Number...", "Ctrl+S", [this] { askSeed(); }));
    game.items.push_back(ui::MenuItem::sep());
    game.items.push_back(item("High Scores", "Ctrl+H", [this] { showScores(); }));
    game.items.push_back(ui::MenuItem::sep());
    game.items.push_back(item("Quit", "Ctrl+Q", [this] { quit(); }));
    menus.push_back(game);

    ui::Menu diff;
    diff.title = "Difficulty";
    const char *keys[4] = {"F1", "F2", "F3", "F4"};
    for (int l = 0; l < 4; ++l) {
      ui::MenuItem it;
      it.label = l < 3 ? std::string(LEVELS[l].name) + " (" + std::to_string(LEVELS[l].w) + "x" +
                             std::to_string(LEVELS[l].h) + ", " + std::to_string(LEVELS[l].mines) + " mines)"
                       : "Custom...";
      it.shortcut = keys[l];
      it.radio = true;
      it.checked = [this, l] { return level_ == l; };
      it.action = [this, l] { if (l == 3) askCustom(); else setLevel(l); };
      diff.items.push_back(it);
    }
    menus.push_back(diff);
  }

  void layout(int w, int top, int bottom) override {
    int m = std::max(6, w / 100);
    int panelH = std::max(36, std::min(56, (bottom - top) / 10));
    int availW = w - 2 * m - 12, availH = bottom - top - 3 * m - panelH - 12;
    cs_ = std::max(8, std::min(40, std::min(availW / w_, availH / h_)));
    int bw = cs_ * w_, bh = cs_ * h_;
    int totalW = std::max(bw, 180) + 12;
    int x0 = (w - totalW) / 2;
    int y0 = top + m;
    panel_ = Rect(x0, y0, totalW, panelH);
    board_ = Rect(x0 + (totalW - bw) / 2, y0 + panelH + m + 6, bw, bh);
    int fs = panelH - 12;
    face_ = Rect(panel_.x + (panel_.w - fs) / 2, panel_.y + 6, fs, fs);
    int dh = panelH - 16, dw = dh * 3 * 13 / 23 + 6;
    counter_ = Rect(panel_.x + 8, panel_.y + 8, dw, dh);
    timer_ = Rect(panel_.x + panel_.w - 8 - dw, panel_.y + 8, dw, dh);
  }

  // ------------------------------------------------ drawing
  static void bevel(Surface &s, Rect r, int t, bool raised) {
    uint32_t light = rgb(255, 255, 255), dark = rgb(128, 128, 128);
    uint32_t a = raised ? light : dark, b = raised ? dark : light;
    for (int i = 0; i < t; ++i) {
      gfx::fill(s, Rect(r.x + i, r.y + i, r.w - 2 * i, 1), a);
      gfx::fill(s, Rect(r.x + i, r.y + i, 1, r.h - 2 * i), a);
      gfx::fill(s, Rect(r.x + i, r.y + r.h - 1 - i, r.w - 2 * i, 1), b);
      gfx::fill(s, Rect(r.x + r.w - 1 - i, r.y + i, 1, r.h - 2 * i), b);
    }
  }

  // Seven-segment number (red on black), like the old counters
  static void led(Surface &s, Rect r, int value) {
    gfx::fill(s, r, rgb(0, 0, 0));
    char buf[8];
    if (value < -99) value = -99;
    if (value > 999) value = 999;
    snprintf(buf, sizeof buf, value < 0 ? "-%02d" : "%03d", value < 0 ? -value : value);
    static const uint8_t SEG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    int dw = (r.w - 6) / 3, dh = r.h - 6;
    int t = std::max(2, dh / 9);
    for (int k = 0; k < 3; ++k) {
      int x = r.x + 3 + k * dw + 1, y = r.y + 3, w = dw - 3, h = dh;
      uint8_t on = buf[k] == '-' ? 0x40 : SEG[buf[k] - '0'];
      for (int sgm = 0; sgm < 7; ++sgm) {
        Rect seg;
        switch (sgm) {
          case 0: seg = Rect(x + t, y, w - 2 * t, t); break;                       // top
          case 1: seg = Rect(x + w - t, y + t, t, h / 2 - t); break;                // top right
          case 2: seg = Rect(x + w - t, y + h / 2 + 1, t, h / 2 - t - 1); break;    // bottom right
          case 3: seg = Rect(x + t, y + h - t, w - 2 * t, t); break;                // bottom
          case 4: seg = Rect(x, y + h / 2 + 1, t, h / 2 - t - 1); break;            // bottom left
          case 5: seg = Rect(x, y + t, t, h / 2 - t); break;                        // top left
          default: seg = Rect(x + t, y + h / 2 - t / 2, w - 2 * t, t); break;      // middle
        }
        gfx::fill(s, seg, (on >> sgm) & 1 ? rgb(255, 0, 0) : rgb(70, 0, 0));
      }
    }
  }

  void drawFace(Surface &s) {
    bevel(s, face_, 2, !facePressed_);
    gfx::fill(s, Rect(face_.x + 2, face_.y + 2, face_.w - 4, face_.h - 4), rgb(192, 192, 192));
    int d = face_.w * 7 / 10;
    Rect c(face_.x + (face_.w - d) / 2 + (facePressed_ ? 1 : 0), face_.y + (face_.h - d) / 2 + (facePressed_ ? 1 : 0), d, d);
    gfx::fillRound(s, c, d / 2, rgb(0, 0, 0));
    gfx::fillRound(s, Rect(c.x + 1, c.y + 1, d - 2, d - 2), (d - 2) / 2, rgb(255, 230, 0));
    float cx = c.x + d / 2.0f, cy = c.y + d / 2.0f, r = d / 2.0f;
    int ex = (int)(r * 0.38f), ey = (int)(r * 0.3f), es = std::max(2, d / 10);
    bool worried = (pressX_ >= 0 || leftHeld_) && !over_ && !won_;
    if (over_) {   // crosses for eyes
      for (int side = -1; side <= 1; side += 2)
        for (int k = -es; k <= es; ++k) {
          gfx::fill(s, Rect((int)cx + side * ex + k, (int)cy - ey + k, 1, 1), rgb(0, 0, 0));
          gfx::fill(s, Rect((int)cx + side * ex + k, (int)cy - ey - k, 1, 1), rgb(0, 0, 0));
        }
    } else if (won_) {   // sunglasses
      gfx::fill(s, Rect((int)cx - ex - es - 1, (int)cy - ey - es / 2 - 1, 2 * (ex + es) + 3, 1), rgb(0, 0, 0));
      for (int side = -1; side <= 1; side += 2)
        gfx::fillRound(s, Rect((int)cx + side * ex - es - 1, (int)cy - ey - es / 2 - 1, 2 * es + 3, es + 3), 2, rgb(0, 0, 0));
    } else {
      for (int side = -1; side <= 1; side += 2)
        gfx::fillRound(s, Rect((int)cx + side * ex - es / 2, (int)cy - ey - es / 2, es + 1, es + 1), es, rgb(0, 0, 0));
    }
    // mouth
    if (worried) {
      int m = std::max(3, d / 6);
      gfx::frameRound(s, Rect((int)cx - m / 2, (int)(cy + r * 0.3f), m, m), m / 2, rgb(0, 0, 0), 1);
    } else {
      float mr = r * 0.5f;
      for (int y = (int)(cy - mr); y <= (int)(cy + mr) + 1; ++y)
        for (int x = (int)(cx - mr) - 1; x <= (int)(cx + mr) + 1; ++x) {
          float dx = x + 0.5f - cx, dy = y + 0.5f - (over_ ? cy + r * 0.75f : cy);
          float dd = std::sqrt(dx * dx + dy * dy);
          bool lower = over_ ? dy < -mr * 0.45f : dy > mr * 0.45f;
          if (lower && std::fabs(dd - mr) < 0.8f) gfx::fill(s, Rect(x, y, 1, 1), rgb(0, 0, 0));
        }
    }
  }

  void drawMine(Surface &s, Rect r) {
    int d = r.w * 6 / 10;
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    int sp = r.w * 4 / 10;
    gfx::fill(s, Rect(cx - sp, cy, 2 * sp + 1, std::max(1, r.w / 16)), rgb(0, 0, 0));
    gfx::fill(s, Rect(cx, cy - sp, std::max(1, r.w / 16), 2 * sp + 1), rgb(0, 0, 0));
    for (int k = -sp * 7 / 10; k <= sp * 7 / 10; ++k) {
      gfx::fill(s, Rect(cx + k, cy + k, 1, 1), rgb(0, 0, 0));
      gfx::fill(s, Rect(cx + k, cy - k, 1, 1), rgb(0, 0, 0));
    }
    gfx::fillRound(s, Rect(cx - d / 2, cy - d / 2, d, d), d / 2, rgb(0, 0, 0));
    int g = std::max(2, d / 4);
    gfx::fillRound(s, Rect(cx - d / 4, cy - d / 4, g, g), g / 2, rgb(255, 255, 255));
  }

  void drawFlag(Surface &s, Rect r) {
    int cx = r.x + r.w / 2;
    int pole = std::max(1, r.w / 14);
    int top = r.y + r.h / 5, base = r.y + r.h * 4 / 5;
    gfx::fill(s, Rect(cx, top, pole, base - top), rgb(0, 0, 0));
    gfx::fill(s, Rect(cx - r.w / 4, base - std::max(2, r.h / 12), r.w / 2 + pole, std::max(2, r.h / 12)), rgb(0, 0, 0));
    gfx::fill(s, Rect(cx - r.w / 6, base - std::max(4, r.h / 6), r.w / 3 + pole, std::max(2, r.h / 12)), rgb(0, 0, 0));
    int fh = r.h * 3 / 10;
    for (int y = 0; y < fh; ++y) {
      int len = (r.w * 3 / 10) * (fh / 2 - std::abs(y - fh / 2)) / std::max(1, fh / 2);
      gfx::fill(s, Rect(cx - len, top + y, len + pole, 1), rgb(230, 0, 0));
    }
  }

  void draw(Surface &s) override {
    // the frame around everything, the panel and the board
    Rect outer(panel_.x - 6, panel_.y - 6, panel_.w + 12, board_.y + board_.h + 12 - panel_.y);
    bevel(s, outer, 3, true);
    bevel(s, panel_, 2, false);
    bevel(s, Rect(board_.x - 3, board_.y - 3, board_.w + 6, board_.h + 6), 3, false);
    led(s, counter_, mines_ - flags());
    led(s, timer_, seconds());
    drawFace(s);

    const FontData &nf = cs_ >= 26 ? gfx::fontBig() : gfx::fontBold();
    static const uint32_t NUM[9] = {0, rgb(0, 0, 255), rgb(0, 128, 0), rgb(255, 0, 0), rgb(0, 0, 128),
                                    rgb(128, 0, 0), rgb(0, 128, 128), rgb(0, 0, 0), rgb(128, 128, 128)};
    int bt = std::max(1, cs_ / 10);
    for (int y = 0; y < h_; ++y)
      for (int x = 0; x < w_; ++x) {
        Rect r(board_.x + x * cs_, board_.y + y * cs_, cs_, cs_);
        int i = at(x, y);
        bool pressed = !open_[i] && !flag_[i] && !over_ && !won_ &&
                       ((x == pressX_ && y == pressY_) ||
                        (chordPress_ && std::abs(x - pressX_) <= 1 && std::abs(y - pressY_) <= 1));
        if (open_[i] || pressed) {
          gfx::fill(s, r, (x == boomX_ && y == boomY_) ? rgb(255, 0, 0) : rgb(192, 192, 192));
          gfx::fill(s, Rect(r.x, r.y, r.w, 1), rgb(128, 128, 128));
          gfx::fill(s, Rect(r.x, r.y, 1, r.h), rgb(128, 128, 128));
          if (open_[i]) {
            if (mine_[i]) drawMine(s, r);
            else {
              int n = adjacent(x, y);
              if (n) gfx::textCentered(s, nf, Rect(r.x + 1, r.y + 1, r.w, r.h), std::to_string(n), NUM[n]);
            }
          }
        } else {
          gfx::fill(s, r, rgb(192, 192, 192));
          bevel(s, r, bt, true);
          if (flag_[i]) {
            drawFlag(s, r);
            if (over_ && !mine_[i]) {   // a wrong flag
              drawMine(s, r);
              for (int k = 2; k < cs_ - 2; ++k) {
                gfx::fill(s, Rect(r.x + k, r.y + k, 2, 1), rgb(255, 0, 0));
                gfx::fill(s, Rect(r.x + cs_ - 1 - k, r.y + k, 2, 1), rgb(255, 0, 0));
              }
            }
          }
        }
      }
    if (keyboardInUse()) {
      Rect r(board_.x + curX_ * cs_, board_.y + curY_ * cs_, cs_, cs_);
      gfx::frame(s, r, rgb(0, 90, 255), std::max(2, cs_ / 10));
    }
  }

  bool cellAt(int px, int py, int &x, int &y) const {
    if (!board_.contains(px, py)) return false;
    x = (px - board_.x) / cs_;
    y = (py - board_.y) / cs_;
    return inside(x, y);
  }

  // ------------------------------------------------ input
  void mouseDown(int px, int py, int button, int clicks) override {
    (void)clicks;
    if (face_.contains(px, py) && button == SDL_BUTTON_LEFT) {
      facePressed_ = true;
      redraw();
      return;
    }
    int x, y;
    bool cell = cellAt(px, py, x, y);
    if (button == SDL_BUTTON_LEFT) leftHeld_ = true;
    if (!cell || over_ || won_) { redraw(); return; }
    if (button == SDL_BUTTON_RIGHT) {
      toggleFlag(x, y);
    } else if (button == SDL_BUTTON_LEFT || button == SDL_BUTTON_MIDDLE) {
      pressX_ = x;
      pressY_ = y;
      chordPress_ = button == SDL_BUTTON_MIDDLE || open_[at(x, y)];
    }
    redraw();
  }

  void mouseMove(int px, int py, bool leftDown) override {
    if (facePressed_) {
      bool in = face_.contains(px, py);
      (void)in;
      return;
    }
    if (pressX_ < 0 || !leftDown) return;
    int x, y;
    if (!cellAt(px, py, x, y)) { x = y = -1; }
    if (x != pressX_ || y != pressY_) {
      pressX_ = x;
      pressY_ = y;
      if (x >= 0) chordPress_ = open_[at(x, y)];
      redraw();
    }
  }

  void mouseUp(int px, int py, int button) override {
    if (button == SDL_BUTTON_LEFT) leftHeld_ = false;
    if (facePressed_) {
      facePressed_ = false;
      if (face_.contains(px, py)) newGame();
      redraw();
      return;
    }
    if (pressX_ >= 0 && (button == SDL_BUTTON_LEFT || button == SDL_BUTTON_MIDDLE)) {
      int x = pressX_, y = pressY_;
      bool chordIt = button == SDL_BUTTON_MIDDLE;
      pressX_ = pressY_ = -1;
      chordPress_ = false;
      int cx, cy;
      if (cellAt(px, py, cx, cy) && cx == x && cy == y) {
        if (chordIt) chord(x, y);
        else reveal(x, y);
      }
    }
    redraw();
  }

  bool key(SDL_Keycode k, SDL_Keymod mod) override {
    bool ctrl = (mod & SDL_KMOD_CTRL) != 0;
    if (ctrl) {
      switch (k) {
        case SDLK_R: resetGame(); return true;
        case SDLK_S: askSeed(); return true;
        case SDLK_H: showScores(); return true;
        case SDLK_N: newGame(); return true;
        default: return false;
      }
    }
    switch (k) {
      case SDLK_N: case SDLK_F5: newGame(); return true;
      case SDLK_F1: setLevel(0); return true;
      case SDLK_F2: setLevel(1); return true;
      case SDLK_F3: setLevel(2); return true;
      case SDLK_F4: askCustom(); return true;
      case SDLK_LEFT: curX_ = (curX_ + w_ - 1) % w_; return true;
      case SDLK_RIGHT: curX_ = (curX_ + 1) % w_; return true;
      case SDLK_UP: curY_ = (curY_ + h_ - 1) % h_; return true;
      case SDLK_DOWN: curY_ = (curY_ + 1) % h_; return true;
      case SDLK_SPACE: case SDLK_RETURN: case SDLK_KP_ENTER:
        reveal(curX_, curY_);
        return true;
      case SDLK_F: case SDLK_INSERT: case SDLK_0:
        toggleFlag(curX_, curY_);
        return true;
      default: return false;
    }
  }

  std::string statusLeft() override {
    char buf[96];
    snprintf(buf, sizeof buf, "Mines left: %d     Time: %d:%02d", mines_ - flags(), seconds() / 60, seconds() % 60);
    std::string s = buf;
    if (over_) s += "     Boom! Click the face or press N for a new game";
    else if (won_) s += "     Cleared!";
    return s;
  }

  std::string statusRight() override {
    char buf[64];
    snprintf(buf, sizeof buf, "%s  %dx%d, %d mines", levelName(), w_, h_, mines_);
    std::string s = buf;
    if (seeded_) s += "  (game " + std::to_string(seed_) + ")";
    return s;
  }

  void dumpState(FILE *f) override {
    fprintf(f, "level %d %dx%d mines %d over %d won %d seed %lu flags %d\n", level_, w_, h_, mines_, over_,
            won_, (unsigned long)seed_, flags());
    for (int y = 0; y < h_; ++y) {
      for (int x = 0; x < w_; ++x) {
        int i = at(x, y);
        char c = flag_[i] ? 'F' : !open_[i] ? (mine_[i] ? '*' : '#') : mine_[i] ? 'X' : (char)('0' + adjacent(x, y));
        fputc(c, f);
      }
      fputc('\n', f);
    }
  }

  std::string howToPlay() override {
    return "Open every square that doesn't hide a mine.\n\n"
           "Left-click a square to open it. A number tells how many of the eight squares around it "
           "hide mines; an empty square opens its neighbours by itself. The first square you open "
           "never has a mine.\n\n"
           "Right-click a square to put a flag on it (or take it off) where you think a mine is.\n\n"
           "Click a number (or middle-click it) when all its mines are flagged to open the rest of "
           "the squares around it. A wrong flag there sets off a mine.\n\n"
           "The counter on the left shows the mines left to flag, the one on the right the time. "
           "Click the face to start again.\n\n"
           "The best ten times of Easy, Medium and Hard go in the high scores.";
  }

  std::string keysHelp() override {
    return "Arrow keys: move the square cursor.   Space or Enter: open it (or open around a number).\n"
           "F, Insert or 0: flag.\n\n"
           "N or F5: new game.   F1 / F2 / F3: Easy / Medium / Hard.   F4: custom board.\n"
           "Ctrl+R: the same mines again.   Ctrl+S: game number.   Ctrl+H: high scores.";
  }

  std::string aboutText() override {
    return "Minesweeper\n\nBy Jason Brian Hall, https://github.com/jasonbrianhall/minesweeper";
  }
};

int main(int argc, char **argv) {
  Minesweeper game;
  return game.run(argc, argv);
}
