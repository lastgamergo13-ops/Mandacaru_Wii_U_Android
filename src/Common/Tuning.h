/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/. */

#pragma once

// Experiment knobs that can be changed without a new build: "key=value" lines in
//   <user data>/tuning.txt             every game
//   <user data>/tuning_<TITLEID>.txt   one game (16 hex digits, lower case; its values win over tuning.txt)
// Values are numbers (decimal or 0x hex) or on/off/true/false/yes/no (= 1/0). "#" starts a comment.
// The files are read once per process, the first time a knob is asked for, so a change needs the app to be restarted.
// Every value that differs from the built-in default is written to log.txt once ("Tuning: key = value").
//
//   static const bool s_enabled = Tuning::IsOn("my_fix");   // inside a function: reads the file on first use
//
// Do not use it in a namespace scope initializer: those run before the user data path is known.

#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "config/ActiveSettings.h"
#include "Cafe/TitleList/TitleId.h"
#include "Cemu/Logging/CemuLogging.h"

namespace CafeSystem
{
	TitleId GetForegroundTitleId(); // only needed for tuning_<titleid>.txt
}

namespace Tuning
{
	namespace detail
	{
		struct State
		{
			std::once_flag loadOnce;
			std::unordered_map<std::string, sint64> values;
			std::mutex logMutex;
			std::unordered_set<std::string> logged;
		};

		inline State& GetState()
		{
			static State s_state;
			return s_state;
		}

		inline std::string Trim(std::string_view text)
		{
			size_t begin = 0, end = text.size();
			while (begin < end && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r'))
				begin++;
			while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r'))
				end--;
			return std::string(text.substr(begin, end - begin));
		}

		inline bool ParseValue(const std::string& text, sint64& out)
		{
			std::string lower = text;
			for (char& c : lower)
				c = (char)std::tolower((unsigned char)c);
			if (lower == "on" || lower == "true" || lower == "yes")
			{
				out = 1;
				return true;
			}
			if (lower == "off" || lower == "false" || lower == "no")
			{
				out = 0;
				return true;
			}
			try
			{
				size_t used = 0;
				out = std::stoll(text, &used, 0);
				return used == text.size();
			}
			catch (...)
			{
				return false;
			}
		}

		inline void LoadFile(State& state, const fs::path& path)
		{
			std::ifstream file(path);
			if (!file.is_open())
				return;
			size_t count = 0;
			std::string line;
			while (std::getline(file, line))
			{
				const size_t hash = line.find('#');
				if (hash != std::string::npos)
					line.erase(hash);
				const size_t eq = line.find('=');
				if (eq == std::string::npos)
					continue;
				const std::string key = Trim(std::string_view(line).substr(0, eq));
				const std::string value = Trim(std::string_view(line).substr(eq + 1));
				if (key.empty())
					continue;
				sint64 parsed = 0;
				if (!ParseValue(value, parsed))
				{
					cemuLog_log(LogType::Force, "Tuning: ignoring \"{}\": \"{}\" is not a number", key, value);
					continue;
				}
				state.values[key] = parsed;
				count++;
			}
			cemuLog_log(LogType::Force, "Tuning: {} value(s) read from {}", count, _pathToUtf8(path));
		}
	} // namespace detail

	inline sint64 Get(std::string_view key, sint64 defaultValue)
	{
		auto& state = detail::GetState();
		std::call_once(state.loadOnce, [&state] {
			detail::LoadFile(state, ActiveSettings::GetUserDataPath("tuning.txt"));
			const TitleId titleId = CafeSystem::GetForegroundTitleId();
			if (titleId != 0)
				detail::LoadFile(state, ActiveSettings::GetUserDataPath("tuning_{:016x}.txt", titleId));
		});
		const auto it = state.values.find(std::string(key));
		if (it == state.values.end())
			return defaultValue;
		if (it->second != defaultValue)
		{
			std::scoped_lock lock(state.logMutex);
			if (state.logged.insert(std::string(key)).second)
				cemuLog_log(LogType::Force, "Tuning: {} = {} (default {})", key, it->second, defaultValue);
		}
		return it->second;
	}

	inline bool IsOn(std::string_view key, bool defaultValue = true)
	{
		return Get(key, defaultValue ? 1 : 0) != 0;
	}
} // namespace Tuning
