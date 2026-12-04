#include "library.h"
#include "config.h"
#include <algorithm>

void Library::Scan(const std::vector<std::wstring> &folders) {
    std::unordered_set<std::wstring> seen;
    for (const auto &dir : folders) {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) {
            Log(L"folder not found: %s", dir.c_str());
            continue;
        }
        int found = 0;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            Clip c;
            wchar_t ext[8] = {};
            if (swscanf_s(fd.cFileName, L"%d=%d=%d=%d.%7s", &c.gen, &c.id, &c.first, &c.last, ext, 8) != 5) continue;
            if (_wcsicmp(ext, L"avi") && _wcsicmp(ext, L"mp4")) continue;
            std::wstring key = Format(L"%d=%d=%d=%d", c.gen, c.id, c.first, c.last);
            if (!seen.insert(key).second) continue;
            c.name = fd.cFileName;
            c.path = dir + L"\\" + fd.cFileName;
            clips.push_back(c);
            found++;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        Log(L"%d clips in %s", found, dir.c_str());
    }
    std::sort(clips.begin(), clips.end(), [](const Clip &a, const Clip &b) { return a.id < b.id; });
    for (int i = 0; i < int(clips.size()); i++) {
        if (clips[i].Loop()) loopOf[clips[i].id] = i;
        else edgesFrom[clips[i].first].push_back(i);
    }
    Log(L"library: %d clips, %d loops", int(clips.size()), int(loopOf.size()));
}

Walker::Walker(const Library &lib, unsigned seed, int loopIterations, int startSheep)
    : lib_(lib), rng_(seed), loops_(std::max(1, loopIterations)), start_(startSheep) {}

void Walker::MarkBad(int clip) {
    if (clip >= 0) bad_.insert(clip);
}

bool Walker::Recent(int sheep) const {
    return std::find(recent_.begin(), recent_.end(), sheep) != recent_.end();
}

Step Walker::Enter(int clip, Join join) {
    cur_ = clip;
    if (clip < 0) return {-1, Join::Fade};
    const Clip &c = lib_.clips[clip];
    left_ = c.Loop() ? loops_ : 1;
    recent_.push_back(c.last);
    if (recent_.size() > 12) recent_.pop_front();
    return {clip, join};
}

// Prefer edges that lead to a loop, then ones to sheep not seen lately.
int Walker::PickEdge(const std::vector<int> &edges) {
    int bestScore = -100;
    std::vector<int> best;
    for (int e : edges) {
        if (!Ok(e)) continue;
        int end = lib_.clips[e].last, score = 0;
        auto l = lib_.loopOf.find(end);
        if (l != lib_.loopOf.end() && Ok(l->second)) score += 2;
        else if (!lib_.edgesFrom.count(end)) score -= 2;   // dead end: a fade follows
        if (!Recent(end)) score += 1;
        if (score > bestScore) { bestScore = score; best.clear(); }
        if (score == bestScore) best.push_back(e);
    }
    if (best.empty()) return -1;
    return best[std::uniform_int_distribution<size_t>(0, best.size() - 1)(rng_)];
}

int Walker::RandomStart() {
    std::vector<int> pool, fresh;
    for (const auto &kv : lib_.loopOf)
        if (Ok(kv.second)) pool.push_back(kv.second);
    if (pool.empty())
        for (int i = 0; i < int(lib_.clips.size()); i++)
            if (Ok(i)) pool.push_back(i);
    if (pool.empty()) return -1;
    std::sort(pool.begin(), pool.end());   // unordered_map order isn't stable; keep seeded walks repeatable
    for (int c : pool)
        if (!Recent(lib_.clips[c].last) && c != cur_) fresh.push_back(c);
    const auto &from = fresh.empty() ? pool : fresh;
    return from[std::uniform_int_distribution<size_t>(0, from.size() - 1)(rng_)];
}

Step Walker::Next() {
    if (start_) {   // test option: begin at this sheep's loop
        auto l = lib_.loopOf.find(start_);
        start_ = 0;
        if (l != lib_.loopOf.end() && Ok(l->second)) return Enter(l->second, Join::Fade);
    }
    if (Ok(cur_)) {
        const Clip &c = lib_.clips[cur_];
        if (c.Loop() && left_ > 1) {
            left_--;
            return {cur_, Join::Seamless};
        }
        int end = c.last;
        if (!c.Loop()) {
            auto l = lib_.loopOf.find(end);
            if (l != lib_.loopOf.end() && Ok(l->second)) return Enter(l->second, Join::Seamless);
        }
        auto e = lib_.edgesFrom.find(end);
        if (e != lib_.edgesFrom.end()) {
            int pick = PickEdge(e->second);
            if (pick >= 0) return Enter(pick, Join::Seamless);
        }
    }
    return Enter(RandomStart(), Join::Fade);
}

