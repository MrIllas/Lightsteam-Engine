#include "JoltUtilities.h"
#include "Globals.h"

#include <Jolt/Core/Factory.h>
#include <Jolt/RegisterTypes.h>

#include <cstdarg>
#include <cstdio>

namespace
{
	void WriteTrace(const char* format, ...)
	{
		char text[1024];
		va_list arguments;
		va_start(arguments, format);
		vsnprintf(text, sizeof(text), format, arguments);
		va_end(arguments);
		LOG(LOG_TYPE::ATTENTION, "Physics: %s", text);
	}

#ifdef JPH_ENABLE_ASSERTS
	bool ReportAssert(const char* expression, const char* message, const char* file, JPH::uint line)
	{
		LOG(LOG_TYPE::ERRO, "Physics assert: %s %s (%s:%u)", expression, message ? message : "", file, line);
#ifdef _WIN32
		return IsDebuggerPresent() != FALSE;
#else
		return false; // Log assertions without triggering a trap outside the debugger.
#endif
	}
#endif
}

JoltUtilities::Library::Library()
{
	JPH::RegisterDefaultAllocator();
	JPH::Trace = WriteTrace;
	JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = ReportAssert;)
	JPH::Factory::sInstance = new JPH::Factory();
	JPH::RegisterTypes();
}

JoltUtilities::Library::~Library()
{
	JPH::UnregisterTypes();
	delete JPH::Factory::sInstance;
	JPH::Factory::sInstance = nullptr;
}

JPH::Vec3 JoltUtilities::ToJolt(const float3& value)
{
	return JPH::Vec3(value.x, value.y, value.z);
}

JPH::Quat JoltUtilities::ToJolt(const Quat& value)
{
	return JPH::Quat(value.x, value.y, value.z, value.w).Normalized();
}

float3 JoltUtilities::FromJolt(JPH::Vec3Arg value)
{
	return {value.GetX(), value.GetY(), value.GetZ()};
}

Quat JoltUtilities::FromJolt(JPH::QuatArg value)
{
	return {value.GetX(), value.GetY(), value.GetZ(), value.GetW()};
}
