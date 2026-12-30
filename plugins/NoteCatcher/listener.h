// The window side of Note Catcher. work(), caught(), version(), message(), midiFile(), save() and
// load() take no locks, so the plugin must never run two of them at once, and none on the audio
// thread. The sound side may play at the same time.
//
// Call work() many times a second, whether or not the window is open. Each call does a small part
// of the listening, so nothing else on that thread is held up.
#pragma once
#include "midi_file.h"
#include "preview.h"
#include "segments.h"
#include "tape.h"
#include <cstring>
#include <string>

namespace catcher {

// Everything the window needs to show.
struct Caught {
  std::vector<Note> notes;     // in time order, in beats of the song
  Key key;                     // the one the notes were matched to
  double clear = 0;            // how much of the sound had one clear note, 0 to 1
  bool soundsUnclear = false;  // chords or drums: say so, and do not promise anything
  bool isPlaced = false;       // the song position was known
  bool isFull = false;         // it ran into the five minute limit
  bool isEmpty = true;         // nothing has been recorded yet
  double bpm = 120;
  double startBeat = 0;  // the file starts here, on a bar line if the position is known
  double endBeat = 0;
  int firstBar = 1, lastBar = 1;
};

class Listener {
public:
  Listener(Tape& tape, Score& score) : mTape(tape), mScore(score) {}
  Listener(const Listener&) = delete;
  Listener& operator=(const Listener&) = delete;

  // One small slice of work. Returns true while there is more to do.
  bool work(const Settings& settings, bool isCatching) {
    if (!isCatching)
      mTape.hold(false);
    mIsCatching = isCatching;
    followTape();
    if (hearSome())
      return true;
    if (settings.sensitivity != mSettings.sensitivity)
      mHasNewFrames = true;
    if (mHasNewFrames) {
      if (!mSegmenter.work(shown().frames, settings.sensitivity, kReadPerSlice))
        return true;
      mReading = mSegmenter.reading(shown().frames);
      mHasNewFrames = false;
      arrange(settings);
    } else if (!(settings == mSettings)) {
      arrange(settings);
    }
    return false;
  }

  const Caught& caught() const { return mCaught; }

  // Goes up whenever caught() has changed.
  int version() const { return mVersion; }

  // The bytes of a MIDI file, or nothing if there are no notes. It holds what work() has finished.
  std::vector<std::uint8_t> midiFile() const {
    if (mCaught.notes.empty())
      return {};
    return MidiFile::write(mCaught.notes, mCaught.startBeat, mCaught.endBeat, mCaught.bpm);
  }

  // Plain sentences about where things stand.
  std::string message() const {
    if (mCaught.isEmpty)
      return "Turn on Catch, then play the section once.";
    if (mCaught.soundsUnclear)
      return "This sounds like chords or drums, so the notes may be wrong.";
    if (mCaught.notes.empty())
      return "No clear notes yet. Try a higher Sensitivity or a lower Shortest note.";
    if (mCaught.isFull)
      return "Stopped after five minutes. " + whereToDrop();
    return whereToDrop();
  }

  // Catch is on, but nothing is recorded until it has been switched off and on again, so that
  // notes saved with a song are not lost by playing it.
  bool isKeepingOldNotes() const { return mTape.isHeld() && mIsCatching; }

  // ---- Saving inside the song ----

  // Holds what work() has finished.
  std::vector<std::uint8_t> save() const {
    const Take& take = shown();
    std::vector<std::uint8_t> bytes(kMark, kMark + 4);
    if (take.frames.empty())
      return bytes;
    addNumber(bytes, (take.isPlaced ? 1 : 0) | (take.isFull ? 2 : 0), 1);
    addDecimal(bytes, take.secondsPerFrame);
    addDecimal(bytes, take.firstFrame);
    addNumber(bytes, take.stretches.size(), 4);
    for (const Stretch& stretch : take.stretches) {
      addDecimal(bytes, stretch.second);
      addDecimal(bytes, stretch.beat);
      addDecimal(bytes, stretch.bpm);
    }
    addNumber(bytes, take.frames.size(), 4);
    for (const Frame& frame : take.frames) {
      addNumber(bytes, frame.pitch, 2);
      addNumber(bytes, frame.level, 2);
      addNumber(bytes, frame.clarity, 1);
      addNumber(bytes, frame.fundamental, 1);
    }
    return bytes;
  }

