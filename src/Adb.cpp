#include "Adb.hpp"
#include "Log.hpp"

#include <opencv2/imgcodecs.hpp>

#include <cstdio>
#include <vector>

#ifdef _WIN32
#define POPEN _popen
#define PCLOSE _pclose
#else
#define POPEN popen
#define PCLOSE pclose
#endif

Adb::Adb(std::string adbPath, std::string serial)
    : adbPath_(std::move(adbPath)), serial_(std::move(serial)) {}

std::string Adb::base() const {
    std::string cmd = "\"" + adbPath_ + "\"";
    if (!serial_.empty()) cmd += " -s " + serial_;
    return cmd;
}

std::string Adb::run(const std::string& args, bool binary) {
    std::string cmd = base() + " " + args;
#ifdef _WIN32
    // cmd.exe strips the outer quotes of the whole line, so wrap it once more.
    cmd = "\"" + cmd + "\"";
#endif
#ifdef _WIN32
    FILE* pipe = POPEN(cmd.c_str(), binary ? "rb" : "r");
#else
    (void)binary;   // POSIX popen has no binary mode (and rejects "rb")
    FILE* pipe = POPEN(cmd.c_str(), "r");
#endif
    if (!pipe) {
        logx::error("Failed to run: " + cmd);
        return {};
    }
    std::string out;
    std::vector<char> buf(1 << 16);
    size_t n;
    while ((n = fread(buf.data(), 1, buf.size(), pipe)) > 0) out.append(buf.data(), n);
    PCLOSE(pipe);
    return out;
}

bool Adb::isConnected() {
    std::string state = run("get-state");
    return state.find("device") != std::string::npos;
}

std::string Adb::shell(const std::string& cmd) { return run("shell " + cmd); }

cv::Mat Adb::screenshot() {
    // exec-out returns raw PNG bytes without line-ending conversion.
    std::string png = run("exec-out screencap -p", true);
    if (png.size() < 100) {
        logx::warn("Screenshot: adb returned " + std::to_string(png.size()) +
                   " bytes (is the phone connected, unlocked and authorized?)");
        return {};
    }
    // Some adb/phone combinations turn every "\n" into "\r\n" even with exec-out.
    // A real PNG starts with 89 50 4E 47 0D 0A, so "\r\r\n" there means it happened: undo it.
    if (png.compare(0, 7, "\x89PNG\r\r\n") == 0) {
        std::string fixed;
        fixed.reserve(png.size());
        for (size_t i = 0; i < png.size(); ++i) {
            if (png[i] == '\r' && i + 1 < png.size() && png[i + 1] == '\n') continue;
            fixed.push_back(png[i]);
        }
        png.swap(fixed);
    }
    std::vector<uchar> data(png.begin(), png.end());
    cv::Mat img = cv::imdecode(data, cv::IMREAD_COLOR);
    if (img.empty()) {
        // Show what adb actually sent, so text errors become visible.
        std::string head = png.substr(0, 120);
        for (char& c : head)
            if (c < 32 || c > 126) c = '.';
        logx::warn("Screenshot: " + std::to_string(png.size()) + " bytes but not a valid PNG. Starts with: " + head);
    }
    return img;
}

void Adb::tap(int x, int y) {
    shell("input tap " + std::to_string(x) + " " + std::to_string(y));
}

void Adb::swipe(int x1, int y1, int x2, int y2, int durationMs) {
    shell("input swipe " + std::to_string(x1) + " " + std::to_string(y1) + " " +
          std::to_string(x2) + " " + std::to_string(y2) + " " + std::to_string(durationMs));
}

void Adb::holdDrag(int x1, int y1, int x2, int y2, int holdMs) {
    // DOWN at the origin, MOVE to the deflected point, hold, then UP — all in one shell
    // session so the touch stays down the whole time (a held joystick = continuous walk).
    char sec[16];
    std::snprintf(sec, sizeof(sec), "%.2f", holdMs / 1000.0);
    shell("input motionevent DOWN " + std::to_string(x1) + " " + std::to_string(y1) +
          "; input motionevent MOVE " + std::to_string(x2) + " " + std::to_string(y2) +
          "; sleep " + sec +
          "; input motionevent UP " + std::to_string(x2) + " " + std::to_string(y2));
}

void Adb::back() { shell("input keyevent 4"); }

void Adb::keepScreenOn(bool on) {
    shell(std::string("svc power stayon ") + (on ? "true" : "false"));
}

std::string Adb::foregroundApp() {
    // Filter on our side: a "|" here would be run by the PC's shell, not the phone's.
    std::string out = shell("dumpsys window");
    size_t pos = out.find("mCurrentFocus");
    if (pos == std::string::npos) return {};
    size_t end = out.find('\n', pos);
    return out.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
}

void Adb::launchApp(const std::string& package) {
    shell("monkey -p " + package + " -c android.intent.category.LAUNCHER 1");
}
