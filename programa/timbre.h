#pragma once
// Acerto do som de um clone: 31 ganhos em dB (escala mel, 100 a 9000 Hz) viram um filtro, e o volume fica igual em toda fala.
// Serve para vozes com caracter de aparelho, como um robo sem graves, que o clone enche de graves de gente.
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
	constexpr int BANDAS = 31, PONTOS = 511, N = 1024;
	using Filtro = std::vector<float>;

	// Vazio = arquivo que nao serve; o som passa como veio.
	inline Filtro Faz(const std::string& a_t, std::uint32_t a_taxa)
	{
		std::istringstream f(a_t);
		std::array<double, BANDAS> g{};
		for (auto& x : g) {
			if (!(f >> x) || !std::isfinite(x) || x < -60 || x > 24) {
				return {};
			}
		}
		const auto mel = [](double h) { return 2595.0 * std::log10(1.0 + h / 700.0); };
		const double a = mel(100), p = (mel(9000) - a) / (BANDAS + 1);
		std::array<double, N / 2 + 1> m{};
		for (int i = 0; i <= N / 2; ++i) {
			const double x = std::clamp((mel(i * static_cast<double>(a_taxa) / N) - a) / p - 1.0, 0.0, BANDAS - 1.0);
			const int k = std::min(static_cast<int>(x), BANDAS - 2);
			m[static_cast<std::size_t>(i)] = std::pow(10.0, (g[static_cast<std::size_t>(k)] * (1 - (x - k)) + g[static_cast<std::size_t>(k) + 1] * (x - k)) / 20.0);
		}
		Filtro h(PONTOS);
		constexpr double PI = 3.14159265358979323846;
		for (int n = 0; n < PONTOS; ++n) {
			const int t = n - PONTOS / 2;
			double s = m[0] + m[N / 2] * (t % 2 ? -1 : 1);
			for (int i = 1; i < N / 2; ++i) {
				s += 2 * m[static_cast<std::size_t>(i)] * std::cos(2 * PI * i * t / N);
			}
			h[static_cast<std::size_t>(n)] = static_cast<float>(s / N * (0.5 - 0.5 * std::cos(2 * PI * n / (PONTOS - 1))));
		}
		return h;
	}

	inline void Acerta(std::vector<std::int16_t>& e, std::uint32_t a_taxa, const Filtro& a_h)
	{
		const int n = static_cast<int>(e.size()), t = static_cast<int>(a_h.size());
		std::vector<float> s(e.begin(), e.end());
		if (t) {
			const std::vector<float> x = s;
			for (int i = 0; i < n; ++i) {
				float v = 0;
				const int de = std::max(0, i + t / 2 - n + 1), ate = std::min(t - 1, i + t / 2);
				for (int k = de; k <= ate; ++k) {
					v += a_h[static_cast<std::size_t>(k)] * x[static_cast<std::size_t>(i + t / 2 - k)];
				}
				s[static_cast<std::size_t>(i)] = v;
			}
		}
		// Volume pela parte falada (blocos de 20 ms acima de 10% do mais forte).
		std::vector<float> b;
		float maior = 0;
		const int passo = std::max(1, static_cast<int>(a_taxa / 50));
		for (int i = 0; i + passo <= n; i += passo) {
			float q = 0;
			for (int k = i; k < i + passo; ++k) {
				q += s[static_cast<std::size_t>(k)] * s[static_cast<std::size_t>(k)];
			}
			q /= static_cast<float>(passo);
			b.push_back(q);
			maior = std::max(maior, q);
		}
		float soma = 0;
		int c = 0;
		for (const float q : b) {
			if (q > maior * 0.01F) {
				soma += q;
				++c;
			}
		}
		if (!c || soma <= 0) {
			return;
		}
		float pico = 1;
		for (const float v : s) {
			pico = std::max(pico, std::abs(v));
		}
		// So ganho, limitado pelo pico: achatar os picos quebra a voz.
		const float g = std::min({ 7200.0F / std::sqrt(soma / static_cast<float>(c)), 31500.0F / pico, 8.0F });
		for (int i = 0; i < n; ++i) {
			e[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(s[static_cast<std::size_t>(i)] * g);
		}
	}
}
