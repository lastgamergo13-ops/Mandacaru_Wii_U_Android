#pragma once
// Mandacaru (diagnostico): traz para o log.txt o que o driver Mesa/Turnip escreve. O Mesa grava num arquivo proprio
// (MESA_LOG=file), lido aqui aos poucos. So aparece o que o driver decide avisar: um desenho errado sem aviso nao e registrado.
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <string>
#include "config/ActiveSettings.h"
#include "Cemu/Logging/CemuLogging.h"

namespace TurnipLog
{
	inline std::mutex s_mutex;
	inline std::streamoff s_offset = 0;
	inline uint32 s_lines = 0;
	inline uint32 s_repeated = 0;
	inline std::string s_lastLine;
	inline bool s_active = false;

	// antes de carregar o driver
	inline void Setup()
	{
		const fs::path path = ActiveSettings::GetUserDataPath("turnip_mesa.log");
		const fs::path previous = ActiveSettings::GetUserDataPath("turnip_mesa_anterior.log");
		std::error_code ec;
		if (fs::exists(path, ec))
		{
			fs::remove(previous, ec);
			fs::rename(path, previous, ec);
			// o fim da execucao anterior ajuda quando o app fechou sozinho
			std::ifstream in(previous);
			std::string line, tail[15];
			uint32 count = 0;
			while (std::getline(in, line))
				tail[count++ % 15] = line;
			for (uint32 i = count > 15 ? count - 15 : 0; i < count; i++)
				cemuLog_log(LogType::Force, "[Turnip anterior] {}", tail[i % 15]);
		}
#if !BOOST_OS_WINDOWS
		setenv("MESA_LOG", "file", 1);
		setenv("MESA_LOG_FILE", _pathToUtf8(path).c_str(), 1);
		s_active = true;
#endif
	}

	// copia as linhas novas do driver para o log (no maximo 600 por execucao)
	inline void Poll()
	{
		if (!s_active)
			return;
		std::lock_guard lock(s_mutex);
		if (s_lines >= 600)
			return;
		std::ifstream in(ActiveSettings::GetUserDataPath("turnip_mesa.log"));
		if (!in)
			return;
		in.seekg(s_offset);
		std::string line;
		while (s_lines < 600 && std::getline(in, line))
		{
			if (in.eof())
				break; // linha ainda incompleta
			s_offset = in.tellg();
			if (line == s_lastLine)
			{
				s_repeated++;
				continue;
			}
			if (s_repeated)
				cemuLog_log(LogType::Force, "[Turnip] (a linha anterior se repetiu {} vezes)", s_repeated);
			s_repeated = 0;
			s_lastLine = line;
			s_lines++;
			cemuLog_log(LogType::Force, "[Turnip] {}", line);
		}
	}
}
