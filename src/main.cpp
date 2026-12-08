#include "Adb.hpp"
#include "Bot.hpp"
#include "ChapterRunner.hpp"
#include "Config.hpp"
#include "Log.hpp"
#include "SelfTest.hpp"
#include "TaskScript.hpp"
#include "Vision.hpp"

#include <opencv2/imgcodecs.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {
void usage() {
    std::cout <<
        "Usage: a2bot [--config FILE] COMMAND\n"
        "\n"
        "Commands:\n"
        "  run                 main loop: daily tasks every cycle, chapter runs every Nth cycle\n"
        "  task NAME           run one task from tasks.txt (e.g. task quick_hunt)\n"
        "  pick                menu: call any tasks by number, as often as you like\n"
        "  chapter [N]         play N chapter runs (default 1)\n"
        "  chapters            read the energy, then play as many chapter runs as it allows\n"
        "  tasks               list the tasks found in tasks.txt\n"
        "  screenshot [FILE]   save a screenshot (default shot.png) to cut templates from\n"
        "  find NAME           look for template NAME on screen, print score and position\n"
        "                      (NAME can be text:Some words to look for text with OCR)\n"
        "  selftest [fix]      visit every screen of screens.txt and check its templates;\n"
        "                      fix = recrop the ones a game update changed\n"
        "  scan FILE [MIN]     score every template (and read the text) on a saved screenshot\n";
}
}  // namespace


// Energy on the home screen ("47/80"), -1 if it can't be read.
static int readEnergy(Bot& bot) {
    if (!bot.goHome()) return -1;
    int x = 470, y = 125, w = 170, h = 47;
    std::sscanf(bot.cfg().str("energy_roi", "470 125 170 47").c_str(), "%d %d %d %d", &x, &y, &w, &h);
    return bot.vision().readWhiteNumber(bot.grab(), cv::Rect(x, y, w, h), "en");
}

