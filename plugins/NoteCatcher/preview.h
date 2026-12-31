// A quiet, soft tone that plays the caught notes along with the track. It is off by default,
// makes room for the track so that the two together stay below full scale, and stops with the song.
#pragma once
#include "music.h"
#include "tempo.h"
#include <atomic>
#include <memory>

namespace catcher {

// Notes for the preview, handed from the window side to the sound side without locks. There are
// three copies: one being written, one being played, and one waiting in between.
class Score {
public:
  static constexpr int kMaxNotes = 8192;  // in each line
  static constexpr int kLines = 2;        // the tune, and its harmony

  struct Item {
    double start, end;  // beats
    int pitch, velocity;
  };
  struct Copy {
    int count[kLines];
    Item items[kLines][kMaxNotes];
  };

  // Allocated here, so that notes can be written before the host has said how it will play. The
  // notes themselves are left untouched, so that a preview that is never used costs next to
  // nothing.
  Score() : mCopies(new Copy[3]) {
    for (int i = 0; i < 3; ++i) {
      for (int& count : mCopies[i].count)
        count = 0;
    }
  }

  // Main thread only.
  void write(const std::vector<Note>& notes) {
    Copy& copy = mCopies[mWriting];
    for (int& count : copy.count)
      count = 0;
    for (const Note& note : notes) {
      const int line = note.isHarmony ? 1 : 0;
      if (copy.count[line] >= kMaxNotes)
        continue;
      copy.items[line][copy.count[line]++] = {note.start, note.start + note.length, note.pitch,
                                              note.velocity};
    }
    mWriting = mWaiting.exchange(mWriting | kIsNew, std::memory_order_acq_rel) & ~kIsNew;
  }

  // Sound side. The newest notes there are.
  const Copy& read() {
    if (mWaiting.load(std::memory_order_relaxed) & kIsNew) {
      mReading = mWaiting.exchange(mReading, std::memory_order_acq_rel) & ~kIsNew;
    }
    return mCopies[mReading];
  }

private:
  static constexpr int kIsNew = 4;

  std::unique_ptr<Copy[]> mCopies;
  int mWriting = 0;
  std::atomic<int> mWaiting{1};
  int mReading = 2;
};

class Preview {
public:
  static constexpr double kLoudest = -12;  // decibels, both lines together

  Score& score() { return mScore; }

  void reset(double sampleRate) {
    mSampleRate = sampleRate;
    mRoomBack = 1 - std::exp(-1 / (0.3 * sampleRate));
    mTrackPeak = 0;
    mIsFollowing = false;
    for (Voice& voice : mVoices) {
      voice = {};
      voice.level.setTime(0.008, sampleRate);
      voice.step.setTime(0.003, sampleRate);
    }
    mVolume.snap(0);
    mVolume.setTime(0.01, sampleRate);
  }

  // Adds to the sound in `block.out`, or leaves it exactly as it is when there is nothing to play.
  void process(const gs::Block& block, bool isOn, double db) {
    const double beatsPerSample = usableTempo(block.transport.bpm) / 60 / mSampleRate;
    const bool isPlaying = isOn && followSong(block, beatsPerSample);
    if (!isOn)
      mIsFollowing = false;
    if (!isPlaying && isSilent())
      return;
    const Score::Copy& copy = mScore.read();
    const double volume = isPlaying ? gs::dbToGain(std::min(db, kLoudest)) : 0;
    if (isPlaying)
      findPlace(copy, mBeat);
    for (int i = 0; i < block.frames; ++i) {
      const double beat = mBeat + i * beatsPerSample;
      const double y = tick(copy, beat, beatsPerSample, isPlaying, volume, peakAt(block, i));
      if (y == 0)
        continue;
      for (int c = 0; c < block.channels; ++c)
        block.out[c][i] += y;
    }
  }

private:
  static constexpr double kTiny = 1e-6;
  static constexpr double kCeiling = 0.9;
  static constexpr double kFull = 0.98;
  static constexpr double kLongestStuck = 0.1;    // seconds
  static constexpr double kGapBeforeNext = 0.02;  // seconds, so that repeated notes are heard

  struct Voice {
    double phase = 0;
    gs::Smoother level, step;
    int next = 0;  // the first note that has not ended yet
  };

  bool isSilent() {
    for (Voice& voice : mVoices) {
      if (voice.level.y >= kTiny)
        return false;
      voice.level.snap(0);
    }
    return true;
  }

