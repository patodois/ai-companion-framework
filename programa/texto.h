#pragma once
// JSON minimo, limpeza da resposta e corte em frases. Sem rede e sem janela: testado em testes.cpp.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace json
{
	inline std::string Aspas(std::string_view a_t)
	{
		static constexpr char H[] = "0123456789abcdef";
		std::string r = "\"";
		for (const char ch : a_t) {
			const auto c = static_cast<unsigned char>(ch);
			if (c == '"' || c == '\\') {
				r += '\\';
				r += ch;
			} else if (c == '\n') {
				r += "\\n";
			} else if (c < 0x20) {
				r += "\\u00";
				r += H[c >> 4];
				r += H[c & 15];
			} else {
				r += ch;
			}
		}
		return r + '"';
	}

	inline void Utf8(std::string& a_s, std::uint32_t a_c)
	{
		if (a_c < 0x80) {
			a_s += static_cast<char>(a_c);
		} else if (a_c < 0x800) {
			a_s += static_cast<char>(0xC0 | (a_c >> 6));
			a_s += static_cast<char>(0x80 | (a_c & 63));
		} else if (a_c < 0x10000) {
			a_s += static_cast<char>(0xE0 | (a_c >> 12));
			a_s += static_cast<char>(0x80 | ((a_c >> 6) & 63));
			a_s += static_cast<char>(0x80 | (a_c & 63));
		} else {
			a_s += static_cast<char>(0xF0 | (a_c >> 18));
			a_s += static_cast<char>(0x80 | ((a_c >> 12) & 63));
			a_s += static_cast<char>(0x80 | ((a_c >> 6) & 63));
			a_s += static_cast<char>(0x80 | (a_c & 63));
		}
	}

	struct Valor
	{
		enum Tipo { kNada, kBool, kNumero, kTexto, kLista, kObjeto } tipo{ kNada };
		double numero{ 0 };
		std::string texto;
		std::vector<Valor> lista;
		std::map<std::string, Valor> objeto;

		const Valor& operator[](const char* a_k) const
		{
			static const Valor nada;
			const auto i = objeto.find(a_k);
			return i == objeto.end() ? nada : i->second;
		}
		const Valor& operator[](int a_i) const
		{
			static const Valor nada;
			return a_i >= 0 && static_cast<std::size_t>(a_i) < lista.size() ? lista[static_cast<std::size_t>(a_i)] : nada;
		}
	};

	class Leitor
	{
	public:
		explicit Leitor(std::string_view a_t) : t(a_t) {}
		bool Le(Valor& a_v) { return Um(a_v, 0) && (Espaco(), i == t.size()); }

	private:
		std::string_view t;
		std::size_t i{ 0 };

		void Espaco()
		{
			while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) {
				++i;
			}
		}
		bool Come(char a_c)
		{
			Espaco();
			if (i < t.size() && t[i] == a_c) {
				++i;
				return true;
			}
			return false;
		}
		bool Hexa(std::uint32_t& a_v)
		{
			if (i + 4 > t.size()) {
				return false;
			}
			a_v = 0;
			for (int k = 0; k < 4; ++k) {
				const char c = t[i++];
				const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
				if (d < 0) {
					return false;
				}
				a_v = a_v * 16 + static_cast<std::uint32_t>(d);
			}
			return true;
		}
		bool Texto(std::string& a_s)
		{
			if (!Come('"')) {
				return false;
			}
			while (i < t.size()) {
				const char c = t[i++];
				if (c == '"') {
					return true;
				}
				if (c != '\\') {
					a_s += c;
					continue;
				}
				if (i >= t.size()) {
					return false;
				}
				const char e = t[i++];
				if (e == 'u') {
					std::uint32_t a = 0, b = 0;
					if (!Hexa(a)) {
						return false;
					}
					if (a >= 0xD800 && a < 0xDC00 && t.substr(i, 2) == "\\u") {
						i += 2;
						if (!Hexa(b)) {
							return false;
						}
						a = b >= 0xDC00 && b < 0xE000 ? 0x10000 + ((a - 0xD800) << 10) + (b - 0xDC00) : 0xFFFD;
					} else if (a >= 0xD800 && a < 0xE000) {
						a = 0xFFFD;
					}
					Utf8(a_s, a);
				} else {
					a_s += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
				}
			}
			return false;
		}
		bool Um(Valor& a_v, int a_fundo)
		{
			Espaco();
			if (i >= t.size() || a_fundo > 32) {
				return false;
			}
			const char c = t[i];
			if (c == '"') {
				a_v.tipo = Valor::kTexto;
				return Texto(a_v.texto);
			}
			if (c == '{') {
				++i;
				a_v.tipo = Valor::kObjeto;
				if (Come('}')) {
					return true;
				}
				do {
					std::string k;
					if (!Texto(k) || !Come(':') || !Um(a_v.objeto[k], a_fundo + 1)) {
						return false;
					}
				} while (Come(','));
				return Come('}');
			}
			if (c == '[') {
				++i;
				a_v.tipo = Valor::kLista;
				if (Come(']')) {
					return true;
				}
				do {
					if (!Um(a_v.lista.emplace_back(), a_fundo + 1)) {
						return false;
					}
				} while (Come(','));
				return Come(']');
			}
			for (const auto* p : { "true", "false", "null" }) {
				if (t.substr(i, std::char_traits<char>::length(p)) == p) {
					i += std::char_traits<char>::length(p);
					a_v.tipo = *p == 'n' ? Valor::kNada : Valor::kBool;
					a_v.numero = *p == 't';
					return true;
				}
			}
			const auto a = i;
			while (i < t.size() && (std::string_view("+-.eE0123456789").find(t[i]) != std::string_view::npos)) {
				++i;
			}
			if (i == a) {
				return false;
			}
			a_v.tipo = Valor::kNumero;
			a_v.numero = std::strtod(std::string(t.substr(a, i - a)).c_str(), nullptr);
			return true;
		}
	};
}