// Play chapter runs while the energy allows. Energy is read again before each run
// (it refills during long runs). If it can't be read, runs until the game says no energy.
static int runAllChapters(Bot& bot, ChapterRunner& runner) {
    const int cost = std::max(1, bot.cfg().integer("chapter_energy_cost", 5));
    const int cap = bot.cfg().integer("chapter_max_runs", 20);
    int done = 0;
    for (; done < cap; ++done) {
        int e = readEnergy(bot);
        if (e >= 0) {
            logx::info("Energy " + std::to_string(e) + " -> " + std::to_string(e / cost) + " chapter run(s) possible");
            if (e < cost) break;
        } else {
            logx::warn("Could not read the energy (missing digit picture?): trying a run anyway");
        }
        if (!runner.runOnce()) break;   // e.g. out of energy
    }
    logx::info("Chapter runs done: " + std::to_string(done));
    return done;
}

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    std::string cfgPath = "config/bot.ini";
    if (args.size() >= 2 && args[0] == "--config") {
        cfgPath = args[1];
        args.erase(args.begin(), args.begin() + 2);
    }
    if (args.empty()) { usage(); return 1; }
    const std::string cmd = args[0];

    Config cfg;
    if (!cfg.load(cfgPath)) {
        logx::error("Cannot read config " + cfgPath);
        return 1;
    }

    logx::setFile(cfg.str("log_file", "a2bot.log"));
    TaskScript::setStateFile(cfg.str("state_file", "a2bot_state.txt"));
    Adb adb(cfg.str("adb_path", "adb"), cfg.str("device"));
    if (cmd != "scan" && !adb.isConnected()) {   // scan works on a saved screenshot
        logx::error("No device. Check USB debugging and run 'adb devices'.");
        return 1;
    }

    Vision vision(cfg.str("templates_dir", "templates/archero2"), cfg.number("match_threshold", 0.85));
    {
        // Other template sizes to try when the cropped size isn't found (game updates).
        std::vector<double> scales;
        for (const auto& s : cfg.list("match_scales")) {
            try { scales.push_back(std::stod(s)); } catch (...) {}
        }
        if (cfg.str("match_scales").empty()) scales = {0.75, 0.8, 0.85, 0.9, 0.95, 1.05, 1.1, 1.15, 1.2, 1.25, 1.3, 1.35};
        vision.setScales(scales);
        if (!cfg.str("match_scales_skip").empty()) vision.setScaleSkip(cfg.list("match_scales_skip"));
    }
    Bot bot(cfg, adb, vision);

    TaskScript scripts;
    std::string tasksPath = cfg.str("tasks_file", "config/tasks.txt");
    if (!scripts.load(tasksPath)) {
        logx::error("Cannot read " + tasksPath);
        return 1;
    }
    {
        std::string screensPath = tasksPath;
        size_t slash = screensPath.find_last_of("/\\");
        screensPath = (slash == std::string::npos ? std::string() : screensPath.substr(0, slash + 1)) + "screens.txt";
        if (!scripts.loadScreens(screensPath)) logx::warn("No " + screensPath + ": 'goto' won't work");
    }

    if (cmd == "screenshot") {
        std::string file = args.size() > 1 ? args[1] : "shot.png";
        cv::Mat img = adb.screenshot();
        if (img.empty()) { logx::error("Screenshot failed: no image from the phone (see warning above)"); return 1; }
        if (!cv::imwrite(file, img)) { logx::error("Screenshot taken but could not save " + file); return 1; }
        logx::info("Saved " + file + " (" + std::to_string(img.cols) + "x" + std::to_string(img.rows) + ")");
        return 0;
    }
    if (cmd == "find" && args.size() > 1) {
        Match m = bot.find(args[1]);
        std::cout << args[1] << ": " << (m.found ? "FOUND" : "not found") << "  score=" << m.score
                  << "  at " << m.center.x << "," << m.center.y;
        if (std::abs(m.scale - 1.0) > 1e-3) std::cout << "  (size " << m.scale << "x)";
        std::cout << "\n";
        return m.found ? 0 : 2;
    }
    if (cmd == "scan" && args.size() > 1) {
        return scanImage(bot, args[1], args.size() > 2 ? std::atof(args[2].c_str()) : 0.7);
    }
    if (cmd == "tasks") {
        for (const auto& n : scripts.names()) std::cout << n << "\n";
        return 0;
    }

    if (cfg.boolean("keep_screen_on", true)) adb.keepScreenOn(true);
    ChapterRunner runner(bot, scripts);
    scripts.setRunner(&runner);
    bot.setUnfinishedBattleHandler([&runner](bool tip) { return runner.resumeUnfinished(tip); });
    // Every command that plays makes sure the screen is on and Archero 2 is open first.
    if (cmd == "pick" || cmd == "task" || cmd == "chapter" || cmd == "chapters") {
        if (!bot.ensureGameRunning()) logx::warn("Archero 2 could not be opened / brought home");
    }

    if (cmd == "pick") {
        // Interactive "call" menu: choose one or more tasks by number and run them now.
        scripts.setIgnoreDaily(true);
        auto names = scripts.names();
        names.erase(std::remove_if(names.begin(), names.end(), [](const std::string& n) {
                        return n.rfind("chapter_", 0) == 0;  // internal helpers of the chapter runner
                    }), names.end());
        for (;;) {
            std::cout << "\n  Tasks you can call:\n";
            for (size_t i = 0; i < names.size(); ++i)
                std::cout << "  " << (i + 1 < 10 ? " " : "") << (i + 1) << "  " << names[i] << "\n";
            std::cout << "   c  one chapter 42 run\n"
                         "   a  all chapter runs the energy allows\n"
                         "   0  back\n\n"
                         "  Numbers to run (e.g. 3 or 1,4,7): ";
            std::string line;
            if (!std::getline(std::cin, line)) return 0;
            line = trim(line);
            if (line.empty()) continue;
            if (line == "0") return 0;
            std::stringstream ss(line);
            std::string part;
            while (std::getline(ss, part, ',')) {
                part = trim(part);
                if (part == "c" || part == "C") {
                    runner.runOnce();
                    continue;
                }
                if (part == "a" || part == "A") {
                    runAllChapters(bot, runner);
                    continue;
                }
                int n = std::atoi(part.c_str());
                if (n >= 1 && n <= static_cast<int>(names.size())) scripts.run(bot, names[n - 1]);
                else std::cout << "  '" << part << "' is not on the list\n";
            }
        }
    }
    if (cmd == "selftest") {
        if (!bot.ensureGameRunning()) logx::warn("Archero 2 could not be opened / brought home");
        return runSelfTest(bot, scripts, args.size() > 1 && args[1] == "fix");
    }
    if (cmd == "task" && args.size() > 1) {
        scripts.setIgnoreDaily(true);
        return scripts.run(bot, args[1]) ? 0 : 1;
    }
    if (cmd == "chapter") {
        int n = args.size() > 1 ? std::max(1, std::atoi(args[1].c_str())) : 1;
        for (int i = 0; i < n; ++i)
            if (!runner.runOnce()) break;
        return 0;
    }
    if (cmd == "chapters") {
        runAllChapters(bot, runner);
        for (const auto& t : cfg.list("after_chapter_tasks")) scripts.run(bot, t);
        return 0;
    }
    if (cmd == "run") {
        const auto daily = cfg.list("daily_tasks");
        const int every = cfg.integer("chapter_every_n_cycles", 3);
        const int runsPerSession = cfg.integer("chapter_runs_per_session", 1);
        const int intervalMin = cfg.integer("cycle_interval_min", 60);

        for (long cycle = 0;; ++cycle) {
            logx::info("=== Cycle " + std::to_string(cycle + 1) + " ===");
            if (!bot.ensureGameRunning()) {
                logx::error("Game is not reachable, retrying next cycle");
            } else {
                for (const auto& t : daily) scripts.run(bot, t);
                if (every > 0 && cycle % every == 0) {
                    if (cfg.str("chapter_runs_per_session") == "all") runAllChapters(bot, runner);
                    else
                        for (int i = 0; i < runsPerSession; ++i)
                            if (!runner.runOnce()) break;   // usually: out of energy
                    // Spend what is left (e.g. energy Quick Hunts) after the runs.
                    for (const auto& t : cfg.list("after_chapter_tasks")) scripts.run(bot, t);
                }
            }
            logx::info("Sleeping " + std::to_string(intervalMin) + " min");
            bot.sleepMs(intervalMin * 60 * 1000);
        }
    }

    usage();
    return 1;
}
