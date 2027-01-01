// The window side of Note Catcher. work(), caught(), version(), message(), midiFile(), clear(),
// save() and load() take no locks, so the plugin must never run two of them at once, and none on
// the audio thread. The sound side may play at the same time.
//
// Call work() many times a second, whether or not the window is open. Each call does a small part
// of the listening, so nothing else on that thread is held up.
#pragma once
#include "hearing.h"
#include "midi_file.h"
#include "preview.h"
#include "saving.h"
#include "segments.h"
#include <string>

namespace catcher {

// Everything the window needs to show.
struct Caught {
  std::vector<Note> notes;     // in time order, in beats of the song
  Key key;                     // the one the notes were matched to
  double clear = 0;            // how much of the sound had one clear note, 0 to 1
  bool soundsUnclear = false;  // chords or drums: say so, and do not promise anything
  bool isFull = false;         // no more of the song fits
  bool isEmpty = true;         // nothing has been heard yet
  double bpm = 120;
  double startBeat = 0;  // the file starts here, on a bar line
  double endBeat = 0;
  int firstBar = 1, lastBar = 1;
};

class Listener {
public:
  Listener(Tape& tape, Score& score) : mTape(tape), mHearing(tape), mScore(score) {}
  Listener(const Listener&) = delete;
  Listener& operator=(const Listener&) = delete;

