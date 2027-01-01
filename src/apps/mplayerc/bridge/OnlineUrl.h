// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <string>
#include <string_view>

namespace Bridge {
// Page validation and playback memory must agree on the first exact query key.
inline std::string OnlineQueryValue(std::string_view url, std::string_view name)
{
	url = url.substr(0, url.find('#'));
	const auto start = url.find('?');
	if (start == url.npos) { return {}; }
	auto query = url.substr(start + 1);
	while (!query.empty()) {
		const auto end = query.find('&');
		const auto part = query.substr(0, end);
		if (part.size() > name.size() && part[name.size()] == '=' && part.substr(0, name.size()) == name) {
			return std::string(part.substr(name.size() + 1));
		}
		if (end == query.npos) { break; }
		query.remove_prefix(end + 1);
	}
	return {};
}

inline bool IsOnlineIdentifier(std::string_view value)
{
	return !value.empty() && value.size() <= 128 && std::all_of(value.begin(), value.end(), [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
	});
}

// This entry accepts public video-page URLs. It never accepts process arguments or local paths.
bool NormalizeOnlineUrl(std::string_view input, std::string& output, std::string& error);
}