  // Returns false, and changes nothing, if the bytes are not from save(). Call work() afterwards.
  //
  // Loaded notes are safe from being recorded over until work() has seen Catch switched off, so
  // restore the controls before calling this.
  bool load(const std::uint8_t* bytes, std::size_t size) {
    Unpacker from{bytes, size};
    for (std::uint8_t expected : kMark) {
      if (from.number(1) != expected)
        return false;
    }
    Take take;
    if (from.at < size && !unpack(from, take))
      return false;
    mTape.hold(!take.frames.empty());
    mTakes[mShown] = take;
    skipTape();
    readFromStart();
    return true;
  }

private:
  static constexpr int kHearPerSlice = 40;  // frames of 10 ms, so 3 calls a second keep up
  static constexpr int kReadPerSlice = 2000;
  static constexpr double kAlmostSilent = -50;  // decibels
  static constexpr double kClearEnough = 0.6;
  static constexpr std::uint8_t kMark[4] = {'N', 't', 'C', '1'};

  // What has been heard of one reel.
  struct Take {
    std::vector<Frame> frames;
    std::vector<Stretch> stretches;
    double secondsPerFrame = 0.01;
    double firstFrame = 0;  // seconds
    bool isPlaced = false, isFull = false;

    double secondsAt(int frame) const { return firstFrame + frame * secondsPerFrame; }
    double beatAt(double second) const {
      if (stretches.empty())
        return second * 2;
      size_t i = stretches.size() - 1;
      while (i > 0 && stretches[i].second > second)
        --i;
      const Stretch& stretch = stretches[i];
      return stretch.beat + (second - stretch.second) * stretch.bpm / 60;
    }
    double tempoAt(double second) const {
      if (stretches.empty())
        return 120;
      size_t i = stretches.size() - 1;
      while (i > 0 && stretches[i].second > second)
        --i;
      return stretches[i].bpm;
    }
  };

  const Take& shown() const { return mTakes[mShown]; }

  void readFromStart() {
    mSegmenter.restart();
    mHasNewFrames = true;
  }

  // ---- Listening to the tape ----

  // Leaves whatever is on the tape now unheard.
  void skipTape() {
    mBuilding = mShown;
    mFollowed = mTape.shown();
    mFollowedGeneration = mFollowed >= 0 ? mTape.reel(mFollowed).generation() : 0;
    mIsFollowing = false;
  }

  // Starts on a new take when there is one. The old notes stay until it has caught up.
  void followTape() {
    if (mTape.isHeld()) {
      // The sound side may have begun a take just before it noticed.
      skipTape();
      return;
    }
    const int index = mTape.shown();
    if (index < 0)
      return;
    const std::uint32_t generation = mTape.reel(index).generation();
    if (index == mFollowed && generation == mFollowedGeneration)
      return;
    mFollowed = index;
    mFollowedGeneration = generation;
    mIsFollowing = true;
    mBuilding = 1 - mShown;
    mTakes[mBuilding] = Take{};
    mEar.setRate(mTape.reel(index).rate());
    mTakes[mBuilding].secondsPerFrame = mEar.secondsPerFrame();
    mTakes[mBuilding].firstFrame = 0;
    mSound.resize(mEar.needs());
  }

  // Returns true if there is more waiting.
  bool hearSome() {
    if (!mIsFollowing)
      return false;
    const Reel& reel = mTape.reel(mFollowed);
    Take& take = mTakes[mBuilding];
    const bool isClosed = reel.isClosed();
    const int length = reel.length();
    const int heard = int(take.frames.size());

    mFresh.clear();
    while (int(mFresh.size()) < kHearPerSlice &&
           canHear(heard + int(mFresh.size()), length, isClosed)) {
      mFresh.push_back(hearFrame(reel, heard + int(mFresh.size()), length));
    }
    const Take places = placesOn(reel, int(take.stretches.size()));
    if (!reel.isStill(mFollowedGeneration)) {
      // Recorded over while it was being read. The next call starts on whatever is there now.
      mIsFollowing = false;
      mFollowed = -1;
      return true;
    }
    addTo(take, places);
    if (mBuilding == mShown && !mFresh.empty())
      mHasNewFrames = true;
    if (canHear(int(take.frames.size()), length, isClosed))
      return true;
    if (mBuilding != mShown && hasSomethingToShow(take)) {
      mShown = mBuilding;
      readFromStart();
    }
    return false;
  }

  // The tail of an echo, or a click, is no reason to throw away the notes of the last take.
  bool hasSomethingToShow(const Take& take) const {
    constexpr int kEnough = 10;  // frames
    if (shown().frames.empty())
      return !take.frames.empty();
    int loud = 0;
    for (const Frame& frame : take.frames)
      loud += frame.db() > kAlmostSilent;
    return loud >= kEnough;
  }

