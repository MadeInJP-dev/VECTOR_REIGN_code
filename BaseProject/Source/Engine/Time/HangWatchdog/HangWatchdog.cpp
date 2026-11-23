#include "HangWatchdog.h"

#include <ctime>
#include <TlHelp32.h>
#include <DbgHelp.h>

#pragma comment(lib, "dbghelp.lib")

namespace Engine::Time
{
	namespace
	{
		// 書き出す先(作業ディレクトリからの相対)。起動のたびに作り直す
		constexpr const char* HANG_LOG_FILE_PATH = "HangLog.txt";
		constexpr const wchar_t* HANG_DUMP_FILE_PATH = L"HangDump.dmp";

		// 1スレッドでたどる段の上限
		constexpr int MAX_STACK_FRAME = 48;

		// 止まったときに書く印の数
		constexpr size_t MAX_PHASE_LINE = 32;

		//------------------------------------------------------------------
		// 段の印(MarkPhase)
		//
		// 書く側を軽くするため、固定長の輪にアトミックで書くだけ。
		// 読むのは止まった後(書く側が止まっている)なので、書きかけを読むことはまず無い
		//------------------------------------------------------------------
		constexpr size_t PHASE_RING_SIZE = 128;

		struct PhaseEntry
		{
			std::atomic<const char*>	label = nullptr;
			std::atomic<int64_t>		timeNs = 0;
			std::atomic<uint32_t>		threadID = 0;
		};

		std::array<PhaseEntry, PHASE_RING_SIZE> g_phaseRing = {};
		std::atomic<uint64_t> g_phaseIndex = 0;

