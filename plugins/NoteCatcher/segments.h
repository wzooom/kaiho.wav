// Turns pitch moment by moment into separate notes. It works through a take a part at a time, and
// starts again when the sensitivity changes, so it never needs the sound a second time.
#pragma once
#include "ear.h"
#include <bitset>

namespace catcher {

// A note as it was heard, before any tidying up.
struct Segment {
  int from = 0, to = 0;  // frames
  int note = 0;
  double pitch = 0;        // the same, with the part that is out of tune
  double db = 0;           // its loudest moment, against the loudest of the take
  bool followsOn = false;  // no gap and no new attack since the note before
};

struct Reading {
  std::vector<Segment> segments;
  double clear = 0;  // how much of the sound had one clear note, 0 to 1
};

class Segmenter {
public:
  // Works through up to `budget` frames. Returns true when it has reached the end.
  bool work(const std::vector<Frame>& frames, double sensitivity, int budget) {
    const int count = int(frames.size());
    const int first = mMeasured;
    measure(frames);
    if (sensitivity != mSensitivity || needsFreshStart())
      startAgain(sensitivity);
    // The newest frames cannot be smoothed yet, so they are read again next time.
    mRead = std::min(mRead, std::max(0, first - kSmoothing));
    budget = std::max(budget, 2 * kSmoothing + 1);
    for (; mRead < count && budget > 0; ++mRead, --budget)
      step(frames, mRead);
    return mRead >= count;
  }

  void restart() { *this = Segmenter{}; }

  Reading reading(const std::vector<Frame>& frames) const {
    Reading reading;
    reading.clear = clearShare(frames);
    std::vector<int> path = bestPath();
    for (int f = 0; f < mRead; ++f) {
      if (path[f] < 0)
        continue;
      const int from = f;
      while (f + 1 < mRead && path[f + 1] == path[from])
        ++f;
      addNote(reading.segments, frames, path[from], from, f + 1);
    }
    absorbSlides(reading.segments, frames);
    sharpenEdges(reading.segments, frames);
    return reading;
  }

  double tuning() const { return mTuning; }

private:
  static constexpr int kSmoothing = 2;  // frames each side
  static constexpr int kLowest = 23;
  static constexpr int kStates = 87;        // notes 23 to 109
  static constexpr int kVibratoCycle = 19;  // frames: about 5 wobbles a second
  static constexpr int kRowsKept = 8;       // more than are ever read again
  static constexpr double kChangeCost = 3;  // of moving to another note
  static constexpr double kFurthest = 3;    // semitones: a brief wrong octave costs no more
  static constexpr double kFaintest = -58;  // decibels
  static constexpr double kAttack = 3.2;    // decibels in 30 ms
  static constexpr int kEdgeReach = 8;      // frames
  static constexpr double kEdge = 6;        // decibels under the note's own level
  static constexpr double kMissingFundamental = 0.04;

  struct Moment {
    std::bitset<kStates> stays;  // which notes were already sounding
    std::int8_t best = -1;       // the likeliest note, or -1 for no note
  };

  // ---- The whole take: loudness and tuning ----

  void measure(const std::vector<Frame>& frames) {
    for (; mMeasured < int(frames.size()); ++mMeasured) {
      mLoudest = std::max(mLoudest, frames[mMeasured].db());
      mAllPitches.add(frames, mMeasured, mMeasured + 1);
      mSteadyPitches.add(frames, mMeasured + 1 - kVibratoCycle, mMeasured + 1);
    }
  }

  // How far the notes are from true pitch, as an average that wraps round at half a semitone.
  struct Tuning {
    double x = 0, y = 0;
    int count = 0;

    // Averages the frames first. Left out if any are unclear, or if they are not all one note.
    void add(const std::vector<Frame>& frames, int from, int to) {
      if (from < 0)
        return;
      double sum = 0;
      double lowest = 1e9;
      double highest = 0;
      for (int f = from; f < to; ++f) {
        if (!frames[f].hasPitch() || frames[f].clarity < 217)
          return;
        sum += frames[f].note();
        lowest = std::min(lowest, frames[f].note());
        highest = std::max(highest, frames[f].note());
      }
      if (highest - lowest > 2.5)
        return;
      const double turn = 2 * gs::kPi * sum / (to - from);
      x += std::cos(turn);
      y += std::sin(turn);
      ++count;
    }
    double value() const { return std::atan2(y, x) / (2 * gs::kPi); }
  };

