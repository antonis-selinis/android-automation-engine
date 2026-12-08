#include "ChapterRunner.hpp"
#include "Log.hpp"

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <chrono>
#include <ctime>
#include <fstream>
#include <cstdio>
#include <cstdlib>

namespace {
using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point t) {
    return std::chrono::duration<double>(Clock::now() - t).count();
}

// Small grey thumbnail used to notice a frozen screen (a popup nobody recognises).
cv::Mat thumb(const cv::Mat& screen) {
    cv::Mat g, t;
    if (screen.channels() == 1) g = screen;
    else cv::cvtColor(screen, g, cv::COLOR_BGR2GRAY);
    cv::resize(g, t, cv::Size(), 0.125, 0.125, cv::INTER_AREA);
    return t;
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

ChapterRunner::RunSpec ChapterRunner::specFor(const std::string& name) const {
    RunSpec r;
    r.profile = name;
    if (name.empty()) return r;   // chapter run: the defaults
    const Config& cfg = bot_.cfg();
    r.end = cfg.list(name + "_run_end");
    r.openingWalk = cfg.integer(name + "_opening_walk_ms", 0);   // other modes: no walk to a wheel
    r.maxMinutes = cfg.number(name + "_max_minutes", 8);         // safety limit
    return r;
}

// The run type is kept in a small file, so a battle can be continued with the right
// settings even after the bot itself was restarted (a2bot_state.txt -> a2bot_state_lastrun.txt).
std::string ChapterRunner::lastRunFile() const {
    std::string f = bot_.cfg().str("state_file", "a2bot_state.txt");
    size_t dot = f.rfind(".txt");
    return dot == std::string::npos ? f + "_lastrun" : f.substr(0, dot) + "_lastrun.txt";
}

void ChapterRunner::rememberRun(const std::string& profile) {
    std::ofstream out(lastRunFile(), std::ios::trunc);
    out << (profile.empty() ? "chapter" : profile) << "\n";
}

std::string ChapterRunner::recallRun() const {
    std::ifstream in(lastRunFile());
    std::string p;
    std::getline(in, p);
    p = trim(p);
    return p == "chapter" ? "" : p;
}

bool ChapterRunner::runProfile(const std::string& name) {
    std::string startTask = bot_.cfg().str(name + "_start_task", name + "_run");
    logx::info("playrun '" + name + "' (start task: " + startTask + ")");
    RunSpec r = specFor(name);
    return runOnce(startTask, r.end, r.openingWalk, r.maxMinutes, name);
}

bool ChapterRunner::runOnce(const std::string& startTask,
                            const std::vector<std::string>& endOverride,
                            int openingWalkOverride, double maxMinutesOverride,
                            const std::string& profile) {
    if (!start(startTask)) return false;
    logx::info("Run started (" + startTask + ")");
    last_ = RunSpec{endOverride, openingWalkOverride, maxMinutesOverride, profile};
    haveLast_ = true;
    rememberRun(profile);
    return play(last_, false);
}

bool ChapterRunner::waitInsideRun(double seconds) {
    std::vector<std::string> markers = bot_.cfg().list("in_run_marker");
    if (markers.empty()) markers.push_back("run_pause_button");
    for (const auto& m : bot_.cfg().list("skill_screen_marker")) markers.push_back(m);
    auto deadline = Clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000));
    do {
        if (!firstVisible(bot_.grab(), markers, nullptr).empty()) return true;
        bot_.sleepMs(500);
    } while (Clock::now() < deadline);
    return false;
}

