#undef NDEBUG
#include <cassert>
#include "lingua.h"
#define NOMINMAX
#include <Windows.h>
#include "ditado.h"
#include "chatgpt.h"
#include "contexto.h"
#include "custo.h"
#include "formato.h"
#include <fstream>
#include "memoria.h"
#include "texto.h"
#include "timbre.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#define OK(x) do { if (!(x)) { std::printf("FALHOU linha %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
static std::vector<std::string> Tudo(const std::string& t, std::size_t passo)
{
	Frases f; std::vector<std::string> r;
	for (std::size_t i = 0; i < t.size(); i += passo) for (auto& s : f.Mais(t.substr(i, passo))) r.push_back(s);
	for (auto& s : f.Fim()) r.push_back(s);
	return r;
}
int main()
{
	{
		using lingua::Qual;
		assert(Qual(L"Kill Walter.", L"") == L"en" && Qual(L"Follow me.", L"pt") == L"en" && Qual(L"no", L"pt") == L"pt" && Qual(L"no", L"") == L"en" && Qual(L"ok", L"") == L"en" && Qual(L"ok", L"fr") == L"fr" && Qual(L"", L"de") == L"de");
		assert(Qual(L"Vamos.", L"") == L"pt" && Qual(L"Vamos.", L"es") == L"es" && Qual(L"Warte hier.", L"") == L"de" && Qual(L"Seguimi.", L"en") == L"it" && Qual(L"Czekaj tutaj.", L"") == L"pl" && Qual(L"Attends ici.", L"") == L"fr");
		assert(Qual(L"\u0416\u0434\u0438.", L"en") == L"ru" && Qual(L"\u3053\u3053\u3067\u5F85\u3063\u3066", L"en") == L"ja" && Qual(L"\u5728\u8FD9\u91CC\u7B49\u7740", L"") == L"zh" && Qual(L"\uAE30\uB2E4\uB824", L"") == L"ko");
		Frases f;  // chines e japones: a pontuacao larga termina a frase
		auto r = f.Mais("\xE5\x9C\xA8\xE8\xBF\x99\xE9\x87\x8C\xE7\xAD\x89\xE7\x9D\x80\xE3\x80\x82\xE6\x88\x91\xEF\xBC\x9F");
		for (auto& x : f.Fim()) r.push_back(x);
		assert(r.size() == 2 && r[0].ends_with(".") && r[1].ends_with("?"));
	}
	{
		const std::string n = "Hadsworth\nLantern Hills\nWalter Garvin\nBandit\nTessa\n";
		OK(ditado::Nomes("Badsworth, wait here.", n) == "Hadsworth, wait here." && ditado::Nomes("Is that hads worth?", n) == "Is that Hadsworth?");
		const std::string m = "Warder\nWardens\nLantern Hills\nWarder = warded, war dear\nTimber Wolf = x\r\n";
		OK(ditado::Nomes("He warded the door, war dear.", m) == "He warded the door, war dear." && ditado::Nomes("The wardenz ran", m) == "The Wardens ran" && ditado::Nomes("a wardar", m) == "a Warder");
		OK(ditado::Nomes("Hadsworth's and Badsworths, two bandits.", n) == "Hadsworth's and Hadsworths, two Bandits.");
		OK(ditado::ListaDeNomes(m, 9) == "Warder, Wardens, Lantern Hills, Timber Wolf" && ditado::ListaDeNomes(m, 1) == "Warder" && ditado::ListaDeNomes("", 9).empty());
		{
			const std::string q = "Hadsworth, Tessa/Tesser/Tess her, Old Tom";
			OK(ditado::Chamou("Hadsworth, wait here.", q) == "Hadsworth, wait here." && ditado::Chamou("Wait for old Tom!", q) == "Wait for old Tom!");
			OK(ditado::Chamou("Hey, tesser, look.", q) == "Hey, Tessa, look." && ditado::Chamou("Ask Tess her, now", q) == "Ask Tessa, now" && ditado::Chamou("It is Hadsworth's hat", q) == "It is Hadsworth's hat");
			OK(ditado::Chamou("Wait here, Tom.", q).empty() && ditado::Chamou("", q).empty() && ditado::Chamou("Hadsworth", "").empty());
			// Silencio, frase, silencio, frase, um estalo; ouvido tapado no fim.
			std::vector<std::int16_t> som;
			const auto poe = [&](double a_s, int a_alto) { for (int i = 0; i < static_cast<int>(a_s * ditado::TAXA); ++i) som.push_back(static_cast<std::int16_t>(a_alto * std::sin(i * 0.12) + (i * 7919 % 41) - 20)); };
			poe(4, 0); poe(1.2, 6000); poe(2, 0); poe(0.7, 5000); poe(1.5, 0); poe(0.06, 9000); poe(2, 0); poe(1, 6000); poe(2, 0);
			ditado::Vela v(ditado::Escuta{ 1.0F, 8.0F, 30.0F, 5.0F });
			std::vector<double> foi; std::size_t cheio = 0; int alto = 0;
			for (std::size_t i = 0; i + 1600 <= som.size(); i += 1600) {
				const auto f = v.Ouve(som.data() + i, 1600, i > 16000 * 11);
				if (!f.empty()) foi.push_back(static_cast<double>(f.size()) / ditado::TAXA);
				cheio = std::max(cheio, v.Guardado()); alto = std::max(alto, v.Nivel());
			}
			OK(foi.size() == 2 && foi[0] > 1.3 && foi[0] < 2.1 && foi[1] > 0.8 && foi[1] < 1.6 && alto > 20 && v.Nivel() == 0 && v.Guardado() < 16000 && cheio < 16000 * 4);
		}
		OK(ditado::Curto("Brazilian Portuguese") == "pt" && ditado::Curto("").empty());
		{
			// fala de mentira: um tom de 150 Hz que treme, com barulho de fundo por baixo
			const auto prova = [](float a_antes, float a_fala, float a_depois, int a_voz, int a_ruido, const ditado::Escuta& a_e, float a_buraco = 0) {
				ditado::Voz v(a_e.sensivel);
				std::vector<std::int16_t> s;
				unsigned r = 1;
				const int total = static_cast<int>((a_antes + a_fala + a_depois) * 50);
				for (int i = 0; i < total; ++i) {
					const float t = static_cast<float>(i) / 50 - a_antes;
					const bool fala = t >= 0 && t < a_fala && !(a_buraco > 0 && t > a_fala / 2 && t < a_fala / 2 + a_buraco);
					for (std::size_t k = 0; k < ditado::PASSO; ++k) {
						r = r * 1103515245 + 12345;
						s.push_back(static_cast<std::int16_t>((static_cast<int>(r >> 16) % (a_ruido * 2 + 1)) - a_ruido + (fala ? std::lround(a_voz * std::sin(static_cast<double>(s.size()) * 0.0589)) : 0)));
					}
					v.Ouve(s.data() + s.size() - ditado::PASSO, ditado::PASSO);
					if (ditado::Chega(v, a_e)) {
						return std::pair{ static_cast<float>(i + 1) / 50 - a_antes - a_fala, static_cast<float>(v.Corta(s).size()) / ditado::TAXA };
					}
				}
				return std::pair{ 99.0F, static_cast<float>(v.Corta(s).size()) / ditado::TAXA };
			};
			ditado::Escuta e{ 1.5F, 6, 30, 5 };
			auto x = prova(1, 3, 5, 3000, 40, e);
			std::printf("silencio: %.2f s, sobra %.2f s\n", x.first, x.second);
			OK(std::abs(x.first - 1.5F) < 0.1F && x.second > 3 && x.second < 4.6F);  // para 1,5 s depois da ultima palavra
			x = prova(1, 3, 5, 3000, 40, e, 1.0F);
			OK(std::abs(x.first - 1.5F) < 0.1F);  // uma pausa menor que o silencio pedido nao corta
			x = prova(1, 4, 5, 3000, 40, e, 1.8F);
			OK(x.first < 0);  // uma maior corta
			x = prova(1, 3, 5, 3000, 600, e);
			OK(std::abs(x.first - 1.5F) < 0.15F);  // com barulho constante alto
			x = prova(0, 0, 9, 0, 600, e);
			OK(std::abs(x.first - 6) < 0.1F);  // ninguem falou: desiste, mesmo com barulho
			e.silencio = 0;
			OK(prova(1, 3, 9, 3000, 40, e).first == 99.0F);  // desligado: so para quando mandarem
			e.silencio = 0.5F;
			OK(std::abs(prova(0, 2, 5, 3000, 40, e).first - 0.5F) < 0.1F);  // ja comecou falando
		}
		OK(ditado::Nomes("Hards worth what do you think", n) == "Hadsworth what do you think");
		OK(ditado::Nomes("tell me Hadsworth", n) == "tell me Hadsworth" && ditado::Nomes("Attack the bandit", n) == "Attack the Bandit");
		OK(ditado::Nomes("is it worth a card", n) == "is it worth a card" && ditado::Nomes("a paper on the car", n) == "a paper on the car" && ditado::Nomes("", n).empty() && ditado::Nomes("wait here", "") == "wait here");
	}
	json::Valor v;
	const std::string j1 = R"({"choices":[{"delta":{"content":"Ol\u00e1 \ud83d\ude00 \"sir\"\n"}}],"n":-1.5e2,"x":null,"b":true})";
	OK(json::Leitor(j1).Le(v));
	OK(v["choices"][0]["delta"]["content"].texto == "Ol\xC3\xA1 \xF0\x9F\x98\x80 \"sir\"\n" && v["n"].numero == -150 && v["b"].numero == 1 && v["nada"][3]["x"].texto.empty());
	for (const auto* r : { "", "{", "{\"a\"", "[1,]", "{\"a\":1}x", "\"\\u12\"", "\"abc" }) { json::Valor z; OK(!json::Leitor(r).Le(z)); }
	{ json::Valor z; OK(!json::Leitor(std::string(5000, '[')).Le(z)); }
	{ json::Valor z; OK(json::Leitor(json::Aspas("a\"\\\n\x01 \xC3\xA9")).Le(z) && z.texto == "a\"\\\n\x01 \xC3\xA9"); }
	const std::string t = "Ah, there you are, sir! I spoke to Mr. Barker today. *whirs and spins his arms around* It was \xE2\x80\x9Creally\xE2\x80\x9D *quite* dreadful\xE2\x80\x94truly \xF0\x9F\x98\x80 awful\xE2\x80\xA6 Shall we go? Yes.";
	const auto a = Tudo(t, 1);
	for (std::size_t p = 2; p < 40; ++p) OK(Tudo(t, p) == a);  // o corte da rede nao muda nada
	for (auto& s : a) std::printf("[%s]\n", s.c_str());
	OK(a.size() == 4 && a[0] == "Ah, there you are, sir!" && a[1] == "I spoke to Mr. Barker today.");
	std::string junto; for (auto& s : a) junto += s + " ";
	OK(junto.find('*') == std::string::npos && junto.find("whirs") == std::string::npos && junto.find("quite") != std::string::npos && junto.find("Mr. Barker today.") != std::string::npos);
	const auto longa = Tudo(std::string(40, 'a') + ", " + [] { std::string s; for (int i = 0; i < 90; ++i) s += "word "; return s; }(), 7);
	for (auto& s : longa) OK(s.size() <= 260);
	OK(longa.size() >= 2 && Tudo("...", 1).empty() && Tudo("*bows deeply to you*", 3).empty() && Tudo("a * b", 1).size() == 1);
	{
		// Gestos no meio da fala: a mesma resposta em pedacos de qualquer tamanho da as mesmas frases, limpas, com cada marca no lugar.
		const std::string r = "<look:player>Quite right, sir.<emote:scan high> I would not go near <look:2>that one, <face:sad>truly! Good <look:1>. <emote:yes>";
		std::vector<std::string> base; std::string bs;
		for (std::size_t p = 1; p < 40; ++p) {
			Etiquetas k; Frases f; std::vector<std::string> v; int m = 0;
			const auto poe = [&](std::vector<std::string> x) { for (auto& y : x) v.push_back(y); };
			for (std::size_t i = 0; i < r.size(); i += p) for (auto& x : k.Mais(r.substr(i, p))) { if (x.etiqueta) f.Marca(m++); else poe(f.Mais(x.texto)); }
			poe(f.Fim());
			const auto so = f.Sobra();
			if (p == 1) { base = v; bs = so; }
			OK(m == 6 && v == base && so == bs);
		}
		OK(base.size() == 3 && base[0] == "\x0EQuite right, sir." && base[1] == "\x0FI would not go near \x10that one, \x11truly!" && base[2] == "Good \x12. \x13" && bs.empty());
		OK(Tudo("Plain \x0E words here, sir. And more of them.", 3) == Tudo("Plain words here, sir. And more of them.", 3));  // o modelo nao pode escrever uma marca
	}
	int n = 0; Eventos e; std::string ult;
	const std::string sse = ": keep-alive\r\n\r\ndata: {\"a\":1}\r\n\r\ndata: [DONE]\n\n";
	for (const char c : sse) e.Mais(std::string(1, c), [&](std::string_view l) { ++n; ult = l; });
	OK(n == 2 && ult == "[DONE]");
	{
		const std::string r = "<Voice:Worried><do:{attack 3}>Oh my, sir! <voice:calm>Two < three, <b>they</b> say. <do:follow";
		std::string base;
		for (std::size_t p = 1; p < 30; ++p) {
			Etiquetas k; std::string d, q;
			for (std::size_t i = 0; i < r.size(); i += p) for (auto& x : k.Mais(r.substr(i, p))) (x.etiqueta ? q : d) += x.texto + (x.etiqueta ? "|" : "");
			OK(q == "voice:worried|do:attack 3|voice:calm|");
			OK(d.find('<') == std::string::npos && d.find("attack") == std::string::npos && d.find("follow") == std::string::npos && d.starts_with("Oh my, sir! "));
			OK(base.empty() || d == base); base = d;
		}
	}
	{
		std::string plano; for (int i = 0; i < 31; ++i) plano += "0 ";
		std::string grave = "-30 -30 -30 "; for (int i = 3; i < 31; ++i) grave += "0 ";
		for (const int hz : { 24000, 44100 }) {
			const auto t = static_cast<std::uint32_t>(hz);
			const auto nivel = [&](const timbre::Filtro& f, double q) { double a = 0, b = 0; for (std::size_t i = 0; i < f.size(); ++i) { a += f[i] * std::cos(6.283185307 * q * i / hz); b += f[i] * std::sin(6.283185307 * q * i / hz); } return 20 * std::log10(std::sqrt(a * a + b * b)); };
			const auto p = timbre::Faz(plano, t), g = timbre::Faz(grave, t);
			OK(p.size() == 511 && std::abs(nivel(p, 150)) < 0.1 && std::abs(nivel(p, 3000)) < 0.1);
			OK(nivel(g, 150) < -24 && std::abs(nivel(g, 1500)) < 0.5);
			OK(timbre::Faz("1 2 3", t).empty() && timbre::Faz("", t).empty() && timbre::Faz("nan " + plano, t).empty() && timbre::Faz("99 " + plano, t).empty());
			for (const double forca : { 300.0, 9000.0 }) {
				std::vector<std::int16_t> x(t);
				for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<std::int16_t>(forca * std::sin(6.283185307 * 500 * static_cast<double>(i) / hz));
				timbre::Acerta(x, t, p);
				double q = 0; int m = 0; for (const auto v : x) { q += double(v) * v; m = std::max(m, std::abs(int(v))); }
				q = std::sqrt(q / hz); OK(m <= 31600 && x.size() == t && (forca < 1000 ? q > 1500 && q < 1800 : q > 7000 && q < 7400));
			}
			{ std::vector<std::int16_t> x(t, 200); for (std::size_t i = 0; i < x.size(); i += 2) x[i] = -200; for (std::size_t i = 300; i < x.size(); i += 3000) x[i] = 30000;
				timbre::Acerta(x, t, {});
				int m = 0; for (const auto v : x) m = std::max(m, std::abs(int(v))); OK(m > 31000 && m <= 31600 && std::abs(x[300] + 150 * x[1000]) < 200); }
			{	// aos pedacos: o mesmo som que inteiro, de qualquer tamanho que o pedaco venha
				std::vector<std::int16_t> x(t * 3);
				for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<std::int16_t>((i / (t / 4) % 3 ? 5000.0 : 20.0) * std::sin(6.283185307 * 300 * static_cast<double>(i) / hz) + (i % 977 ? 0 : 900));
				auto certo = x; timbre::Acerta(certo, t, g);
				for (const std::size_t n : { std::size_t(777), std::size_t(t / 2), x.size() }) {
					timbre::Corrente c(t, g, 0); std::vector<std::int16_t> y;
					for (std::size_t i = 0; i < x.size(); i += n) { const auto m = std::min(n, x.size() - i); const auto z = c.Mais(x.data() + i, m, i + m == x.size()); y.insert(y.end(), z.begin(), z.end()); }
					int pior = 0; for (std::size_t i = x.size() * 2 / 3; i < x.size(); ++i) pior = std::max(pior, std::abs(int(y[i]) - certo[i]));
					OK(y.size() == x.size() && pior < 700);
					int salto = 0; for (std::size_t i = 1; i < y.size(); ++i) salto = std::max(salto, std::abs(int(y[i]) - y[i - 1]) - std::abs(int(certo[i]) - certo[i - 1])); OK(salto < 1500);
					OK(c.Nivel() > 0); timbre::Corrente d(t, g, c.Nivel()); const auto q = d.Mais(x.data(), t, false); OK(q.size() + 255 == t);
				}
				timbre::Corrente c(t, {}, 0); OK(c.Mais(nullptr, 0, true).empty()); const std::vector<std::int16_t> m(t, 0); OK(c.Mais(m.data(), t, true) == m && c.Nivel() == 0);
			}
			std::vector<std::int16_t> vazio, mudo(4800, 0); timbre::Acerta(vazio, t, p); timbre::Acerta(mudo, t, p); OK(vazio.empty() && mudo == std::vector<std::int16_t>(4800, 0));
		}
	}
	{
		using namespace memoria;
		const auto troca = [](std::uint32_t id, std::uint32_t antes, std::string p, std::string c) { Item i; i.id = id; i.antes = antes; i.quando = "Day 3, 10:0" + std::to_string(id % 10) + ", Milford"; i.jogador = p; i.companheiro = c; return i; };
		std::string arq = CABECALHO;
		std::vector<Item> t;
		for (std::uint32_t i = 1; i <= 10; ++i) { t.push_back(troca(i, i - 1, "fala " + std::to_string(i), "<voice:calm> resposta " + std::to_string(i))); arq += Escreve(t.back()); }
		Item n; n.id = 11; n.antes = 10; n.ate = 6; n.fatos = { "The player is Maria." }; n.momentos = { "Day 3, Milford: they met." }; t.push_back(n); arq += Escreve(n);
		t.push_back(troca(12, 11, "nova [9 < 8]", "<do:follow> ok")); arq += Escreve(t.back());
		t.push_back(troca(13, 4, "outro caminho", "certo")); arq += Escreve(t.back());  // carregou um save antigo e seguiu dali
		for (const bool crlf : { false, true }) {  // como o mod escreve, e como o Bloco de Notas devolve
			std::string a = crlf ? "\xEF\xBB\xBF" : ""; for (const char c : arq) { if (c == '\n' && crlf) a += '\r'; a += c; }
			const auto l = Le(a); OK(l.size() == 13 && l[11].jogador == "nova [9 < 8]" && l[11].companheiro == "<do:follow> ok" && l[10].ate == 6 && l[0].quando == "Day 3, 10:01, Milford");
			const auto s = Ate(l, 12); OK(s.fatos.size() == 1 && s.momentos.size() == 1 && s.trocas.size() == 5 && s.trocas[0].id == 7 && s.trocas[4].id == 12);
			const auto v = Ate(l, 8); OK(v.fatos.empty() && v.trocas.size() == 8);           // save de antes das notas: palavra por palavra
			const auto o = Ate(l, 13); OK(o.trocas.size() == 5 && o.trocas[3].id == 4 && o.trocas[4].id == 13);
			OK(Ate(l, 0).trocas.empty() && Ate({}, 9).trocas.empty() && Proximo(l, 0) == 14 && Proximo(l, 40) == 41 && Proximo({}, 0) == 1);
		}
		{ auto f = t; f.erase(f.begin() + 7); OK(Ate(f, 12).trocas.size() == 4); }                 // a pessoa apagou o item 8
		OK(Le("lixo\n[x < 1] a\n[5 < 9] b\n[3 < 3] c\n[4 < 1\nPlayer: x\n").empty());
		OK(Fora(40, 40) == 0 && Fora(41, 40) == 16 && Fora(56, 40) == 16 && Fora(57, 40) == 32 && Fora(0, 40) == 0);
		OK(UmaLinha("a\r\n b\t c  ") == "a b c" && UmaLinha("caf\xC3\xA9s", 4) == "caf" && UmaLinha("caf\xC3\xA9s", 5) == "caf");
		{
			Item o; o.id = 1; o.quando = "Day 1"; o.jogador = "oi"; o.companheiro = "<voice:calm> ola"; o.ouvido = { "(Day 1, 09:00, Milford)", "Walter Garvin: They took the museum." };
			const auto l = Le(Escreve(o)); OK(l.size() == 1 && l[0].ouvido == o.ouvido && l[0].jogador == "oi" && l[0].companheiro == o.companheiro);
			const auto s2 = Ate(l, 1); OK(Conversa(s2, 1).find("Heard nearby, Walter Garvin: They took the museum.\n(Day 1)\nPlayer: oi") != std::string::npos);
			OK(Provado(s2, 1, "they took the museum") && Ouvido({}).empty() && Ouvido(o.ouvido).starts_with("[Heard]\n(Day 1"));
		}
		OK(SemSinais("[Situation: x]\n<do:attack 1> {a}") == "(Situation: x) (do:attack 1) (a)");
		OK(SemEtiquetas("<voice:calm> Oh, <b>sir</b> <do") == "Oh, sir");
		// aplicar: so entra o que tem prova, e so sai o que o limite deixa
		Sabe s; s.trocas = { troca(1, 0, "They took my son Tommy from the cellar.", "How dreadful, mum."), troca(2, 1, "I don't trust the Council.", "Nor do I.") };
		OK(Aplica(s, 2, "+ The player's son Tommy was taken. || they took my SON, Tommy\n+ The player owns a boat. || I own a boat\n+ No proof here at all.\n= The player told of the kidnapping. || How dreadful, mum\nlixo\n"));
		OK(s.fatos == std::vector<std::string>{ "The player's son Tommy was taken." } && s.momentos == std::vector<std::string>{ "Day 3, 10:01, Milford: The player told of the kidnapping." });
		OK(TemData("October 26, 1893: a") && TemData("Day 4, Milford") && !TemData("May they rest") && !TemData("May "));
		OK(Aplica(s, 2, "+ the player's son tommy was taken || they took my son\n= October 26, 1893, Milford: x y z. || I don't trust the Council") && s.fatos.size() == 1 && s.momentos.size() == 2);
		OK(Aplica(s, 2, "none") && !Aplica(s, 2, "") && !Aplica(s, 2, "Sure! Here are the notes.") && !Aplica(s, 1, "+ The player distrusts the Council. || I don't trust the Council"));
		OK(Aplica(s, 2, "- 1") && s.fatos.size() == 1);                                               // com poucos, apagar sozinho nao vale
		OK(Aplica(s, 2, "- 1\n+ Tommy was taken from Cellar 9. || Tommy from the cellar") && s.fatos.size() == 1 && s.fatos[0].starts_with("Tommy was"));  // trocar vale
		s.fatos.clear(); for (int i = 0; i < 20; ++i) s.fatos.push_back("fato " + std::to_string(i));
		std::string tudo; for (int i = 1; i <= 20; ++i) tudo += "- " + std::to_string(i) + "\n";
		OK(Aplica(s, 2, tudo) && s.fatos.size() == 10 && Aplica(s, 2, tudo) && s.fatos.size() == 6 && Aplica(s, 2, tudo) && s.fatos.size() == 6);
		OK(Aplica(s, 2, "- 1 because it is old\n- 99\nnone") && s.fatos.size() == 6);
		s.momentos.assign(MAX_MOMENTOS, "m"); OK(Conversa(s, 2).find("starting with ~") != std::string::npos);
		OK(Aplica(s, 2, "~ all of it joined\n= new one. || I don't trust the Council") && s.momentos.size() == MAX_MOMENTOS - JUNTA + 2 && s.momentos[0] == "all of it joined");
		{
			Sabe r; r.trocas = { troca(1, 0, "They took my son Tommy from the cellar.", "How dreadful, mum.") };
			OK(Aplica(r, 1, "@ The player is a lawyer.\n") == false && r.sobre.empty());  // sem fato com prova, nao ha retrato
			OK(Aplica(r, 1, "+ The player's son Tommy was taken. || they took my son Tommy\n@ A parent looking <x>for</x> Tommy [Situation: y]. || z") && r.sobre == "A parent looking for Tommy (Situation: y).");
			Item n; n.id = 2; n.antes = 1; n.ate = 1; n.sobre = r.sobre; n.fatos = r.fatos;
			const auto v = Ate(Le(Escreve(n)), 2); OK(v.sobre == r.sobre && v.fatos == r.fatos);
			OK(Bloco(r, true).find("as far as you know: A parent") != std::string::npos && Bloco(r).find("A parent") == std::string::npos && Bloco({}, true).find("nothing yet") != std::string::npos && Conversa(r, 1).find("A parent") == std::string::npos);
		}
		OK(Bloco({}).empty() && Bloco(s).find("- fato") != std::string::npos && Conversa(s, 2).find("Tommy from the cellar") != std::string::npos);
	}
	{
		using namespace custo;
		// Segunda a sexta, 01-04 e 06-10 UTC; o fim de cada faixa ja esta fora.
		OK(!Pico(1, 0) && Pico(1, 1) && Pico(5, 3) && !Pico(3, 4) && !Pico(3, 5) && Pico(3, 6) && Pico(3, 9) && !Pico(3, 10) && !Pico(3, 23));
		OK(!Pico(0, 2) && !Pico(6, 7));
		const Uso u{ 3000000, 2000000, 1000000 };
		OK(Preco("api.deepseek.com", "deepseek-flash", false, u, false) == "0.75600000" && Preco("api.deepseek.com", "deepseek-flash", false, u, true) == "1.51200000");
		OK(Preco("api.deepseek.com", "deepseek-v4-pro", false, u, false).empty() && Preco("openrouter.ai", "deepseek-flash", false, u, false).empty());  // sem preco conhecido: vazio, nunca um chute
		OK(Preco("api.deepseek.com", "deepseek-flash", false, {}, false).empty() && Preco("127.0.0.1", "x", true, {}, false) == "0.00000000");
		OK(Campo("a,b\"c\nd") == "a b c d");
		OK(std::count(CABECALHO, CABECALHO + std::strlen(CABECALHO), ',') == 14);
	}
	{
		using contexto::Le;
		const std::string o = R"({"models":[{"name":"gemma4:latest","model":"gemma4:latest","context_length":4096},{"name":"b","context_length":32768}]})";
		OK(Le(o, "gemma4") == 4096 && Le(o, "b") == 32768 && Le(o, "c") == 0 && Le(o, "") == 4096);
		const std::string s = R"({"models":[{"key":"g/x","max_context_length":131072,"loaded_instances":[{"id":"g/x:2","config":{"context_length":8192}}]},{"key":"y","loaded_instances":[]}]})";
		OK(Le(s, "g/x") == 8192 && Le(s, "g/x:2") == 8192 && Le(s, "y") == 0 && Le(s, "") == 8192);
		OK(Le(R"({"default_generation_settings":{"n_ctx":1024}})", "z") == 1024 && Le(R"({"models":[]})", "") == 0 && Le("Not Found", "") == 0 && Le(R"({"models":[{"name":"b","context_length":-5}]})", "b") == 0);
	}
	{
		using namespace formato;
		OK(De(L"/v1/messages") == kAnthropic && De(L"/v1/responses/") == kRespostas && De(L"/v1/chat/completions?x=/messages") == kComum);
		const std::string conversa = R"({"role":"system","content":"Rules \"a\"\nb"},{"role":"user","content":"Hi"},{"role":"assistant","content":"<voice:calm>Hello."},{"role":"user","content":""},{"role":"user","content":"Go"})";
		{ const std::string certo = R"({"model":"claude-haiku-5-5","thinking":{"type":"disabled"},"output_config":{"effort":"low"},"stream":true,"max_tokens":160,"system":[{"type":"text","text":"Rules \"a\"\nb","cache_control":{"type":"ephemeral"}}],"messages":[{"role":"user","content":[{"type":"text","text":"Hi"}]},{"role":"assistant","content":[{"type":"text","text":"<voice:calm>Hello.","cache_control":{"type":"ephemeral"}}]},{"role":"user","content":[{"type":"text","text":"Go"}]}]})"; OK(Corpo(kAnthropic, "claude-haiku-5-5", conversa, 160, false) == certo); }
		const auto opus = Corpo(kAnthropic, "claude-opus-5-6", conversa, 160, false);
		OK(Tem(opus, R"("max_tokens":4160,"fallbacks":"default")") && !Tem(opus, "thinking") && !Tem(Corpo(kAnthropic, "claude-haiku-4-5", conversa, 160, false), "effort"));
		{ const std::string certo = R"({"model":"gpt-6-luna","reasoning":{"effort":"none"},"stream":true,"store":false,"max_output_tokens":160,"instructions":"Rules \"a\"\nb","input":[{"role":"user","content":"Hi"},{"role":"assistant","content":"<voice:calm>Hello."},{"role":"user","content":"Go"}]})"; OK(Corpo(kRespostas, "gpt-6-luna", conversa, 160, false) == certo); }
		const auto plano = Corpo(kRespostas, "gpt-6.2-sol", conversa, 160, true);
		OK(!Tem(plano, "max_output_tokens") && Tem(plano, R"("effort":"low")") && Tem(plano, R"("store":false)") && !Tem(plano, "temperature"));
		OK(!Tem(SemAjustes(kRespostas, "gpt-6.2-sol", plano), "reasoning") && SemAjustes(kRespostas, "gpt-6.2-sol", SemAjustes(kRespostas, "gpt-6.2-sol", plano)).empty());
		const std::string foto = R"({"role":"user","content":[{"type":"text","text":"See"},{"type":"image_url","image_url":{"url":"data:image/jpeg;base64,/9j/AA=="}}]})";
		OK(Tem(Corpo(kAnthropic, "claude-haiku-5-5", foto, 9, false), R"([{"type":"text","text":"See"},{"type":"image","source":{"type":"base64","media_type":"image/jpeg","data":"/9j/AA=="}}])"));
		OK(Tem(Corpo(kRespostas, "gpt-6-luna", foto, 9, false), R"([{"type":"input_text","text":"See"},{"type":"input_image","image_url":"data:image/jpeg;base64,/9j/AA=="}])"));
		OK(Corpo(kAnthropic, "x", "{", 9, false).empty());
		const auto le = [](Qual q, const char* t, custo::Uso& u) { json::Valor v; OK(json::Leitor(t).Le(v)); return Le(q, v, u); };
		custo::Uso u;
		le(kAnthropic, R"({"type":"message_start","message":{"usage":{"input_tokens":10,"cache_creation_input_tokens":200,"cache_read_input_tokens":3000,"output_tokens":1}}})", u);
		OK(u.entrada == 3210 && u.cache == 3000);
		OK(le(kAnthropic, R"({"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"Hey"}})", u).texto == "Hey" && le(kAnthropic, R"({"type":"content_block_delta","index":0,"delta":{"type":"thinking_delta","thinking":"hmm"}})", u).texto.empty());
		OK(le(kAnthropic, R"({"type":"message_delta","delta":{"stop_reason":"max_tokens"},"usage":{"output_tokens":42}})", u).cortada && u.saida == 42 && le(kAnthropic, R"({"type":"message_delta","delta":{"stop_reason":"refusal"},"usage":{"output_tokens":2}})", u).erro == kRecusou);
		OK(le(kAnthropic, R"({"type":"error","error":{"type":"overloaded_error","message":"x"}})", u).erro == 503 && le(kAnthropic, R"({"type":"message_stop"})", u).fim);
		OK(le(kRespostas, R"({"type":"response.output_text.delta","delta":"Yo"})", u).texto == "Yo" && le(kRespostas, R"({"type":"response.failed","response":{"error":{"code":"subscription_sharing_usage_limit_exceeded"}}})", u).erro == kLimiteDoPlano);
		const auto f = le(kRespostas, R"({"type":"response.completed","response":{"incomplete_details":null,"usage":{"input_tokens":900,"input_tokens_details":{"cached_tokens":512},"output_tokens":7}}})", u);
		OK(f.fim && !f.cortada && !f.erro && u.entrada == 900 && u.cache == 512 && u.saida == 7 && le(kRespostas, R"({"type":"response.incomplete","response":{"incomplete_details":{"reason":"max_output_tokens"}}})", u).cortada);
		OK(le(kComum, R"({"choices":[{"delta":{"content":"A"},"finish_reason":"length"}],"usage":{"prompt_tokens":5,"prompt_tokens_details":{"cached_tokens":2},"completion_tokens":1}})", u).cortada && u.entrada == 5 && u.cache == 2);
		OK(Razao(R"({"type":"error","error":{"type":"invalid_request_error","message":"Your credit balance is too low"}})") == 402 && Razao(R"({"error":{"code":"insufficient_quota","type":"insufficient_quota"}})") == 402 && Razao(R"({"detail":"x"})") == 0 && Razao("nada") == 0);
		json::Valor ms; OK(json::Leitor(R"({"models":[{"slug":"escondido-luna","visibility":"hide"},{"slug":"gpt-6.2-sol","visibility":"list"},{"slug":"gpt-6-luna","visibility":"list"}]})").Le(ms) && Escolhe(ms) == "gpt-6-luna" && Escolhe({}).empty());
	}
	{
		using namespace chatgpt;
		std::string x; OK(Base64Url("\xFF\xEE?") == "_-4_" && DeBase64Url("_-4_", x) && x == "\xFF\xEE?" && !DeBase64Url("a+b", x));
		OK(Base64Url(Sha256("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk")) == "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM");  // o exemplo da RFC 7636
		OK(DaBusca("code=a%2Fb+c&state=x&code2=n", "code") == "a/b c" && DaBusca("code2=n", "code").empty() && DaBusca("a=%4", "a") == "%4" && DaBusca("a=%41", "a") == "A" && Url("a b/ç") == "a%20b%2F%C3%A7");
		OK(TemPalavra("openid chatgpt.tokens.use.direct email", USAR) && !TemPalavra("chatgpt.tokens.use.directo", USAR));
		const auto pc = NovoPc(); OK(pc.size() == 45 && pc.starts_with("urn:uuid:") && pc[23] == '4' && pc != NovoPc());
		Conta c; c.pc = pc; Tentativa t; OK(Comeca(t, 1455) && t.volta == "http://127.0.0.1:1455/auth/callback");
		auto l = Login(EMISSOR, c, t); OK(l.find("client_id=dynamic_agent_client&agent_name_hint=AI%20Companion%20Framework") != l.npos && l.find("id_token_hint") == l.npos && l.find(t.prova) == l.npos);
		c.cliente = "oaiapp_1"; c.id = "ID"; l = Login(EMISSOR, c, t); OK(l.find("client_id=oaiapp_1&id_token_hint=ID") != l.npos && l.find("agent_name_hint") == l.npos); c.id.assign(1500, 'x'); l = Login(EMISSOR, c, t); OK(l.size() < 2000 && l.find("id_token_hint") == l.npos); c.id = "ID";
		c.renova = "segredo-r"; c.acesso = "segredo-a"; c.quem = "eu"; c.ate = 1800000000;
		const auto p = std::filesystem::temp_directory_path() / ("chatgpt-prova-" + std::to_string(GetCurrentProcessId()) + ".bin");
		OK(Guarda(p, c)); { std::ifstream a(p, std::ios::binary); const std::string b(std::istreambuf_iterator<char>(a), {}); OK(!b.empty() && b.find("segredo") == b.npos); }
		auto d = Abre(p); OK(d.Ligada() && d.pc == pc && d.renova == "segredo-r" && d.ate == 1800000000 && d.quem == "eu"); d.Sai(); OK(!d.Ligada() && d.cliente == "oaiapp_1" && d.id.empty());
		std::filesystem::remove(p); OK(!Abre(p).Ligada());
		bool pode = false; OK(LeTroca(R"({"access_token":"n","expires_in":3600,"scope":"openid chatgpt.tokens.use.direct"})", 100, c, pode) && pode && c.renova == "segredo-r" && c.acesso == "n" && c.ate == 3700 && !LeTroca("{}", 1, c, pode));
		OK(Acabou(R"({"error":"invalid_grant"})") && Acabou(R"({"error":{"code":"refresh_token_reused"}})") && !Acabou(R"({"error":"invalid_client"})") && !Acabou("<html>"));
		OK(Confere("a.b", "{}", EMISSOR, "c", "n", 1).empty() && Confere("e30.e30.AA", R"({"keys":[]})", EMISSOR, "c", "n", 1).empty());
	}
	std::puts("TEXTO CERTO");
}
