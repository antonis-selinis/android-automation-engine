#include <cstdio>
#include <ctime>
#include "Bot.hpp"
#include "Log.hpp"
#ifdef A2BOT_WITH_OCR
#include "ocrcpp/ocr.hpp"
#endif
#include <opencv2/imgcodecs.hpp>

#include <chrono>
#include <thread>

struct Bot::OcrState {
#ifdef A2BOT_WITH_OCR
    std::unique_ptr<ocrcpp::Ocr> engine;
#endif
    bool tried = false, ok = false;
    cv::Mat lastScreen;            // keeps the last screenshot alive, so its pointer is a safe key
    std::vector<TextHit> lastLines;
};

Bot::Bot(const Config& cfg, Adb& adb, Vision& vision)
    : cfg_(cfg), adb_(adb), vision_(vision),
      tapDelayMs_(cfg.integer("tap_delay_ms", 900)), ocr_(std::make_unique<OcrState>()) {}

Bot::~Bot() = default;

cv::Mat Bot::grab() { return adb_.screenshot(); }

bool Bot::ocrAvailable() {
    if (ocr_->tried) return ocr_->ok;
    ocr_->tried = true;
#ifdef A2BOT_WITH_OCR
    const std::string dir = cfg_.str("ocr_models", "ocr_models");
    ocr_->engine = std::make_unique<ocrcpp::Ocr>(dir);
    ocr_->ok = ocr_->engine->ok();
    if (ocr_->ok) logx::info("OCR ready (models: " + dir + ")");
    else logx::warn("OCR not available: " + ocr_->engine->error());
#else
    logx::warn("OCR not available: the bot was built without ocr-cpp");
#endif
    return ocr_->ok;
}

std::vector<TextHit> Bot::readText(const cv::Mat& screen) {
    if (screen.empty() || !ocrAvailable()) return {};
    if (screen.data == ocr_->lastScreen.data) return ocr_->lastLines;
    std::vector<TextHit> out;
#ifdef A2BOT_WITH_OCR
    for (const auto& l : ocr_->engine->read(screen)) out.push_back({l.box, l.text, l.confidence});
#endif
    ocr_->lastScreen = screen;
    ocr_->lastLines = out;
    return out;
}

Match Bot::findText(const cv::Mat& screen, const std::string& text) {
    Match m;
#ifdef A2BOT_WITH_OCR
    std::vector<ocrcpp::TextLine> lines;
    for (const auto& h : readText(screen)) lines.push_back({h.box, h.text, h.confidence});
    if (auto hit = ocrcpp::Ocr::find(lines, text)) {
        m.found = true;
        m.score = hit->confidence;
        m.box = hit->box;
        m.center = cv::Point(hit->box.x + hit->box.width / 2, hit->box.y + hit->box.height / 2);
    }
#else
    (void)screen; (void)text;
    ocrAvailable();   // logs once why there is no OCR
#endif
    return m;
}

Match Bot::findOn(const cv::Mat& screen, const std::string& tpl) {
    // "text:Quick Raid" = find those words with OCR.
    if (tpl.rfind("text:", 0) == 0 && tpl.find('|') == std::string::npos) return findText(screen, tpl.substr(5));
    // "a|b" = whichever of the images is on screen (e.g. two animation frames).
    size_t bar = tpl.find('|');
    if (bar == std::string::npos) return vision_.find(screen, tpl);
    size_t start = 0;
    Match best;
    while (start <= tpl.size()) {
        size_t end = tpl.find('|', start);
        if (end == std::string::npos) end = tpl.size();
        const std::string part = tpl.substr(start, end - start);
        Match m = part.rfind("text:", 0) == 0 ? findText(screen, part.substr(5)) : vision_.find(screen, part);
        if (m.found) return m;
        if (m.score > best.score) best = m;
        start = end + 1;
    }
    return best;
}

Match Bot::find(const std::string& tpl) { return findOn(grab(), tpl); }

void Bot::sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

void Bot::tap(cv::Point p) {
    adb_.tap(p.x, p.y);
    sleepMs(tapDelayMs_);
}