bool ChapterRunner::resumeUnfinished(bool tapConfirm) {
    if (inRun_) return false;   // the run loop handles its own recovery
    const Config& cfg = bot_.cfg();
    if (!haveLast_) { last_ = specFor(recallRun()); haveLast_ = true; }   // bot was restarted
    const std::string what = last_.profile.empty() ? std::string("chapter") : last_.profile;
    if (tapConfirm) {
        logx::warn("Unfinished battle found: continuing it (" + what + ")");
        if (!bot_.waitAndTap(cfg.str("unfinished_battle_confirm", "unfinished_battle_confirm"), 3)) return false;
        if (!waitInsideRun(cfg.number("resume_wait_sec", 40))) {
            logx::warn("  the battle did not come back");
            return false;
        }
    } else {
        logx::warn("A battle is going on: playing it out (" + what + ")");
    }
    RunSpec spec = last_;
    spec.openingWalk = 0;   // already past the start
    bool ok = play(spec, true);
    // The task that started this run was cut short, so its steps after the run never ran.
    // "<profile>_resumed" in tasks.txt (e.g. monster_invasion_resumed) does them now.
    const std::string rest = (spec.profile.empty() ? std::string("chapter") : spec.profile) + "_resumed";
    if (ok && scripts_.has(rest)) scripts_.run(bot_, rest);
    return ok;
}

bool ChapterRunner::restartAndResume() {
    const Config& cfg = bot_.cfg();
    const std::string pkg = cfg.str("game_package");
    if (pkg.empty()) return false;
    logx::warn("  run: restarting the game to continue the battle");
    bot_.wakeScreen();
    bot_.adb().shell("am force-stop " + pkg);
    bot_.sleepMs(2000);
    bot_.adb().launchApp(pkg);

    std::vector<std::string> markers = cfg.list("in_run_marker");
    if (markers.empty()) markers.push_back("run_pause_button");
    for (const auto& m : cfg.list("skill_screen_marker")) markers.push_back(m);
    const std::string tip = cfg.str("unfinished_battle_marker", "unfinished_battle_text");
    const std::string confirm = cfg.str("unfinished_battle_confirm", "unfinished_battle_confirm");

    auto deadline = Clock::now() + std::chrono::seconds(cfg.integer("resume_wait_sec", 120));
    int idle = 0;
    while (Clock::now() < deadline) {
        bot_.sleepMs(2000);
        cv::Mat screen = bot_.grab();
        if (screen.empty()) continue;
        if (!firstVisible(screen, markers, nullptr).empty()) {
            logx::info("  run: back in the battle");
            return true;
        }
        Match m = bot_.findOn(screen, tip);
        if (m.found) {
            Match c = bot_.findOn(screen, confirm);
            if (c.found) {
                logx::info("  run: 'unfinished battle' -> Confirm");
                bot_.tap(c.center);
                idle = 0;
                continue;
            }
        }
        // Loading screen / login announcements: tap an empty spot now and then.
        if (++idle % 3 == 0) bot_.tap(cv::Point(540, 300));
    }
    logx::warn("  run: could not get back into the battle");
    return false;
}

