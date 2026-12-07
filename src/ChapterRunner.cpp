#include "ChapterRunner.hpp"
#include "Log.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace {
using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point t) {
    return std::chrono::duration<double>(Clock::now() - t).count();
}
}  // namespace

std::vector<ChapterRunner::MoveStep> ChapterRunner::buildPattern(const std::vector<std::string>& items) {
    // "up:1200, left:400, down:600, wait:0" -> move steps
    std::vector<MoveStep> out;
    for (const auto& item : items) {
        size_t colon = item.find(':');
        if (colon == std::string::npos) continue;
        std::string dir = trim(item.substr(0, colon));
        int ms = 0;
        try { ms = std::stoi(item.substr(colon + 1)); } catch (...) { continue; }
        MoveStep s{0, 0, ms};
        if (dir == "up") s.dy = -1;
        else if (dir == "down") s.dy = 1;
        else if (dir == "left") s.dx = -1;
        else if (dir == "right") s.dx = 1;
        else if (dir == "wait") {}
        else { logx::warn("move_pattern: unknown direction '" + dir + "'"); continue; }
        out.push_back(s);
    }
    return out;
}

ChapterRunner::ChapterRunner(Bot& bot, const TaskScript& scripts) : bot_(bot), scripts_(scripts) {
    pattern_ = buildPattern(bot_.cfg().list("move_pattern"));
}

std::string ChapterRunner::firstVisible(const cv::Mat& screen, const std::vector<std::string>& tpls,
                                        cv::Point* where) {
    for (const auto& t : tpls) {
        Match m = bot_.findOn(screen, t);
        if (m.found) {
            if (where) *where = m.center;
            return t;
        }
    }
    return {};
}

bool ChapterRunner::start(const std::string& startTask) {
    // Navigation lives in tasks.txt so it can be fixed without recompiling.
    // The start task is responsible for getting to the right screen and pressing Start.
    if (!scripts_.run(bot_, startTask)) return false;

    // Wait until we are actually inside the run (e.g. the pause button shows).
    // Inside the run = pause button (normal or greyed) or the opening ability choice.
    std::vector<std::string> markers = bot_.cfg().list("in_run_marker");
    if (markers.empty()) markers.push_back("run_pause_button");
    for (const auto& m : bot_.cfg().list("skill_screen_marker")) markers.push_back(m);
    markers.push_back("skill_choose_title");
    bool inside = false;
    auto deadline = Clock::now() + std::chrono::seconds(bot_.cfg().integer("run_start_timeout_sec", 25));
    while (!inside && Clock::now() < deadline) {
        inside = !firstVisible(bot_.grab(), markers, nullptr).empty();
        if (!inside) bot_.sleepMs(500);
    }
    if (!inside) {
        logx::warn("Run did not start (out of energy, or chapter_start needs fixing)");
        bot_.goHome();
        return false;
    }
    return true;
}

void ChapterRunner::pickSkill(const cv::Mat& screen, const std::string& marker) {
    const Config& cfg = bot_.cfg();
    cv::Point p;
    if (!fastSkill_) {
    std::string skill = firstVisible(screen, cfg.list("skill_priority"), &p);
    if (!skill.empty()) {
        logx::info("  skill (" + marker + "): " + skill);
        bot_.tap(p);
        return;
    }

    // Nothing wanted was offered. If a skill_avoid list is set, pick any card that
    // is NOT an avoided skill, using the card slot centres for this screen.
    const auto avoid = cfg.list("skill_avoid");
    std::vector<cv::Point> slots;
    const std::string slotKey = cfg.list("slots_" + marker).empty() ? "skill_slots" : "slots_" + marker;
    for (const auto& s : cfg.list(slotKey)) {
        int x = 0, y = 0;
        if (std::sscanf(s.c_str(), "%d %d", &x, &y) == 2) slots.emplace_back(x, y);
    }
    if (!avoid.empty() && !slots.empty()) {
        std::vector<cv::Point> bad;
        for (const auto& a : avoid) {
            Match m = bot_.findOn(screen, a);
            if (m.found) bad.push_back(m.center);
        }
        const int tol = cfg.integer("skill_slot_tol", 150);
        for (const auto& s : slots) {
            bool blocked = false;
            for (const auto& b : bad)
                if (std::abs(b.x - s.x) < tol) { blocked = true; break; }
            if (!blocked) {
                logx::info("  skill (" + marker + "): avoiding listed skill, taking another card");
                bot_.tap(s);
                return;
            }
        }
    }
    }   // end !fastSkill_

    // Fast mode, or nothing from the priority list: tap this screen's fallback position.
    // "fallback_<marker> = x, y" lets 2-choice screens (valkyrie, devil) differ from 3-choice ones.
    int x = bot_.cfg().integer("skill_fallback_x", 540);
    int y = bot_.cfg().integer("skill_fallback_y", 1400);
    auto xy = bot_.cfg().list("fallback_" + marker);
    if (xy.size() == 2) {
        try { x = std::stoi(xy[0]); y = std::stoi(xy[1]); } catch (...) {}
    }
    logx::info(std::string("  skill (") + marker + "): " + (fastSkill_ ? "fast pick" : "fallback position"));
    bot_.tap(cv::Point(x, y));
}

