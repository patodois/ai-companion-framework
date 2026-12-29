#pragma once
// What both sides of the link use: files, WAV and names. No Windows and no game here.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace util
{
	inline std::optional<std::string> Read(const std::filesystem::path& a_p)
	{
		std::ifstream f(a_p, std::ios::binary);
		if (!f) {
			return std::nullopt;
		}
		return std::string(std::istreambuf_iterator<char>(f), {});
	}

	struct Wav
	{
		std::uint32_t rate{ 0 };
		std::vector<std::int16_t> samples;
		float SecondsOf() const { return rate ? static_cast<float>(samples.size()) / static_cast<float>(rate) : 0.0F; }
	};

	// Only 16-bit PCM, one channel: what any game can play.
	inline std::optional<Wav> ReadWav(const std::string& a_b)
	{
		const auto u32 = [&](std::size_t i) { std::uint32_t v; std::memcpy(&v, a_b.data() + i, 4); return v; };
		const auto u16 = [&](std::size_t i) { std::uint16_t v; std::memcpy(&v, a_b.data() + i, 2); return v; };
		if (a_b.size() < 12 || a_b.compare(0, 4, "RIFF") != 0 || a_b.compare(8, 4, "WAVE") != 0) {
			return std::nullopt;
		}
		Wav w;
		bool formatOf = false;
		for (std::size_t i = 12; i + 8 <= a_b.size();) {
			const std::size_t n = u32(i + 4);
			const std::size_t d = i + 8;
			if (a_b.compare(i, 4, "fmt ") == 0) {
				if (n < 16 || d + 16 > a_b.size() || u16(d) != 1 || u16(d + 2) != 1 || u16(d + 14) != 16) {
					return std::nullopt;
				}
				w.rate = u32(d + 4);
				formatOf = w.rate >= 8000 && w.rate <= 48000;
			} else if (a_b.compare(i, 4, "data") == 0) {
				if (!formatOf) {
					return std::nullopt;
				}
				const std::size_t c = (std::min)(n, a_b.size() - d) / 2;
				w.samples.resize(c);
				std::memcpy(w.samples.data(), a_b.data() + d, c * 2);
				return c ? std::optional(std::move(w)) : std::nullopt;
			}
			i = d + n + (n & 1);
		}
		return std::nullopt;
	}

	inline std::string MakeWav(const Wav& a_w)
	{
		std::string b(44, '\0');
		const auto p32 = [&](std::size_t i, std::uint32_t v) { std::memcpy(b.data() + i, &v, 4); };
		const auto p16 = [&](std::size_t i, std::uint16_t v) { std::memcpy(b.data() + i, &v, 2); };
		const auto n = static_cast<std::uint32_t>(a_w.samples.size() * 2);
		std::memcpy(b.data(), "RIFF", 4);
		p32(4, 36 + n);
		std::memcpy(b.data() + 8, "WAVEfmt ", 8);
		p32(16, 16);
		p16(20, 1);
		p16(22, 1);
		p32(24, a_w.rate);
		p32(28, a_w.rate * 2);
		p16(32, 2);
		p16(34, 16);
		std::memcpy(b.data() + 36, "data", 4);
		p32(40, n);
		b.append(reinterpret_cast<const char*>(a_w.samples.data()), n);
		return b;
	}

	inline bool SaveWav(const std::filesystem::path& a_p, const Wav& a_w)
	{
		const auto b = MakeWav(a_w);
		std::ofstream f(a_p, std::ios::binary | std::ios::trunc);
		f.write(b.data(), static_cast<std::streamsize>(b.size()));
		f.close();
		return !f.fail();
	}

	// Names that become a folder or a file: only lowercase letters, numbers, - and _.
	inline bool ValidName(std::string_view a_t)
	{
		return !a_t.empty() && a_t.size() <= 64 && std::all_of(a_t.begin(), a_t.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
	}

	// The id of a character.
	inline bool ValidId(std::string_view a_t) { return a_t.size() <= 40 && ValidName(a_t); }
}
