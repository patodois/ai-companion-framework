#pragma once
// How much each request to the model cost: only numbers, one line per request, in a file that grows and is never erased.
// Nothing that was said and no key passes through here.
#include <cstdio>
#include <string>
#include <string_view>

namespace cost
{
	constexpr const char* HEADER = "utc,local,session,minute,type,model,route,attempt,result,http,tokens_in,tokens_in_cached,tokens_out,peak,usd\n";

	struct Usage
	{
		int input{ -1 }, cache{ 0 }, output{ 0 };
		bool Came() const { return input >= 0; }  // a request cut in the middle does not say how much it spent
	};

	// Only deepseek-flash at the official address has a price here. Read on 2026-12-29 at api-docs.deepseek.com/quick_start/pricing.
	inline bool HasPrice(std::string_view a_route, std::string_view a_model) { return a_route == "api.deepseek.com" && (a_model == "deepseek-flash" || a_model == "deepseek-v4-flash"); }

	// 01:00-04:00 and 06:00-10:00 UTC, Monday (1) to Friday (5). Chinese holidays, which leave the peak, are not known here.
	inline bool Peak(int a_weekday, int a_hour) { return a_weekday >= 1 && a_weekday <= 5 && ((a_hour >= 1 && a_hour < 4) || (a_hour >= 6 && a_hour < 10)); }

	inline double Dollar(const Usage& a_u, bool a_peak) { return ((a_u.input - a_u.cache) * 0.15 + a_u.cache * 0.003 + a_u.output * 0.60) * (a_peak ? 2.0 : 1.0) / 1e6; }

	// Empty = not known. Zero = a model on this very PC.
	inline std::string Price(std::string_view a_route, std::string_view a_model, bool a_localOne, const Usage& a_u, bool a_peak)
	{
		if (!a_localOne && (!a_u.Came() || !HasPrice(a_route, a_model))) {
			return {};
		}
		char b[32];
		std::snprintf(b, sizeof(b), "%.8f", a_localOne ? 0.0 : Dollar(a_u, a_peak));
		return b;
	}

	// The name of the model and the address come from the menu: nothing in them may become another column.
	inline std::string Field(std::string a_s)
	{
		for (auto& c : a_s) {
			c = c == ',' || c == '"' || static_cast<unsigned char>(c) < ' ' ? ' ' : c;
		}
		return a_s.substr(0, 80);
	}
}