void ChapterRunner::moveStep() {
    if (pattern_.empty()) return;
    const MoveStep& s = pattern_[patternPos_];
    patternPos_ = (patternPos_ + 1) % pattern_.size();
    if (s.dx == 0 && s.dy == 0) { bot_.sleepMs(s.ms); return; }  // "wait" step: stand and shoot

    const Config& cfg = bot_.cfg();
    int jx = cfg.integer("joystick_x", 540);
    int jy = cfg.integer("joystick_y", 1900);
    // Drag FAR past the joystick so it pins at full deflection almost instantly (a short drag
    // only inches the stick off-centre and the hero barely moves), in short repeated bursts so
    // it stays pinned for the whole step.
    int far = cfg.integer("joystick_far", 1200);
    int burst = cfg.integer("joystick_burst_ms", 250);
    int ex = jx + s.dx * far, ey = jy + s.dy * far;
    for (int elapsed = 0; elapsed < s.ms; elapsed += burst)
        bot_.adb().swipe(jx, jy, ex, ey, burst);
}

bool ChapterRunner::runProfile(const std::string& name) {
    const Config& cfg = bot_.cfg();
    std::string startTask = cfg.str(name + "_start_task", name + "_run");
    std::vector<std::string> end = cfg.list(name + "_run_end");
    int ow = cfg.integer(name + "_opening_walk_ms", 0);          // other modes: no walk to a wheel
    double mm = cfg.number(name + "_max_minutes", 8);            // safety limit
    logx::info("playrun '" + name + "' (start task: " + startTask + ")");
    return runOnce(startTask, end, ow, mm, name);
}

