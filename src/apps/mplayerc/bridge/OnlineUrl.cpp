// SPDX-License-Identifier: GPL-3.0-or-later
#include "OnlineUrl.h"
#include <algorithm>

namespace Bridge {
bool NormalizeOnlineUrl(std::string_view input, std::string& output, std::string& error)
{
	error.clear();
	while (!input.empty() && (input.front() == ' ' || input.front() == '\r' || input.front() == '\n' || input.front() == '\t')) { input.remove_prefix(1); }
	while (!input.empty() && (input.back() == ' ' || input.back() == '\r' || input.back() == '\n' || input.back() == '\t')) { input.remove_suffix(1); }
	if (input.empty() || input.size() > 4096) { error = "Paste a video URL of at most 4096 bytes."; return false; }
	for (const unsigned char c : input) {
		if (c <= 0x20 || c == 0x7f || c == '"' || c == '\\') {
			error = "The URL contains an unsupported character."; return false;
		}
	}
	const auto separator = input.find("://");
	const auto start = separator == input.npos ? 0 : separator + 3;
	const auto end = input.find_first_of("/?#", start);
	std::string origin(input.substr(0, end));
	std::transform(origin.begin(), origin.end(), origin.begin(), [](unsigned char c) {
		return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
	});
	if (!start || (origin.substr(0, separator) != "https" && origin.substr(0, separator) != "http")) {
		error = "Use an HTTP or HTTPS video-page URL."; return false;
	}
	const auto host = std::string_view(origin).substr(start);
	const bool youtube = host == "youtube.com" || host == "www.youtube.com" || host == "m.youtube.com";
	const bool shortYoutube = host == "youtu.be";
	const bool bilibili = host == "bilibili.com" || host == "www.bilibili.com" || host == "m.bilibili.com";
	if (!youtube && !shortYoutube && !bilibili) {
		error = "Use a full Bilibili or YouTube video-page URL (youtu.be is also supported)."; return false;
	}
	if (end == std::string::npos) { error = "The URL does not identify a video."; return false; }
	const auto suffix = input.substr(end);
	const auto path = suffix.substr(0, suffix.find_first_of("?#"));
	const auto hasId = [&path](std::string_view prefix) {
		if (path.substr(0, prefix.size()) != prefix) { return false; }
		auto id = path.substr(prefix.size());
		if (!id.empty() && id.back() == '/') { id.remove_suffix(1); }
		return IsOnlineIdentifier(id);
	};
	const bool watch = youtube && path == "/watch" && IsOnlineIdentifier(OnlineQueryValue(suffix, "v"));
	const bool video = (youtube && (watch || hasId("/shorts/")))
		|| (shortYoutube && hasId("/"))
		|| (bilibili && (hasId("/video/") || hasId("/bangumi/play/")));
	if (!video) { error = "Paste a video-page link rather than a channel or home-page link."; return false; }
	output.assign(input);
	return true;
}
}