  Frame hearFrame(const Reel& reel, int frame, int length) {
    // The first frame is centred on the first sound of the take, with silence before it.
    const int from = startOf(frame);
    const int skip = std::max(0, -from);
    const int count = std::min(mEar.needs(), length - from) - skip;
    std::fill(mSound.begin(), mSound.end(), 0.0);
    reel.copySound(from + skip, count, mSound.data() + skip);
    return mEar.hear(mSound.data());
  }

  // The end of a finished take is heard too, as if silence followed it.
  bool canHear(int frame, int length, bool isClosed) const {
    const int needed = isClosed ? mEar.span() / 2 + 1 : mEar.needs();
    return startOf(frame) + needed <= length;
  }

  int startOf(int frame) const { return frame * mEar.hop() - mEar.span() / 2; }

  static Take placesOn(const Reel& reel, int fromStretch) {
    Take places;
    places.isPlaced = reel.isPlaced();
    places.isFull = reel.isFull();
    for (int i = fromStretch; i < reel.stretchCount(); ++i) {
      places.stretches.push_back(reel.stretch(i));
    }
    return places;
  }

  void addTo(Take& take, const Take& places) {
    take.frames.insert(take.frames.end(), mFresh.begin(), mFresh.end());
    take.stretches.insert(take.stretches.end(), places.stretches.begin(), places.stretches.end());
    if (take.isPlaced != places.isPlaced || take.isFull != places.isFull)
      mHasNewFrames = true;
    take.isPlaced = places.isPlaced;
    take.isFull = places.isFull;
  }

  // ---- Making the result ----

  void arrange(const Settings& settings) {
    mSettings = settings;
    const Take& take = shown();
    const std::vector<HeardNote> heard = heardNotes(take);
    const double origin = take.isPlaced || heard.empty() ? 0 : heard.front().start;
    Arrangement arrangement = Arranger::arrange(heard, settings, origin);

    mCaught = Caught{};
    mCaught.notes = std::move(arrangement.notes);
    mCaught.key = arrangement.key;
    mCaught.clear = mReading.clear;
    mCaught.isEmpty = take.frames.empty();
    mCaught.soundsUnclear = !mCaught.isEmpty && isUnclear(heard);
    mCaught.isPlaced = take.isPlaced;
    mCaught.isFull = take.isFull;
    if (!mReading.segments.empty()) {
      mCaught.bpm = take.tempoAt(take.secondsAt(mReading.segments.front().from));
    }
    placeInBars(settings.beatsPerBar);
    mScore.write(mCaught.isPlaced ? mCaught.notes : std::vector<Note>{});
    ++mVersion;
  }

  // In time order, and never two at once.
  std::vector<HeardNote> heardNotes(const Take& take) const {
    std::vector<HeardNote> heard;
    double earliest = -1e9;
    for (const Segment& segment : mReading.segments) {
      const double from = take.secondsAt(segment.from);
      const double to = take.secondsAt(segment.to);
      HeardNote note;
      note.seconds = to - from;
      note.start = std::max(earliest, take.beatAt(from));
      const double longest = note.seconds * kFastest / 60;
      note.end = std::clamp(take.beatAt(to), note.start, note.start + longest);
      earliest = note.end;
      note.pitch = segment.pitch;
      note.velocity = velocityFor(segment.db);
      note.followsOn = segment.followsOn;
      heard.push_back(note);
    }
    return heard;
  }

  // Half the loudness of the loudest note is about 13 steps lower.
  static int velocityFor(double db) {
    return int(std::lround(std::clamp(112 + db * 2.2, 25.0, 112.0)));
  }

  // A kick drum has a pitch, but it is always the same low one.
  bool isUnclear(const std::vector<HeardNote>& heard) const {
    if (mReading.clear < kClearEnough)
      return true;
    if (heard.size() < 4)
      return false;
    double lowest = 127;
    double highest = 0;
    for (const HeardNote& note : heard) {
      lowest = std::min(lowest, note.pitch);
      highest = std::max(highest, note.pitch);
    }
    return highest < 38 && highest - lowest < 3.5;
  }

  void placeInBars(double beatsPerBar) {
    if (mCaught.notes.empty())
      return;
    constexpr double kRing = 0.12;  // beats
    const double bar = std::max(1.0, beatsPerBar);
    double end = 0;
    double start = mCaught.notes.front().start;
    for (const Note& note : mCaught.notes)
      end = std::max(end, note.start + note.length);
    if (mCaught.isPlaced) {
      mCaught.firstBar = int(std::floor(start / bar + 1e-6)) + 1;
      // A note that rings over the bar line by a moment does not need another bar.
      mCaught.lastBar = std::max(mCaught.firstBar, int(std::ceil((end - kRing) / bar)));
      mCaught.startBeat = (mCaught.firstBar - 1) * bar;
      mCaught.endBeat = mCaught.lastBar * bar;
    } else {
      mCaught.startBeat = start;
      mCaught.endBeat = end;
    }
  }

