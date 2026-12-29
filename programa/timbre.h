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

	// O mesmo acerto com o som chegando aos pedacos. O filtro da o mesmo resultado; o volume comeca pelo da fala anterior
	// desta voz e vai ate o certo sem degrau.
	class Corrente
	{
	public:
		Corrente(std::uint32_t a_taxa, Filtro a_h, float a_nivel) :
			passo(std::max<std::size_t>(1, a_taxa / 50)), h(std::move(a_h)), antes(a_nivel) {}

		std::vector<std::int16_t> Mais(const std::int16_t* a_p, std::size_t a_n, bool a_fim)
		{
			x.insert(x.end(), a_p, a_p + a_n);
			const auto n = static_cast<std::ptrdiff_t>(x.size()), t = static_cast<std::ptrdiff_t>(h.size()), meio = t / 2;
			const auto comeco = s.size();
			for (auto i = static_cast<std::ptrdiff_t>(comeco); i < n && (a_fim || i + meio < n); ++i) {
				float v = t ? 0.0F : x[static_cast<std::size_t>(i)];
				for (auto k = std::max<std::ptrdiff_t>(0, i + meio - n + 1); k <= std::min(t - 1, i + meio); ++k) {
					v += h[static_cast<std::size_t>(k)] * x[static_cast<std::size_t>(i + meio - k)];
				}
				s.push_back(v);
				pico = std::max(pico, std::abs(v));
			}
			for (; (b.size() + 1) * passo <= s.size();) {
				float q = 0;
				for (std::size_t k = b.size() * passo, fim = k + passo; k < fim; ++k) {
					q += s[k] * s[k];
				}
				b.push_back(q / static_cast<float>(passo));
				maior = std::max(maior, b.back());
			}
			double soma = 0;
			int c = 0;
			for (const float q : b) {
				if (q > maior * 0.01F && q > 100.0F) {
					soma += q;
					++c;
				}
			}
			nivel = c ? static_cast<float>(soma / c) : 0.0F;
			// O volume da fala anterior conta como um segundo de voz.
			const double peso = antes > 0 ? 50.0 : 0.0;
			const double junto = c || peso > 0 ? (soma + peso * antes) / (c + peso) : 0.0;
			const float novo = junto > 0 ? std::min({ 7200.0F / static_cast<float>(std::sqrt(junto)), 31500.0F / pico, 8.0F }) : 1.0F;
			ganho = ganho > 0 ? ganho : novo;
			std::vector<std::int16_t> r;
			r.reserve(s.size() - comeco);
			const float ate = static_cast<float>(passo * 3);
			for (auto i = comeco; i < s.size(); ++i) {
				const float quanto = std::min(1.0F, static_cast<float>(i - comeco) / ate);
				r.push_back(static_cast<std::int16_t>(std::clamp(s[i] * (ganho + (novo - ganho) * quanto), -32000.0F, 32000.0F)));
			}
			ganho = r.empty() ? ganho : ganho + (novo - ganho) * std::min(1.0F, static_cast<float>(r.size()) / ate);
			return r;
		}
		float Nivel() const { return nivel; }  // para a proxima fala da mesma voz

	private:
		std::size_t passo;
		Filtro h;
		std::vector<float> x, s, b;
		float antes, pico{ 1 }, maior{ 0 }, nivel{ 0 }, ganho{ 0 };
	};
}
