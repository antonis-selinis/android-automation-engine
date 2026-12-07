#pragma once
#include "Adb.hpp"
#include "Config.hpp"
#include "Vision.hpp"

#include <string>
#include <vector>

// Generic engine: screenshots, template search, taps, waiting, getting back home.
// Nothing in here is specific to one game.
class Bot {
public:
    Bot(const Config& cfg, Adb& adb, Vision& vision);

    const Config& cfg() const { return cfg_; }
    Adb& adb() { return adb_; }
    Vision& vision() { return vision_; }

    cv::Mat grab();                                   // fresh screenshot
    Match find(const std::string& tpl);               // on a fresh screenshot
    Match findOn(const cv::Mat& screen, const std::string& tpl);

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

private:
    const Config& cfg_;
    Adb& adb_;
    Vision& vision_;
    int tapDelayMs_;
    bool restarting_ = false;
};