  // Singers and old samples are often a little sharp or flat from start to finish. Averaging over
  // a whole cycle of vibrato is best, but a fast tune may have no notes that long.
  double measuredTuning() const {
    const bool isMostlySteady = 5 * mSteadyPitches.count > mAllPitches.count;
    return (isMostlySteady ? mSteadyPitches : mAllPitches).value();
  }

  bool needsFreshStart() const {
    double change = std::abs(measuredTuning() - mTuning);
    change = std::min(change, 1 - change);
    return change > 0.04 || mLoudest > mGateLoudest + 0.5;
  }

  void startAgain(double sensitivity) {
    mSensitivity = sensitivity;
    mTuning = measuredTuning();
    mGateLoudest = mLoudest;
    const double share = 0.12 - 0.1 * sensitivity;
    mGate = std::max(kFaintest, mLoudest + 20 * std::log10(share));
    mNeeded = 0.92 - 0.17 * sensitivity;
    mRead = 0;
  }

  // ---- Moment by moment ----

  bool isLoud(const Frame& frame) const { return frame.db() >= mGate; }
  bool isClear(const Frame& frame) const {
    return isLoud(frame) && frame.hasPitch() && frame.clarity >= 255 * mNeeded;
  }

  // The middle one of the pitches around this moment, or -1 if most of them are unclear.
  double smoothedPitch(const std::vector<Frame>& frames, int at) const {
    double pitches[2 * kSmoothing + 1] = {};
    int count = 0;
    for (int f = at - kSmoothing; f <= at + kSmoothing; ++f) {
      if (f < 0 || f >= int(frames.size()) || !isClear(frames[f]))
        continue;
      int place = count++;
      for (; place > 0 && pitches[place - 1] > frames[f].note(); --place) {
        pitches[place] = pitches[place - 1];
      }
      pitches[place] = frames[f].note();
    }
    if (count <= kSmoothing)
      return -1;
    return pitches[count / 2] - mTuning;
  }

  // Finds the likeliest line of notes. Every note costs as much as it is out of tune, and every
  // change of note costs a fixed amount, so vibrato and slides do not turn into runs of notes.
  void step(const std::vector<Frame>& frames, int at) {
    mMoments.resize(at);
    mMoments.push_back({});
    const double pitch = smoothedPitch(frames, at);
    if (pitch < kLowest || pitch > kLowest + kStates - 1)
      return;

    Moment& now = mMoments[at];
    float* costs = mCosts[at % kRowsKept];
    const float* before = mCosts[(at + kRowsKept - 1) % kRowsKept];
    const bool continues = at > 0 && mMoments[at - 1].best >= 0;
    // Counted from the last best, so that the numbers stay small through a long note.
    const float base = continues ? before[mMoments[at - 1].best] : 0;
    const float change = continues ? float(kChangeCost) : 0;
    int best = 0;
    for (int n = 0; n < kStates; ++n) {
      const float off = float(std::min(kFurthest, std::abs(pitch - kLowest - n)));
      const bool stays = continues && before[n] - base <= change;
      now.stays[n] = stays;
      costs[n] = (stays ? before[n] - base : change) + off;
      if (costs[n] < costs[best])
        best = n;
    }
    now.best = std::int8_t(best);
  }

  // Follows the likeliest line back from the end. Gives a note number or -1 for every frame.
  std::vector<int> bestPath() const {
    std::vector<int> path(mRead, -1);
    int state = -1;
    for (int f = mRead - 1; f >= 0; --f) {
      const Moment& moment = mMoments[f];
      if (moment.best < 0) {
        state = -1;
        continue;
      }
      if (state < 0)
        state = moment.best;
      path[f] = kLowest + state;
      if (!moment.stays[state])
        state = -1;
    }
    return path;
  }

  // ---- Notes ----

