#include "Loggs.h"
#include <utility>
#include "Globals.h"

#include <atlstr.h>

Loggs* Loggs::instance = nullptr;

Loggs* Loggs::Instance()
{
	if (instance == nullptr)
		instance = new Loggs();
	return instance;
}

bool Loggs::HasInstance()
{
	return instance != nullptr;
}

void Loggs::Delete()
{
	if (instance != nullptr)
		RELEASE(instance);
}

static void WriteLog(const char file[], int line, LOG_TYPE type, LOG_SOURCE source, const char* format, va_list ap)
{
	static char tmpString[4096];
	static char tmpString2[4096];

	// Construct the string from variable arguments
	_vsnprintf_s(tmpString, sizeof(tmpString), _TRUNCATE, format, ap);
	_snprintf_s(tmpString2, sizeof(tmpString2), _TRUNCATE, "\n%s(%d) : %s", file, line, tmpString);
	OutputDebugString(tmpString2);
	if (GetEnvironmentVariableA("LIGHTSTEAM_VK_VALIDATION", nullptr, 0))
		fprintf(stderr, "%s\n", tmpString);

	// Time
	std::string stt;
	CString cstrMessage;
	SYSTEMTIME st;

	GetLocalTime(&st);

	cstrMessage.Format("[%02d:%02d:%02d]", st.wHour, st.wMinute, st.wSecond);

	stt = cstrMessage;

	if (Loggs::HasInstance())
		Loggs::Instance()->AddLog(tmpString, type, stt, source);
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
	if (!text.starts_with('['))
		return false;

	const size_t severityEnd = text.find("] ");
	if (severityEnd == std::string::npos)
		return false;

	return text.compare(severityEnd + 2, strlen(EmberTag), EmberTag) == 0;
}

Loggs::Loggs() = default;

bool Loggs::Entry::Matches(const Entry& other) const
{
	return source == other.source && type == other.type && text == other.text;
}

void Loggs::AddLog(std::string text, LOG_TYPE type, std::string time, LOG_SOURCE source)
{
	if (source == LOG_SOURCE::ENGINE && HasEmberTag(text))
		source = LOG_SOURCE::EMBER;

	const size_t index = entries.size();
	const Entry& latest = entries.emplace_back(std::move(text), type, std::move(time), source);
	for (Group& group : groups)
	{
		if (entries[group.latest].Matches(latest))
		{
			group.latest = index;
			++group.count;
			return;
		}
	}
	groups.push_back({index, 1});
}

const Loggs::Entry& Loggs::Get(size_t index, bool collapse) const
{
	return entries[collapse ? groups[index].latest : index];
}

size_t Loggs::Size(bool collapse) const
{
	return collapse ? groups.size() : entries.size();
}

int Loggs::GetCollapseCount(size_t index) const
{
	return groups[index].count;
}