  // One small slice of work. Returns true while there is more to do. While the song plays, the
  // notes are worked out a few times a second, unless `isHurried` asks for them now.
  bool work(const Settings& settings, bool isHolding, bool isHurried = false) {
    mIsHolding = isHolding;
    if (mHearing.work(kHearPerSlice))
      return true;
    if (mHearing.hasEnded()) {
      keepTake(settings.beatsPerBar);
      return true;
    }
    if (mStep == Step::Done) {
      if (settings.sensitivity != mReadSensitivity)
        mStep = Step::Read;
      else if (mHearing.newFrames() >= (isHurried ? 1 : framesPerLook()))
        look(settings.beatsPerBar);
    }
    if (makeNotes(settings))
      return true;
    return isHurried && mHearing.newFrames() > 0;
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

  // What is happening now, in a few words. Empty when nothing is.
  std::string status() const {
    if (mIsHolding)
      return "Holding these notes";
    if (mTape.isRecording())
      return "Listening";
    if (mWasSilent && !mCaught.notes.empty())
      return "That was silent, so nothing changed";
    if (!mCaught.notes.empty())
      return "Play whole bars again to refresh them";
    return "";
  }

  // Plain sentences about where things stand, and what to do next.
  std::string message() const {
    if (mCaught.notes.empty())
      return whyNoNotes();
    if (mCaught.soundsUnclear)
      return "This sounds like chords or drums, so the notes may be wrong.";
    if (mCaught.isFull)
      return "Only 15 minutes fit. " + whereToDrop();
    return whereToDrop();
  }

  // Forgets every note. If the song is playing, it carries on listening from here.
  void clear() { startFrom(Song{}); }

  // ---- Saving inside the song ----

  // Holds what work() has finished.
  std::vector<std::uint8_t> save() const { return Saving::pack(mShown); }

  // Returns false, and changes nothing, if the bytes are not from save(). Call work() afterwards.
  // Loaded notes are like any others: playing a part of the song again refreshes that part.
  bool load(const std::uint8_t* bytes, std::size_t size) {
    Song song;
    if (!Saving::unpack(bytes, size, song))
      return false;
    startFrom(std::move(song));
    return true;
  }

private:
  static constexpr int kHearPerSlice = 40;  // frames of 10 ms, so 3 calls a second keep up
  static constexpr int kReadPerSlice = 2000;
  static constexpr double kClearEnough = 0.6;

  // The work left after the shown song has changed, one or more slices each.
  enum class Step { Read, Sort, Tidy, Arrange, Done };

  // ---- Putting takes into the song ----

  // Long songs take longer to work out, so they are looked at less often.
  int framesPerLook() const { return std::max(25, mShown.size() / 600); }

  // Shows what has been heard so far, without deciding on it yet.
  void look(double beatsPerBar) {
    mHearing.sawFrames();
    Song song = withTake(beatsPerBar);
    const std::vector<Frame>& before = mShown.frames();
    const std::vector<Frame>& now = song.frames();
    const bool isLonger = now.size() >= before.size() &&
                          std::equal(before.begin(), before.end(), now.begin(), isSameFrame);
    if (isLonger && now.size() == before.size())
      return;
    mShown = std::move(song);
    mIsSettled = false;
    if (!isLonger)
      mSegmenter.restart();
    mStep = Step::Read;
  }

  void keepTake(double beatsPerBar) {
    if (isLongEnough())
      mWasSilent = !hasSound(mHearing.take());
    mKept = withTake(beatsPerBar);
    mHearing.startNext();
    const bool isSame =
        mKept.size() == mShown.size() && std::equal(mKept.frames().begin(), mKept.frames().end(),
                                                    mShown.frames().begin(), isSameFrame);
    if (isSame && mIsSettled)
      return;
    // Read from the beginning, so that the notes do not depend on how the song was cut up while
    // it played.
    show(mKept);
  }

  void startFrom(Song song) {
    mHearing.skip();
    mKept = std::move(song);
    mWasSilent = false;
    show(mKept);
    mReading = {};
    arrange(mSettings);
  }

  void show(const Song& song) {
    mShown = song;
    mIsSettled = true;
    mSegmenter.restart();
    mStep = Step::Read;
  }

  Song withTake(double beatsPerBar) const {
    const Song& take = mHearing.take();
    if (!isLongEnough() || !hasSound(take))
      return mKept;
    Song mixed = Mixer::mix(mKept, take, playedThrough(take, beatsPerBar));
    if (mixed.size() <= Song::kMostFrames)
      return mixed;

    Song shorter = take;
    int cut = mixed.size() - Song::kMostFrames;
    while (mixed.size() > Song::kMostFrames) {
      shorter.cutTo(shorter.size() - cut);
      mixed = Mixer::mix(mKept, shorter, playedThrough(shorter, beatsPerBar));
      cut *= 2;
    }
    return mixed;
  }

  // The bars that were played from start to end. Only these replace what was there before, so that
  // starting and stopping in the middle of a note cannot damage it. A cycle that has come round
  // was played from start to end too, wherever its bar lines are.
  Range playedThrough(const Song& take, double beatsPerBar) const {
    constexpr double kNearly = 0.06;  // seconds
    if (take.isEmpty())
      return {};
    const double bar = std::max(1.0, beatsPerBar);
    const Range played = {take.beatAt(0), take.beatAt(take.size())};
    if (mHearing.isWholeCycle())
      return played;
    const double nearlyAtStart = kNearly * take.tempoAt(0) / 60;
    const double nearlyAtEnd = kNearly * take.tempoAt(take.size() - 1) / 60;
    const double firstBar = bar * std::ceil((played.from - nearlyAtStart) / bar);
    const double lastBar = bar * std::floor((played.to + nearlyAtEnd) / bar);
    return {std::max(played.from, firstBar), std::min(played.to, lastBar)};
  }

  // A cycle can be as short as anyone likes. Anything else that short is only a tap on Play.
  bool isLongEnough() const {
    return mHearing.isWholeCycle() || mHearing.take().size() >= kEnoughFrames;
  }

  static constexpr int kEnoughFrames = 100;

  // The tail of an echo, or a track that is muted, is no reason to change any notes.
  static bool hasSound(const Song& take) {
    constexpr double kAlmostSilent = -50;  // decibels
    constexpr int kEnoughLoud = 10;        // frames
    int loud = 0;
    for (const Frame& frame : take.frames()) {
      loud += frame.db() > kAlmostSilent;
      if (loud >= kEnoughLoud)
        return true;
    }
    return false;
  }

  static bool isSameFrame(const Frame& a, const Frame& b) {
    return a.pitch == b.pitch && a.level == b.level && a.clarity == b.clarity &&
           a.fundamental == b.fundamental;
  }

  // ---- Making the result ----

  // Returns true while there is more to do.
  bool makeNotes(const Settings& settings) {
    switch (mStep) {
      case Step::Read:
        mReadSensitivity = settings.sensitivity;
        if (mSegmenter.work(mShown.frames(), settings.sensitivity, kReadPerSlice))
          mStep = Step::Sort;
        return true;
      case Step::Sort:
        mUntidy = mSegmenter.reading(mShown.frames());
        mStep = Step::Tidy;
        return true;
      case Step::Tidy:
        mSegmenter.tidy(mUntidy, mShown.frames());
        mReading = std::move(mUntidy);
        mStep = Step::Arrange;
        return true;
      case Step::Arrange:
        arrange(settings);
        mStep = Step::Done;
        return false;
      case Step::Done:
        if (!(settings == mSettings))
          arrange(settings);
        return false;
    }
    return false;
  }

  void arrange(const Settings& settings) {
    mSettings = settings;
    const std::vector<HeardNote> heard = heardNotes();
    Arrangement arrangement = Arranger::arrange(heard, settings);

    mCaught = Caught{};
    mCaught.notes = std::move(arrangement.notes);
    mCaught.key = arrangement.key;
    mCaught.clear = mReading.clear;
    mCaught.isEmpty = mShown.isEmpty();
    mCaught.soundsUnclear = !mCaught.isEmpty && isUnclear(heard);
    mCaught.isFull = mShown.size() > Song::kMostFrames - kEnoughFrames;
    if (!mReading.segments.empty())
      mCaught.bpm = mShown.tempoAt(mReading.segments.front().from);
    placeInBars(settings.beatsPerBar);
    mScore.write(mCaught.notes);
    ++mVersion;
  }

  // In time order, and never two at once.
  std::vector<HeardNote> heardNotes() const {
    std::vector<HeardNote> heard;
    double earliest = -1e9;
    for (const Segment& segment : mReading.segments) {
      HeardNote note;
      note.seconds = (segment.to - segment.from) * kFrameSeconds;
      note.start = std::max(earliest, mShown.beatAt(segment.from));
      const double longest = note.seconds * kFastest / 60;
      note.end = std::clamp(mShown.beatAt(segment.to), note.start, note.start + longest);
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
    const double start = mCaught.notes.front().start;
    double end = 0;
    for (const Note& note : mCaught.notes)
      end = std::max(end, note.start + note.length);
    mCaught.firstBar = int(std::floor(start / bar + 1e-6)) + 1;
    // A note that rings over the bar line by a moment does not need another bar.
    mCaught.lastBar = std::max(mCaught.firstBar, int(std::ceil((end - kRing) / bar)));
    mCaught.startBeat = (mCaught.firstBar - 1) * bar;
    mCaught.endBeat = mCaught.lastBar * bar;
  }

  // ---- Words ----

  std::string whyNoNotes() const {
    if (mIsHolding)
      return "Turn off Hold notes, then press play.";
    if (mTape.hasNoPosition())
      return "This app doesn't say where the song is, so no notes can be caught.";
    if (!mCaught.isEmpty)
      return "No clear notes yet. Try a higher Sensitivity or a lower Shortest note.";
    if (mTape.isRecording())
      return "Listening. The notes appear here.";
    if (mWasSilent)
      return "No sound yet. Play a part of the song where this track has a tune.";
    return "Press play. The notes appear here.";
  }

  std::string whereToDrop() const {
    const std::string first = std::to_string(mCaught.firstBar);
    if (mCaught.firstBar == mCaught.lastBar)
      return "Bar " + first + ". Drop the notes at bar " + first + ".";
    return "Bars " + first + " to " + std::to_string(mCaught.lastBar) + ". Drop the notes at bar " +
           first + ".";
  }

  Tape& mTape;
  Hearing mHearing;
  Score& mScore;

  Song mKept;              // every take that is finished
  Song mShown;             // the same, with what is playing now. The notes are made from this one.
  bool mIsSettled = true;  // mShown has been read from the beginning, in one go

  Segmenter mSegmenter;
  Reading mReading, mUntidy;
  Step mStep = Step::Read;
  double mReadSensitivity = -1;
  Settings mSettings;
  Caught mCaught;
  int mVersion = 0;
  bool mIsHolding = false, mWasSilent = false;
};

}  // namespace catcher
