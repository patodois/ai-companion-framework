#pragma once
// Adjusting the sound of a clone: 31 gains in dB (mel scale, 100 to 9000 Hz) become a filter, and the volume is the same in every line.
// Useful for voices with the character of a device, such as a robot with no bass, which the clone fills with human bass.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace timbre
{
	constexpr int BANDS = 31, POINTS = 511, N = 1024;
	using Filter = std::vector<float>;

	// Empty = a file that is no good; the sound passes as it came.
	inline Filter Build(const std::string& a_t, std::uint32_t a_rate)
	{
		std::istringstream f(a_t);
		std::array<double, BANDS> g{};
		for (auto& x : g) {
			if (!(f >> x) || !std::isfinite(x) || x < -60 || x > 24) {
				return {};
			}
		}
		const auto honey = [](double h) { return 2595.0 * std::log10(1.0 + h / 700.0); };
		const double a = honey(100), p = (honey(9000) - a) / (BANDS + 1);
		std::array<double, N / 2 + 1> m{};
		for (int i = 0; i <= N / 2; ++i) {
			const double x = std::clamp((honey(i * static_cast<double>(a_rate) / N) - a) / p - 1.0, 0.0, BANDS - 1.0);
			const int k = std::min(static_cast<int>(x), BANDS - 2);
			m[static_cast<std::size_t>(i)] = std::pow(10.0, (g[static_cast<std::size_t>(k)] * (1 - (x - k)) + g[static_cast<std::size_t>(k) + 1] * (x - k)) / 20.0);
		}
		Filter h(POINTS);
		constexpr double PI = 3.14159265358979323846;
		for (int n = 0; n < POINTS; ++n) {
			const int t = n - POINTS / 2;
			double s = m[0] + m[N / 2] * (t % 2 ? -1 : 1);
			for (int i = 1; i < N / 2; ++i) {
				s += 2 * m[static_cast<std::size_t>(i)] * std::cos(2 * PI * i * t / N);
			}
			h[static_cast<std::size_t>(n)] = static_cast<float>(s / N * (0.5 - 0.5 * std::cos(2 * PI * n / (POINTS - 1))));
		}
		return h;
	}

	inline void Adjust(std::vector<std::int16_t>& e, std::uint32_t a_rate, const Filter& a_h)
	{
		const int n = static_cast<int>(e.size()), t = static_cast<int>(a_h.size());
		std::vector<float> s(e.begin(), e.end());
		if (t) {
			const std::vector<float> x = s;
			for (int i = 0; i < n; ++i) {
				float v = 0;
				const int origin = std::max(0, i + t / 2 - n + 1), until = std::min(t - 1, i + t / 2);
				for (int k = origin; k <= until; ++k) {
					v += a_h[static_cast<std::size_t>(k)] * x[static_cast<std::size_t>(i + t / 2 - k)];
				}
				s[static_cast<std::size_t>(i)] = v;
			}
		}
		// Volume of the spoken part (20 ms blocks above 10% of the strongest).
		std::vector<float> b;
		float bigger = 0;
		const int step = std::max(1, static_cast<int>(a_rate / 50));
		for (int i = 0; i + step <= n; i += step) {
			float q = 0;
			for (int k = i; k < i + step; ++k) {
				q += s[static_cast<std::size_t>(k)] * s[static_cast<std::size_t>(k)];
			}
			q /= static_cast<float>(step);
			b.push_back(q);
			bigger = std::max(bigger, q);
		}
		float sum = 0;
		int c = 0;
		for (const float q : b) {
			if (q > bigger * 0.01F) {
				sum += q;
				++c;
			}
		}
		if (!c || sum <= 0) {
			return;
		}
		float peak = 1;
		for (const float v : s) {
			peak = std::max(peak, std::abs(v));
		}
		// Only gain, limited by the peak: flattening the peaks breaks the voice.
		const float g = std::min({ 7200.0F / std::sqrt(sum / static_cast<float>(c)), 31500.0F / peak, 8.0F });
		for (int i = 0; i < n; ++i) {
			e[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(s[static_cast<std::size_t>(i)] * g);
		}
	}

	// The same adjustment with the sound arriving bit by bit. The filter gives the same result; the volume starts from the previous line
	// of this voice and goes to the right one without a step.
	class Stream
	{
	public:
		Stream(std::uint32_t a_rate, Filter a_h, float a_levelOf) :
			step(std::max<std::size_t>(1, a_rate / 50)), h(std::move(a_h)), before(a_levelOf) {}

		std::vector<std::int16_t> More(const std::int16_t* a_p, std::size_t a_n, bool a_finishAt)
		{
			x.insert(x.end(), a_p, a_p + a_n);
			const auto n = static_cast<std::ptrdiff_t>(x.size()), t = static_cast<std::ptrdiff_t>(h.size()), middle = t / 2;
			const auto beginning = s.size();
			for (auto i = static_cast<std::ptrdiff_t>(beginning); i < n && (a_finishAt || i + middle < n); ++i) {
				float v = t ? 0.0F : x[static_cast<std::size_t>(i)];
				for (auto k = std::max<std::ptrdiff_t>(0, i + middle - n + 1); k <= std::min(t - 1, i + middle); ++k) {
					v += h[static_cast<std::size_t>(k)] * x[static_cast<std::size_t>(i + middle - k)];
				}
				s.push_back(v);
				peak = std::max(peak, std::abs(v));
			}
			for (; (b.size() + 1) * step <= s.size();) {
				float q = 0;
				for (std::size_t k = b.size() * step, finishAt = k + step; k < finishAt; ++k) {
					q += s[k] * s[k];
				}
				b.push_back(q / static_cast<float>(step));
				bigger = std::max(bigger, b.back());
			}
			double sum = 0;
			int c = 0;
			for (const float q : b) {
				if (q > bigger * 0.01F && q > 100.0F) {
					sum += q;
					++c;
				}
			}
			levelOf = c ? static_cast<float>(sum / c) : 0.0F;
			// The volume of the previous line counts as a second of voice.
			const double weight = before > 0 ? 50.0 : 0.0;
			const double together = c || weight > 0 ? (sum + weight * before) / (c + weight) : 0.0;
			const float fresh = together > 0 ? std::min({ 7200.0F / static_cast<float>(std::sqrt(together)), 31500.0F / peak, 8.0F }) : 1.0F;
			gain = gain > 0 ? gain : fresh;
			std::vector<std::int16_t> r;
			r.reserve(s.size() - beginning);
			const float until = static_cast<float>(step * 3);
			for (auto i = beginning; i < s.size(); ++i) {
				const float howMuch = std::min(1.0F, static_cast<float>(i - beginning) / until);
				r.push_back(static_cast<std::int16_t>(std::clamp(s[i] * (gain + (fresh - gain) * howMuch), -32000.0F, 32000.0F)));
			}
			gain = r.empty() ? gain : gain + (fresh - gain) * std::min(1.0F, static_cast<float>(r.size()) / until);
			return r;
		}
		float LevelOf() const { return levelOf; }  // for the next line of the same voice

	private:
		std::size_t step;
		Filter h;
		std::vector<float> x, s, b;
		float before, peak{ 1 }, bigger{ 0 }, levelOf{ 0 }, gain{ 0 };
	};
}