		int64_t NowNs()
		{
			return std::chrono::duration_cast<std::chrono::nanoseconds>(
				std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		std::string FormatText(const char* a_fmt, ...)
		{
			char _buf[1024];
			va_list _args;
			va_start(_args, a_fmt);
			vsnprintf(_buf, sizeof(_buf), a_fmt, _args);
			va_end(_args);
			return _buf;
		}

		std::string ToUTF8(const wchar_t* a_wstr)
		{
			if (a_wstr == nullptr || a_wstr[0] == L'\0') return {};
			const int _size = WideCharToMultiByte(CP_UTF8, 0, a_wstr, -1, nullptr, 0, nullptr, nullptr);
			if (_size <= 1) return {};
			std::string _str(static_cast<size_t>(_size - 1), '\0');
			WideCharToMultiByte(CP_UTF8, 0, a_wstr, -1, _str.data(), _size, nullptr, nullptr);
			return _str;
		}

		//------------------------------------------------------------------
		// 止めたスレッドの段をたどる
		//
		// 相手を止めている間はメモリを確保しない(相手がヒープのロックを握っていると、こちらまで止まる)。
		// x64 の巻き戻し情報(RtlLookupFunctionEntry / RtlVirtualUnwind)で戻り先を固定長の配列へ集めるだけ。
		// 壊れたスタックを読んで例外になっても、そこで打ち切る
		//------------------------------------------------------------------
		int CaptureStackOfContext(CONTEXT a_context, DWORD64* a_pOutAddresses, int a_maxCount)
		{
			int _count = 0;
			__try
			{
				while (_count < a_maxCount && a_context.Rip != 0)
				{
					a_pOutAddresses[_count++] = a_context.Rip;

					DWORD64 _imageBase = 0;
					PRUNTIME_FUNCTION _pFunction = RtlLookupFunctionEntry(a_context.Rip, &_imageBase, nullptr);
					if (_pFunction == nullptr)
					{
						// 巻き戻し情報の無い末端の関数 : 戻り先はスタックの一番上
						a_context.Rip = *reinterpret_cast<DWORD64*>(a_context.Rsp);
						a_context.Rsp += sizeof(DWORD64);
						continue;
					}

					PVOID _handlerData = nullptr;
					DWORD64 _establisherFrame = 0;
					RtlVirtualUnwind(UNW_FLAG_NHANDLER, _imageBase, a_context.Rip, _pFunction,
						&a_context, &_handlerData, &_establisherFrame, nullptr);
				}
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
			}
			return _count;
		}

		// 1スレッドを止めて段を集める。止められなければ 0
		int CaptureThreadStack(HANDLE a_hThread, DWORD64* a_pOutAddresses, int a_maxCount)
		{
			if (SuspendThread(a_hThread) == static_cast<DWORD>(-1)) return 0;

			CONTEXT _context = {};
			_context.ContextFlags = CONTEXT_FULL;
			int _count = 0;
			if (GetThreadContext(a_hThread, &_context))
			{
				_count = CaptureStackOfContext(_context, a_pOutAddresses, a_maxCount);
			}

			ResumeThread(a_hThread);
			return _count;
		}

		// アドレスを「モジュール!関数+ずれ (ファイル:行)」にする
		std::string DescribeAddress(HANDLE a_hProcess, DWORD64 a_address, bool a_isReturnAddress)
		{
			// 戻り先は呼んだ命令の次を指すので、行を引くときは1つ戻す
			const DWORD64 _lookup = a_isReturnAddress ? (a_address - 1) : a_address;

			std::string _text = FormatText("%016llX ", static_cast<unsigned long long>(a_address));

			// モジュール名
			IMAGEHLP_MODULEW64 _module = {};
			_module.SizeOfStruct = sizeof(_module);
			if (SymGetModuleInfoW64(a_hProcess, _lookup, &_module))
			{
				_text += ToUTF8(_module.ModuleName) + "!";
			}

			// 関数名
			alignas(SYMBOL_INFOW) char _symbolBuf[sizeof(SYMBOL_INFOW) + 512 * sizeof(wchar_t)] = {};
			auto* _pSymbol = reinterpret_cast<SYMBOL_INFOW*>(_symbolBuf);
			_pSymbol->SizeOfStruct = sizeof(SYMBOL_INFOW);
			_pSymbol->MaxNameLen = 511;
			DWORD64 _displacement = 0;
			if (SymFromAddrW(a_hProcess, _lookup, &_displacement, _pSymbol))
			{
				_text += ToUTF8(_pSymbol->Name);
				_text += FormatText("+0x%llX", static_cast<unsigned long long>(_displacement));
			}
			else
			{
				_text += "?";
			}

			// ファイルと行
			IMAGEHLP_LINEW64 _line = {};
			_line.SizeOfStruct = sizeof(_line);
			DWORD _lineDisplacement = 0;
			if (SymGetLineFromAddrW64(a_hProcess, _lookup, &_lineDisplacement, &_line))
			{
				_text += FormatText("  (%s:%lu)", ToUTF8(_line.FileName).c_str(), _line.LineNumber);
			}

			return _text;
		}

		// スレッドの名前(SetThreadDescription で付けたもの)
		std::string GetThreadName(HANDLE a_hThread)
		{
			PWSTR _pName = nullptr;
			std::string _name = {};
			if (SUCCEEDED(GetThreadDescription(a_hThread, &_pName)) && _pName)
			{
				_name = ToUTF8(_pName);
				LocalFree(_pName);
			}
			return _name;
		}
	}

	HangWatchdog::~HangWatchdog()
	{
		Release();
	}

	void HangWatchdog::Init(std::function<std::string()> a_describeState)
	{
		Release();

		m_mainThreadID = GetCurrentThreadId();
		m_describeState = std::move(a_describeState);
		m_lastHeartbeatNs.store(0, std::memory_order_release);
		m_frameCount.store(0, std::memory_order_release);

		{
			std::lock_guard _lock(m_mutex);
			m_isRunning = true;
		}
		m_thread = std::thread([this]() { ThreadMain(); });
		SetThreadDescription(m_thread.native_handle(), L"HangWatchdog");
	}

	void HangWatchdog::Release()
	{
		{
			std::lock_guard _lock(m_mutex);
			if (!m_isRunning && !m_thread.joinable()) return;
			m_isRunning = false;
		}
		m_condition.notify_all();
		if (m_thread.joinable()) m_thread.join();

		if (m_file.is_open()) m_file.close();
		if (m_isSymbolReady)
		{
			SymCleanup(GetCurrentProcess());
			m_isSymbolReady = false;
		}
	}

	void HangWatchdog::SetEnabled(bool a_isEnabled)
	{
		// 入れ直したときは今から数える(切っていた間を止まっていたと数えない)。
		// 最初のフレームの前(起動中)は数えないので、まだ鼓動が無ければそのまま
		if (a_isEnabled && !m_isEnabled.load(std::memory_order_acquire)
			&& m_lastHeartbeatNs.load(std::memory_order_acquire) != 0)
		{
			m_lastHeartbeatNs.store(NowNs(), std::memory_order_release);
		}
		m_isEnabled.store(a_isEnabled, std::memory_order_release);
	}

	void HangWatchdog::Heartbeat()
	{
		m_lastHeartbeatNs.store(NowNs(), std::memory_order_release);
		m_frameCount.fetch_add(1, std::memory_order_acq_rel);
	}

	void HangWatchdog::MarkPhase(const char* a_label)
	{
		const uint64_t _index = g_phaseIndex.fetch_add(1, std::memory_order_acq_rel) % PHASE_RING_SIZE;
		PhaseEntry& _entry = g_phaseRing[_index];
		_entry.timeNs.store(NowNs(), std::memory_order_relaxed);
		_entry.threadID.store(GetCurrentThreadId(), std::memory_order_relaxed);
		_entry.label.store(a_label, std::memory_order_release);
	}

	//======================================================================================
	// 見張り
	//--------------------------------------------------------------------------------------
	// 止まったまま : 1回目(FIRST_REPORT_SEC)と2回目(SECOND_REPORT_SEC)を書く。
	// 書いた後に動き出したら、どれだけ止まっていたかを書く
	//======================================================================================
	void HangWatchdog::ThreadMain()
	{
		int64_t _prevTickNs = NowNs();
		int64_t _stallBeatNs = 0;		// 書いた止まりの、止まる前の最後の鼓動(0 なら書いていない)
		int _reportCount = 0;

		while (true)
		{
			{
				std::unique_lock _lock(m_mutex);
				m_condition.wait_for(_lock, std::chrono::milliseconds(CHECK_INTERVAL_MS), [this]() { return !m_isRunning; });
				if (!m_isRunning) break;
			}

			const int64_t _nowNs = NowNs();
			const double _tickSec = static_cast<double>(_nowNs - _prevTickNs) * 1e-9;
			_prevTickNs = _nowNs;

			const int64_t _beatNs = m_lastHeartbeatNs.load(std::memory_order_acquire);
			if (!m_isEnabled.load(std::memory_order_acquire) || _beatNs == 0)
			{
				_stallBeatNs = 0;
				_reportCount = 0;
				continue;
			}

			// 見張り役も止められていた(デバッガで止めた・スリープ) : その間は数えない
			if (_tickSec >= SELF_SUSPEND_SEC)
			{
				// メインスレッドの鼓動と重なっても、どちらも「今」なので構わない
				m_lastHeartbeatNs.store(_nowNs, std::memory_order_release);
				continue;
			}

			// 動き出した : 書いた止まりがあれば、その長さを書く
			if (_stallBeatNs != 0 && _beatNs != _stallBeatNs)
			{
				const double _stalledSec = static_cast<double>(_beatNs - _stallBeatNs) * 1e-9;
				WriteText(FormatText("[Hang] 動き出しました : %.1f 秒止まっていました(長い処理で、固まってはいなかった)\n\n", _stalledSec));
				_stallBeatNs = 0;
				_reportCount = 0;
			}

			const double _stallSec = static_cast<double>(_nowNs - _beatNs) * 1e-9;
			if (_reportCount == 0 && _stallSec >= FIRST_REPORT_SEC)
			{
				_stallBeatNs = _beatNs;
				_reportCount = 1;
				WriteReport(_stallSec, true);
			}
			else if (_reportCount == 1 && _stallSec >= SECOND_REPORT_SEC)
			{
				_reportCount = 2;
				WriteReport(_stallSec, false);
			}
		}
	}

	void HangWatchdog::WriteReport(double a_stallSec, bool a_isWriteDump)
	{
		const HANDLE _hProcess = GetCurrentProcess();
		const int64_t _nowNs = NowNs();

		//------------------------------------------------------------------
		// 先に全スレッドの段を集める(名前引きは後) : 止めている時間を短くするため
		//------------------------------------------------------------------
		struct ThreadStack
		{
			DWORD	threadID = 0;
			std::string name = {};
			std::array<DWORD64, MAX_STACK_FRAME> addresses = {};
			int		count = 0;
		};
		std::vector<ThreadStack> _stackVec = {};
		{
			std::vector<DWORD> _threadIDVec = {};
			const HANDLE _hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
			if (_hSnapshot != INVALID_HANDLE_VALUE)
			{
				THREADENTRY32 _entry = {};
				_entry.dwSize = sizeof(_entry);
				if (Thread32First(_hSnapshot, &_entry))
				{
					do
					{
						if (_entry.th32OwnerProcessID != GetCurrentProcessId()) continue;
						if (_entry.th32ThreadID == GetCurrentThreadId()) continue;
						_threadIDVec.push_back(_entry.th32ThreadID);
					} while (Thread32Next(_hSnapshot, &_entry));
				}
				CloseHandle(_hSnapshot);
			}

			// メインスレッドを先頭に
			std::stable_partition(_threadIDVec.begin(), _threadIDVec.end(), [this](DWORD a_id) { return a_id == m_mainThreadID; });

			_stackVec.reserve(_threadIDVec.size());
			for (const DWORD _threadID : _threadIDVec)
			{
				const HANDLE _hThread = OpenThread(
					THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE, _threadID);
				if (_hThread == nullptr) continue;

				ThreadStack& _stack = _stackVec.emplace_back();
				_stack.threadID = _threadID;
				_stack.name = GetThreadName(_hThread);
				_stack.count = CaptureThreadStack(_hThread, _stack.addresses.data(), MAX_STACK_FRAME);
				CloseHandle(_hThread);
			}
		}

		// ミニダンプ : Visual Studio で開くとスレッドごとの位置と変数が見られる
		std::string _dumpText = {};
		if (a_isWriteDump)
		{
			const HANDLE _hFile = CreateFileW(HANG_DUMP_FILE_PATH, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (_hFile != INVALID_HANDLE_VALUE)
			{
				const auto _type = static_cast<MINIDUMP_TYPE>(
					MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules | MiniDumpWithIndirectlyReferencedMemory);
				const BOOL _isOK = MiniDumpWriteDump(_hProcess, GetCurrentProcessId(), _hFile, _type, nullptr, nullptr, nullptr);
				CloseHandle(_hFile);
				_dumpText = _isOK ? "  ミニダンプ : HangDump.dmp(VS で開いて「ネイティブのみでデバッグ」→ 並列スタック)\n"
					: "  ミニダンプ : 書けませんでした\n";
			}
		}

		// 名前引きの用意(初めて書くときだけ)。PDB は exe の隣を探す
		if (!m_isSymbolReady)
		{
			SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_FAIL_CRITICAL_ERRORS);
			wchar_t _exePath[MAX_PATH] = {};
			GetModuleFileNameW(nullptr, _exePath, MAX_PATH);
			std::wstring _searchPath = std::filesystem::path(_exePath).parent_path().wstring();
			m_isSymbolReady = (SymInitializeW(_hProcess, _searchPath.c_str(), TRUE) != FALSE);
		}

		//------------------------------------------------------------------
		// 書く
		//------------------------------------------------------------------
		std::string _text = {};

		const std::time_t _time = std::time(nullptr);
		std::tm _tm = {};
		localtime_s(&_tm, &_time);
		_text += FormatText("==================================================================\n");
		_text += FormatText("[Hang] メインスレッドが %.1f 秒止まっています(%04d-%02d-%02d %02d:%02d:%02d / フレーム %llu)\n",
			a_stallSec, _tm.tm_year + 1900, _tm.tm_mon + 1, _tm.tm_mday, _tm.tm_hour, _tm.tm_min, _tm.tm_sec,
			static_cast<unsigned long long>(m_frameCount.load(std::memory_order_acquire)));
		_text += _dumpText;

		// 直前に通った段(新しい順)
		_text += "\n直前に通った段(新しい順。M = メインスレッド):\n";
		{
			const uint64_t _end = g_phaseIndex.load(std::memory_order_acquire);
			const uint64_t _count = (std::min)(static_cast<uint64_t>(MAX_PHASE_LINE), (std::min)(_end, static_cast<uint64_t>(PHASE_RING_SIZE)));
			for (uint64_t _i = 0; _i < _count; ++_i)
			{
				const PhaseEntry& _entry = g_phaseRing[(_end - 1 - _i) % PHASE_RING_SIZE];
				const char* _pLabel = _entry.label.load(std::memory_order_acquire);
				if (_pLabel == nullptr) continue;
				const double _agoSec = static_cast<double>(_nowNs - _entry.timeNs.load(std::memory_order_relaxed)) * 1e-9;
				const uint32_t _threadID = _entry.threadID.load(std::memory_order_relaxed);
				_text += FormatText("  %8.3f 秒前 %s %s\n", _agoSec, (_threadID == m_mainThreadID) ? "M" : "W", _pLabel);
			}
		}

		// GPU・読み込みの様子
		if (m_describeState)
		{
			_text += "\n様子:\n";
			_text += m_describeState();
		}

		// スレッドごとの段
		_text += "\nスレッド:\n";
		for (const ThreadStack& _stack : _stackVec)
		{
			const bool _isMain = (_stack.threadID == m_mainThreadID);
			_text += FormatText("--- スレッド %lu%s%s%s ---\n", _stack.threadID,
				_isMain ? " [メイン]" : "",
				_stack.name.empty() ? "" : " ", _stack.name.c_str());
			if (_stack.count == 0)
			{
				_text += "  (たどれませんでした)\n";
				continue;
			}
			for (int _i = 0; _i < _stack.count; ++_i)
			{
				_text += "  " + (m_isSymbolReady
					? DescribeAddress(_hProcess, _stack.addresses[_i], _i > 0)
					: FormatText("%016llX", static_cast<unsigned long long>(_stack.addresses[_i]))) + "\n";
			}
		}
		_text += "\n";

		WriteText(_text);
	}

	void HangWatchdog::WriteText(const std::string& a_text)
	{
		if (!m_file.is_open())
		{
			m_file.open(HANG_LOG_FILE_PATH, std::ios::out | std::ios::trunc | std::ios::binary);
			if (!m_file.is_open()) return;
		}
		m_file << a_text;
		m_file.flush();

		// VS の出力にも出す(長いので見出しだけ)
		const size_t _lineEnd = a_text.find('\n', a_text.find("[Hang]"));
		const std::string _head = a_text.substr(0, (std::min)(a_text.size(), _lineEnd + 1));
		Core::Debug::Internal::OutputDebugStringUTF8(_head.c_str());
	}
}
