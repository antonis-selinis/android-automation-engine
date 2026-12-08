#pragma once
#include "Adb.hpp"
#include "Config.hpp"
#include "Vision.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

// Generic engine: screenshots, template search, taps, waiting, getting back home.
// Nothing in here is specific to one game.
// A line of text found on screen by OCR.
struct TextHit {
    cv::Rect box;
    std::string text;
    float confidence = 0.f;
};

class Bot {
public:
    Bot(const Config& cfg, Adb& adb, Vision& vision);
    ~Bot();

    const Config& cfg() const { return cfg_; }
    Adb& adb() { return adb_; }
    Vision& vision() { return vision_; }

    cv::Mat grab();                                   // fresh screenshot
    // tpl is a template name, "a|b" (whichever is there), or "text:Some words" to find
    // words on screen with OCR instead of a picture (needs the ocr-cpp models).
    Match find(const std::string& tpl);               // on a fresh screenshot
    Match findOn(const cv::Mat& screen, const std::string& tpl);

    // OCR. Results are cached per screenshot, so several text checks on the same
    // screen read it only once.
    bool ocrAvailable();
    std::vector<TextHit> readText(const cv::Mat& screen);
    Match findText(const cv::Mat& screen, const std::string& text);

    bool waitFor(const std::string& tpl, double timeoutSec);
    bool waitAndTap(const std::string& tpl, double timeoutSec);
    int tapWhileVisible(const std::string& tpl, int maxTaps);

    void tap(cv::Point p);
    void sleepMs(int ms);

    bool isHome();
    bool goHome();                                    // back out of menus / popups
    bool gameInForeground();   // true when game_package is empty (no check)
    void wakeScreen();
    bool ensureGameRunning();

    // What to do when goHome meets a battle: the "unfinished battle, continue?" Tip
    // (arg true: tap Confirm first) or a battle already on screen, e.g. a skill choice
    // (arg false). Set in main: play it out with the run engine. Returns true if handled.
    void setUnfinishedBattleHandler(std::function<bool(bool)> h) { onUnfinished_ = std::move(h); }

private:
    const Config& cfg_;
    Adb& adb_;
    Vision& vision_;
    int tapDelayMs_;
    bool restarting_ = false;
    std::function<bool(bool)> onUnfinished_;
    struct OcrState;
    std::unique_ptr<OcrState> ocr_;
};