bool ChapterRunner::play(const RunSpec& spec, bool resumed) {
    struct Guard { bool& b; Guard(bool& x) : b(x) { b = true; } ~Guard() { b = false; } } guard(inRun_);
    // Trying other template sizes costs time on every miss; a battle checks many templates
    // several times a second, so it only uses the size each template was last found at.
    struct ScaleGuard {
        Vision& v; bool was;
        ScaleGuard(Vision& vv, bool on) : v(vv), was(vv.multiScale()) { v.setMultiScale(on); }
        ~ScaleGuard() { v.setMultiScale(was); }
    } scaleGuard(bot_.vision(), bot_.cfg().boolean("match_scales_in_run", false));
    const std::vector<std::string>& endOverride = spec.end;
    const int openingWalkOverride = spec.openingWalk;
    const double maxMinutesOverride = spec.maxMinutes;
    const std::string& profile = spec.profile;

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
    int skills = resumed ? 1 : 0;   // resumed: the opening ability is long done
    // Some modes hand out a batch of skills first (Monster Invasion: 10 in a row).
    // Don't walk until they are picked; if no skill screen shows for a while, walk anyway.
    const int skillsBeforeMove = cfg.integer(pkey("skills_before_move"), 0);
    const double skillsWaitSec = cfg.number(pkey("skills_before_move_timeout"), 8);
    int picked = 0;
    auto lastSkillScreen = Clock::now();
    int restarts = 0;
    const int maxRestarts = cfg.integer("run_max_restarts", 2);
    auto lastFgCheck = Clock::now();

    // Stall watchdog: in a real fight the screen never stays still (enemies, arrows, walking).
    // If it barely changes for run_stall_sec, an unknown popup is blocking the run (e.g. a
    // skill screen whose title template didn't match). Escalate step by step to unblock it.
    const double stallSec = cfg.number("run_stall_sec", 20);
    const double stallDiff = cfg.number("run_stall_diff", 2.0);   // mean pixel change (0-255)
    cv::Mat stallRef;
    auto stallSince = Clock::now();
    int stallLevel = 0;

    while (secondsSince(started) < maxMinutes * 60) {
        cv::Mat screen = bot_.grab();
        if (screen.empty()) { bot_.sleepMs(1000); continue; }
        cv::Point p;

        // Game crashed or got closed mid-run? Reopen it and continue the battle.
        if (secondsSince(lastFgCheck) >= 30) {
            lastFgCheck = Clock::now();
            if (!bot_.gameInForeground()) {
                if (restarts < maxRestarts && cfg.boolean("resume_unfinished_battle", true)) {
                    ++restarts;
                    logx::warn("  run: Archero 2 is not on screen any more");
                    if (restartAndResume()) { stallRef.release(); stallSince = Clock::now(); continue; }
                }
                break;
            }
        }

        if (stallSec > 0) {
            cv::Mat t = thumb(screen);
            double diff = 255.0;
            if (!stallRef.empty() && stallRef.size() == t.size()) {
                cv::Mat d;
                cv::absdiff(t, stallRef, d);
                diff = cv::mean(d)[0];
            }
            if (diff > stallDiff) {   // screen moved: fresh reference
                stallRef = t;
                stallSince = Clock::now();
                stallLevel = 0;
            } else if (secondsSince(stallSince) >= stallSec) {
                ++stallLevel;
                if (stallLevel == 1) {
                    std::string f = "screenshots/stall_" + std::to_string(std::time(nullptr)) + ".png";
                    cv::imwrite(f, screen);
                    logx::warn("  run: screen frozen for " + std::to_string(static_cast<int>(stallSec)) +
                               "s (saved " + f + "), tapping the middle skill card");
                    bot_.tap(cv::Point(cfg.integer("skill_fallback_x", 540), cfg.integer("skill_fallback_y", 1250)));
                } else if (stallLevel == 2) {
                    logx::warn("  run: still frozen, tapping the left card");
                    auto l = cfg.list("fallback_angel_title");
                    int x = 320, y = 1250;
                    if (l.size() == 2) { try { x = std::stoi(l[0]); y = std::stoi(l[1]); } catch (...) {} }
                    bot_.tap(cv::Point(x, y));
                } else if (stallLevel == 3) {
                    logx::warn("  run: still frozen, tapping an empty area");
                    bot_.tap(cv::Point(cfg.integer("tap_anywhere_x", 540), cfg.integer("tap_anywhere_y", 2150)));
                } else {
                    if (restarts < maxRestarts && cfg.boolean("resume_unfinished_battle", true)) {
                        ++restarts;
                        logx::warn("  run: frozen and nothing helped (restart " + std::to_string(restarts) + "/" +
                                   std::to_string(maxRestarts) + ")");
                        if (restartAndResume()) {
                            stallRef.release();
                            stallSince = Clock::now();
                            stallLevel = 0;
                            lastMove = Clock::now();
                            continue;
                        }
                    }
                    logx::warn("  run: frozen and nothing helped, giving up on this run");
                    break;
                }
                stallRef.release();   // judge the next stretch from scratch
                stallSince = Clock::now();
                continue;
            }
        }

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
            ++picked;
            lastSkillScreen = Clock::now();
            if (skillsBeforeMove > 0 && picked == skillsBeforeMove)
                logx::info("  " + std::to_string(picked) + " skills picked: moving from now on");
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
        const bool mayMove = picked >= skillsBeforeMove || secondsSince(lastSkillScreen) >= skillsWaitSec;
        if (mayMove && !firstVisible(screen, inRunMarkers, nullptr).empty()) {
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

    logx::warn("Run ended without a result screen (time limit or frozen screen), aborting");
    if (scripts_.has("chapter_abort")) scripts_.run(bot_, "chapter_abort");
    else bot_.goHome();
    return false;
}
