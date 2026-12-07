#pragma once
#include <opencv2/core.hpp>
#include <string>

// Thin wrapper around the adb command-line tool.
class Adb {
public:
    Adb(std::string adbPath, std::string serial);

    bool isConnected();
    std::string shell(const std::string& cmd);

    cv::Mat screenshot();                      // BGR image, empty on failure
    void tap(int x, int y);
    void swipe(int x1, int y1, int x2, int y2, int durationMs);
    // Press at (x1,y1), drag to (x2,y2) and HOLD there for holdMs (then release).
    // Used for walking: a floating joystick needs a sustained deflection, which
    // a plain swipe (which releases immediately) does not give.
    void holdDrag(int x1, int y1, int x2, int y2, int holdMs);
    void back();
    void keepScreenOn(bool on);
    std::string foregroundApp();
    void launchApp(const std::string& package);

private:
    std::string base() const;                  // "adb -s SERIAL"
    std::string run(const std::string& args, bool binary = false);

    std::string adbPath_;
    std::string serial_;
};
