#include "appbase.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "font_data.h"
#include "video.h"

// SDL_GAME_TRACE=file logs startup steps and script
// commands, for finding where something stops on a machine without a debugger
static void trace(const char *what) {
  static const char *file = getenv("SDL_GAME_TRACE");
  if (!file || !*file) return;
  FILE *f = fopen(file, "a");
  if (!f) return;
  fprintf(f, "%lu %s\n", (unsigned long)SDL_GetTicks(), what);
  fclose(f);
}

// ---------------------------------------------------------------- settings
bool Settings::load(const std::string &file) {
  FILE *f = fopen(file.c_str(), "r");
  if (!f) return false;
  char line[512];
  while (fgets(line, sizeof line, f)) {
    std::string s(line);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    size_t eq = s.find('=');
    if (eq == std::string::npos || s[0] == '#' || s[0] == ';') continue;
    values_[s.substr(0, eq)] = s.substr(eq + 1);
  }
  fclose(f);
  return true;
}

bool Settings::save(const std::string &file) const {
  FILE *f = fopen(file.c_str(), "w");
  if (!f) return false;
  for (auto &kv : values_) fprintf(f, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
  fclose(f);
  return true;
}

std::string Settings::get(const std::string &key, const std::string &def) const {
  auto it = values_.find(key);
  return it == values_.end() ? def : it->second;
}

int Settings::getInt(const std::string &key, int def) const {
  auto it = values_.find(key);
  return it == values_.end() || it->second.empty() ? def : atoi(it->second.c_str());
}

// ---------------------------------------------------------------- setup
AppBase::AppBase(const char *title, const char *shortName) : title_(title), short_(shortName) {}
AppBase::~AppBase() {}

std::string AppBase::upper(std::string s) {
  for (char &c : s)
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
  return s;
}

static std::string withSlash(std::string d) {
  if (!d.empty() && d.back() != '/' && d.back() != '\\') d += '/';
  return d;
}

void AppBase::findPaths(const char *argv0) {
  const char *base = SDL_GetBasePath();
  if (base && *base) exeDir_ = withSlash(base);
  else if (argv0) {
    std::string a(argv0);
    size_t s = a.find_last_of("/\\");
    exeDir_ = s == std::string::npos ? "./" : a.substr(0, s + 1);
  } else {
    exeDir_ = "./";
  }
#ifdef __DJGPP__
  configDir_ = exeDir_;   // next to the EXE, as DOS programs do
#else
  char *pref = SDL_GetPrefPath("sdl-games", short_.c_str());
  configDir_ = pref ? withSlash(pref) : exeDir_;
  SDL_free(pref);
#endif
}

static std::string settingsFile(const std::string &dir, const std::string &name) {
#ifdef __DJGPP__
  return dir + AppBase::upper(name) + ".INI";
#else
  return dir + name + ".ini";
#endif
}

void AppBase::saveSettings() {
  settings_.set("video", video::modeId());
  saveOptions(settings_);
  settings_.save(settingsFile(configDir_, short_));
}

int AppBase::run(int argc, char **argv) {
  findPaths(argc > 0 ? argv[0] : nullptr);
  settings_.load(settingsFile(configDir_, short_));
  trace("SDL_Init");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
    printf("SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  std::string env = upper(short_) + "_VIDEO";
  if (!video::open(title_.c_str(), settings_.get("video"), env.c_str())) {
    printf("Video: %s\n", SDL_GetError());
    SDL_Quit();
    return 1;
  }
  SDL_SetWindowTitle(video::window(), title_.c_str());
  srand((unsigned)time(nullptr) ^ SDL_GetTicks());
  loadOptions(settings_);
  buildAllMenus();
  video::sizeChanged();
  relayout();
  trace("start");
  start(argc, argv);
  loadScript();
  trace("main loop");

  while (running_) {
    SDL_Event e;
    bool busy = scriptPos_ < script_.size();
    if (busy) {
      while (SDL_PollEvent(&e)) handleEvent(e);
    } else if (SDL_WaitEventTimeout(&e, 100)) {
      handleEvent(e);
      while (SDL_PollEvent(&e)) handleEvent(e);
    }
    runScript();
    if (video::sizeChanged()) relayout();
    frame();
    if (busy) SDL_Delay(5);
  }
  saveSettings();
  video::close();
  SDL_Quit();
  return 0;
}

int AppBase::tableTop() const { return ui::MenuBar::height(); }
int AppBase::tableBottom() const { return fb_.h - (gfx::lineHeight(gfx::fontUI()) + 6); }

void AppBase::relayout() {
  int w = video::width(), h = video::height();
  if (w <= 0 || h <= 0) return;
  fb_.resize(w, h);
  under_.clear();
  layout(w, tableTop(), tableBottom());
  for (auto &d : dialogs_) d->layout(w, h);
  dirty_ = true;
}

// ---------------------------------------------------------------- menus
void AppBase::buildAllMenus() {
  using ui::Menu;
  using ui::MenuItem;
  menu_.menus.clear();
  buildMenus(menu_.menus);
  auto item = [](const std::string &l, const std::string &sc, std::function<void()> a) {
    MenuItem m;
    m.label = l;
    m.shortcut = sc;
    m.action = std::move(a);
    return m;
  };
  Menu opts;
  opts.title = "Options";
  opts.items.push_back(item("Display Mode...", "", [this] { chooseMode(); }));
  if (video::canFullscreen()) opts.items.push_back(item("Full Screen", "F11", [] { video::toggleFullscreen(); }));
  size_t before = opts.items.size();
  buildOptionsMenu(opts);
  if (opts.items.size() != before) opts.items.insert(opts.items.begin() + before, MenuItem::sep());
  menu_.menus.push_back(opts);

  Menu help;
  help.title = "Help";
  help.items.push_back(item("How to Play", "", [this] {
    showDialog(new ui::MessageDialog("How to Play - " + title_, howToPlay(), {"OK"}, nullptr, 540));
  }));
  help.items.push_back(item("Keyboard", "", [this] {
    showDialog(new ui::MessageDialog("Keyboard", keysHelp() +
                                     "\n\nF10 or Alt: the menus.   Ctrl+Q: quit.", {"OK"}, nullptr, 520));
  }));
  help.items.push_back(item("About", "", [this] {
    std::string t = aboutText() + "\n\nThis is the SDL3 version, which also runs on MS-DOS and FreeDOS "
                    "(and vmdos), as well as Linux and Windows.\n\nScreen: " + video::modeId();
    showDialog(new ui::MessageDialog("About", t, {"OK"}, nullptr, 440));
  }));
  menu_.menus.push_back(help);
}

void AppBase::message(const std::string &title, const std::string &text, int width) {
  showDialog(new ui::MessageDialog(title, text, {"OK"}, nullptr, width));
}

void AppBase::showDialog(ui::Dialog *d) {
  menu_.close();
  d->layout(fb_.w, fb_.h);
  dialogs_.emplace_back(d);
  dirty_ = true;
}

void AppBase::closeDoneDialogs() {
  dialogs_.erase(std::remove_if(dialogs_.begin(), dialogs_.end(),
                                [](const std::unique_ptr<ui::Dialog> &d) { return d->done; }),
                 dialogs_.end());
}

void AppBase::chooseMode() {
  std::vector<video::Mode> ms = video::modes();
  if (ms.empty()) {
    message("Display Mode", "No other display modes.");
    return;
  }
  std::vector<std::string> names;
  for (auto &m : ms) names.push_back(m.name);
  showDialog(new ui::ListDialog("Display Mode", names, video::currentMode(), [this](int i) {
    if (!video::setMode(i)) message("Display Mode", std::string("That mode didn't work: ") + SDL_GetError());
    video::sizeChanged();
    relayout();
    saveSettings();
  }));
}

void AppBase::busyMessage(const std::string &text) {
  const FontData &f = gfx::fontBold();
  int w = gfx::textWidth(f, text) + 40, h = f.height + 24;
  Rect r((fb_.w - w) / 2, (fb_.h - h) / 2, w, h);
  gfx::fillRound(fb_, r, 6, rgba(0, 0, 0, 190));
  gfx::text(fb_, f, r.x + 20, r.y + 12, text, rgb(255, 255, 255));
  video::present(fb_, {r});
  SDL_PumpEvents();
  dirty_ = true;
}

// ---------------------------------------------------------------- drawing
void AppBase::drawStatus() {
  int y = tableBottom();
  Rect r(0, y, fb_.w, fb_.h - y);
  gfx::fill(fb_, r, rgb(236, 236, 232));
  gfx::fill(fb_, Rect(0, y, fb_.w, 1), rgb(170, 170, 166));
  const FontData &f = gfx::fontUI();
  lastStatus_ = statusLeft();
  gfx::text(fb_, f, 8, y + 4, lastStatus_, rgb(30, 30, 30));
  std::string right = statusRight();
  if (!right.empty()) gfx::text(fb_, f, fb_.w - 8 - gfx::textWidth(f, right), y + 4, right, rgb(30, 30, 30));
  damage_.push_back(r);
}

void AppBase::render() {
  fb_.resetClip();
  int top = tableTop(), bottom = tableBottom();
  gfx::fill(fb_, Rect(0, top, fb_.w, bottom - top), background());
  fb_.clip = Rect(0, top, fb_.w, bottom - top);
  draw(fb_);
  fb_.resetClip();
  drawStatus();
  menu_.draw(fb_, fb_.w, title_);
  if (!dialogs_.empty()) {
    gfx::fillBlend(fb_, Rect(0, 0, fb_.w, fb_.h), rgba(0, 0, 0, 70));
    for (auto &d : dialogs_) d->draw(fb_);
  }
  damage_.push_back(Rect(0, 0, fb_.w, fb_.h));
}

static void drawArrow(Surface &fb, int x, int y) {
  static const char *const arrow[] = {
      "X           ", "XX          ", "X.X         ", "X..X        ", "X...X       ",
      "X....X      ", "X.....X     ", "X......X    ", "X.......X   ", "X........X  ",
      "X.........X ", "X......XXXXX", "X...X..X    ", "X..XX..X    ", "X.X  X..X   ",
      "XX   X..X   ", "X     X..X  ", "      X..X  ", "       XX   "};
  for (int r = 0; r < 19; ++r)
    for (int c = 0; c < 12; ++c) {
      char ch = arrow[r][c];
      int px = x + c, py = y + r;
      if (ch == ' ' || px < 0 || py < 0 || px >= fb.w || py >= fb.h) continue;
      fb.row(py)[px] = ch == 'X' ? rgb(0, 0, 0) : rgb(255, 255, 255);
    }
}

void AppBase::frame() {
  // the mouse pointer (DOS) comes off first
  for (auto it = under_.rbegin(); it != under_.rend(); ++it) {
    Rect r = it->r;
    for (int y = 0; y < r.h; ++y) memcpy(fb_.row(r.y + y) + r.x, &it->px[(size_t)y * r.w], r.w * 4);
    damage_.push_back(r);
  }
  under_.clear();
  idle();
  if (dirty_) {
    render();
    dirty_ = false;
  } else if (statusLeft() != lastStatus_) {
    drawStatus();
  }
  if (video::drawsOwnCursor() && mouseShown_) {
    Rect r = Rect(mouseX_, mouseY_, 12, 19).intersect(Rect(0, 0, fb_.w, fb_.h));
    if (!r.empty()) {
      Under u;
      u.r = r;
      u.px.resize((size_t)r.w * r.h);
      for (int y = 0; y < r.h; ++y) memcpy(&u.px[(size_t)y * r.w], fb_.row(r.y + y) + r.x, r.w * 4);
      under_.push_back(std::move(u));
      drawArrow(fb_, mouseX_, mouseY_);
      damage_.push_back(r);
    }
  }
  if (damage_.size() > 12) {
    Rect u;
    for (const Rect &r : damage_) u = u.unite(r);
    damage_.assign(1, u);
  }
  video::present(fb_, damage_);
  damage_.clear();
}

// ---------------------------------------------------------------- input
void AppBase::handleEvent(const SDL_Event &e) {
  switch (e.type) {
    case SDL_EVENT_QUIT: running_ = false; break;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_EXPOSED: dirty_ = true; break;
    case SDL_EVENT_MOUSE_MOTION: onMouseMove((int)e.motion.x, (int)e.motion.y); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      onMouseDown((int)e.button.x, (int)e.button.y, e.button.button, e.button.clicks);
      break;
    case SDL_EVENT_MOUSE_BUTTON_UP: onMouseUp((int)e.button.x, (int)e.button.y, e.button.button); break;
    case SDL_EVENT_MOUSE_WHEEL: {
      int dy = e.wheel.y > 0 ? 1 : (e.wheel.y < 0 ? -1 : 0);
      if (!dy) break;
      if (!dialogs_.empty()) { if (dialogs_.back()->wheel(dy)) dirty_ = true; }
      else if (!menu_.isOpen()) wheel(mouseX_, mouseY_, dy);
    } break;
    case SDL_EVENT_KEY_DOWN: onKey(e.key.key, e.key.mod); break;
    case SDL_EVENT_KEY_UP:
      // a lone Alt opens the menu bar, as in DOS and Windows programs
      if ((e.key.key == SDLK_LALT || e.key.key == SDLK_RALT) && dialogs_.empty()) {
        if (menu_.isOpen()) menu_.close();
        else menu_.openMenu(-1);
        dirty_ = true;
      }
      break;
    default: break;
  }
}

void AppBase::onMouseDown(int x, int y, int button, int clicks) {
  mouseX_ = x;
  mouseY_ = y;
  kbUsed_ = false;
  if (button == SDL_BUTTON_LEFT) leftDown_ = true;
  if (!dialogs_.empty()) {
    ui::Dialog *d = dialogs_.back().get();
    if (d->rect.contains(x, y)) d->mouseDown(x, y);
    closeDoneDialogs();
    dirty_ = true;
    return;
  }
  if (menu_.isOpen() || y < tableTop()) {
    if (menu_.mouseDown(x, y)) dirty_ = true;
    return;
  }
  if (y >= tableBottom()) return;
  mouseDown(x, y, button, clicks);
}

void AppBase::onMouseUp(int x, int y, int button) {
  mouseX_ = x;
  mouseY_ = y;
  if (button == SDL_BUTTON_LEFT) leftDown_ = false;
  if (!dialogs_.empty()) {
    dialogs_.back()->mouseUp(x, y);
    closeDoneDialogs();
    dirty_ = true;
    return;
  }
  if (menu_.isOpen()) {
    if (menu_.mouseUp(x, y)) dirty_ = true;
    return;
  }
  mouseUp(x, y, button);
}

void AppBase::onMouseMove(int x, int y) {
  mouseX_ = x;
  mouseY_ = y;
  mouseShown_ = true;
  if (!dialogs_.empty()) {
    if (dialogs_.back()->mouseMove(x, y)) dirty_ = true;
    return;
  }
  if (menu_.mouseMove(x, y)) { dirty_ = true; return; }
  if (!menu_.isOpen()) mouseMove(x, y, leftDown_);
}

void AppBase::onKey(SDL_Keycode k, SDL_Keymod mod) {
  if (!dialogs_.empty()) {
    dialogs_.back()->key(k, mod);
    closeDoneDialogs();
    dirty_ = true;
    return;
  }
  if (menu_.isOpen()) {
    menu_.key(k, mod);
    dirty_ = true;
    return;
  }
  if (k == SDLK_LALT || k == SDLK_RALT) return;   // on release
  bool ctrl = (mod & SDL_KMOD_CTRL) != 0;
  if (ctrl && k == SDLK_Q) { running_ = false; return; }
  if ((mod & SDL_KMOD_ALT) && k == SDLK_X) { running_ = false; return; }
  if (k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_UP || k == SDLK_DOWN) {
    kbUsed_ = true;
    mouseShown_ = false;
  }
  if (key(k, mod)) { dirty_ = true; return; }
  switch (k) {
    case SDLK_F10: case SDLK_ESCAPE: menu_.openMenu(-1); dirty_ = true; break;
    case SDLK_F11: video::toggleFullscreen(); break;
    default: break;
  }
}

// ---------------------------------------------------------------- test scripts
// SDL_GAME_SCRIPT=file runs commands, one a line, as if typed and clicked:
//   wait MS | move X Y | click X Y [right|middle] | dclick X Y | key NAME [ctrl|shift|alt]
//   shot FILE.BMP | dump FILE | quit
void AppBase::loadScript() {
  const char *f = getenv("SDL_GAME_SCRIPT");
  if (!f || !*f) return;
  FILE *in = fopen(f, "r");
  if (!in) return;
  char line[256];
  while (fgets(line, sizeof line, in)) {
    std::string l(line);
    while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
    if (!l.empty() && l[0] != '#') script_.push_back(l);
  }
  fclose(in);
}

void AppBase::screenshot(const std::string &file) {
  SDL_Surface *s = SDL_CreateSurfaceFrom(fb_.w, fb_.h, SDL_PIXELFORMAT_XRGB8888, fb_.px.data(), fb_.w * 4);
  if (!s) return;
  SDL_SaveBMP(s, file.c_str());
  SDL_DestroySurface(s);
}

void AppBase::runScript() {
  uint32_t now = SDL_GetTicks();
  while (scriptPos_ < script_.size() && now >= scriptWait_) {
    char cmd[32] = {0}, arg[200] = {0};
    int a = 0, b = 0;
    const std::string &l = script_[scriptPos_++];
    trace(l.c_str());
    sscanf(l.c_str(), "%31s", cmd);
    std::string rest = l.size() > strlen(cmd) ? l.substr(strlen(cmd) + 1) : "";
    std::string sc(cmd);
    if (sc == "wait") { scriptWait_ = now + (uint32_t)atoi(rest.c_str()); return; }
    if (sc == "move") { sscanf(rest.c_str(), "%d %d", &a, &b); onMouseMove(a, b); }
    else if (sc == "click" || sc == "dclick") {
      sscanf(rest.c_str(), "%d %d %199s", &a, &b, arg);
      int btn = !strcmp(arg, "right") ? SDL_BUTTON_RIGHT : (!strcmp(arg, "middle") ? SDL_BUTTON_MIDDLE : SDL_BUTTON_LEFT);
      onMouseMove(a, b);
      onMouseDown(a, b, btn, 1);
      onMouseUp(a, b, btn);
      if (sc == "dclick") { onMouseDown(a, b, btn, 2); onMouseUp(a, b, btn); }
    } else if (sc == "key") {
      char name[64] = {0}, m[32] = {0};
      sscanf(rest.c_str(), "%63s %31s", name, m);
      SDL_Keymod mod = SDL_KMOD_NONE;
      if (!strcmp(m, "ctrl")) mod = SDL_KMOD_LCTRL;
      if (!strcmp(m, "shift")) mod = SDL_KMOD_LSHIFT;
      if (!strcmp(m, "alt")) mod = SDL_KMOD_LALT;
      SDL_Keycode k = SDL_GetKeyFromName(name);
      if (k != SDLK_UNKNOWN) onKey(k, mod);
    } else if (sc == "shot") { frame(); screenshot(rest); }
    else if (sc == "dump") {
      FILE *f = fopen(rest.c_str(), "w");
      if (f) { dumpState(f); fclose(f); }
    } else if (sc == "quit") { running_ = false; return; }
    frame();
  }
}