bool Bot::waitFor(const std::string& tpl, double timeoutSec) {
    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(static_cast<int>(timeoutSec * 1000));
    do {
        if (find(tpl).found) return true;
        sleepMs(400);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

bool Bot::waitAndTap(const std::string& tpl, double timeoutSec) {
    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(static_cast<int>(timeoutSec * 1000));
    do {
        Match m = find(tpl);
        if (m.found) {
            tap(m.center);
            return true;
        }
        sleepMs(400);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

int Bot::tapWhileVisible(const std::string& tpl, int maxTaps) {
    int taps = 0;
    while (taps < maxTaps) {
        Match m = find(tpl);
        if (!m.found) break;
        tap(m.center);
        ++taps;
    }
    return taps;
}

bool Bot::isHome() { return find(cfg_.str("home_marker", "home_marker")).found; }

bool Bot::goHome() {
    // Works from any screen: known close buttons first, then blind "safe" taps
    // (empty area, back-arrow spot, Home tab), then restart the game as a last resort.
    const auto closers = cfg_.list("popup_close_templates");
    std::vector<cv::Point> blind;
    for (const auto& s : cfg_.list("home_fallback_taps")) {
        int x = 0, y = 0;
        if (std::sscanf(s.c_str(), "%d %d", &x, &y) == 2) blind.emplace_back(x, y);
    }
    if (blind.empty()) blind = {{540, 300}, {130, 2310}, {540, 2310}};

    // Game closed or another app on top (crash, a call, an ad store page...)? Open it again.
    if (!restarting_ && !gameInForeground()) {
        logx::warn("Archero 2 is not on screen: opening it");
        wakeScreen();
        adb_.launchApp(cfg_.str("game_package"));
        sleepMs(10000);
    }

    const int attempts = cfg_.integer("home_attempts", 18);
    int blindIdx = 0;
    for (int attempt = 0; attempt < attempts; ++attempt) {
        cv::Mat screen = grab();
        if (screen.empty()) { sleepMs(1500); continue; }
        // "You have an unfinished battle, continue?" -> play it out (then the run's after-steps),
        // instead of cancelling it. If that isn't possible, popup_close_templates taps Cancel.
        if (onUnfinished_ && cfg_.boolean("resume_unfinished_battle", true)) {
            bool tip = findOn(screen, cfg_.str("unfinished_battle_marker", "unfinished_battle_text")).found;
            bool battle = false;   // a skill choice on screen = a battle is going on
            if (!tip)
                for (const auto& m : cfg_.list("skill_screen_marker"))
                    if (findOn(screen, m).found) { battle = true; break; }
            if (tip || battle) {
                if (onUnfinished_(tip)) { sleepMs(1000); continue; }
                screen = grab();
            }
        }
        if (findOn(screen, cfg_.str("home_marker", "home_marker")).found) return true;

        bool closed = false;
        for (const auto& c : closers) {
            // "marker>button": only tap BUTTON when MARKER is on screen too, so a generic
            // button (e.g. Confirm) is never pressed on a purchase popup.
            std::string btn = c;
            size_t gt = c.find('>');
            if (gt != std::string::npos) {
                if (!findOn(screen, c.substr(0, gt)).found) continue;
                btn = c.substr(gt + 1);
            }
            Match m = findOn(screen, btn);
            if (m.found) {
                logx::info("  home: tapping '" + btn + "'");
                tap(m.center);
                closed = true;
                break;
            }
        }
        // Let the screen settle before re-checking, so we SEE the home screen after a
        // close/Campaign tap instead of blind-tapping again (a 2nd Campaign/Home tap on
        // the home screen opens Guild Community and gets the bot lost).
        if (closed) { sleepMs(cfg_.integer("home_settle_ms", 1300)); continue; }

        if (attempt == 6) {   // keep a picture of the unknown screen so it can be added later
            std::string f = std::string("screenshots/stuck_") + (restarting_ ? "restart_" : "") +
                            std::to_string(std::time(nullptr)) + ".png";
            cv::imwrite(f, screen);
            logx::warn("  home: unknown screen saved as " + f);
        }
        cv::Point p = blind[blindIdx++ % blind.size()];
        logx::info("  home: blind tap " + std::to_string(p.x) + "," + std::to_string(p.y));
        tap(p);
        sleepMs(cfg_.integer("home_settle_ms", 1300));   // let it settle before re-checking home
    }

    if (!restarting_ && cfg_.boolean("restart_if_stuck", true)) {
        std::string pkg = cfg_.str("game_package");
        if (pkg.empty()) {   // "mCurrentFocus=Window{... u0 com.pkg/com.pkg.Activity}"
            std::string fg = adb_.foregroundApp();
            size_t u = fg.find(" u0 "), sl = fg.find('/');
            if (u != std::string::npos && sl != std::string::npos && sl > u + 4)
                pkg = fg.substr(u + 4, sl - (u + 4));
        }
        if (!pkg.empty()) {
            logx::warn("Still not home: restarting the game (" + pkg + ")");
            restarting_ = true;
            adb_.shell("am force-stop " + pkg);
            sleepMs(2000);
            adb_.launchApp(pkg);
            bool ok = false;
            for (int i = 0; i < 12 && !ok; ++i) {   // loading screen + login popups
                sleepMs(5000);
                ok = goHome();
            }
            restarting_ = false;
            if (ok) return true;
        }
    }
    logx::warn("Could not get back to the home screen");
    return false;
}

bool Bot::gameInForeground() {
    std::string pkg = cfg_.str("game_package");
    return pkg.empty() || adb_.foregroundApp().find(pkg) != std::string::npos;
}

void Bot::wakeScreen() {
    // Screen off -> wake it; a swipe-only lock screen is dismissed (a PIN can't be).
    std::string power = adb_.shell("dumpsys power");
    if (power.find("mWakefulness=Awake") == std::string::npos) {
        logx::info("Phone screen is off: waking it");
        adb_.shell("input keyevent KEYCODE_WAKEUP");
        sleepMs(1000);
        adb_.shell("wm dismiss-keyguard");
        sleepMs(1000);
    }
}

bool Bot::ensureGameRunning() {
    wakeScreen();
    std::string pkg = cfg_.str("game_package");
    if (pkg.empty()) return true;
    if (gameInForeground()) {
        logx::info("Archero 2 is open");
        return true;
    }

    logx::info("Archero 2 is not open: launching " + pkg);
    adb_.launchApp(pkg);
    // Loading screens and login popups take a while.
    for (int i = 0; i < 12; ++i) {
        sleepMs(5000);
        if (goHome()) return true;
    }
    return false;
}