bool ChapterRunner::runOnce(const std::string& startTask,
                            const std::vector<std::string>& endOverride,
                            int openingWalkOverride, double maxMinutesOverride,
                            const std::string& profile) {
    if (!start(startTask)) return false;
    logx::info("Run started (" + startTask + ")");

    const Config& cfg = bot_.cfg();
    std::vector<std::string> skillMarkers = cfg.list("skill_screen_marker");
    if (skillMarkers.empty()) skillMarkers.push_back("skill_choose_title");
    std::vector<std::string> inRunMarkers = cfg.list("in_run_marker");
    if (inRunMarkers.empty()) inRunMarkers.push_back("run_pause_button");
    const auto endTemplates = endOverride.empty() ? cfg.list("run_end_templates") : endOverride;
    const auto runPopups = cfg.list("run_popup_templates");
    const auto tapAnywhere = cfg.list("run_tap_anywhere_templates");
    const int openingWalkMs = openingWalkOverride >= 0 ? openingWalkOverride : cfg.integer("opening_walk_ms", 1000);
    const bool revive = cfg.boolean("revive", false);
    const double maxMinutes = maxMinutesOverride > 0 ? maxMinutesOverride : cfg.number("chapter_max_minutes", 30);

    // Profile-aware settings: a mode can override these with <profile>_<key> in bot.ini.
    auto pkey = [&](const std::string& key) -> std::string {
        if (!profile.empty() && !cfg.list(profile + "_" + key).empty()) return profile + "_" + key;
        return key;
    };
    const double moveEvery = cfg.number(pkey("move_every_sec"), 6);
    pattern_ = buildPattern(cfg.list(pkey("move_pattern")));   // per-mode movement (e.g. up/down)
    patternPos_ = 0;
    // Optional: tap a combat skill button every few seconds (only for a named profile that sets it).
    int skillX = 0, skillY = 0;
    const std::string skillBtn = profile.empty() ? "" : cfg.str(profile + "_skill_button", "");
    const bool useSkill = std::sscanf(skillBtn.c_str(), "%d %d", &skillX, &skillY) == 2;
    const double skillEvery = cfg.number(pkey("skill_every_sec"), 0);
    auto lastSkill = Clock::now();
    fastSkill_ = cfg.boolean(pkey("skill_random"), false);   // tap a skill instantly, no search
    const int pollMs = cfg.integer(pkey("run_poll_ms"), 700);

    // Devil / Gluttony and similar "pay a price for a skill" popups to reject.
    std::vector<std::string> demonTitles = cfg.list("devil_titles");
    if (demonTitles.empty()) demonTitles = {"devil_title"};

    auto started = Clock::now();
    auto lastMove = Clock::now();
    int skills = 0;

    while (secondsSince(started) < maxMinutes * 60) {
        cv::Mat screen = bot_.grab();
        if (screen.empty()) { bot_.sleepMs(1000); continue; }
        cv::Point p;

        // 1. Result screen -> run is over.
        std::string end = firstVisible(screen, endTemplates, &p);
        if (!end.empty()) {
            ++finished_;
            logx::info("Run finished (" + end + ") after " +
                       std::to_string(static_cast<int>(secondsSince(started) / 60)) + " min, " +
                       std::to_string(skills) + " skills picked. Total runs: " + std::to_string(finished_));
            std::string afterTask;
            if (!profile.empty() && scripts_.has(profile + "_after")) afterTask = profile + "_after";
            else if (scripts_.has("chapter_after")) afterTask = "chapter_after";
            if (!afterTask.empty()) scripts_.run(bot_, afterTask);
            else bot_.goHome();
            return true;
        }

        // 2a. Devil / Gluttony: sign (costs a price) or reject.
        if (!firstVisible(screen, demonTitles, nullptr).empty()) {
            std::string action = cfg.str("devil_action", "priority");
            bool sign = action == "sign" ||
                        (action == "priority" && !firstVisible(screen, cfg.list("devil_accept"), nullptr).empty());
            logx::info(std::string("  devil: ") + (sign ? "sign" : "reject"));
            if (!bot_.waitAndTap(sign ? "devil_sign" : "devil_reject", 2)) bot_.adb().back();
            continue;
        }

        // 2. Skill choice (the opening ability and every level-up).
        std::string skillScreen = firstVisible(screen, skillMarkers, nullptr);
        if (!skillScreen.empty()) {
            pickSkill(screen, skillScreen);
            ++skills;
            if (skills == 1 && openingWalkMs > 0) {
                // After the opening ability, walk straight up to the lucky wheel.
                bot_.sleepMs(800);
                int jx = cfg.integer("joystick_x", 540), jy = cfg.integer("joystick_y", 1900);
                bot_.adb().swipe(jx, jy, jx, jy - cfg.integer("joystick_radius", 220), openingWalkMs);
                lastMove = Clock::now();
            }
            continue;
        }

        // 2b. Screens closed by tapping anywhere (e.g. the wheel's reward).
        if (!firstVisible(screen, tapAnywhere, nullptr).empty()) {
            bot_.tap(cv::Point(cfg.integer("tap_anywhere_x", 540), cfg.integer("tap_anywhere_y", 2150)));
            continue;
        }

        // 3. Death -> revive or give up.
        const std::string reviveTpl = cfg.str("revive_template");   // empty = no revive check
        if (!reviveTpl.empty() && bot_.findOn(screen, reviveTpl).found) {
            std::string btn = revive ? "revive_yes" : "revive_no";
            logx::info(std::string("  died, ") + (revive ? "reviving" : "not reviving"));
            if (!bot_.waitAndTap(btn, 2)) bot_.adb().back();
            continue;
        }

        // 4. Other in-run popups that just need a tap (angel heal, continue, ...).
        if (!firstVisible(screen, runPopups, &p).empty()) {
            bot_.tap(p);
            continue;
        }

        // 5. Normal combat: walk now and then; optionally tap a skill button to clear faster.
        if (!firstVisible(screen, inRunMarkers, nullptr).empty()) {
            if (secondsSince(lastMove) >= moveEvery) {
                moveStep();
                lastMove = Clock::now();
            }
            if (useSkill && skillEvery > 0 && secondsSince(lastSkill) >= skillEvery) {
                bot_.tap(cv::Point(skillX, skillY));
                lastSkill = Clock::now();
            }
        }
        bot_.sleepMs(pollMs);
    }

    logx::warn("Run took longer than chapter_max_minutes, aborting");
    if (scripts_.has("chapter_abort")) scripts_.run(bot_, "chapter_abort");
    else bot_.goHome();
    return false;
}
