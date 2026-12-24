/*! @file
 * Input latency diagnostics. Define SAKURA_TRACE_INPUT for a diagnostic build.
 * SPDX-License-Identifier: Zlib
 */
#pragma once

#ifdef SAKURA_TRACE_INPUT
#include "window/CInputDispatchScope.h"
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

// Keep disk I/O and formatting out of the message loop.
class CInputLatencyTrace final {
public:
	CInputLatencyTrace(const MSG& msg, int windows, HWND view, HWND miniMap, const char* build) noexcept
		: m_previous(s_active), m_target(msg.hwnd)
	{
		s_active = nullptr;
		if (!CInputDispatchScope::IsActive()) return;

		if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
			m_sourceId = ReadSourceId();
		}
		if (!s_lastInput) {
			::GetSystemTime(&s_session.startedUtc);
			::GetClientRect(view, &s_session.viewRect);
			s_session.miniMapVisible = ::IsWindowVisible(miniMap);
			s_session.build = build;
		}
		m_input = ++s_lastInput;
		s_active = this;
		Record("DispatchBegin", m_target, msg.message, windows, ::GetTickCount() - msg.time);
	}

	~CInputLatencyTrace() noexcept
	{
		if (m_input) Record("DispatchEnd", m_target);
		s_active = m_previous;
	}

	CInputLatencyTrace(const CInputLatencyTrace&) = delete;
	CInputLatencyTrace& operator=(const CInputLatencyTrace&) = delete;

	static LONGLONG Now() noexcept
	{
		LARGE_INTEGER time;
		::QueryPerformanceCounter(&time);
		return time.QuadPart;
	}

	static void Record(const char* name, HWND target, UINT message = 0,
		int windows = 0, DWORD queueAge = 0, LONGLONG start = 0,
		int width = 0, int height = 0, int lines = 0,
		int x = 0, int y = 0, LONGLONG viewTopLine = -1) noexcept
	{
		if (!s_lastInput) return;
		if (s_count == s_records.size()) {
			++s_dropped;
			return;
		}
		const auto end = Now();
		s_records[s_count++] = {name, target, message, windows, queueAge,
			s_active ? s_active->m_input : 0, start ? start : end, end, width, height, lines,
			s_active ? s_active->m_sourceId : 0, x, y, viewTopLine};
	}

	static void RecordViewTop(const char* name, HWND target, LONGLONG viewTopLine) noexcept
	{
		if (s_active) Record(name, target, 0, 0, 0, 0, 0, 0, 0, 0, 0, viewTopLine);
	}

	static bool InDispatch() noexcept { return s_active != nullptr; }
	static bool HasInput() noexcept { return s_lastInput != 0; }
	static HWND Target() noexcept { return s_active ? s_active->m_target : nullptr; }

	static void Flush()
	{
		if (!s_count) return;
		wchar_t directory[MAX_PATH];
		const auto length = ::GetTempPathW(MAX_PATH, directory);
		if (!length || length >= MAX_PATH) {
			::OutputDebugStringW(L"[sakura-input] Could not resolve the temporary directory.\n");
			return;
		}
		const auto path = std::filesystem::path(directory) /
			(L"sakura-input-" + std::to_wstring(::GetCurrentProcessId()) + L".csv");
		std::ofstream output(path);
		LARGE_INTEGER frequency;
		::QueryPerformanceFrequency(&frequency);
		output << "event,hwnd,message,windows,queue_age_ms,input_id,start_qpc,end_qpc,qpc_hz,dropped,"
			"started_utc,pid,build,skip_vscroll_redraw,skip_status,minimap_visible,"
			"view_width_px,view_height_px,session_label,defer_vscroll_redraw,blit_width_px,blit_height_px,paint_lines,source_id,blit_x_px,blit_y_px,view_top_line\n";
		WriteSessionConfig(output, frequency.QuadPart);
		for (size_t i = 0; i < s_count; ++i) {
			const auto& row = s_records[i];
			output << row.name << ',' << row.target << ',' << row.message << ','
				<< row.windows << ',' << row.queueAge << ',' << row.input << ','
				<< row.start << ',' << row.end << ',' << frequency.QuadPart << ','
				<< s_dropped << ",,,,,,,,,,,"
				<< row.width << ',' << row.height << ',' << row.lines << ',' << row.sourceId << ','
				<< row.x << ',' << row.y << ',' << row.viewTopLine << '\n';
		}
		output.close();
		if (!output) ::OutputDebugStringW(L"[sakura-input] Could not write the timeline CSV.\n");
	}

