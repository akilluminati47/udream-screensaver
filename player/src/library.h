// Sheep clips on disk and the walk through them (same idea as Electric Sheep's player).
#pragma once
#include "common.h"

struct Clip {
    std::wstring path, name;
    int gen = 0, id = 0, first = 0, last = 0;
    bool Loop() const { return first == last; }
};

struct Library {
    std::vector<Clip> clips;
    std::unordered_map<int, int> loopOf;                    // sheep id -> its loop clip
    std::unordered_map<int, std::vector<int>> edgesFrom;    // sheep id -> edge clips that start there
    void Scan(const std::vector<std::wstring> &folders);    // gen=id=first=last.avi/.mp4; first folder wins on duplicates
};

enum class Join { Seamless, Fade };
struct Step {
    int clip = -1;
    Join join = Join::Fade;   // how this clip follows the one before
};

// Picks what plays next along edges (loop xN -> edge -> loop, a fade where there is none). Not thread-safe.
class Walker {
public:
    Walker(const Library &lib, unsigned seed, int loopIterations, int startSheep = 0);
    Step Next();
    void MarkBad(int clip);   // a clip that failed to open or decode is skipped from now on
private:
    Step Enter(int clip, Join join);
    int PickEdge(const std::vector<int> &edges);
    int RandomStart();
    bool Ok(int c) const { return c >= 0 && !bad_.count(c); }
    bool Recent(int sheep) const;
    const Library &lib_;
    std::mt19937 rng_;
    int loops_, cur_ = -1, left_ = 0, start_ = 0;
    std::deque<int> recent_;
    std::unordered_set<int> bad_;
};

struct Config;

// What every screen plays. Thread-safe: each screen's decode thread asks for its own next step.
//   Span: one walk (edges and fades) that every screen plays.
//   Independent: a different random loop on each screen; all change together after loop_iterations plays,
//   with a crossfade, so their switches line up.
class Director {
public:
    Director(const Library &lib, const Config &cfg, int screens, unsigned seed);
    Step Next(int screen);
    Step Retry(int screen, int badClip);   // the step Next gave wouldn't open: a replacement in the same place
    void Bad(int clip);                    // failed while decoding: never again
private:
    void Trim();
    std::vector<int> PickRound();
    int PickLoop(const std::unordered_set<int> &taken);
    const Library &lib_;
    bool shared_;                            // one walk for all screens (span, or a single screen)
    int screens_, iterations_, start_;
    std::mutex m_;
    std::mt19937 rng_;
    Walker walker_;                          // span
    std::deque<Step> steps_;                 // shared: the walk
    std::deque<std::vector<int>> rounds_;    // independent: one loop per screen per round
    long long base_ = 0;                     // index of steps_[0] / rounds_[0]
    std::vector<long long> cursor_;          // per screen: steps handed out
    std::deque<int> bag_;                    // independent: every loop once, in random order, then reshuffled
    std::unordered_set<int> bad_;
};
