#pragma once
// "Sign in with ChatGPT": people use their own plan, with their own sign-in, by the path OpenAI publishes for open programs
// that run on the PC of whoever uses them: https://developers.openai.com/siwc/token-sharing-open-source
// Here is what needs no network: the random numbers, the address of the sign-in, the check of who came in and the safe.
// What the sign-in returns stays in a file that only this Windows account can open (DPAPI). It never goes to a log.
#include "text.h"
#include "vision.h"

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
	constexpr const char* EMITTER = "https://auth.openai.com";
	constexpr const wchar_t* API = L"https://api.openai.com/v1/responses";
	constexpr const char* RESOURCE = "https://api.openai.com/v1";
	constexpr const char* FRESH = "dynamic_agent_client";  // only at the first sign-in; after that, the number OpenAI gives counts
	constexpr const char* MENU_ID = "AI Companion Framework";
	constexpr const char* USE = "chatgpt.tokens.use.direct";  // the permission to spend from the plan
	constexpr const char* SCOPE = "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct";
	constexpr const wchar_t* SPENDING = L"https://chatgpt.com/settings/usage";

	inline std::string Base64Url(std::string_view a_t)
	{
		auto s = vision::Base64(a_t);
		for (auto& c : s) {
			c = c == '+' ? '-' : c == '/' ? '_' : c;
		}
		return s.substr(0, s.find('='));
	}
	inline bool FromBase64Url(std::string_view a_t, std::string& a_r)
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

	// Empty = Windows gave no random numbers: the caller gives up.
	inline std::string DrawLots(std::size_t a_n)
	{
		std::string b(a_n, '\0');
		return BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(b.data()), static_cast<ULONG>(a_n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 ? b : std::string{};
	}
	inline std::string Sha256(std::string_view a_t)
	{
		std::string r(32, '\0');
		return BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(a_t.data())), static_cast<ULONG>(a_t.size()), reinterpret_cast<PUCHAR>(r.data()), 32) == 0 ? r : std::string{};
	}
	inline std::string NewPc()  // a number of this PC, drawn once: it says nothing about it
	{
		auto b = DrawLots(16);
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
	// A value of "a=b&c=d". Empty if it did not come.
	inline std::string FromSearch(std::string_view a_q, std::string_view a_k)
	{
		while (!a_q.empty()) {
			const auto one = a_q.substr(0, a_q.find('&'));
			a_q.remove_prefix(std::min(a_q.size(), one.size() + 1));
			const auto i = one.find('=');
			if (i == one.npos || one.substr(0, i) != a_k) {
				continue;
			}
			std::string r;
			const auto v = one.substr(i + 1);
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
	inline bool HasWord(std::string_view a_list, std::string_view a_p)
	{
		return (" " + std::string(a_list) + " ").find(" " + std::string(a_p) + " ") != std::string::npos;
	}

	// ------------------------------------------------------------ what is kept
	struct Account
	{
		std::string pc;       // of this PC, forever
		std::string clientId;  // the number OpenAI gave this program on this PC
		std::string whom;     // the account, checked
		std::string id, access, renew;
		long long until{ 0 };   // when the access expires
		bool PoweredOn() const { return !clientId.empty() && !renew.empty(); }
		void ExitNow()  // the number of the program and of the PC stay: OpenAI asks for them to be reused
		{
			for (auto* s : { &id, &access, &renew }) {
				SecureZeroMemory(s->data(), s->size());
				s->clear();
			}
			until = 0;
		}
	};

	inline Account Open(const std::filesystem::path& a_p)
	{
		Account c;
		std::ifstream f(a_p, std::ios::binary);
		std::string b(std::istreambuf_iterator<char>(f), {});
		DATA_BLOB origin{ static_cast<DWORD>(b.size()), reinterpret_cast<BYTE*>(b.data()) }, stop{};
		if (b.empty() || !CryptUnprotectData(&origin, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &stop)) {
			return c;
		}
		json::ValueOf v;
		if (json::Reader(std::string_view(reinterpret_cast<const char*>(stop.pbData), stop.cbData)).Read(v)) {
			c = { v["pc"].text, v["client"].text, v["subject"].text, v["id"].text, v["access"].text, v["refresh"].text, static_cast<long long>(v["until"].number) };
		}
		SecureZeroMemory(stop.pbData, stop.cbData);
		LocalFree(stop.pbData);
		return c;
	}
	inline bool Store(const std::filesystem::path& a_p, const Account& a_c)
	{
		auto t = "{\"pc\":" + json::Quotes(a_c.pc) + ",\"client\":" + json::Quotes(a_c.clientId) + ",\"subject\":" + json::Quotes(a_c.whom) + ",\"id\":" + json::Quotes(a_c.id) + ",\"access\":" + json::Quotes(a_c.access) + ",\"refresh\":" + json::Quotes(a_c.renew) + ",\"until\":" + std::to_string(a_c.until) + "}";
		DATA_BLOB origin{ static_cast<DWORD>(t.size()), reinterpret_cast<BYTE*>(t.data()) }, stop{};
		const bool ok = CryptProtectData(&origin, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &stop);
		SecureZeroMemory(t.data(), t.size());
		if (!ok) {
			return false;
		}
		std::error_code ec;
		std::filesystem::create_directories(a_p.parent_path(), ec);
		auto fresh = a_p;
		fresh += ".new";
		std::ofstream f(fresh, std::ios::binary | std::ios::trunc);
		f.write(reinterpret_cast<const char*>(stop.pbData), stop.cbData);
		f.close();
		LocalFree(stop.pbData);
		// All or nothing: losing what renews the sign-in halfway through a write would force the person to sign in again.
		return !f.fail() && MoveFileExW(fresh.c_str(), a_p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
	}

	// ------------------------------------------------------------ the sign-in
	struct Attempt
	{
		std::string stateOf, only, proof, comeBack;  // return address = http://127.0.0.1:<port>/auth/callback
	};
	inline bool Begin(Attempt& a_t, int a_port)
	{
		a_t = { Base64Url(DrawLots(32)), Base64Url(DrawLots(32)), Base64Url(DrawLots(48)), "http://127.0.0.1:" + std::to_string(a_port) + "/auth/callback" };
		return a_t.stateOf.size() == 43 && a_t.only.size() == 43 && a_t.proof.size() == 64;
	}
	inline std::string Login(const std::string& a_emitter, const Account& a_c, const Attempt& a_t)
	{
		const bool fresh = a_c.clientId.empty();
		const auto card = Url(a_c.id);
		const bool fits = !card.empty() && card.size() < 1200;  // Windows does not open in the browser an address longer than 2083 letters; without this the page only asks which account
		return a_emitter + "/api/accounts/authorize?client_id=" + Url(fresh ? FRESH : a_c.clientId) + (fresh ? "&agent_name_hint=" + Url(MENU_ID) : fits ? "&id_token_hint=" + card : "") + "&ext_agent_host_id=" + Url(a_c.pc) + "&response_type=code&redirect_uri=" + Url(a_t.comeBack) + "&scope=" + Url(SCOPE) + "&resource=" + Url(RESOURCE) + "&state=" + a_t.stateOf + "&nonce=" + a_t.only + "&code_challenge_method=S256&code_challenge=" + Base64Url(Sha256(a_t.proof));
	}

	// ------------------------------------------------------------ who came in
	// a_n and a_e: the public key, in bytes. RS256 is the only way OpenAI uses.
	inline bool Signed(std::string_view a_saying, std::string_view a_signature, const std::string& a_n, const std::string& a_e)
	{
		if (a_n.size() < 256 || a_n.size() > 1024 || a_e.empty() || a_e.size() > 8 || a_signature.size() != a_n.size()) {
			return false;
		}
		BCRYPT_RSAKEY_BLOB h{ BCRYPT_RSAPUBLIC_MAGIC, static_cast<ULONG>(a_n.size() * 8), static_cast<ULONG>(a_e.size()), static_cast<ULONG>(a_n.size()), 0, 0 };
		auto b = std::string(reinterpret_cast<const char*>(&h), sizeof(h)) + a_e + a_n;
		BCRYPT_KEY_HANDLE k = nullptr;
		if (BCryptImportKeyPair(BCRYPT_RSA_ALG_HANDLE, nullptr, BCRYPT_RSAPUBLIC_BLOB, &k, reinterpret_cast<PUCHAR>(b.data()), static_cast<ULONG>(b.size()), 0) != 0) {
			return false;
		}
		auto r = Sha256(a_saying);
		BCRYPT_PKCS1_PADDING_INFO p{ BCRYPT_SHA256_ALGORITHM };
		const bool ok = r.size() == 32 && BCryptVerifySignature(k, &p, reinterpret_cast<PUCHAR>(r.data()), 32, reinterpret_cast<PUCHAR>(const_cast<char*>(a_signature.data())), static_cast<ULONG>(a_signature.size()), BCRYPT_PAD_PKCS1) == 0;
		BCryptDestroyKey(k);
		return ok;
	}

	// Checks the card of who came in. a_keys = the JSON with the public keys. Returns the account, or empty if something does not match.
	inline std::string Check(const std::string& a_id, const std::string& a_keys, const std::string& a_emitter, const std::string& a_client, const std::string& a_only, long long a_now)
	{
		const auto p1 = a_id.find('.'), p2 = p1 == a_id.npos ? p1 : a_id.find('.', p1 + 1);
		if (p2 == a_id.npos || a_id.find('.', p2 + 1) != a_id.npos) {
			return {};
		}
		std::string c, d, signature;
		json::ValueOf headerText, v, ch;
		if (!FromBase64Url(std::string_view(a_id).substr(0, p1), c) || !FromBase64Url(std::string_view(a_id).substr(p1 + 1, p2 - p1 - 1), d) || !FromBase64Url(std::string_view(a_id).substr(p2 + 1), signature) || !json::Reader(c).Read(headerText) || !json::Reader(d).Read(v) || !json::Reader(a_keys).Read(ch) || headerText["alg"].text != "RS256") {
			return {};
		}
		bool isSigned = false;
		for (const auto& k : ch["keys"].list) {
			std::string n, e;
			if (k["kty"].text == "RSA" && k["kid"].text == headerText["kid"].text && FromBase64Url(k["n"].text, n) && FromBase64Url(k["e"].text, e)) {
				isSigned = isSigned || Signed(std::string_view(a_id).substr(0, p2), signature, n, e);
			}
		}
		bool mine = v["aud"].text == a_client;
		for (const auto& a : v["aud"].list) {
			mine = mine || a.text == a_client;
		}
		constexpr long long SLACK = 300;  // the clock of the PC may be a little off
		const bool right = isSigned && mine && !a_client.empty() && v["iss"].text == a_emitter && !a_only.empty() && v["nonce"].text == a_only && static_cast<long long>(v["exp"].number) > a_now - SLACK;
		return right ? v["sub"].text : std::string{};
	}

	// What comes back from exchanging the code or from the renewal. False = no good.
	inline bool ReadExchange(const std::string& a_b, long long a_now, Account& a_c, bool& a_canSpend)
	{
		json::ValueOf v;
		if (!json::Reader(a_b).Read(v) || v["access_token"].text.empty()) {
			return false;
		}
		a_c.access = v["access_token"].text;
		a_c.renew = v["refresh_token"].text.empty() ? a_c.renew : v["refresh_token"].text;
		a_c.id = v["id_token"].text.empty() ? a_c.id : v["id_token"].text;
		a_c.until = a_now + static_cast<long long>(v["expires_in"].number > 0 ? v["expires_in"].number : 3600);
		a_canSpend = HasWord(v["scope"].text, USE);
		return true;
	}
	// The sign-in is over for good, and only signing in again solves it. Anything else passes: nothing is erased.
	inline bool Finished(const std::string& a_b)
	{
		json::ValueOf v;
		if (!json::Reader(a_b).Read(v)) {
			return false;
		}
		for (const auto* c : { &v["error"].text, &v["error"]["code"].text, &v["code"].text }) {
			for (const auto* e : { "invalid_grant", "invalid_refresh_token", "token_expired", "refresh_token_expired", "refresh_token_invalidated", "refresh_token_reused" }) {
				if (*c == e) {
					return true;
				}
			}
		}
		return false;
	}
}
