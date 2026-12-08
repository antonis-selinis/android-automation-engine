#pragma once
#include "Bot.hpp"

#include <map>
#include <string>
#include <vector>

// Menu tasks (energy, quick hunt, quick raids...) live in config/tasks.txt as
// small scripts, so you can fix them when the game's UI changes without
// recompiling. See the comments at the top of tasks.txt for the commands.
class TaskScript {
public:
    bool load(const std::string& path);
    bool has(const std::string& task) const { return tasks_.count(task) > 0; }
    std::vector<std::string> names() const;
    // Manual calls run "daily" tasks even if they already ran today.
    void setIgnoreDaily(bool on) { ignoreDaily_ = on; }
    // Where "daily"/maxed-hero memory is kept (one file per device).
    static void setStateFile(const std::string& path);

    // Returns true if the task finished (or stopped early via "stopif").
    bool run(Bot& bot, const std::string& task) const;

    // Lets the "playrun NAME" step hand off to the run engine. Set once at startup.
    void setRunner(class ChapterRunner* r) { runner_ = r; }

    // Screen map (config/screens.txt): where every menu is and how to reach it.
    bool loadScreens(const std::string& path);
    // Go to a screen from wherever the game is: finds the deepest known screen on
    // the way that is already showing (or a visible shortcut button), then walks down.
    bool gotoScreen(Bot& bot, const std::string& target) const;

    // For the self-test: screens in screens.txt order, with what should be on each.
    struct ScreenInfo { std::string name, marker; std::vector<std::string> checks; };
    std::vector<ScreenInfo> screenList() const;

private:
    struct Step {
        int line = 0;
        std::vector<std::string> words;
    };
    enum class Result { Done, Stopped, Skipped, Failed };
    Result runSteps(Bot& bot, const std::string& task, const std::vector<Step>& steps,
                    size_t begin, size_t end) const;
    struct Screen {
        std::string name, parent, marker;
        std::vector<std::string> enter;   // "tap TPL" or "tapxy X Y"
        std::vector<std::string> checks;  // "check a,b": more templates on this screen (self-test)
    };
    std::vector<std::string> screenOrder_;
    bool enterScreen(Bot& bot, const Screen& sc) const;
    std::map<std::string, Screen> screens_;
    mutable std::map<std::string, cv::Mat> lastCrops_;   // for the "stopifsame" command
    std::map<std::string, std::vector<Step>> tasks_;
    class ChapterRunner* runner_ = nullptr;
    bool ignoreDaily_ = false;
};