  // The same pitch played again shows as a jump in loudness.
  void addNote(std::vector<Segment>& segments, const std::vector<Frame>& frames, int note, int from,
               int to) const {
    constexpr int kShortest = 6;
    if (isSameNoteStill(segments, frames, note, from)) {
      from = segments.back().from;
      segments.pop_back();
    }
    int start = from;
    bool followsOn = !segments.empty() && segments.back().to == from;
    for (int f = from + kShortest; f < to - 2; ++f) {
      if (f - start < kShortest || !isPlayedAgain(frames, start, f))
        continue;
      segments.push_back(describe(frames, note, start, f - 1, followsOn));
      start = f - 1;
      followsOn = false;
    }
    segments.push_back(describe(frames, note, start, to, followsOn));
  }

  // A note that starts slowly keeps rising for a while, which is not the same as a second attack.
  bool isPlayedAgain(const std::vector<Frame>& frames, int start, int at) const {
    constexpr int kSurelyStarted = 15;  // frames
    if (!isAttack(frames, at))
      return false;
    const double before = loudestNear(frames, start, at - 3);
    return at - start > kSurelyStarted || before > frames[at - 3].db() + 1.5;
  }

  bool isAttack(const std::vector<Frame>& frames, int at) const {
    const double now = frames[at].db();
    return now > frames[at - 3].db() + kAttack && now > mLoudest - 16.5;
  }

  // A crackle or a breath can hide the pitch for a moment without ending the note.
  bool isSameNoteStill(const std::vector<Segment>& segments, const std::vector<Frame>& frames,
                       int note, int from) const {
    constexpr int kBriefGap = 3;
    if (segments.empty() || segments.back().note != note)
      return false;
    if (from - segments.back().to > kBriefGap)
      return false;
    for (int f = from; f < std::min(from + kBriefGap, int(frames.size())); ++f) {
      if (f >= kBriefGap && isAttack(frames, f))
        return false;
    }
    return true;
  }

  Segment describe(const std::vector<Frame>& frames, int note, int from, int to,
                   bool followsOn) const {
    Segment segment;
    segment.note = note;
    segment.from = from;
    segment.to = to;
    segment.followsOn = followsOn;
    double loudest = -120;
    std::vector<double> pitches;
    for (int f = from; f < to; ++f) {
      loudest = std::max(loudest, frames[f].db());
      if (isClear(frames[f]))
        pitches.push_back(frames[f].note());
    }
    segment.db = loudest - mLoudest;
    std::sort(pitches.begin(), pitches.end());
    const double middle = pitches.empty() ? note : pitches[pitches.size() / 2] - mTuning;
    segment.pitch = std::clamp(middle, note - 0.5, note + 0.5);
    return segment;
  }

  // A slow slide passes through the notes in between without resting on any of them. The slide
  // belongs to the note it arrives at, which starts where the pitch leaves the one before.
  void absorbSlides(std::vector<Segment>& segments, const std::vector<Frame>& frames) const {
    std::vector<Segment> kept;
    for (size_t i = 0; i < segments.size(); ++i) {
      Segment note = segments[i];
      const bool leadsOn = i + 1 < segments.size() && segments[i + 1].followsOn;
      if (note.followsOn && leadsOn && isPassing(note, frames)) {
        segments[i + 1].from = note.from;
        continue;
      }
      if (note.followsOn && !kept.empty())
        startAtSlide(kept.back(), note, frames);
      kept.push_back(note);
    }
    segments = kept;
  }

  bool isPassing(const Segment& note, const std::vector<Frame>& frames) const {
    constexpr int kLongest = 25;  // frames
    constexpr int kRest = 4;
    if (note.to - note.from > kLongest)
      return false;
    int restingFor = 0;
    for (int f = note.from; f + 2 < note.to; ++f) {
      const bool isResting = std::abs(frames[f + 2].note() - frames[f].note()) < 0.15;
      restingFor = isResting ? restingFor + 1 : 0;
      if (restingFor >= kRest)
        return false;
    }
    return true;
  }

