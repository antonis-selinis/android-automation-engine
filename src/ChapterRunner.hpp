#pragma once
#include "Bot.hpp"
#include "TaskScript.hpp"

#include <string>
#include <vector>

// Plays one chapter run with a simple strategy: stand still (the hero shoots
// automatically), walk now and then following move_pattern, pick skills from
// a priority list, handle revive / popups, stop at the result screen.
class ChapterRunner {
public:
    ChapterRunner(Bot& bot, const TaskScript& scripts);

    // Returns true if a run was started and reached a result screen.
    // Defaults replay a chapter 42 run; the overrides let other modes
    // (e.g. Monster Invasion) reuse the same engine with a different start
    // task, end screen, no opening walk, and a shorter time limit.
    bool runOnce(const std::string& startTask = "chapter_start",
                 const std::vector<std::string>& endOverride = {},
                 int openingWalkOverride = -1,
                 double maxMinutesOverride = -1,
                 const std::string& profile = "");

    // Data-driven variant used by the "playrun NAME" task step. Reads
    // <NAME>_start_task, <NAME>_run_end, <NAME>_opening_walk_ms and
    // <NAME>_max_minutes from bot.ini.
    bool runProfile(const std::string& name);

    int runsFinished() const { return finished_; }

private:
    struct MoveStep { int dx, dy, ms; };

    bool start(const std::string& startTask);
    void pickSkill(const cv::Mat& screen, const std::string& marker);
    void moveStep();
    std::vector<MoveStep> buildPattern(const std::vector<std::string>& items);
    std::string firstVisible(const cv::Mat& screen, const std::vector<std::string>& tpls, cv::Point* where);

    Bot& bot_;
    const TaskScript& scripts_;
    std::vector<MoveStep> pattern_;
    size_t patternPos_ = 0;
    int finished_ = 0;
    bool fastSkill_ = false;   // pick a skill instantly (no priority search) for this run
};
