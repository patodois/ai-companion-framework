#pragma once
// "Sign in with ChatGPT": a pessoa usa o proprio plano, com o proprio login, pelo caminho que a OpenAI publica para programas abertos
// que rodam no PC de quem usa: https://developers.openai.com/siwc/token-sharing-open-source
// Aqui fica o que nao precisa de rede: os sorteios, o endereco do login, a conferencia de quem entrou e o cofre.
// O que o login devolve fica num arquivo que so esta conta do Windows abre (DPAPI). Nunca vai para log.
#include "texto.h"
#include "visao.h"

#include <Windows.h>
#include <bcrypt.h>
#include <dpapi.h>

#include <array>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#pragma comment(lib, "bcrypt")
#pragma comment(lib, "crypt32")

namespace chatgpt
{
	constexpr const char* EMISSOR = "https://auth.openai.com";
	constexpr const wchar_t* API = L"https://api.openai.com/v1/responses";
	constexpr const char* RECURSO = "https://api.openai.com/v1";
	constexpr const char* NOVO = "dynamic_agent_client";  // so no primeiro login; depois vale o numero que a OpenAI der
	constexpr const char* NOME = "AI Companion Framework";
	constexpr const char* USAR = "chatgpt.tokens.use.direct";  // a permissao de gastar do plano
	constexpr const char* ESCOPO = "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct";
	constexpr const wchar_t* GASTO = L"https://chatgpt.com/settings/usage";

	inline std::string Base64Url(std::string_view a_t)
	{
		auto s = visao::Base64(a_t);
		for (auto& c : s) {
			c = c == '+' ? '-' : c == '/' ? '_' : c;
		}
		return s.substr(0, s.find('='));
	}
	inline bool DeBase64Url(std::string_view a_t, std::string& a_r)
	{
		std::uint32_t n = 0;
		int bits = 0;
		a_r.clear();
		for (const char c : a_t) {
			const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '-' ? 62 : c == '_' ? 63 : -1;
			if (v < 0) {
				return false;
			}
			n = (n << 6) | static_cast<std::uint32_t>(v);
			bits += 6;
			if (bits >= 8) {
				bits -= 8;
				a_r += static_cast<char>((n >> bits) & 255);
			}
		}
		return true;
	}

