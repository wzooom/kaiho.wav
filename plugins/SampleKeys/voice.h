#pragma once
#include "reader.h"

namespace samplekeys {

struct CrushSetting {
  double samplesPerSample = 1;
  double levels = 512;
  double mix = 0;
};

// Fewer samples and fewer levels, with the harshest edge filtered off.
class Crusher {
public:
  void start(double hostRate) {
    *this = Crusher{};
    for (auto& filter : mSoftener)
      filter.set(7500, 0.6, hostRate);
  }
  void crush(Stereo& sound, const CrushSetting& setting) {
    mClock += setting.samplesPerSample;
    if (mClock >= 1) {
      mClock -= 1;
      mHeld.left = std::round(sound.left * setting.levels) / setting.levels;
      mHeld.right = std::round(sound.right * setting.levels) / setting.levels;
    }
    sound.left += setting.mix * (mSoftener[0].tick(mHeld.left).low - sound.left);
    sound.right += setting.mix * (mSoftener[1].tick(mHeld.right).low - sound.right);
  }

private:
  double mClock = 1;
  Stereo mHeld;
  gs::SVF mSoftener[2];
};

// One note: a reader, a volume shape and a pitch that can slide.
class Voice {
public:
  struct Note {
    int key = 60;
    double velocity = 1;
    bool fromSong = false;
  };

  void start(const Library& library, int sound, const Note& note, const Region& region,
             double attackSeconds, double hostRate) {
    mSoundIndex = sound;
    mSound = &library.sound(sound);
    mReader.start(library, sound, region, hostRate);
    mCrusher.start(hostRate);
    mHostRate = hostRate;
    mAttack = 0;
    mAttackStep = 1 / (std::max(kShortestAttack, attackSeconds) * hostRate);
    mFade = 0;
    mFadeStep = 0;
    mReleased = false;
    mChoked = false;
    mLevel = 0;
    mSecondsHeld = 0;
    mActive = true;
    mGainPrimed = false;
    mTouch = touchFor(note.velocity);
    mTouchStep = 1 - std::exp(-1 / (0.005 * hostRate));
    take(note);
    mSemitones = mTargetSemitones;
  }

  // Slides to another key without starting the sound again.
  void slideTo(const Note& note) {
    take(note);
    mSecondsHeld = 0;
  }
  void slideFrom(double semitones) { mSemitones = semitones; }

  // Fades out, from wherever the volume is now. Asking again can only make it sooner.
  void fadeOut(double seconds) {
    mFadeStep = std::max(mFadeStep, 1 / (std::max(kShortestFade, seconds) * mHostRate));
  }
  void release(double seconds) {
    mReleased = true;
    fadeOut(seconds);
  }
  void choke() {
    mChoked = true;
    release(kChokeSeconds);
  }

  // Called every few samples: pitch, and the loudness that goes with it.
  void control(double glideStep, double extraSemitones) {
    mSemitones += glideStep * (mTargetSemitones - mSemitones);
    const double shift = mSemitones + extraSemitones;
    mReader.setPitch(std::exp2(shift / 12));
    mGainTarget = mSound->gainFor(shift);
    if (!mGainPrimed)
      mGain = mGainTarget;
    mGainPrimed = true;
  }

  // The volume of the note itself, not yet including the sound's own shape.
  void moveLevel(const Region& region) {
    mAttack = std::min(1.0, mAttack + mAttackStep);
    if (!region.loop && mReader.samplesLeft(region) < kEndSeconds * mHostRate)
      fadeOut(kEndSeconds);
    // If the host loses a note-off, a loop would otherwise go on for ever.
    mSecondsHeld += 1 / mHostRate;
    if (region.loop && mSecondsHeld > kLongestLoopSeconds)
      fadeOut(kLoopFadeSeconds);
    mFade += mFadeStep;
    if (mFade >= 1) {
      mActive = false;
      mLevel = 0;
      return;
    }
    const double left = 1 - mFade;
    mTouch += mTouchStep * (mTouchTarget - mTouch);
    // Starts to fall gently and ends gently, so neither end of a fade can click.
    mLevel = mTouch * gs::smoothstep(mAttack) * left * left * left * (1 + 3 * mFade);
  }

  Stereo next(const Region& region, const CrushSetting& crush) {
    mGain += mTouchStep * (mGainTarget - mGain);
    Stereo out = mReader.next(region);
    out.left *= mGain;
    out.right *= mGain;
    // Crushed before it is faded, so that the end of a note is not chewed into steps.
    if (crush.mix > 1e-4)
      mCrusher.crush(out, crush);
    out.left *= mLevel;
    out.right *= mLevel;
    return out;
  }

  // How much this note adds to the total, for keeping chords from getting too loud.
  double power() const {
    const double level = mLevel * mReader.outline();
    return level * level;
  }

  bool active() const { return mActive; }
  bool held() const { return mActive && !mReleased; }
  bool choked() const { return mChoked; }
  bool canSlide() const { return held() && mFadeStep == 0; }
  int sound() const { return mSoundIndex; }
  int key() const { return mNote.key; }
  bool fromSong() const { return mNote.fromSong; }
  double level() const { return mLevel; }
  double semitones() const { return mSemitones; }
  double place() const { return mReader.time() / mSound->frames(); }
  int joins() const { return mReader.joins(); }
  bool isNew = false;   // begun since the last buffer
  long long order = 0;  // later notes have higher numbers

private:
  static constexpr double kShortestAttack = 0.0015;
  static constexpr double kShortestFade = 0.005;
  static constexpr double kChokeSeconds = 0.010;
  static constexpr double kEndSeconds = 0.008;
  static constexpr double kLongestLoopSeconds = 30;
  static constexpr double kLoopFadeSeconds = 3;
  static constexpr int kHighestShift = 30;
  static constexpr int kDeepestShift = -24;

  static double touchFor(double velocity) { return 0.4 + 0.6 * std::min(1.0, velocity); }

  // Keys too far from the original fold in by octaves.
  void take(const Note& note) {
    mNote = note;
    int shift = note.key - mSound->info().originalKey;
    while (shift > kHighestShift)
      shift -= 12;
    while (shift < kDeepestShift)
      shift += 12;
    mTargetSemitones = shift;
    mTouchTarget = touchFor(note.velocity);
  }

  int mSoundIndex = 0;
  const StoredSound* mSound = nullptr;
  Reader mReader;
  Crusher mCrusher;
  Note mNote;
  double mHostRate = 44100;
  bool mActive = false;
  bool mReleased = false;
  bool mChoked = false;
  double mAttack = 0, mAttackStep = 1;
  double mFade = 0, mFadeStep = 0;  // 0, then up to 1 as the note fades out
  double mLevel = 0;
  double mSecondsHeld = 0;  // since the last key press
  double mTouch = 1, mTouchTarget = 1, mTouchStep = 1;
  double mGain = 0, mGainTarget = 0;
  bool mGainPrimed = false;
  double mSemitones = 0, mTargetSemitones = 0;  // away from the original key
};

}  // namespace samplekeys