private:
	static DWORD ReadSourceId() noexcept
	{
		// A diagnostic SendInput sender stores the sequence in the low 20 bits.
		constexpr ULONG_PTR sourceIdMask = 0x000fffff;
		constexpr ULONG_PTR sourceIdTag = 0x5a700000;
		const auto extra = static_cast<ULONG_PTR>(::GetMessageExtraInfo());
		return (extra & ~sourceIdMask) == sourceIdTag
			? static_cast<DWORD>(extra & sourceIdMask) : 0;
	}

	struct Session {
		SYSTEMTIME startedUtc;
		RECT viewRect;
		BOOL miniMapVisible;
		const char* build;
	};

	static void WriteSessionConfig(std::ofstream& output, LONGLONG frequency)
	{
		const auto& time = s_session.startedUtc;
		char started[32];
		std::snprintf(started, sizeof(started), "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",
			static_cast<unsigned>(time.wYear), static_cast<unsigned>(time.wMonth),
			static_cast<unsigned>(time.wDay), static_cast<unsigned>(time.wHour),
			static_cast<unsigned>(time.wMinute), static_cast<unsigned>(time.wSecond),
			static_cast<unsigned>(time.wMilliseconds));

		output << "SessionConfig,0,0,0,0,0,0,0," << frequency << ',' << s_dropped << ','
			<< started << ',' << ::GetCurrentProcessId() << ',' << s_session.build << ','
			<< (::GetEnvironmentVariableW(L"SAKURA_TRACE_SKIP_VSCROLL_REDRAW", nullptr, 0) != 0) << ','
			<< (::GetEnvironmentVariableW(L"SAKURA_TRACE_SKIP_STATUS", nullptr, 0) != 0) << ','
			<< (s_session.miniMapVisible != FALSE) << ','
			<< s_session.viewRect.right - s_session.viewRect.left << ','
			<< s_session.viewRect.bottom - s_session.viewRect.top << ",\"";
		for (const char ch : SessionLabel()) {
			if (ch == '"') output.put('"');
			output.put(ch);
		}
		output << "\","
			<< InputLatencyMitigationsEnabled() << ",,,,,,,\n";
	}

	static std::string SessionLabel()
	{
		constexpr auto name = L"SAKURA_TRACE_LABEL";
		const DWORD capacity = ::GetEnvironmentVariableW(name, nullptr, 0);
		if (!capacity) return {};
		std::wstring label(capacity, L'\0');
		const DWORD length = ::GetEnvironmentVariableW(name, label.data(), capacity);
		if (!length || length >= capacity) return {};
		const int wideLength = static_cast<int>(length);
		const int size = ::WideCharToMultiByte(CP_UTF8, 0, label.data(), wideLength,
			nullptr, 0, nullptr, nullptr);
		if (!size) return {};
		std::string utf8(size, '\0');
		::WideCharToMultiByte(CP_UTF8, 0, label.data(), wideLength,
			utf8.data(), size, nullptr, nullptr);
		return utf8;
	}

	inline static thread_local Session s_session{};
	struct Event {
		const char* name;
		HWND target;
		UINT message;
		int windows;
		DWORD queueAge;
		unsigned long long input;
		LONGLONG start;
		LONGLONG end;
		int width;
		int height;
		int lines;
		DWORD sourceId;
		int x;
		int y;
		LONGLONG viewTopLine;
	};
	inline static thread_local CInputLatencyTrace* s_active = nullptr;
	inline static thread_local std::array<Event, 32768> s_records{};
	inline static thread_local size_t s_count = 0;
	inline static thread_local size_t s_dropped = 0;
	inline static thread_local unsigned long long s_lastInput = 0;
	CInputLatencyTrace* m_previous;
	HWND m_target;
	unsigned long long m_input = 0;
	DWORD m_sourceId = 0;
};

class CInputLatencyScope final {
public:
	explicit CInputLatencyScope(const char* name) noexcept
		: CInputLatencyScope(name, CInputLatencyTrace::Target(), CInputLatencyTrace::InDispatch()) {}
	CInputLatencyScope(const char* name, HWND target, bool enabled) noexcept
		: m_name(name), m_target(target), m_start(enabled ? CInputLatencyTrace::Now() : 0) {}
	~CInputLatencyScope() noexcept { Finish(); }

	void Finish(int width = 0, int height = 0, int lines = 0,
		int x = 0, int y = 0, LONGLONG viewTopLine = -1) noexcept
	{
		if (m_start) {
			CInputLatencyTrace::Record(m_name, m_target, 0, 0, 0, m_start, width, height, lines, x, y, viewTopLine);
			m_start = 0;
		}
	}
	CInputLatencyScope(const CInputLatencyScope&) = delete;
	CInputLatencyScope& operator=(const CInputLatencyScope&) = delete;
private:
	const char* m_name;
	HWND m_target;
	LONGLONG m_start;
};

#define INPUT_TRACE_MESSAGE(msg, windows, view, miniMap) CInputLatencyTrace inputMessageTrace(msg, windows, view, miniMap, __DATE__ " " __TIME__)
#define INPUT_TRACE_SCOPE(name, label) CInputLatencyScope name(label)
#define INPUT_TRACE_VIEW_SCOPE(name, label, hwnd) CInputLatencyScope name(label, hwnd, CInputLatencyTrace::HasInput())
#define INPUT_TRACE_VIEW_EVENT(label, hwnd) CInputLatencyTrace::Record(label, hwnd)
#define INPUT_TRACE_FLUSH() CInputLatencyTrace::Flush()
#else
#define INPUT_TRACE_MESSAGE(msg, windows, view, miniMap) ((void)0)
#define INPUT_TRACE_SCOPE(name, label) ((void)0)
#define INPUT_TRACE_VIEW_SCOPE(name, label, hwnd) ((void)0)
#define INPUT_TRACE_VIEW_EVENT(label, hwnd) ((void)0)
#define INPUT_TRACE_FLUSH() ((void)0)
#endif