  std::string whereToDrop() const {
    if (!mCaught.isPlaced) {
      return "The song position is unknown, so the file starts at the first note.";
    }
    const std::string first = std::to_string(mCaught.firstBar);
    if (mCaught.firstBar == mCaught.lastBar) {
      return "Bar " + first + ". Drop the notes at bar " + first + ".";
    }
    return "Bars " + first + " to " + std::to_string(mCaught.lastBar) + ". Drop the notes at bar " +
           first + ".";
  }

  // ---- Packing ----

  static void addNumber(std::vector<std::uint8_t>& bytes, std::uint64_t value, int count) {
    for (int i = 0; i < count; ++i)
      bytes.push_back(std::uint8_t(value >> (8 * i)));
  }

  static void addDecimal(std::vector<std::uint8_t>& bytes, double value) {
    std::uint64_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    addNumber(bytes, bits, 8);
  }

  struct Unpacker {
    const std::uint8_t* bytes;
    std::size_t size;
    std::size_t at = 0;
    bool isBroken = false;

    std::uint64_t number(int count) {
      if (size - at < std::size_t(count)) {
        isBroken = true;
        return 0;
      }
      std::uint64_t value = 0;
      for (int i = 0; i < count; ++i)
        value |= std::uint64_t(bytes[at++]) << (8 * i);
      return value;
    }
    double decimal(double lowest, double highest) {
      const std::uint64_t bits = number(8);
      double value;
      std::memcpy(&value, &bits, sizeof value);
      if (value >= lowest && value <= highest)
        return value;
      isBroken = true;
      return lowest;
    }
  };

  // Whether one stretch can follow another in a real take. The song may only have moved about as
  // far as the time between them allows.
  static bool canFollow(const Stretch& before, const Stretch& next) {
    constexpr double kMostBeatsOff = 8;  // from a sudden change of tempo within a long block
    const double seconds = next.second - before.second;
    const double expected = before.beat + seconds * before.bpm / 60;
    return seconds >= 0 && std::abs(next.beat - expected) <= kMostBeatsOff;
  }

  static bool unpack(Unpacker& from, Take& take) {
    const std::uint64_t flags = from.number(1);
    take.isPlaced = flags & 1;
    take.isFull = flags & 2;
    take.secondsPerFrame = from.decimal(0.0095, 0.0105);
    take.firstFrame = from.decimal(0, 0.1);
    const std::uint64_t stretchCount = from.number(4);
    if (from.isBroken || stretchCount < 1 || stretchCount > std::uint64_t(Reel::kMaxStretches))
      return false;
    for (std::uint64_t i = 0; i < stretchCount && !from.isBroken; ++i) {
      Stretch stretch;
      stretch.second = from.decimal(0, kLongestTake);
      stretch.beat = from.decimal(-1e7, 1e7);
      stretch.bpm = from.decimal(kSlowest, kFastest);
      if (i > 0 && !canFollow(take.stretches.back(), stretch))
        return false;
      take.stretches.push_back(stretch);
    }
    constexpr int kSpareFrames = 10;
    const auto mostFrames = std::uint64_t(kLongestTake / take.secondsPerFrame) + kSpareFrames;
    const std::uint64_t frameCount = from.number(4);
    if (from.isBroken || frameCount > mostFrames)
      return false;
    if (from.size - from.at != frameCount * Frame::kBytes)
      return false;
    take.frames.resize(std::size_t(frameCount));
    for (Frame& frame : take.frames) {
      frame.pitch = std::uint16_t(from.number(2));
      frame.level = std::uint16_t(from.number(2));
      frame.clarity = std::uint8_t(from.number(1));
      frame.fundamental = std::uint8_t(from.number(1));
    }
    return !from.isBroken;
  }

  Tape& mTape;
  Score& mScore;
  Ear mEar;
  Segmenter mSegmenter;
  Reading mReading;
  Settings mSettings;
  Caught mCaught;
  int mVersion = 0;
  std::vector<double> mSound;
  std::vector<Frame> mFresh;

  // One take is shown while the next is worked out. They are the same while following along live.
  Take mTakes[2];
  int mShown = 0, mBuilding = 0;
  int mFollowed = -1;
  std::uint32_t mFollowedGeneration = 0;
  bool mIsFollowing = false, mHasNewFrames = false, mIsCatching = false;
};

}  // namespace catcher