	// Vazio = o Windows nao sorteou: quem chama desiste.
	inline std::string Sorteia(std::size_t a_n)
	{
		std::string b(a_n, '\0');
		return BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(b.data()), static_cast<ULONG>(a_n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 ? b : std::string{};
	}
	inline std::string Sha256(std::string_view a_t)
	{
		std::string r(32, '\0');
		return BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(a_t.data())), static_cast<ULONG>(a_t.size()), reinterpret_cast<PUCHAR>(r.data()), 32) == 0 ? r : std::string{};
	}
	inline std::string NovoPc()  // um numero deste PC, sorteado uma vez: nao diz nada dele
	{
		auto b = Sorteia(16);
		if (b.empty()) {
			return {};
		}
		b[6] = static_cast<char>((b[6] & 0x0F) | 0x40);
		b[8] = static_cast<char>((b[8] & 0x3F) | 0x80);
		std::string r = "urn:uuid:";
		for (std::size_t i = 0; i < 16; ++i) {
			char h[4];
			std::snprintf(h, sizeof(h), "%02x", static_cast<unsigned char>(b[i]));
			r += (i == 4 || i == 6 || i == 8 || i == 10 ? "-" : "") + std::string(h);
		}
		return r;
	}

	inline std::string Url(std::string_view a_t)
	{
		std::string r;
		for (const char c : a_t) {
			if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~') {
				r += c;
			} else {
				char h[4];
				std::snprintf(h, sizeof(h), "%%%02X", static_cast<unsigned char>(c));
				r += h;
			}
		}
		return r;
	}
	// Um valor de "a=b&c=d". Vazio se nao veio.
	inline std::string DaBusca(std::string_view a_q, std::string_view a_k)
	{
		while (!a_q.empty()) {
			const auto um = a_q.substr(0, a_q.find('&'));
			a_q.remove_prefix(std::min(a_q.size(), um.size() + 1));
			const auto i = um.find('=');
			if (i == um.npos || um.substr(0, i) != a_k) {
				continue;
			}
			std::string r;
			const auto v = um.substr(i + 1);
			const auto h = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
			for (std::size_t j = 0; j < v.size(); ++j) {
				if (v[j] == '%' && j + 2 < v.size() && h(v[j + 1]) >= 0 && h(v[j + 2]) >= 0) {
					r += static_cast<char>(h(v[j + 1]) * 16 + h(v[j + 2]));
					j += 2;
				} else {
					r += v[j] == '+' ? ' ' : v[j];
				}
			}
			return r;
		}
		return {};
	}
	inline bool TemPalavra(std::string_view a_lista, std::string_view a_p)
	{
		return (" " + std::string(a_lista) + " ").find(" " + std::string(a_p) + " ") != std::string::npos;
	}

	// ------------------------------------------------------------ o que fica guardado
	struct Conta
	{
		std::string pc;       // deste PC, para sempre
		std::string cliente;  // o numero que a OpenAI deu a este programa neste PC
		std::string quem;     // a conta, conferida
		std::string id, acesso, renova;
		long long ate{ 0 };   // quando o acesso vence
		bool Ligada() const { return !cliente.empty() && !renova.empty(); }
		void Sai()  // o numero do programa e o do PC ficam: a OpenAI pede para reusar
		{
			for (auto* s : { &id, &acesso, &renova }) {
				SecureZeroMemory(s->data(), s->size());
				s->clear();
			}
			ate = 0;
		}
	};

	inline Conta Abre(const std::filesystem::path& a_p)
	{
		Conta c;
		std::ifstream f(a_p, std::ios::binary);
		std::string b(std::istreambuf_iterator<char>(f), {});
		DATA_BLOB de{ static_cast<DWORD>(b.size()), reinterpret_cast<BYTE*>(b.data()) }, para{};
		if (b.empty() || !CryptUnprotectData(&de, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &para)) {
			return c;
		}
		json::Valor v;
		if (json::Leitor(std::string_view(reinterpret_cast<const char*>(para.pbData), para.cbData)).Le(v)) {
			c = { v["pc"].texto, v["client"].texto, v["subject"].texto, v["id"].texto, v["access"].texto, v["refresh"].texto, static_cast<long long>(v["until"].numero) };
		}
		SecureZeroMemory(para.pbData, para.cbData);
		LocalFree(para.pbData);
		return c;
	}
	inline bool Guarda(const std::filesystem::path& a_p, const Conta& a_c)
	{
		auto t = "{\"pc\":" + json::Aspas(a_c.pc) + ",\"client\":" + json::Aspas(a_c.cliente) + ",\"subject\":" + json::Aspas(a_c.quem) + ",\"id\":" + json::Aspas(a_c.id) + ",\"access\":" + json::Aspas(a_c.acesso) + ",\"refresh\":" + json::Aspas(a_c.renova) + ",\"until\":" + std::to_string(a_c.ate) + "}";
		DATA_BLOB de{ static_cast<DWORD>(t.size()), reinterpret_cast<BYTE*>(t.data()) }, para{};
		const bool ok = CryptProtectData(&de, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &para);
		SecureZeroMemory(t.data(), t.size());
		if (!ok) {
			return false;
		}
		std::error_code ec;
		std::filesystem::create_directories(a_p.parent_path(), ec);
		auto novo = a_p;
		novo += ".new";
		std::ofstream f(novo, std::ios::binary | std::ios::trunc);
		f.write(reinterpret_cast<const char*>(para.pbData), para.cbData);
		f.close();
		LocalFree(para.pbData);
		// Inteiro ou nada: perder o que renova o login no meio de uma gravacao obrigaria a pessoa a entrar de novo.
		return !f.fail() && MoveFileExW(novo.c_str(), a_p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
	}

	// ------------------------------------------------------------ o login
	struct Tentativa
	{
		std::string estado, unico, prova, volta;  // volta = http://127.0.0.1:<porta>/auth/callback
	};
	inline bool Comeca(Tentativa& a_t, int a_porta)
	{
		a_t = { Base64Url(Sorteia(32)), Base64Url(Sorteia(32)), Base64Url(Sorteia(48)), "http://127.0.0.1:" + std::to_string(a_porta) + "/auth/callback" };
		return a_t.estado.size() == 43 && a_t.unico.size() == 43 && a_t.prova.size() == 64;
	}
	inline std::string Login(const std::string& a_emissor, const Conta& a_c, const Tentativa& a_t)
	{
		const bool novo = a_c.cliente.empty();
		const auto cartao = Url(a_c.id);
		const bool cabe = !cartao.empty() && cartao.size() < 1200;  // o Windows nao abre no navegador um endereco com mais de 2083 letras; sem isto a pagina so pergunta qual conta
		return a_emissor + "/api/accounts/authorize?client_id=" + Url(novo ? NOVO : a_c.cliente) + (novo ? "&agent_name_hint=" + Url(NOME) : cabe ? "&id_token_hint=" + cartao : "") + "&ext_agent_host_id=" + Url(a_c.pc) + "&response_type=code&redirect_uri=" + Url(a_t.volta) + "&scope=" + Url(ESCOPO) + "&resource=" + Url(RECURSO) + "&state=" + a_t.estado + "&nonce=" + a_t.unico + "&code_challenge_method=S256&code_challenge=" + Base64Url(Sha256(a_t.prova));
	}

	// ------------------------------------------------------------ quem entrou
	// a_n e a_e: a chave publica, em bytes. RS256 e o unico jeito que a OpenAI usa.
	inline bool Assinado(std::string_view a_dito, std::string_view a_ass, const std::string& a_n, const std::string& a_e)
	{
		if (a_n.size() < 256 || a_n.size() > 1024 || a_e.empty() || a_e.size() > 8 || a_ass.size() != a_n.size()) {
			return false;
		}
		BCRYPT_RSAKEY_BLOB h{ BCRYPT_RSAPUBLIC_MAGIC, static_cast<ULONG>(a_n.size() * 8), static_cast<ULONG>(a_e.size()), static_cast<ULONG>(a_n.size()), 0, 0 };
		auto b = std::string(reinterpret_cast<const char*>(&h), sizeof(h)) + a_e + a_n;
		BCRYPT_KEY_HANDLE k = nullptr;
		if (BCryptImportKeyPair(BCRYPT_RSA_ALG_HANDLE, nullptr, BCRYPT_RSAPUBLIC_BLOB, &k, reinterpret_cast<PUCHAR>(b.data()), static_cast<ULONG>(b.size()), 0) != 0) {
			return false;
		}
		auto r = Sha256(a_dito);
		BCRYPT_PKCS1_PADDING_INFO p{ BCRYPT_SHA256_ALGORITHM };
		const bool ok = r.size() == 32 && BCryptVerifySignature(k, &p, reinterpret_cast<PUCHAR>(r.data()), 32, reinterpret_cast<PUCHAR>(const_cast<char*>(a_ass.data())), static_cast<ULONG>(a_ass.size()), BCRYPT_PAD_PKCS1) == 0;
		BCryptDestroyKey(k);
		return ok;
	}

	// Confere o cartao de quem entrou. a_chaves = o JSON das chaves publicas. Devolve a conta, ou vazio se algo nao bate.
	inline std::string Confere(const std::string& a_id, const std::string& a_chaves, const std::string& a_emissor, const std::string& a_cliente, const std::string& a_unico, long long a_agora)
	{
		const auto p1 = a_id.find('.'), p2 = p1 == a_id.npos ? p1 : a_id.find('.', p1 + 1);
		if (p2 == a_id.npos || a_id.find('.', p2 + 1) != a_id.npos) {
			return {};
		}
		std::string c, d, ass;
		json::Valor cab, v, ch;
		if (!DeBase64Url(std::string_view(a_id).substr(0, p1), c) || !DeBase64Url(std::string_view(a_id).substr(p1 + 1, p2 - p1 - 1), d) || !DeBase64Url(std::string_view(a_id).substr(p2 + 1), ass) || !json::Leitor(c).Le(cab) || !json::Leitor(d).Le(v) || !json::Leitor(a_chaves).Le(ch) || cab["alg"].texto != "RS256") {
			return {};
		}
		bool assinado = false;
		for (const auto& k : ch["keys"].lista) {
			std::string n, e;
			if (k["kty"].texto == "RSA" && k["kid"].texto == cab["kid"].texto && DeBase64Url(k["n"].texto, n) && DeBase64Url(k["e"].texto, e)) {
				assinado = assinado || Assinado(std::string_view(a_id).substr(0, p2), ass, n, e);
			}
		}
		bool meu = v["aud"].texto == a_cliente;
		for (const auto& a : v["aud"].lista) {
			meu = meu || a.texto == a_cliente;
		}
		constexpr long long FOLGA = 300;  // o relogio do PC pode estar um pouco fora
		const bool certo = assinado && meu && !a_cliente.empty() && v["iss"].texto == a_emissor && !a_unico.empty() && v["nonce"].texto == a_unico && static_cast<long long>(v["exp"].numero) > a_agora - FOLGA;
		return certo ? v["sub"].texto : std::string{};
	}

	// O que volta da troca do codigo ou da renovacao. Falso = nao serve.
	inline bool LeTroca(const std::string& a_b, long long a_agora, Conta& a_c, bool& a_podeGastar)
	{
		json::Valor v;
		if (!json::Leitor(a_b).Le(v) || v["access_token"].texto.empty()) {
			return false;
		}
		a_c.acesso = v["access_token"].texto;
		a_c.renova = v["refresh_token"].texto.empty() ? a_c.renova : v["refresh_token"].texto;
		a_c.id = v["id_token"].texto.empty() ? a_c.id : v["id_token"].texto;
		a_c.ate = a_agora + static_cast<long long>(v["expires_in"].numero > 0 ? v["expires_in"].numero : 3600);
		a_podeGastar = TemPalavra(v["scope"].texto, USAR);
		return true;
	}
	// O login acabou de vez, e so entrar de novo resolve. O resto e passageiro: nada se apaga.
	inline bool Acabou(const std::string& a_b)
	{
		json::Valor v;
		if (!json::Leitor(a_b).Le(v)) {
			return false;
		}
		for (const auto* c : { &v["error"].texto, &v["error"]["code"].texto, &v["code"].texto }) {
			for (const auto* e : { "invalid_grant", "invalid_refresh_token", "token_expired", "refresh_token_expired", "refresh_token_invalidated", "refresh_token_reused" }) {
				if (*c == e) {
					return true;
				}
			}
		}
		return false;
	}
}
