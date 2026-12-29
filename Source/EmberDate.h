#pragma once
#include <chrono>
#include <charconv>
#include <optional>
#include <string_view>

namespace Ember::Date
{
	inline int Digits(std::string_view s)
	{
		unsigned n{};
		auto end = s.data() + s.size();
		auto parsed = std::from_chars(s.data(), end, n);
		return parsed.ec == std::errc{} && parsed.ptr == end ? int(n) : -1;
	}

	inline std::optional<std::chrono::sys_days> Day(std::string_view s)
	{
		using namespace std::chrono;
		if (s.size() != 10 || s[4] != '-' || s[7] != '-') return {};
		int y = Digits(s.substr(0,4)), m = Digits(s.substr(5,2)), d = Digits(s.substr(8,2));
		if (y < 0 || m < 1 || d < 1) return {};
		auto date = year(y)/month(m)/day(d);
		if (!date.ok()) return {};
		return sys_days(date);
	}

	inline std::optional<std::chrono::sys_seconds> UtcSeconds(std::string_view s)
	{
		using namespace std::chrono;
		if (s.size() < 20 || s[10] != 'T' || s[13] != ':' || s[16] != ':' || s.back() != 'Z') return {};
		auto date = Day(s.substr(0,10));
		int h = Digits(s.substr(11,2)), m = Digits(s.substr(14,2)), sec = Digits(s.substr(17,2));
		if (!date || h < 0 || h > 23 || m < 0 || m > 59 || sec < 0 || sec > 59) return {};
		if (s.size() > 20 && (s.size() == 21 || s[19] != '.' ||
			s.substr(20,s.size()-21).find_first_not_of("0123456789") != s.npos)) return {};
		return *date + hours(h) + minutes(m) + seconds(sec);
	}
}