  // Finds where this block is in the song. Returns false when the song is not moving: some hosts
  // say they are playing while the position stands still, and then a note would never end.
  bool followSong(const gs::Block& block, double beatsPerSample) {
    const gs::Transport& song = block.transport;
    if (!song.playing || !std::isfinite(song.beat)) {
      mIsFollowing = false;
      return false;
    }
    if (mIsFollowing && song.beat == mHostBeat) {
      // Repeating a position for a block or two is common, so carry on for a moment.
      mBeat = mNextBeat;
      mStuckSeconds += block.frames / mSampleRate;
    } else {
      mBeat = song.beat;
      mStuckSeconds = 0;
    }
    mIsFollowing = true;
    mHostBeat = song.beat;
    mNextBeat = mBeat + block.frames * beatsPerSample;
    return mStuckSeconds < kLongestStuck;
  }

  static double peakAt(const gs::Block& block, int i) {
    double peak = std::abs(block.out[0][i]);
    if (block.channels > 1)
      peak = std::max(peak, std::abs(block.out[1][i]));
    return std::isfinite(peak) ? peak : 0;
  }

  // The song may have jumped, or the notes may have changed.
  void findPlace(const Score::Copy& copy, double beat) {
    for (int line = 0; line < Score::kLines; ++line) {
      const Score::Item* items = copy.items[line];
      const auto hasEnded = [](const Score::Item& item, double at) { return item.end <= at; };
      const Score::Item* found = std::lower_bound(items, items + copy.count[line], beat, hasEnded);
      mVoices[line].next = int(found - items);
    }
  }

  double tick(const Score::Copy& copy, double beat, double beatsPerSample, bool isPlaying,
              double volume, double trackPeak) {
    mTrackPeak +=
        trackPeak > mTrackPeak ? trackPeak - mTrackPeak : mRoomBack * (trackPeak - mTrackPeak);
    const double room = std::max(0.0, kCeiling - mTrackPeak);
    const double loudness = mVolume.next(std::min(volume, room));
    double sum = 0;
    for (int line = 0; line < Score::kLines; ++line) {
      const double gap = kGapBeforeNext * mSampleRate * beatsPerSample;
      sum += play(mVoices[line], copy, line, beat, gap, isPlaying);
    }
    // The volume takes a moment to move, so a sudden loud sound needs a firm limit as well.
    const double firmRoom = std::max(0.0, kFull - trackPeak);
    return std::clamp(sum * loudness / Score::kLines, -firmRoom, firmRoom);
  }

  double play(Voice& voice, const Score::Copy& copy, int line, double beat, double gap,
              bool isPlaying) {
    const int count = isPlaying ? copy.count[line] : 0;
    const Score::Item* items = copy.items[line];
    while (voice.next < count && items[voice.next].end <= beat)
      ++voice.next;
    double target = 0;
    if (voice.next < count && items[voice.next].start <= beat) {
      const Score::Item& note = items[voice.next];
      const double step = stepFor(note.pitch);
      if (voice.level.y < kTiny)
        voice.step.snap(step);
      voice.step.next(step);
      if (beat < note.end - std::min(gap, 0.5 * (note.end - note.start))) {
        target = 0.5 + 0.5 * note.velocity / 127.0;
      }
    }
    const double level = voice.level.next(target);
    if (level < kTiny)
      return 0;
    voice.phase += voice.step.y;
    if (voice.phase >= 1)
      voice.phase -= 1;
    return level * tone(voice.phase);
  }

  // Very high notes are moved down, because a pure high tone is hard on the ears.
  double stepFor(int pitch) const {
    while (pitch > 96)
      pitch -= 12;
    return 440 * std::exp2((pitch - 69) / 12.0) / mSampleRate;
  }

  static double tone(double phase) {
    const double turn = 2 * gs::kPi * phase;
    return 0.8 * std::sin(turn) + 0.15 * std::sin(2 * turn) + 0.05 * std::sin(3 * turn);
  }

  Score mScore;
  Voice mVoices[Score::kLines];
  gs::Smoother mVolume;
  double mSampleRate = 44100, mTrackPeak = 0, mRoomBack = 0;

  // Where the song is, in beats.
  bool mIsFollowing = false;
  double mHostBeat = 0, mBeat = 0, mNextBeat = 0, mStuckSeconds = 0;
};

}  // namespace catcher