// Recebe a resposta aos pedacos e devolve frases prontas para falar.
// Separa as etiquetas <nome:valor> que o modelo poe na resposta do que e para ser dito.
class Etiquetas
{
public:
	struct Parte
	{
		bool etiqueta;
		std::string texto;  // da etiqueta: "nome:valor", em minusculas
	};
	std::vector<Parte> Mais(std::string_view a_t)
	{
		std::vector<Parte> r;
		const auto diz = [&](char c) {
			if (r.empty() || r.back().etiqueta) {
				r.push_back({ false, {} });
			}
			r.back().texto += c;
		};
		for (const char c : a_t) {
			if (c == '<') {
				aberta = true;  // outra que ficou aberta e lixo: some
				dentro.clear();
			} else if (!aberta) {
				diz(c);
			} else if (c == '>') {
				aberta = false;
				if (dentro.find(':') != std::string::npos) {
					r.push_back({ true, dentro });
				}
			} else if (c == '{' || c == '}') {
				// o modelo copiou as chaves das regras: vale o que esta dentro
			} else if (dentro.size() < 60) {
				dentro += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
			} else {
				aberta = false;  // comprida demais para etiqueta: nunca e lida em voz alta
			}
		}
		return r;
	}

private:
	bool aberta{ false };
	std::string dentro;
};

class Frases
{
public:
	explicit Frases(std::size_t a_longa = 220) :
		longa(a_longa) {}
	// Um gesto no meio da fala vira uma letra invisivel no lugar exato: MARCA + numero dele. Ela anda junto com o texto ate a frase sair.
	static constexpr char MARCA = 0x0E;
	static constexpr int MARCAS = 0x20 - MARCA;
	static bool EMarca(char c) { return c >= MARCA && c < 0x20; }
	void Marca(int a_n) { cru += static_cast<char>(MARCA + a_n); }
	// As que ficaram sem frase depois delas.
	std::string Sobra() { return std::exchange(sobra, {}); }

