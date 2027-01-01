// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Bridge {

// Bind a public referrer origin to exact media URLs, rather than attaching it to all HTTP traffic.
class MediaRequestHeaders {
	std::mutex m_mutex;
	std::set<std::wstring, std::less<>> m_urls;
	std::wstring m_origin;

	static std::wstring_view HttpScheme(std::wstring_view url)
	{
		for (const std::wstring_view scheme : {L"https://", L"http://"}) {
			if (url.size() >= scheme.size() && std::equal(scheme.begin(), scheme.end(), url.begin(), [](wchar_t a, wchar_t b) {
				return a == (b >= L'A' && b <= L'Z' ? b + (L'a' - L'A') : b);
			})) { return scheme; }
		}
		return {};
	}
public:
	bool SetReferer(const std::vector<std::wstring>& urls, std::wstring_view referer)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_urls.clear();
		m_origin.clear();
		if (referer.empty()) { return true; }
		if (referer.size() > 4096 || urls.size() > 8) { return false; }
		for (const auto c : referer) {
			if (c <= 0x20 || c == 0x7f || c == L'"' || c == L'\\') { return false; }
		}
		const auto scheme = HttpScheme(referer);
		const auto start = scheme.size();
		if (!start) { return false; }
		const auto end = referer.find_first_of(L"/?#", start);
		const auto authority = referer.substr(start, end == std::wstring_view::npos ? end : end - start);
		if (authority.empty() || authority.find(L'@') != std::wstring_view::npos) { return false; }
		// Omit paths, fragments and query tokens from the referrer sent to the CDN.
		m_origin = std::wstring(scheme) + std::wstring(authority) + L"/";
		for (const auto& url : urls) {
			if (!HttpScheme(url).empty()) { m_urls.insert(url); }
		}
		return true;
	}
	std::wstring ForUrl(std::wstring_view url)
	{
		const auto origin = RefererForUrl(url);
		return origin.empty() ? std::wstring() : L"Referer: " + origin + L"\r\n";
	}
	std::wstring RefererForUrl(std::wstring_view url)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		return m_urls.find(url) == m_urls.end() ? std::wstring() : m_origin;
	}
};

inline MediaRequestHeaders mediaRequestHeaders;
}
