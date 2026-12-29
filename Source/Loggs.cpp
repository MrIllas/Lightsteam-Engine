#include "Loggs.h"
#include "Globals.h"

#include <atlstr.h>

Loggs* Loggs::instance = nullptr;

Loggs* Loggs::Instance()
{
	if (instance == nullptr) instance = new Loggs();
	return instance;
}

bool Loggs::HasInstance()
{
	if (instance == nullptr) return false;
	else return true;
}

void Loggs::Delete()
{
	if (instance != nullptr) RELEASE(instance);
}

static void WriteLog(const char file[], int line, LOG_TYPE type, LOG_SOURCE source, const char* format, va_list ap)
{
	static char tmpString[4096];
	static char tmpString2[4096];

	// Construct the string from variable arguments
	_vsnprintf_s(tmpString, sizeof(tmpString), _TRUNCATE, format, ap);
	_snprintf_s(tmpString2, sizeof(tmpString2), _TRUNCATE, "\n%s(%d) : %s", file, line, tmpString);
	OutputDebugString(tmpString2);
	if (GetEnvironmentVariableA("LIGHTSTEAM_VK_VALIDATION", nullptr, 0)) fprintf(stderr, "%s\n", tmpString);

	// Time
	std::string stt;
	CString cstrMessage;
	SYSTEMTIME st;

	GetLocalTime(&st);

	cstrMessage.Format("[%02d:%02d:%02d]",
		st.wHour,
		st.wMinute,
		st.wSecond);

	stt = cstrMessage;

	if (Loggs::HasInstance()) Loggs::Instance()->AddLog(tmpString, type, stt, source);
}

void LogMessage(const char file[], int line, LOG_TYPE type, const char* format, ...)
{
	va_list ap;
	va_start(ap, format);
	WriteLog(file, line, type, LOG_SOURCE::ENGINE, format, ap);
	va_end(ap);
}

void LogGameMessage(const char file[], int line, LOG_TYPE type, const char* format, ...)
{
	va_list ap;
	va_start(ap, format);
	WriteLog(file, line, type, LOG_SOURCE::GAME, format, ap);
	va_end(ap);
}

bool Loggs::HasEmberTag(const std::string& text)
{
	if (!text.starts_with('[')) return false;

	const size_t severityEnd = text.find("] ");
	if (severityEnd == std::string::npos) return false;

	return text.compare(severityEnd + 2, strlen(EmberTag), EmberTag) == 0;
}

void Loggs::AddLogCollapse(Log log)
{
	for (auto& entry : logCollapse)
	{
		if (entry.log.source == log.source && entry.log.type == log.type && entry.log.log == log.log)
		{
			++entry.count;
			entry.log.time = log.time;
			return;
		}
	}

	LogCollapse logC;
	logC.count = 1;
	logC.log = log;
	logCollapse.emplace_back(logC);
}

void Loggs::AddLog(std::string ss, LOG_TYPE tt, std::string time, LOG_SOURCE source)
{
	Log aux;
	aux.log = ss;
	aux.type = tt;
	aux.time = time;
	aux.source = source == LOG_SOURCE::ENGINE && HasEmberTag(ss) ? LOG_SOURCE::EMBER : source;
	log.emplace_back(aux);
	AddLogCollapse(aux);
}