	std::vector<std::string> Mais(std::string_view a_t)
	{
		std::copy_if(a_t.begin(), a_t.end(), std::back_inserter(cru), [](char c) { return !EMarca(c); });
		Limpa(false);
		return Corta(false);
	}
	std::vector<std::string> Fim()
	{
		Limpa(true);
		return Corta(true);
	}

private:
	std::string cru;    // ainda pode ter letra ou *gesto* pela metade
	std::string limpo;  // pronto para cortar
	std::string sobra;  // marcas a espera da proxima frase
	bool primeira{ true };
	std::size_t longa;  // o que a voz aguenta de uma vez

	static void Letra(std::string& a_s, std::uint32_t a_c, std::string_view a_original)
	{
		switch (a_c) {
		case 0x2018: case 0x2019: case 0x02BC: a_s += '\''; return;
		case 0x201C: case 0x201D: a_s += '"'; return;
		case 0x2013: case 0x2014: a_s += ", "; return;
		case 0x2026: a_s += "..."; return;
		// A pontuacao larga do chines e do japones: sem isto a frase nunca termina e a voz nao le.
		case 0x3002: a_s += ". "; return;
		case 0xFF01: a_s += "! "; return;
		case 0xFF1F: a_s += "? "; return;
		case 0xFF0C: case 0x3001: a_s += ", "; return;
		case 0xFF1A: a_s += ": "; return;
		case 0xFF1B: a_s += "; "; return;
		case 0x300C: case 0x300D: a_s += '"'; return;
		case 0x00A0: case 0x202F: case 0x3000: case '\n': case '\r': case '\t': a_s += ' '; return;
		case '#': case '`': case '_': case '~': return;
		default: break;
		}
		if (a_c < 0x20 && EMarca(static_cast<char>(a_c))) {
			a_s += static_cast<char>(a_c);
			return;
		}
		if (a_c < 0x20 || (a_c >= 0x2190 && a_c < 0x2C00) || a_c >= 0xE000) {
			return;  // desenhos e emojis: a voz nao le e a legenda nao mostra
		}
		a_s += a_original;
	}

	void Limpa(bool a_fim)
	{
		std::size_t i = 0;
		while (i < cru.size()) {
			const auto c = static_cast<unsigned char>(cru[i]);
			if (c == '*') {
				// *gesto* sai inteiro; *enfase* de uma ou duas palavras fica sem os asteriscos.
				std::size_t a = i;
				while (a < cru.size() && cru[a] == '*') {
					++a;
				}
				if (a == cru.size() && !a_fim) {
					break;
				}
				const auto f = cru.find('*', a);
				if (f == std::string::npos) {
					if (!a_fim && cru.size() - a < 200) {
						break;
					}
					i = a;
					continue;
				}
				const auto dentro = cru.substr(a, f - a);
				std::size_t espacos = 0;
				for (const char d : dentro) {
					espacos += d == ' ';
				}
				std::size_t depois = f;
				while (depois < cru.size() && cru[depois] == '*') {
					++depois;
				}
				if (espacos < 2) {
					cru.replace(i, depois - i, dentro);
				} else {
					cru.erase(i, depois - i);
				}
				continue;
			}
			const std::size_t n = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
			if (i + n > cru.size()) {
				if (!a_fim) {
					break;
				}
				i = cru.size();
				break;
			}
			std::uint32_t v = n == 1 ? c : c & (0xFF >> (n + 1));
			for (std::size_t k = 1; k < n; ++k) {
				v = (v << 6) | (static_cast<unsigned char>(cru[i + k]) & 63);
			}
			if (!(n == 1 && c >= 0x80)) {
				Letra(limpo, v, std::string_view(cru).substr(i, n));
			}
			i += n;
		}
		cru.erase(0, i);
		std::string s;
		for (const char ch : limpo) {
			// As marcas ficam sempre depois do espaco, coladas na palavra seguinte: nao atrapalham o corte nem dobram espacos.
			auto m = s.size();
			while (m > 0 && EMarca(s[m - 1])) {
				--m;
			}
			if (ch == ' ') {
				if (m > 0 && s[m - 1] != ' ') {
					s.insert(m, 1, ' ');
				}
				continue;
			}
			if (ch == ',' && m > 0 && s[m - 1] == ' ') {
				s.erase(m - 1, 1);
			}
			s += ch;
		}
		limpo = std::move(s);
	}

