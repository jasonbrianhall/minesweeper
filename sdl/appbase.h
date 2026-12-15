/*
 * AppBase: the SDL3 front end's frame for one game -- the main loop, the
 * screen (a VESA mode on MS-DOS, a window elsewhere), the menu bar and
 * dialogs, settings, the mouse pointer on DOS, the status bar and test
 * scripts. A game draws its board and handles its clicks and keys.
 *
 * The same source builds for MS-DOS / FreeDOS / vmdos (DJGPP and SDL3's DOS
 * port, see msdos/) and for Linux and Windows (see Makefile).
 */
#pragma once

#include <SDL3/SDL.h>

#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "gfx.h"
#include "ui.h"

class Settings {
public:
  bool load(const std::string &file);
  bool save(const std::string &file) const;
  std::string get(const std::string &key, const std::string &def = "") const;
  int getInt(const std::string &key, int def) const;
  void set(const std::string &key, const std::string &value) { values_[key] = value; }
  void setInt(const std::string &key, int v) { values_[key] = std::to_string(v); }

private:
  std::map<std::string, std::string> values_;
};

class AppBase {
public:
  // title: "Minesweeper"; shortName: "mines" (settings: MINES.INI on DOS)
  AppBase(const char *title, const char *shortName);
  virtual ~AppBase();
  int run(int argc, char **argv);
  static std::string upper(std::string s);

protected:
  // ------------------------------------------------ what a game provides
  virtual void layout(int width, int top, int bottom) = 0;   // the area between menu and status bar
  virtual void draw(Surface &s) = 0;                        // the whole board area
  virtual void start(int argc, char **argv) = 0;            // first game (after settings and layout)
  virtual void buildMenus(std::vector<ui::Menu> &menus) = 0;   // the game's menus (Options, Help follow)
  virtual void buildOptionsMenu(ui::Menu &m) { (void)m; }  // extra Options items
  virtual void mouseDown(int x, int y, int button, int clicks) { (void)x; (void)y; (void)button; (void)clicks; }
  virtual void mouseUp(int x, int y, int button) { (void)x; (void)y; (void)button; }
  virtual void mouseMove(int x, int y, bool leftDown) { (void)x; (void)y; (void)leftDown; }
  virtual void wheel(int x, int y, int dy) { (void)x; (void)y; (void)dy; }
  virtual bool key(SDL_Keycode key, SDL_Keymod mod) { (void)key; (void)mod; return false; }
  virtual void loadOptions(const Settings &s) { (void)s; }
  virtual void saveOptions(Settings &s) { (void)s; }
  virtual std::string statusLeft() = 0;    // redrawn whenever it changes (timers)
  virtual std::string statusRight() { return ""; }
  virtual std::string howToPlay() = 0;
  virtual std::string keysHelp() = 0;
  virtual std::string aboutText() = 0;
  virtual void dumpState(FILE *f) { (void)f; }   // test scripts
  virtual uint32_t background() { return rgb(192, 192, 192); }
  virtual void idle() {}   // every pass of the main loop (about 10 a second): timers

  // ------------------------------------------------ for the games
  int width() const { return fb_.w; }
  int height() const { return fb_.h; }
  int tableTop() const;
  int tableBottom() const;
  void redraw() { dirty_ = true; }
  void message(const std::string &title, const std::string &text, int width = 400);
  void showDialog(ui::Dialog *d);
  bool dialogOpen() const { return !dialogs_.empty(); }
  Settings &settings() { return settings_; }
  void saveSettings();
  const std::string &configDir() const { return configDir_; }   // settings, scores, saves
  const std::string &title() const { return title_; }
  void quit() { running_ = false; }
  // Show a message on the screen right away (before something slow)
  void busyMessage(const std::string &text);
  bool keyboardInUse() const { return kbUsed_; }

private:
  std::string title_, short_;
  std::string exeDir_, configDir_;
  Settings settings_;
  Surface fb_;
  bool dirty_ = true, running_ = true;
  ui::MenuBar menu_;
  std::vector<std::unique_ptr<ui::Dialog>> dialogs_;
  int mouseX_ = -100, mouseY_ = -100;
  bool mouseShown_ = false, leftDown_ = false, kbUsed_ = false;
  std::string lastStatus_;
  struct Under { Rect r; std::vector<uint32_t> px; };
  std::vector<Under> under_;
  std::vector<Rect> damage_;
  std::vector<std::string> script_;
  size_t scriptPos_ = 0;
  uint32_t scriptWait_ = 0;

  void findPaths(const char *argv0);
  void buildAllMenus();
  void relayout();
  void frame();
  void render();
  void drawStatus();
  void handleEvent(const SDL_Event &e);
  void onMouseDown(int x, int y, int button, int clicks);
  void onMouseUp(int x, int y, int button);
  void onMouseMove(int x, int y);
  void onKey(SDL_Keycode key, SDL_Keymod mod);
  void closeDoneDialogs();
  void chooseMode();
  void loadScript();
  void runScript();
  void screenshot(const std::string &file);
};
