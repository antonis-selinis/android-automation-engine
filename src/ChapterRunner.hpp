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

    // Called by Bot::goHome when the "unfinished battle, continue?" Tip is on screen
    // (outside a run, e.g. after the game was restarted): taps Confirm and plays the
    // battle out with the settings of the last run, then the usual after-run steps.
    // Returns false when it can't (already inside a run, or the run didn't resume).
    // tapConfirm=false: no Tip, the battle is simply on screen (e.g. the bot was restarted).
    bool resumeUnfinished(bool tapConfirm = true);

private:
    struct MoveStep { int dx, dy, ms; };
    struct RunSpec {                 // how the current/last run is played
        std::vector<std::string> end;
        int openingWalk = -1;
        double maxMinutes = -1;
        std::string profile;
    };

    bool play(const RunSpec& spec, bool resumed);   // the in-run loop, until a result screen
    bool restartAndResume();                         // force-stop, relaunch, Confirm the Tip
    bool waitInsideRun(double seconds);
    RunSpec specFor(const std::string& profile) const;   // "" = chapter run
    std::string lastRunFile() const;
    void rememberRun(const std::string& profile);
    std::string recallRun() const;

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
    bool inRun_ = false;       // guards against resuming a battle from inside one
    RunSpec last_;             // settings of the last started run (used to resume it)
    bool haveLast_ = false;
};
