// A plain fast Fourier transform, for lengths that are a power of two.
#pragma once
#include "gs.h"
#include <vector>

namespace slowed {

struct Complex {
  double re = 0;
  double im = 0;
};

inline Complex operator+(Complex a, Complex b) {
  return {a.re + b.re, a.im + b.im};
}
inline Complex operator-(Complex a, Complex b) {
  return {a.re - b.re, a.im - b.im};
}
inline Complex operator*(Complex a, Complex b) {
  return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};
}
inline Complex operator*(double g, Complex a) {
  return {g * a.re, g * a.im};
}
inline Complex conjugate(Complex a) {
  return {a.re, -a.im};
}
inline double power(Complex a) {
  return a.re * a.re + a.im * a.im;
}

class Fourier {
public:
  void resize(int length) {
    mLength = length;
    mTurns.resize(size_t(length / 2));
    for (int i = 0; i < length / 2; ++i) {
      const double angle = -2 * gs::kPi * i / length;
      mTurns[size_t(i)] = {std::cos(angle), std::sin(angle)};
    }
    mSwap.assign(size_t(length), 0);
    for (int i = 1; i < length; ++i) {
      mSwap[size_t(i)] = (mSwap[size_t(i / 2)] / 2) + (i & 1 ? length / 2 : 0);
    }
  }

  void forward(Complex* data) const {
    for (int i = 0; i < mLength; ++i) {
      const int j = mSwap[size_t(i)];
      if (i < j)
        std::swap(data[i], data[j]);
    }
    firstTwoStages(data);
    int half = 4;
    for (; 4 * half <= mLength; half *= 4)
      doubleStage(data, half);
    if (half < mLength)
      lastStage(data);
  }

  // The result is `length` times too loud; the caller includes that in its window.
  void inverse(Complex* data) const {
    for (int i = 0; i < mLength; ++i)
      data[i] = conjugate(data[i]);
    forward(data);
    for (int i = 0; i < mLength; ++i)
      data[i] = conjugate(data[i]);
  }

private:
  // These need no multiplications, so doing them together saves a good part of the work.
  void firstTwoStages(Complex* data) const {
    for (int i = 0; i < mLength; i += 4) {
      const Complex a = data[i] + data[i + 1];
      const Complex b = data[i] - data[i + 1];
      const Complex c = data[i + 2] + data[i + 3];
      const Complex d = data[i + 2] - data[i + 3];
      const Complex turned = {d.im, -d.re};
      data[i] = a + c;
      data[i + 1] = b + turned;
      data[i + 2] = a - c;
      data[i + 3] = b - turned;
    }
  }

  // Two stages in one visit to the memory, which is most of what makes this fast.
  void doubleStage(Complex* data, int half) const {
    const int stride = mLength / (4 * half);
    for (int start = 0; start < mLength; start += 4 * half) {
      for (int k = 0; k < half; ++k) {
        const Complex once = mTurns[size_t(k * stride)];
        const Complex twice = mTurns[size_t(2 * k * stride)];
        Complex* at = data + start + k;
        const Complex a = at[0];
        const Complex b = twice * at[half];
        const Complex c = once * at[2 * half];
        const Complex d = once * (twice * at[3 * half]);
        const Complex sum = a + b;
        const Complex gap = a - b;
        const Complex otherSum = c + d;
        const Complex otherGap = c - d;
        const Complex turned = {otherGap.im, -otherGap.re};
        at[0] = sum + otherSum;
        at[half] = gap + turned;
        at[2 * half] = sum - otherSum;
        at[3 * half] = gap - turned;
      }
    }
  }

  void lastStage(Complex* data) const {
    const int half = mLength / 2;
    for (int k = 0; k < half; ++k) {
      const Complex turned = mTurns[size_t(k)] * data[k + half];
      data[k + half] = data[k] - turned;
      data[k] = data[k] + turned;
    }
  }

  int mLength = 0;
  std::vector<Complex> mTurns;
  std::vector<int> mSwap;
};

}  // namespace slowed