// ---------- Director ----------

Director::Director(const Library &lib, const Config &cfg, int screens, unsigned seed)
    : lib_(lib), shared_(cfg.layout == Layout::Span || screens <= 1), screens_(std::max(1, screens)),
      iterations_(std::max(1, cfg.loopIterations)), start_(cfg.startSheep), rng_(seed ^ 0x9e3779b9u),
      walker_(lib, seed, cfg.loopIterations, cfg.startSheep), cursor_(std::max(1, screens), 0) {}

// Drop what every screen has passed, keeping the last step each one took (Retry may replace it).
void Director::Trim() {
    const long long low = *std::min_element(cursor_.begin(), cursor_.end()) - 1;
    const long long keep = shared_ ? low : (low < 0 ? -1 : low / iterations_);
    while (base_ < keep && (shared_ ? !steps_.empty() : !rounds_.empty())) {
        if (shared_) steps_.pop_front();
        else rounds_.pop_front();
        base_++;
    }
}

// Next loop from the bag: every loop once in random order, then a new order. Skips ones on other screens now.
int Director::PickLoop(const std::unordered_set<int> &taken) {
    for (int pass = 0; pass < 2; pass++) {
        for (auto it = bag_.begin(); it != bag_.end(); ++it) {
            if (taken.count(*it) || bad_.count(*it)) continue;
            const int c = *it;
            bag_.erase(it);
            return c;
        }
        std::vector<int> pool;   // refill
        for (const auto &kv : lib_.loopOf)
            if (!bad_.count(kv.second)) pool.push_back(kv.second);
        if (pool.empty())
            for (int i = 0; i < int(lib_.clips.size()); i++)
                if (!bad_.count(i)) pool.push_back(i);
        if (pool.empty()) return -1;
        std::sort(pool.begin(), pool.end());   // unordered_map order isn't stable; keep seeded runs repeatable
        std::shuffle(pool.begin(), pool.end(), rng_);
        bag_.insert(bag_.end(), pool.begin(), pool.end());
    }
    // More screens than loops: repeat one.
    std::vector<int> any;
    for (const auto &kv : lib_.loopOf)
        if (!bad_.count(kv.second)) any.push_back(kv.second);
    if (any.empty()) return -1;
    std::sort(any.begin(), any.end());
    return any[std::uniform_int_distribution<size_t>(0, any.size() - 1)(rng_)];
}

std::vector<int> Director::PickRound() {
    std::vector<int> round;
    std::unordered_set<int> taken;
    for (int i = 0; i < screens_; i++) {
        int c = -1;
        if (start_ && i == 0) {   // test option: screen 0 begins at this sheep
            auto l = lib_.loopOf.find(start_);
            if (l != lib_.loopOf.end() && !bad_.count(l->second)) c = l->second;
            start_ = 0;
        }
        if (c < 0) c = PickLoop(taken);
        round.push_back(c);
        taken.insert(c);
    }
    return round;
}

Step Director::Next(int screen) {
    std::lock_guard<std::mutex> l(m_);
    const long long k = cursor_[screen]++;
    Step s;
    if (shared_) {
        while (base_ + (long long)steps_.size() <= k) steps_.push_back(walker_.Next());
        s = steps_[size_t(k - base_)];
    } else {
        const long long r = k / iterations_;
        while (base_ + (long long)rounds_.size() <= r) rounds_.push_back(PickRound());
        s = Step{rounds_[size_t(r - base_)][screen], k % iterations_ == 0 ? Join::Fade : Join::Seamless};
    }
    Trim();
    return s;
}

Step Director::Retry(int screen, int badClip) {
    std::lock_guard<std::mutex> l(m_);
    bad_.insert(badClip);
    walker_.MarkBad(badClip);
    const long long k = cursor_[screen] - 1;
    if (shared_) {
        if (k < base_ || k - base_ >= (long long)steps_.size()) return walker_.Next();
        Step &s = steps_[size_t(k - base_)];
        if (s.clip == badClip) {   // first screen to find it bad replaces it for everyone
            s = walker_.Next();
            s.join = Join::Fade;
        }
        return s;
    }
    const long long r = k / iterations_;
    for (size_t i = size_t(std::max(0LL, r - base_)); i < rounds_.size(); i++) {
        for (int &c : rounds_[i]) {
            if (c != badClip) continue;
            std::unordered_set<int> taken(rounds_[i].begin(), rounds_[i].end());
            c = PickLoop(taken);
        }
    }
    if (r < base_ || r - base_ >= (long long)rounds_.size()) return Step{PickLoop({}), Join::Fade};
    return Step{rounds_[size_t(r - base_)][screen], Join::Fade};
}

void Director::Bad(int clip) {
    std::lock_guard<std::mutex> l(m_);
    bad_.insert(clip);
    walker_.MarkBad(clip);
}