	static bool Abreviado(std::string_view a_t)
	{
		for (const auto* p : { "Mr.", "Mrs.", "Ms.", "Dr.", "Dra.", "Sr.", "Sra.", "Srta.", "St.", "vs.", "No.", "Sgt.", "Gen.", "Col.", "Capt.", "Lt." }) {
			const std::string_view v(p);
			if (a_t.size() >= v.size() && a_t.substr(a_t.size() - v.size()) == v && (a_t.size() == v.size() || a_t[a_t.size() - v.size() - 1] == ' ')) {
				return true;
			}
		}
		return false;
	}

	std::vector<std::string> Corta(bool a_fim)
	{
		std::vector<std::string> r;
		std::size_t a = 0, virgula = 0;
		for (std::size_t i = 0; i < limpo.size(); ++i) {
			const char c = limpo[i];
			if ((c == ',' || c == ';' || c == ':') && i + 1 < limpo.size() && limpo[i + 1] == ' ') {
				virgula = i + 1;
			}
			std::size_t corte = 0;
			if (c == '.' || c == '!' || c == '?') {
				std::size_t f = i + 1;
				while (f < limpo.size() && (limpo[f] == '"' || limpo[f] == '\'' || limpo[f] == ')')) {
					++f;
				}
				if (f < limpo.size() && limpo[f] == ' ' && f - a >= (primeira ? 12U : 24U) && !Abreviado(std::string_view(limpo).substr(a, i + 1 - a))) {
					corte = f;
				}
			}
			if (!corte && i - a >= longa && c == ' ') {
				corte = virgula > a + 24 ? virgula : i;
			}
			if (corte) {
				Guarda(r, limpo.substr(a, corte - a));
				primeira = false;  // a primeira pode ser curta: e ela que faz esperar
				a = corte;
				i = corte;
			}
		}
		limpo.erase(0, a);
		if (a_fim) {
			Guarda(r, limpo);
			limpo.clear();
		}
		return r;
	}

	void Guarda(std::vector<std::string>& a_r, std::string a_s)
	{
		a_s.insert(0, std::exchange(sobra, {}));
		while (!a_s.empty() && a_s.front() == ' ') {
			a_s.erase(0, 1);
		}
		while (!a_s.empty() && a_s.back() == ' ') {
			a_s.pop_back();
		}
		for (const char c : a_s) {
			if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 0x80) {
				a_r.push_back(std::move(a_s));
				return;
			}
		}
		std::copy_if(a_s.begin(), a_s.end(), std::back_inserter(sobra), EMarca);
	}
};

// Linhas "data: {...}" que chegam cortadas em qualquer ponto.
class Eventos
{
public:
	template <class F>
	void Mais(std::string_view a_t, F&& a_f)
	{
		b.append(a_t);
		std::size_t i = 0, f = 0;
		while ((f = b.find('\n', i)) != std::string::npos) {
			auto l = std::string_view(b).substr(i, f - i);
			if (!l.empty() && l.back() == '\r') {
				l.remove_suffix(1);
			}
			if (l.substr(0, 5) == "data:") {
				l.remove_prefix(5);
				while (!l.empty() && l.front() == ' ') {
					l.remove_prefix(1);
				}
				a_f(l);
			}
			i = f + 1;
		}
		b.erase(0, i);
	}

private:
	std::string b;
};
