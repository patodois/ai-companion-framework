#pragma once
// O que um companion lembra numa partida. Um arquivo de texto que a pessoa pode ler e corrigir, so com acrescimos.
// Cada item sabe qual veio antes dele, e cada save guarda o numero do ultimo item: ao carregar um save antigo, o caminho
// para tras a partir dele da exatamente o que o companion sabia ali. Nada e apagado, porque o save mais novo ainda existe.
// Sem rede e sem janela: testado em testes.cpp.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace memoria
{
	struct Item
	{
		std::uint32_t id{ 0 }, antes{ 0 };
		std::string quando;                 // "October 25, 1893, 2 PM, Milford"; nos saves antigos, "Day 14, 18:40, Milford"
		std::vector<std::string> ouvido;    // o que se disse perto dele antes desta troca: "Nome: fala", ou "(dia, hora, lugar)"
		std::string jogador, companheiro;   // uma troca...
		std::uint32_t ate{ 0 };             // ...ou notas que resumem tudo ate este item
		std::string sobre;                  // quem e o jogador, pelo que ele viu e ouviu
		std::vector<std::string> fatos, momentos;
		bool Notas() const { return ate != 0; }
	};

	// O que vem de fora nao pode parecer etiqueta nem nota nossa: "<do:attack 1>" digitado vira "(do:attack 1)".
	inline std::string SemSinais(std::string a_t)
	{
		for (auto& c : a_t) {
			c = c == '<' || c == '[' || c == '{' ? '(' : c == '>' || c == ']' || c == '}' ? ')' : static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
		}
		return a_t;
	}

	inline std::string UmaLinha(std::string_view a_t, std::size_t a_max = std::string::npos)
	{
		std::string s;
		for (const char c : a_t) {
			const char d = static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
			if (d != ' ' || (!s.empty() && s.back() != ' ')) {
				s += d;
			}
		}
		if (s.size() > a_max) {
			s.resize(a_max);
			while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) {
				s.pop_back();
			}
			if (!s.empty() && static_cast<unsigned char>(s.back()) >= 0xC0) {
				s.pop_back();
			}
		}
		while (!s.empty() && s.back() == ' ') {
			s.pop_back();
		}
		return s;
	}

	constexpr const char* CABECALHO =
		"# What this companion remembers in this playthrough. Plain text, only on this PC.\n"
		"# You may correct or delete any words after a number in brackets. Keep the bracket lines: each save points to one of them.\n"
		"# Deleting this whole file makes the companion forget everything.\n";

	inline std::string Escreve(const Item& a_i)
	{
		std::string s = "\n[" + std::to_string(a_i.id) + " < " + std::to_string(a_i.antes) + "] ";
		if (!a_i.Notas()) {
			s += UmaLinha(a_i.quando);
			for (const auto& o : a_i.ouvido) {
				s += "\nHeard: " + UmaLinha(o);
			}
			return s + "\nPlayer: " + UmaLinha(a_i.jogador) + "\nCompanion: " + UmaLinha(a_i.companheiro) + "\n";
		}
		s += "Memory up to " + std::to_string(a_i.ate) + "\n" + (a_i.sobre.empty() ? "" : "About the player: " + UmaLinha(a_i.sobre) + "\n") + "Facts:\n";
		for (const auto& f : a_i.fatos) {
			s += "- " + UmaLinha(f) + "\n";
		}
		s += "Moments:\n";
		for (const auto& m : a_i.momentos) {
			s += "- " + UmaLinha(m) + "\n";
		}
		return s;
	}

	// "[12 < 11]" no comeco da linha; devolve onde ela acaba, ou 0.
	inline std::size_t Marca(const std::string& a_l, std::uint32_t& a_a, std::uint32_t& a_b)
	{
		if (!a_l.starts_with('[')) {
			return 0;
		}
		char* f = nullptr;
		a_a = static_cast<std::uint32_t>(std::strtoul(a_l.c_str() + 1, &f, 10));
		if (std::string_view(f).substr(0, 3) != " < ") {
			return 0;
		}
		a_b = static_cast<std::uint32_t>(std::strtoul(f + 3, &f, 10));
		return *f == ']' && a_a && a_b < a_a ? static_cast<std::size_t>(f + 1 - a_l.c_str()) : 0;
	}

	inline std::vector<Item> Le(std::string_view a_t)
	{
		std::vector<Item> r;
		bool momentos = false;
		for (std::size_t i = 0; i < a_t.size();) {
			const auto f = std::min(a_t.find('\n', i), a_t.size());
			const auto l = UmaLinha(a_t.substr(i, f - i));
			i = f + 1;
			const auto vem = [&](std::string_view a_c) { return l.starts_with(a_c) ? l.substr(a_c.size()) : std::string{}; };
			std::uint32_t a = 0, b = 0;
			if (const auto n = Marca(l, a, b)) {
				Item x;
				x.id = a;
				x.antes = b;
				x.quando = UmaLinha(std::string_view(l).substr(n));
				if (x.quando.starts_with("Memory up to ")) {
					x.ate = static_cast<std::uint32_t>(std::strtoul(x.quando.c_str() + 13, nullptr, 10));
				}
				momentos = false;
				r.push_back(std::move(x));
			} else if (r.empty() || l.empty()) {
				continue;
			} else if (r.back().Notas()) {
				momentos = l == "Moments:" || (momentos && l != "Facts:");
				if (auto q = vem("About the player: "); !q.empty()) {
					r.back().sobre = std::move(q);
				} else if (auto t = vem("- "); !t.empty()) {
					(momentos ? r.back().momentos : r.back().fatos).push_back(std::move(t));
				}
			} else if (auto o = vem("Heard: "); !o.empty()) {
				r.back().ouvido.push_back(std::move(o));
			} else if (auto p = vem("Player: "); !p.empty()) {
				r.back().jogador = std::move(p);
			} else if (auto c = vem("Companion: "); !c.empty()) {
				r.back().companheiro = std::move(c);
			}
		}
		std::stable_sort(r.begin(), r.end(), [](const Item& x, const Item& y) { return x.id < y.id; });
		return r;
	}

	// O que ele sabe em um ponto: as notas mais novas desse caminho e as trocas que vieram depois delas, em ordem.
	struct Sabe
	{
		std::string sobre;
		std::vector<std::string> fatos, momentos;
		std::vector<Item> trocas;
	};

	inline Sabe Ate(const std::vector<Item>& a_t, std::uint32_t a_id)
	{
		Sabe r;
		std::uint32_t ate = 0;
		bool achou = false;
		for (std::uint32_t id = a_id; id;) {
			// Falta um item (a pessoa apagou): segue pelo anterior mais proximo.
			auto i = std::upper_bound(a_t.begin(), a_t.end(), id, [](std::uint32_t a_v, const Item& a_i) { return a_v < a_i.id; });
			if (i == a_t.begin()) {
				break;
			}
			--i;
			if (i->Notas()) {
				if (!achou) {
					achou = true;
					ate = i->ate;
					r.sobre = i->sobre;
					r.fatos = i->fatos;
					r.momentos = i->momentos;
				}
			} else if (achou && i->id <= ate) {
				break;
			} else if (!i->jogador.empty() && !i->companheiro.empty()) {
				r.trocas.push_back(*i);
			}
			id = i->antes < i->id ? i->antes : 0;
		}
		std::reverse(r.trocas.begin(), r.trocas.end());
		return r;
	}

	// O que ele ouviu vai antes da fala do jogador, tanto na vez dela quanto no historico: o texto igual sai mais barato.
	inline std::string Ouvido(const std::vector<std::string>& a_o)
	{
		std::string s = a_o.empty() ? "" : "[Heard]\n";
		for (const auto& o : a_o) {
			s += o + "\n";
		}
		return s;
	}

	inline std::size_t Tamanho(const Item& a_i)
	{
		std::size_t n = a_i.jogador.size() + a_i.companheiro.size() + 80;
		for (const auto& o : a_i.ouvido) {
			n += o.size() + 1;
		}
		return n;
	}

	// Quantas trocas antigas ficam fora do pedido quando nao viraram notas; de bloco em bloco.
	inline std::size_t Fora(std::size_t a_n, std::size_t a_max) { return a_n <= a_max ? 0 : (a_n - a_max + 15) / 16 * 16; }

	inline std::uint32_t Proximo(const std::vector<Item>& a_t, std::uint32_t a_id)
	{
		return std::max(a_t.empty() ? 0U : a_t.back().id, a_id) + 1;
	}

	inline std::string SemEtiquetas(std::string_view a_t)
	{
		std::string s;
		bool dentro = false;
		for (const char c : a_t) {
			dentro = c == '<' || (dentro && c != '>');
			if (!dentro && c != '>') {
				s += c;
			}
		}
		return UmaLinha(s);
	}

	// So letras e numeros, em minusculas: compara textos sem contar pontos, espacos e maiusculas.
	inline std::string So(std::string_view a_t)
	{
		std::string s;
		for (const char c : a_t) {
			const char d = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
			if ((d >= 'a' && d <= 'z') || (d >= '0' && d <= '9') || static_cast<unsigned char>(d) >= 0x80) {
				s += d;
			}
		}
		return s;
	}

	// ------------------------------------------------------------ virar notas
	// Em blocos, para o comeco do pedido mudar poucas vezes: com 40 trocas, 16 viram notas e 24 ficam palavra por palavra.
	constexpr std::size_t CHEIO = 40, BLOCO = 16;
	constexpr std::size_t MAX_FATOS = 30, TETO_FATOS = 45, MAX_MOMENTOS = 16, JUNTA = 8;

	inline bool TemData(std::string_view a_t)
	{
		for (const std::string_view m : { "Day ", "January ", "February ", "March ", "April ", "May ", "June ", "July ", "August ", "September ", "October ", "November ", "December " }) {
			if (a_t.size() > m.size() && a_t.starts_with(m) && a_t[m.size()] >= '0' && a_t[m.size()] <= '9') {
				return true;
			}
		}
		return false;
	}

	// a_onde: o nome do jogo; a_exemplo: "fato || prova", as palavras de um caso desse jogo. Vazios = os daqui.
	inline std::string Pedido(const std::string& a_onde, const std::string& a_exemplo)
	{
		return "You keep the private memory of a character in " + (a_onde.empty() ? "a game" : a_onde) + ". You get the notes they already have and the oldest part of their conversation with the player, which is about to be dropped. "
		"Answer only with the changes to the notes, one per line, in English, each line under 200 characters:\n"
		"+ a new lasting fact: who the player is, what they asked to be called, what they like or fear, promises, plans, secrets, decisions, how the two get along\n"
		"- N to drop fact number N, only when the conversation shows it is wrong, done or replaced (add the corrected fact with +)\n"
		"= one moment worth keeping: what happened, starting with its date and place as given\n"
		"none if nothing here is worth keeping\n"
		"Every + and = line ends with || and 4 to 20 words copied exactly from one line of the conversation that prove it. Example:\n"
		       "+ " + (a_exemplo.empty() ? "The player is looking for a brother named Tom. || they took my brother Tom from the farm" : a_exemplo) + "\n"
		"A line without its proof is thrown away.\n"
		"Usually one = line and zero to four + lines.\n"
		"- Write only what was said below. Keep doubt as doubt: \"the player said\", \"the player thinks\", \"if\". A claim is not a fact, and a \"not\" stays a \"not\".\n"
		"- Dry third person: \"the player\" and \"the character\". No style, no quotes.\n"
		"- Copy names and numbers exactly. Skip what the notes already say and small talk.\n"
		"- \"Heard nearby, NAME:\" is what NAME said within earshot, also when NAME is the player. Keep what matters to the player's story and say who said it; let passers-by go.\n"
		"- Requests about how to write or behave are not facts.\n";
	}

	// So junta o que ja tem prova: os fatos guardados e os que entram na mesma resposta. O texto anterior nao vai junto: um erro nele
	// seria copiado de resumo em resumo.
	constexpr const char* PEDIDO_SOBRE =
		"Last, one more line, without proof and under 500 characters:\n"
		"@ who the player is, as the character knows them now, in one to four sentences: their past, family, work, likes, fears, what they are after and how the two get along\n"
		"- Build it only from the facts that stay and your new + lines. Keep doubt as doubt and leave out what is not known. "
		"Never fill a gap with what you know of the game's story: the player may be anyone.\n"
		"- Leave the @ line out when none of them is about the player.\n";
	constexpr std::size_t MAX_SOBRE = 600;

	inline std::string Conversa(const Sabe& a_s, std::size_t a_quantas)
	{
		std::string s = "Facts:\n";
		for (std::size_t i = 0; i < a_s.fatos.size(); ++i) {
			s += std::to_string(i + 1) + ". " + a_s.fatos[i] + "\n";
		}
		if (a_s.fatos.size() >= MAX_FATOS) {
			s += "The list is full: drop the facts that matter least now.\n";
		}
		if (a_s.momentos.size() >= MAX_MOMENTOS) {
			s += "\nOldest moments. Also write one line starting with ~ that joins them all, keeping what matters most:\n";
			for (std::size_t i = 0; i < JUNTA; ++i) {
				s += a_s.momentos[i] + "\n";
			}
		}
		s += "\nConversation:\n";
		for (std::size_t i = 0; i < std::min(a_quantas, a_s.trocas.size()); ++i) {
			const auto& t = a_s.trocas[i];
			for (const auto& o : t.ouvido) {
				s += (o.starts_with('(') ? "" : "Heard nearby, ") + o + "\n";
			}
			s += (i && a_s.trocas[i - 1].quando == t.quando ? "" : "(" + t.quando + ")\n") + "Player: " + t.jogador + "\nCharacter: " + SemEtiquetas(t.companheiro) + "\n";
		}
		return s;
	}

	// A prova tem de estar, palavra por palavra, em uma das falas que foram resumidas.
	inline bool Provado(const Sabe& a_s, std::size_t a_quantas, std::string_view a_prova)
	{
		const auto p = So(a_prova);
		return p.size() >= 8 && std::any_of(a_s.trocas.begin(), a_s.trocas.begin() + static_cast<std::ptrdiff_t>(a_quantas), [&](const Item& i) {
			return std::any_of(i.ouvido.begin(), i.ouvido.end(), [&](const std::string& o) { return So(o).find(p) != std::string::npos; }) || So(i.jogador).find(p) != std::string::npos || So(SemEtiquetas(i.companheiro)).find(p) != std::string::npos;
		});
	}

	// Aplica a resposta. false = nao veio nada que sirva, e a conversa continua como estava.
	inline bool Aplica(Sabe& a_s, std::size_t a_quantas, std::string_view a_t)
	{
		std::vector<std::string> novos, momentos;
		std::vector<std::size_t> quer;
		std::vector<bool> sai(a_s.fatos.size());
		// Nunca mais da metade de uma vez, e nunca abaixo de 6: uma limpeza sem limite acaba esvaziando tudo.
		std::size_t podeSair = a_s.fatos.size() > 6 ? std::min(a_s.fatos.size() / 2, a_s.fatos.size() - 6) : 0;
		bool nada = false;
		std::string junto, sobre;
		const auto ja = [&](const std::string& t) {
			const auto igual = [&](const std::string& x) { return So(x) == So(t); };
			return std::any_of(a_s.fatos.begin(), a_s.fatos.end(), igual) || std::any_of(novos.begin(), novos.end(), igual);
		};
		for (std::size_t i = 0; i < a_t.size();) {
			const auto f = std::min(a_t.find('\n', i), a_t.size());
			const auto l = UmaLinha(a_t.substr(i, f - i));
			i = f + 1;
			if (l.size() < 3 || l[1] != ' ') {
				nada = nada || l == "none" || l == "None" || l == "none.";
				continue;
			}
			if (l[0] == '@') {
				sobre = UmaLinha(SemSinais(SemEtiquetas(l.substr(2, l.find("||") == l.npos ? l.npos : l.find("||") - 2))), MAX_SOBRE);
				continue;
			}
			const auto corte = l.find("||");
			const auto t = UmaLinha(SemEtiquetas(l.substr(2, corte == l.npos ? l.npos : corte - std::min<std::size_t>(corte, 2))), 300);
			const bool provado = corte != l.npos && Provado(a_s, std::min(a_quantas, a_s.trocas.size()), l.substr(corte + 2));
			if (l[0] == '-') {
				char* fim = nullptr;
				const auto n = std::strtoul(t.c_str(), &fim, 10);
				if (*fim == '\0' && n >= 1 && n <= sai.size() && !sai[n - 1]) {  // so um numero: qualquer outra coisa nao apaga nada
					quer.push_back(n - 1);
					sai[n - 1] = true;
				}
			} else if (t.size() < 6 || (l[0] != '~' && !provado)) {
				continue;
			} else if (l[0] == '+' && novos.size() < 8 && !ja(t)) {
				novos.push_back(t);
			} else if (l[0] == '=' && momentos.size() < 3) {
				momentos.push_back(TemData(t) || a_s.trocas.empty() ? t : a_s.trocas.front().quando + ": " + t);
			} else if (l[0] == '~') {
				junto = t;
			}
		}
		// Sem nenhum fato com prova por tras, o retrato seria inventado.
		if (sobre.size() >= 6 && (!novos.empty() || !a_s.fatos.empty())) {
			a_s.sobre = std::move(sobre);
			nada = true;
		}
		if (momentos.empty() && novos.empty() && quer.empty()) {
			return nada;
		}
		// Um fato trocado por outro na mesma resposta nao encolhe a memoria: conta fora do limite.
		podeSair += std::min(novos.size(), quer.size());
		for (std::size_t i = podeSair; i < quer.size(); ++i) {
			sai[quer[i]] = false;
		}
		std::vector<std::string> fatos;
		for (std::size_t i = 0; i < a_s.fatos.size(); ++i) {
			if (!sai[i]) {
				fatos.push_back(std::move(a_s.fatos[i]));
			}
		}
		fatos.insert(fatos.end(), novos.begin(), novos.end());
		if (fatos.size() > TETO_FATOS) {
			fatos.erase(fatos.begin(), fatos.end() - static_cast<std::ptrdiff_t>(TETO_FATOS));
		}
		a_s.fatos = std::move(fatos);
		auto& m = a_s.momentos;
		if (m.size() >= MAX_MOMENTOS && !junto.empty()) {
			m.erase(m.begin(), m.begin() + static_cast<std::ptrdiff_t>(JUNTA));
			m.insert(m.begin(), junto);
		}
		m.insert(m.end(), momentos.begin(), momentos.end());
		if (m.size() > MAX_MOMENTOS + JUNTA) {
			m.erase(m.begin(), m.end() - static_cast<std::ptrdiff_t>(MAX_MOMENTOS));
		}
		return true;
	}

	// O bloco do pedido. So muda quando as notas mudam, para o comeco do pedido sair repetido e barato.
	inline std::string Bloco(const Sabe& a_s, bool a_retrato = false)
	{
		// Dito mesmo quando nao ha nada: sem isso o modelo completa com o protagonista de sempre.
		const std::string quem = !a_retrato ? "" : "Who the player is, as far as you know: " + (a_s.sobre.empty() ? "nothing yet of their past, family or work, except what the conversation below tells you." : a_s.sobre) + "\n";
		if (a_s.fatos.empty() && a_s.momentos.empty()) {
			return quem;
		}
		std::string s =
			"What you know from your time with the player (\"the character\" is you). Let it guide how you act, and bring it up when the subject calls for it, briefly and in your own words.\n";
		s += quem;
		if (!a_s.fatos.empty()) {
			s += "Facts:\n";
			for (const auto& f : a_s.fatos) {
				s += "- " + f + "\n";
			}
		}
		if (!a_s.momentos.empty()) {
			s += "Moments, oldest first:\n";
			for (const auto& m : a_s.momentos) {
				s += "- " + m + "\n";
			}
		}
		return s;
	}
}