  void startAtSlide(Segment& before, Segment& note, const std::vector<Frame>& frames) const {
    constexpr int kReach = 15;
    constexpr double kLeft = 0.5;  // semitones
    const int earliest = std::max(before.from + 3, note.from - kReach);
    const bool goesUp = note.pitch > before.pitch;
    int start = note.from;
    while (start > earliest && isClear(frames[start - 1])) {
      const double away = frames[start - 1].note() - mTuning - before.pitch;
      if ((goesUp ? away : -away) < kLeft)
        break;
      --start;
    }
    note.from = start;
    before.to = start;
  }

  // Pitch is only clear once a note is well under way, so find where the loudness of each one
  // really rose and fell. Two notes close together meet at the quietest moment between them.
  void sharpenEdges(std::vector<Segment>& segments, const std::vector<Frame>& frames) const {
    for (size_t i = 1; i < segments.size(); ++i)
      splitAtDip(segments[i - 1], segments[i], frames);
    int limit = 0;
    for (size_t i = 0; i < segments.size(); ++i) {
      sharpenStart(segments[i], frames, limit);
      const bool isLast = i + 1 == segments.size();
      limit = quietest(frames, segments[i].to, isLast ? int(frames.size()) : segments[i + 1].from);
      sharpenEnd(segments[i], frames, limit);
    }
  }

  void splitAtDip(Segment& before, Segment& note, const std::vector<Frame>& frames) const {
    if (!note.followsOn)
      return;
    const int from = std::max(before.from + 3, note.from - kEdgeReach);
    const int to = std::min(note.to - 3, note.from + kEdgeReach);
    if (from >= to)
      return;
    const int dip = quietest(frames, from, to);
    const double quieterSide =
        std::min(loudestNear(frames, from - 3, dip), loudestNear(frames, dip, to + 3));
    if (frames[dip].db() > quieterSide - kEdge)
      return;
    before.to = dip;
    note.from = dip;
    note.followsOn = false;
  }

  void sharpenStart(Segment& note, const std::vector<Frame>& frames, int limit) const {
    const int earliest = std::max(note.from - kEdgeReach, limit);
    const int latest = std::min(note.from + kEdgeReach, note.to - 3);
    const double level = loudestNear(frames, note.from, note.from + kEdgeReach) - kEdge;
    while (note.from > earliest && frames[note.from - 1].db() >= level)
      --note.from;
    while (note.from < latest && frames[note.from].db() < level)
      ++note.from;
  }

  void sharpenEnd(Segment& note, const std::vector<Frame>& frames, int limit) const {
    const int latest = std::min(note.to + kEdgeReach, limit);
    const int earliest = std::max(note.to - kEdgeReach, note.from + 3);
    const double level = loudestNear(frames, note.to - kEdgeReach, note.to) - kEdge;
    while (note.to < latest && frames[note.to].db() >= level)
      ++note.to;
    while (note.to > earliest && frames[note.to - 1].db() < level)
      --note.to;
  }

  static int quietest(const std::vector<Frame>& frames, int from, int to) {
    int best = from;
    for (int f = from; f < std::min(to, int(frames.size())); ++f) {
      if (frames[f].level < frames[best].level)
        best = f;
    }
    return best;
  }

  static double loudestNear(const std::vector<Frame>& frames, int from, int to) {
    double loudest = -120;
    for (int f = std::max(0, from); f < std::min(to, int(frames.size())); ++f) {
      loudest = std::max(loudest, frames[f].db());
    }
    return loudest;
  }

  double clearShare(const std::vector<Frame>& frames) const {
    int loud = 0;
    int clear = 0;
    for (int f = 0; f < mRead; ++f) {
      if (!isLoud(frames[f]))
        continue;
      ++loud;
      if (mMoments[f].best >= 0 && frames[f].fundamental >= 255 * kMissingFundamental)
        ++clear;
    }
    return loud ? double(clear) / loud : 0;
  }

  double mSensitivity = -1, mTuning = 0, mGate = 0, mNeeded = 1, mGateLoudest = -120;
  double mLoudest = -120;
  Tuning mAllPitches, mSteadyPitches;
  int mMeasured = 0, mRead = 0;
  std::vector<Moment> mMoments;
  float mCosts[kRowsKept][kStates] = {};
};

}  // namespace catcher
