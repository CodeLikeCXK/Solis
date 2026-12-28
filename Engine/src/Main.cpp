#include "pch.h"
#include "EditorApplication.h"
#include <crtdbg.h>
#include <cstdlib>
#include <exception>

static LONG WINAPI CrashHandler(EXCEPTION_POINTERS *info)
{
	if (info && info->ExceptionRecord)
		CORE_ERROR("UNHANDLED EXCEPTION code=0x{:08X} addr=0x{:p}", (uint32_t)info->ExceptionRecord->ExceptionCode, info->ExceptionRecord->ExceptionAddress);
	return EXCEPTION_EXECUTE_HANDLER;
}

int main(int argc, char *argv[])
{
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
	_CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
	SetUnhandledExceptionFilter(CrashHandler);
	std::set_terminate([]()
	{
		CORE_ERROR("std::terminate called");
		abort();
	});

	EditorApplication app(argc, argv);
	app.run();
	return 0;
}

#if SOLIS_ENABLE_AGILITY_SDK
#ifdef D3D12_PREVIEW_SDK
	extern "C" { __declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_PREVIEW_SDK_VERSION;}
#else
	extern "C" { __declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_SDK_VERSION;}
#endif
extern "C" { __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\"; }
#endif
