#include "CommandLine.h"
#include "Scenario/Scenario.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <cstdio>
#include <fmt/format.h>
#include <cassert>
#include <chrono>
#include <cstring>
#include <exception>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
// timeGetTime is unavailable if we use lean and mean
// #define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <objbase.h>
#include <windows.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")

// `small` is used as a type in `windows.h`
#undef small
#endif

#include "Audio/Audio.h"
#include "Config.h"
#include "Date.h"
#include "Economy/Economy.h"
#include "EditorController.h"
#include "Effects/EffectsManager.h"
#include "Entities/EntityManager.h"
#include "Entities/EntityTweener.h"
#include "Environment.h"
#include "Game.h"
#include "GameCommands/GameCommands.h"
#include "GameException.hpp"
#include "GameState.h"
#include "GameStateFlags.h"
#include "HangWatchdog.h"
#include "Graphics/Colour.h"
#include "Graphics/Gfx.h"
#include "Gui.h"
#include "Input.h"
#include "Input/Shortcuts.h"
#include "Intro.h"
#include "Jukebox.h"
#include "Localisation/Formatting.h"
#include "Localisation/LanguageFiles.h"
#include "Localisation/Languages.h"
#include "Localisation/StringIds.h"
#include "Logging.h"
#include "Map/AnimationManager.h"
#include "Map/TileManager.h"
#include "Map/WaveManager.h"
#include "MessageManager.h"
#include "MultiPlayer.h"
#include "Network/DesyncGuard.h"
#include "Network/MultiplayerVersion.h"
#include "Network/Network.h"
#include "Network/SelfTest.h"
#include "Objects/ObjectIndex.h"
#include "Objects/ObjectManager.h"
#include "OpenLoco.h"
#include "Random.h"
#include "S5/S5.h"
#include "Scenario/ScenarioManager.h"
#include "Scenario/ScenarioOptions.h"
#include "SceneManager.h"
#include "Title.h"
#include "Tutorial.h"
#include "Ui.h"
#include "Ui/ProgressBar.h"
#include "Ui/ToolTip.h"
#include "Ui/WindowManager.h"
#include "Vehicles/Vehicle.h"
#include "Vehicles/VehicleManager.h"
#include "ViewportManager.h"
#include "World/CompanyManager.h"
#include "World/IndustryManager.h"
#include "World/StationManager.h"
#include "World/TownManager.h"
#include <OpenLoco/Core/Numerics.hpp>
#include <OpenLoco/Platform/Crash.h>
#include <OpenLoco/Platform/Platform.h>
#include <OpenLoco/Utility/String.hpp>
#include <OpenLoco/Version.hpp>
#include <typeinfo>

using namespace OpenLoco::Ui;
using namespace OpenLoco::Input;
using namespace OpenLoco::Diagnostics;

namespace OpenLoco
{
    using Clock = std::chrono::high_resolution_clock;
    using Timepoint = Clock::time_point;

    static double _accumulator = 0.0;
    static Timepoint _lastUpdate = Clock::now();
    static CrashHandler::Handle _exHandler = nullptr;

#ifdef _WIN32
    // Four crashes in a row left nothing in the log but the line before them, which says only
    // where we were, never where it broke. dbghelp can read the pdb that sits next to the exe,
    // so the log can name the function and the source line instead. Diagnostics only - the
    // filter passes the exception straight on afterwards.
    //
    // Every frame also carries its offset into OpenLoco.exe ("exe+0x..."). A player's machine
    // usually has no pdb, so names come out as <unknown> there - but with the offset, the
    // frame can be resolved afterwards against the pdb of exactly that release.
    // walkThread/readMemory: the hang watchdog walks the main thread from another thread, over
    // a copy of its stack taken while it was suspended (see HangWatchdog.h).
    static void logStackTrace(CONTEXT* context, const char* prefix = "CRASH-STACK", HANDLE walkThread = nullptr, PREAD_PROCESS_MEMORY_ROUTINE64 readMemory = nullptr)
    {
        // DbgHelp is single threaded, and every call here pairs SymInitialize with SymCleanup.
        // The viewport is painted on several threads at once; when a label threw on all of
        // them together (client, 20.11.2026, vehicleOrderUp), one thread cleaned DbgHelp up
        // under another one's StackWalk64 and the process died without a crash line - while
        // the exception itself was caught and harmless.
        static std::mutex dbgHelpLock;
        std::lock_guard<std::mutex> guard(dbgHelpLock);

        const auto process = GetCurrentProcess();
        const auto thread = walkThread != nullptr ? walkThread : GetCurrentThread();
        const auto exeBase = reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr));

        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        if (!SymInitialize(process, nullptr, TRUE))
        {
            Logging::error("{}: no symbols available (SymInitialize failed)", prefix);
            return;
        }

        STACKFRAME64 frame{};
        frame.AddrPC.Offset = context->Rip;
        frame.AddrPC.Mode = AddrModeFlat;
        frame.AddrFrame.Offset = context->Rbp;
        frame.AddrFrame.Mode = AddrModeFlat;
        frame.AddrStack.Offset = context->Rsp;
        frame.AddrStack.Mode = AddrModeFlat;

        for (int depth = 0; depth < 48; ++depth)
        {
            if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, context, readMemory,
                    SymFunctionTableAccess64, SymGetModuleBase64, nullptr))
            {
                break;
            }
            if (frame.AddrPC.Offset == 0)
            {
                break;
            }

            alignas(SYMBOL_INFO) char symbolBuffer[sizeof(SYMBOL_INFO) + MAX_SYM_NAME]{};
            auto* symbol = reinterpret_cast<SYMBOL_INFO*>(symbolBuffer);
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen = MAX_SYM_NAME;

            DWORD64 symbolOffset = 0;
            const char* name = SymFromAddr(process, frame.AddrPC.Offset, &symbolOffset, symbol) ? symbol->Name : "<unknown>";

            const auto pc = frame.AddrPC.Offset;
            const auto moduleBase = SymGetModuleBase64(process, pc);
            const auto where = moduleBase == exeBase ? fmt::format("exe+0x{:x}", pc - exeBase)
                                                     : fmt::format("0x{:x}", pc);

            IMAGEHLP_LINE64 lineInfo{};
            lineInfo.SizeOfStruct = sizeof(lineInfo);
            DWORD lineOffset = 0;
            if (SymGetLineFromAddr64(process, pc, &lineOffset, &lineInfo) && lineInfo.FileName != nullptr)
            {
                Logging::error("{} [{}] {} ({}:{}) [{}]", prefix, depth, name, lineInfo.FileName, lineInfo.LineNumber, where);
            }
            else
            {
                Logging::error("{} [{}] {} +0x{:x} [{}]", prefix, depth, name, symbolOffset, where);
            }
        }

        SymCleanup(process);
    }

    static LONG WINAPI onUnhandledException(EXCEPTION_POINTERS* info)
    {
        if (info != nullptr && info->ExceptionRecord != nullptr && info->ContextRecord != nullptr)
        {
            Logging::error("CRASH: unhandled exception 0x{:x} at 0x{:x}",
                static_cast<uint32_t>(info->ExceptionRecord->ExceptionCode),
                reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress));
            logStackTrace(info->ContextRecord);
        }
        // Let whatever would normally happen still happen.
        return EXCEPTION_CONTINUE_SEARCH;
    }

    static void onTerminate()
    {
        // An exception thrown out of the drawing code and never caught ends up here, and up to
        // now it ended the process without writing a single word about itself.
        try
        {
            if (auto current = std::current_exception())
            {
                std::rethrow_exception(current);
            }
            Logging::error("CRASH: terminate called without an active exception");
        }
        catch (const std::exception& e)
        {
            Logging::error("CRASH: uncaught exception: {}", e.what());
        }
        catch (...)
        {
            Logging::error("CRASH: uncaught exception of unknown type");
        }

        CONTEXT context{};
        RtlCaptureContext(&context);
        logStackTrace(&context);

        std::abort();
    }

    // The type name of a C++ exception, read from the throw information the MSVC runtime hands
    // to RaiseException: ExceptionInformation = { magic, object, ThrowInfo, image base }, and on
    // x64 every pointer inside is relative to that image base. Returns "" if it is not a C++
    // exception or the layout is not what we expect.
    static std::string cppExceptionTypeName(const EXCEPTION_RECORD* record)
    {
        constexpr DWORD kMsvcCppException = 0xE06D7363;
        if (record->ExceptionCode != kMsvcCppException || record->NumberParameters < 4)
        {
            return {};
        }
        const auto base = static_cast<uintptr_t>(record->ExceptionInformation[3]);
        const auto* throwInfo = reinterpret_cast<const uint32_t*>(record->ExceptionInformation[2]);
        if (base == 0 || throwInfo == nullptr || throwInfo[3] == 0)
        {
            return {};
        }
        // ThrowInfo: attributes, pmfnUnwind, pForwardCompat, pCatchableTypeArray
        const auto* catchableTypes = reinterpret_cast<const int32_t*>(base + throwInfo[3]);
        if (catchableTypes[0] < 1)
        {
            return {};
        }
        // CatchableType: properties, pType -> TypeDescriptor { pVFTable, spare, name[] }
        const auto* catchable = reinterpret_cast<const uint32_t*>(base + static_cast<uint32_t>(catchableTypes[1]));
        const auto* typeDescriptor = reinterpret_cast<const char*>(base + catchable[1]);
        return std::string(typeDescriptor + 2 * sizeof(void*));
    }

    // The crash a player hit in the first internet game ("Malformed vehicle. Incorrect subType!")
    // was caught at the top of main(), where the stack it came from is long gone - the log could
    // say what broke but not where. A vectored handler sees every C++ exception the moment it is
    // thrown, before any unwinding, so the stack still leads straight to the culprit.
    // GameException is skipped: the game throws it on purpose every time a save is loaded.
    // Capped, because exceptions that are thrown and caught on purpose would otherwise fill the
    // log; the cap is per run.
    static LONG WINAPI onFirstChanceException(EXCEPTION_POINTERS* info)
    {
        if (info == nullptr || info->ExceptionRecord == nullptr || info->ContextRecord == nullptr)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        const auto type = cppExceptionTypeName(info->ExceptionRecord);
        if (type.empty() || type.find("GameException") != std::string::npos)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        // A C++ exception thrown while this very thread is already writing a stack would try
        // to take the DbgHelp lock a second time.
        static thread_local bool insideHandler = false;
        if (insideHandler)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        static std::atomic<int> logged{ 0 };
        if (logged.fetch_add(1) >= 10)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        insideHandler = true;
        struct ResetFlag
        {
            ~ResetFlag() { insideHandler = false; }
        } resetFlag;
        Logging::warn("THROW-STACK: C++ exception {} thrown, stack at the throw follows", type);
        // StackWalk64 rewrites the context it walks, and this one is still needed to deliver
        // the exception.
        CONTEXT copy = *info->ContextRecord;
        logStackTrace(&copy, "THROW-STACK");
        return EXCEPTION_CONTINUE_SEARCH;
    }

    static void installCrashDiagnostics()
    {
        SetUnhandledExceptionFilter(onUnhandledException);
        AddVectoredExceptionHandler(1, onFirstChanceException);
        std::set_terminate(onTerminate);
    }

    namespace HangWatchdogState
    {
        static constexpr uint64_t kReportAfterMs[] = { 10'000, 30'000, 120'000 };

        static std::atomic<uint64_t> heartbeatMs{ 0 };
        static std::atomic<const char*> phase{ "startup" };
        static HANDLE mainThread = nullptr;
        static ULONG_PTR mainStackLow = 0;
        static ULONG_PTR mainStackHigh = 0;
        // Allocated up front: while the main thread is suspended nothing may allocate - it
        // could be holding the heap lock.
        static std::vector<uint8_t> stackCopy;
        static DWORD64 stackCopyBase = 0;
        static size_t stackCopySize = 0;
    }

    static BOOL CALLBACK readFromStackCopy(HANDLE process, DWORD64 base, PVOID buffer, DWORD size, LPDWORD bytesRead)
    {
        using namespace HangWatchdogState;
        if (base >= stackCopyBase && base + size <= stackCopyBase + stackCopySize)
        {
            std::memcpy(buffer, stackCopy.data() + (base - stackCopyBase), size);
            if (bytesRead != nullptr)
            {
                *bytesRead = size;
            }
            return TRUE;
        }
        // Code and unwind data do not change; read them live.
        SIZE_T got = 0;
        const auto ok = ReadProcessMemory(process, reinterpret_cast<LPCVOID>(base), buffer, size, &got);
        if (bytesRead != nullptr)
        {
            *bytesRead = static_cast<DWORD>(got);
        }
        return ok;
    }

    // Registers and stack of the main thread, taken in the few microseconds it is suspended.
    // Only GetThreadContext and memcpy in between, nothing that could need a lock the main
    // thread might hold.
    static bool captureMainThread(CONTEXT& context)
    {
        using namespace HangWatchdogState;
        if (SuspendThread(mainThread) == static_cast<DWORD>(-1))
        {
            return false;
        }
        context = {};
        context.ContextFlags = CONTEXT_FULL;
        const bool ok = GetThreadContext(mainThread, &context) != FALSE;
        stackCopySize = 0;
        if (ok && context.Rsp >= mainStackLow && context.Rsp < mainStackHigh)
        {
            stackCopyBase = context.Rsp;
            stackCopySize = std::min<size_t>(mainStackHigh - context.Rsp, stackCopy.size());
            std::memcpy(stackCopy.data(), reinterpret_cast<const void*>(context.Rsp), stackCopySize);
        }
        ResumeThread(mainThread);
        return ok;
    }

    static void hangWatchdogLoop()
    {
        using namespace HangWatchdogState;
        size_t reports = 0;
        uint64_t stallStart = 0;
        while (true)
        {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            const auto last = heartbeatMs.load();
            if (last == 0)
            {
                continue;
            }
            const auto now = GetTickCount64();
            const auto stalled = now > last ? now - last : 0;
            if (stalled < kReportAfterMs[0])
            {
                if (reports > 0)
                {
                    Logging::info("HANG-END: the main thread runs again, it stood for about {} s", (last - stallStart) / 1000);
                    reports = 0;
                }
                continue;
            }
            if (reports >= std::size(kReportAfterMs) || stalled < kReportAfterMs[reports])
            {
                continue;
            }
            if (reports == 0)
            {
                stallStart = last;
            }
            ++reports;
            CONTEXT context{};
            if (!captureMainThread(context))
            {
                Logging::error("HANG: the main thread has stood for {} s (phase {}), its stack could not be read", stalled / 1000, phase.load());
                continue;
            }
            Logging::error("HANG: the main thread has stood for {} s (phase {}, tick {}), its stack follows",
                stalled / 1000, phase.load(), ScenarioManager::getScenarioTicks());
            logStackTrace(&context, "HANG-STACK", mainThread, readFromStackCopy);
        }
    }

    void HangWatchdog::start()
    {
        using namespace HangWatchdogState;
        if (mainThread != nullptr)
        {
            return;
        }
        if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &mainThread,
                THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0))
        {
            mainThread = nullptr;
            Logging::warn("HANG: watchdog not started (DuplicateHandle failed)");
            return;
        }
        GetCurrentThreadStackLimits(&mainStackLow, &mainStackHigh);
        stackCopy.resize(std::min<size_t>(mainStackHigh - mainStackLow, 4 * 1024 * 1024));
        heartbeat();
        std::thread(hangWatchdogLoop).detach();
    }

    void HangWatchdog::heartbeat()
    {
        HangWatchdogState::heartbeatMs.store(GetTickCount64());
    }

    void HangWatchdog::setPhase(const char* newPhase)
    {
        HangWatchdogState::phase.store(newPhase);
    }

    void HangWatchdog::logCurrentStack(const char* prefix)
    {
        CONTEXT context{};
        RtlCaptureContext(&context);
        logStackTrace(&context, prefix);
    }
#else
    static void installCrashDiagnostics()
    {
    }

    void HangWatchdog::start() {}
    void HangWatchdog::heartbeat() {}
    void HangWatchdog::setPhase(const char*) {}
    void HangWatchdog::logCurrentStack(const char*) {}
#endif

    static uint16_t _time_since_last_tick; // 0x0050C19C
    static uint32_t _last_tick_time;       // 0x0050C19E

    static int32_t _monthsSinceLastAutosave;

    static void autosaveReset();
    static void multiplayerAutosaveCheck();
    static void tickLogic(int32_t count);
    static void tickLogic();
    static void dateTick();

    // 0x004BE621
    [[noreturn]] void exitWithError(StringId titleStringId, StringId messageStringId)
    {
        char titleBuffer[256] = { 0 };
        char messageBuffer[256] = { 0 };
        StringManager::formatString(titleBuffer, 255, titleStringId);
        StringManager::formatString(messageBuffer, 255, messageStringId);
        Ui::showMessageBox(titleBuffer, messageBuffer);

        exitCleanly();
    }

    // 0x004BE65E
    [[noreturn]] void exitCleanly()
    {
        Audio::close();
        Audio::disposeDSound();
        Ui::disposeCursors();
        Localisation::unloadLanguageFile();

        auto tempFilePath = Environment::getPathNoWarning(Environment::PathId::_1tmp);
        if (fs::exists(tempFilePath))
        {
            auto path8 = tempFilePath.u8string();
            Logging::info("Removing temp file '{}'", path8.c_str());
            fs::remove(tempFilePath);
        }
        CrashHandler::shutdown(_exHandler);

        // Logging should be the last before terminating.
        Logging::shutdown();

        // SDL_Quit();
        exit(0);
    }

    // 0x00441400
    static void startupChecks()
    {
        const auto& config = Config::get();
        if (!config.allowMultipleInstances && !Platform::lockSingleInstance())
        {
            exitWithError(StringIds::game_init_failure, StringIds::loco_already_running);
        }

        // Originally the game would check that all the game
        // files exist are some have the correct checksum. We
        // do not need to do this anymore, the game should work
        // with g1 alone and some objects?
    }

    // 0x004C57C0
    void resetSubsystems()
    {
        Ui::Windows::MapToolTip::reset();

        Colours::initColourMap();
        Ui::WindowManager::init();
        Ui::ViewportManager::init();

        Input::init();
        Input::initMouse();

        // tooltip-related
        Ui::ToolTip::set_52336E(false);

        Ui::Windows::TextInput::cancel();

        // TODO Move this to a more generic, initialise game state function when
        //      we have one hooked / implemented.
        autosaveReset();
    }

    static void initialise()
    {
        _last_tick_time = Platform::getTime();

        std::srand(std::time(nullptr));

        World::TileManager::allocateMapElements();
        Environment::resolvePaths();
        Localisation::enumerateLanguages();
        Localisation::loadLanguageFile();
        startupChecks();

        Gfx::loadG1();
        Gfx::initialise();

        Ui::initialise();
        Ui::initialiseCursors();
        resetSubsystems();
        Gui::init();

        MessageManager::reset();
        Scenario::reset();

        ObjectManager::loadIndex();
        ScenarioManager::loadIndex();

        const auto& cmdLineOptions = getCommandLineOptions();
        if (cmdLineOptions.action == CommandLineAction::intro)
        {
            Intro::state(Intro::State::begin);
        }
        else
        {
            Intro::state(Intro::State::end);
        }

        Title::start();
    }

    static bool loadFile(const fs::path& path)
    {
        auto extension = path.extension().u8string();
        if (Utility::iequals(extension, S5::extensionSC5))
        {
            return Scenario::loadAndStart(path);
        }
        else
        {
            return S5::importSaveToGameState(path, S5::LoadFlags::none);
        }
    }

    static bool loadFile(const std::string& path)
    {
        return loadFile(fs::u8path(path));
    }

    static bool launchGameFromCmdLineOptions()
    {
        const auto& cmdLineOptions = getCommandLineOptions();
        try
        {
            if (cmdLineOptions.action == CommandLineAction::host)
            {
                Network::openServer();
                return loadFile(cmdLineOptions.path);
            }
            else if (cmdLineOptions.action == CommandLineAction::join)
            {
                if (cmdLineOptions.port)
                {
                    return Network::joinServer(cmdLineOptions.address, *cmdLineOptions.port);
                }
                else
                {
                    return Network::joinServer(cmdLineOptions.address);
                }
            }
            else if (!cmdLineOptions.path.empty())
            {
                return loadFile(cmdLineOptions.path);
            }
        }
        catch (const std::exception& e)
        {
            Logging::error("Unable to load park: {}", e.what());
        }
        return false;
    }

    void sub_431695(uint16_t var_F253A0)
    {
        GameCommands::setUpdatingCompanyId(CompanyManager::getControllingId());
        for (auto i = 0; i < var_F253A0; i++)
        {
            MessageManager::sub_428E47();
            WindowManager::dispatchUpdateAll();
        }

        Input::processKeyboardInput();
        WindowManager::update();
        Ui::handleInput();
        CompanyManager::updateOwnerStatus();
    }

    // This is called when the game requested to end the current tick early.
    // This can be caused by loading a new save game or exceptions.
    static void tickInterrupted()
    {
        EntityTweener::get().reset();
        Logging::info("Tick interrupted");
    }

    // 0x0046A794
    static void tick()
    {
        try
        {
            uint32_t time = Platform::getTime();
            _time_since_last_tick = (uint16_t)std::min(time - _last_tick_time, 500U);
            _last_tick_time = time;

            if (Tutorial::state() != Tutorial::State::none)
            {
                _time_since_last_tick = 31;
            }

            GameCommands::resetCommandNestLevel();
            Ui::update();

            {
                // Original called 0x00440DEC here which handled legacy cmd line options
                // like installing scenarios and handling multiplayer.

                Input::handleKeyboard();
                Input::processMouseMovement();
                Audio::update();

               try
            {
                Network::update();
            }
            catch (const std::exception& e)
            {
                Logging::error(">>> Network::update threw: type={} what()={}",
                    typeid(e).name(), e.what());
                throw;  // re-throw so original behavior continues
            }

                if (Intro::isActive())
                {
                    Intro::update();
                    if (Intro::state() == Intro::State::end2)
                    {
                        // Leave the intro BEFORE launching. Loading a save or starting a
                        // scenario ends with GameException::Interrupt, which skipped the old
                        // "state = none" after a successful launch. The intro then stayed in
                        // end2, and on the next frame Intro::updateEnd2() ran Title::reset(),
                        // which loads the title screen map over the game that had just been
                        // loaded and clears the networked flag. Every `host <file>` started
                        // from the command line therefore hosted the title map, with a host
                        // that no longer considered itself networked. Found by the self test:
                        // the host never saw itself as networked and the player company owned
                        // no track at all. If the launch fails, fall back to the title screen
                        // exactly as before.
                        Intro::state(Intro::State::none);
                        if (!launchGameFromCmdLineOptions())
                        {
                            Intro::state(Intro::State::end2);
                        }
                    }
                }
                else
                {
                    uint16_t numUpdates = std::clamp<uint16_t>(_time_since_last_tick / (uint16_t)31, 1, 3);
                    if (WindowManager::find(Ui::WindowType::multiplayer, 0) != nullptr)
                    {
                        numUpdates = 1;
                    }
                    if (SceneManager::isNetworked())
                    {
                        numUpdates = 1;
                    }
                    if (Input::hasPendingMouseInputUpdate())
                    {
                        Input::clearPendingMouseInputUpdate();
                        numUpdates = 1;
                    }
                    else
                    {
                        switch (Input::state())
                        {
                            case State::reset:
                            case State::normal:
                            case State::dropdownActive:
                                if (Input::hasFlag(Flags::viewportScrolling))
                                {
                                    Input::resetFlag(Flags::viewportScrolling);
                                    numUpdates = 1;
                                }
                                break;
                            case State::widgetPressed: break;
                            case State::positioningWindow: break;
                            case State::viewportRight: break;
                            case State::viewportLeft: break;
                            case State::scrollLeft: break;
                            case State::resizing: break;
                            case State::scrollRight: break;
                        }
                    }

                    Ui::WindowManager::setVehiclePreviewRotationFrame(Ui::WindowManager::getVehiclePreviewRotationFrame() + numUpdates);

                    if (SceneManager::isPaused())
                    {
                        // In a networked game only the host may genuinely stop ticking.
                        // A client's pace already comes from the server through
                        // shouldProcessTick(), so it can never outrun the host - and game
                        // commands carry the tick they have to be executed on, which is
                        // always a little in the future. A client that stops ticking
                        // therefore never reaches the command that would unpause it, and
                        // every command after that piles up unexecuted: its world freezes
                        // while the host keeps building. Pause on a client is expressed by
                        // the host's tick standing still, not by the client stopping.
                        if (!SceneManager::isNetworked() || SceneManager::isNetworkHost())
                        {
                            numUpdates = 0;

                            // tickLogic() is where the network command pump lives, so with
                            // numUpdates at 0 the host would never run its own queued
                            // unpause either. Pump the queue here, without advancing the
                            // simulation.
                            if (SceneManager::isNetworked())
                            {
                                Network::processGameCommands(ScenarioManager::getScenarioTicks());
                            }
                        }
                    }
                    uint16_t var_F253A0 = std::max<uint16_t>(1, numUpdates);
                    SceneManager::setSceneAge(std::min(0xFFFF, (int32_t)SceneManager::getSceneAge() + var_F253A0));
                    if (SceneManager::getGameSpeed() != GameSpeed::Normal)
                    {
                        numUpdates *= 3;
                        if (SceneManager::getGameSpeed() != GameSpeed::FastForward)
                        {
                            numUpdates *= 3;
                        }
                    }

                    // Catch up to server (usually after we have just joined the game).
                    // Signed on purpose: getServerTick() can briefly be lower than our own
                    // tick, and the unsigned subtraction used to wrap around to a huge
                    // positive value and trigger a bogus catch-up.
                    const int32_t numTicksBehind = static_cast<int32_t>(Network::getServerTick() - ScenarioManager::getScenarioTicks());
                    if (numTicksBehind > 4)
                    {
                        if (SceneManager::isNetworked())
                        {
                            // The old hard limit of 4 ticks per frame was below the 9 ticks
                            // per frame a host produces at ExtraFastForward, so a client
                            // could never close the gap: it kept falling further behind for
                            // as long as fast forward was on and then crawled back at 4
                            // ticks per frame afterwards. Let it actually catch up.
                            numUpdates = static_cast<uint16_t>(std::clamp(numTicksBehind, 4, 32));
                        }
                        else
                        {
                            numUpdates = 4;
                        }
                    }

                    // Lockstep flow control. A host on fast forward produces up to nine
                    // ticks per frame, which is far more than a client can simulate and
                    // acknowledge, so the client falls behind without any chance of ever
                    // catching up - the gap only closes once the host slows down again.
                    // Hold the host back whenever it gets too far ahead of its slowest
                    // client; the clients then stay within a fraction of a second and fast
                    // forward simply runs at the speed the whole session can sustain.
                    constexpr uint32_t kMaxHostLeadTicks = 240;
                    if (SceneManager::isNetworked() && SceneManager::isNetworkHost()
                        && Network::getHostLeadTicks() > kMaxHostLeadTicks)
                    {
                        numUpdates = 0;

                        // Exactly the same trap as with pause: tickLogic() is what executes
                        // and broadcasts the queued game commands. Simply stopping it would
                        // leave the clients waiting forever for commands that are never
                        // sent, so they could never catch up - which is the one thing this
                        // brake exists to make happen. Keep the pump running.
                        Network::processGameCommands(ScenarioManager::getScenarioTicks());
                    }

                    // Throughput probe. When a client is catching up this says once per
                    // second how many ticks per frame it is actually allowed to run and how
                    // many frames it manages, which distinguishes "the catch-up limit is
                    // capping us" from "the machine simply cannot simulate any faster".
                    if (SceneManager::isNetworked())
                    {
                        static uint32_t tickRateLogTime = 0;
                        static uint32_t framesSinceLog = 0;
                        static uint32_t ticksSinceLog = 0;
                        framesSinceLog++;
                        ticksSinceLog += numUpdates;

                        const auto tickRateNow = Platform::getTime();
                        if (tickRateNow - tickRateLogTime >= 1000)
                        {
                            if (tickRateLogTime != 0 && numTicksBehind > 4)
                            {
                                Logging::info("NET-RATE: numUpdates={} frames/s={} ticks/s={} ticksBehind={}",
                                    numUpdates, framesSinceLog, ticksSinceLog, numTicksBehind);
                            }
                            tickRateLogTime = tickRateNow;
                            framesSinceLog = 0;
                            ticksSinceLog = 0;
                        }
                    }

                    tickLogic(numUpdates);

                    getGameState().var_014A++;
                    if (SceneManager::isEditorMode())
                    {
                        EditorController::tick();
                    }

                    Audio::playBackgroundMusic();

                    sub_431695(var_F253A0);

                    // After the input handling on purpose: the self test acts like a player,
                    // so its commands have to come from where a player's commands come from.
                    Network::SelfTest::update();
                    Network::DesyncGuard::update();
                    multiplayerAutosaveCheck();
                }
            }
        }
        catch (GameException)
        {
            // Premature end of current tick; use a different message to indicate it's from C++ code
            tickInterrupted();
            return;
        }
    }

    static void tickLogic(int32_t count)
    {
        for (int32_t i = 0; i < count; i++)
        {
            HangWatchdog::heartbeat();
            tickLogic();
        }
    }

    // 0x0046ABCB
    static void tickLogic()
    {
        if (!Network::shouldProcessTick(ScenarioManager::getScenarioTicks() + 1))
        {
            // We are not allowed to advance past the server yet. The command pump still has
            // to run though, because a command is stamped with the tick it must execute on
            // and the client regularly ends up standing exactly ON that tick: it is only
            // ever allowed to advance up to the pending command's tick, and then this early
            // return used to skip the pump entirely. The command that would let localTick
            // move forward was itself waiting for localTick to move forward - a standstill
            // with no way out, which looked like "I build, the other side sees it, I don't".
            Network::processGameCommands(ScenarioManager::getScenarioTicks());
            return;
        }

        // Per subsystem rng trace. A lockstep desync can only be pinned down by finding
        // where the two instances' rng streams first part ways, so record the state after
        // every step of every tick. Compare the two logs: the first TICK-TRACE line that
        // differs names the tick, and the first column that differs names the step that
        // diverged. Networked games only, and the line is deliberately compact - this runs
        // 40 times a second.
        char rngTrace[224];
        int rngTraceLen = 0;
        const bool traceRng = SceneManager::isNetworked() && Config::get().networkDesyncTrace;

        const auto traceRngStep = [&]() {
            if (traceRng && rngTraceLen < static_cast<int>(sizeof(rngTrace)) - 12)
            {
                rngTraceLen += std::snprintf(rngTrace + rngTraceLen, sizeof(rngTrace) - rngTraceLen,
                    "%08x ", getGameState().rng.srand_0());
            }
        };

        ScenarioManager::setScenarioTicks(ScenarioManager::getScenarioTicks() + 1);
        ScenarioManager::setScenarioTicks2(ScenarioManager::getScenarioTicks2() + 1);

        // The first run of this trace showed the two sides already differing in the very
        // first column, with the previous tick still identical all the way to its last
        // column - so whatever diverges happens between two ticks, not inside one. These
        // two samples split that gap: anything between 'preCmd' and 'postCmd' is the
        // replicated game commands being executed, while a difference already at 'preCmd'
        // means it happened outside the tick entirely - which would point at the extra
        // local query pass a client runs when it sends a command.
        traceRngStep();
        // processGameCommands() takes the last COMPLETED tick, not the one starting now. A
        // command stamped T runs "after tick T finished, before T+1 simulates" on every
        // instance. The host used to stamp in-tick commands with the tick that was starting
        // (T+1) but commands it ran outside a tick - paused, or held back by the lead brake -
        // with the already finished tick T. A client that was behind ran those at the START
        // of tick T, one full tick earlier than the host: a real desync, every time the
        // brake engaged while a command came in (02:54, 20.11.2026, client 241 ticks behind
        // because an expense prompt was open).
        Network::processGameCommands(ScenarioManager::getScenarioTicks() - 1);
        traceRngStep();

        recordTickStartPrng();
        World::TileManager::defragmentTilePeriodic();

        // Back up the `madeAnyChanges` variable to ensure we only capture user changes
        bool userMadeAnyChanges = Scenario::getOptions().madeAnyChanges;

        // A tick step should be well under a millisecond. Anything past this is either a
        // pathological case in that subsystem or an outright hang, and when the game locks
        // up the last line in the log names the culprit instead of leaving us guessing.
        constexpr int64_t kSlowTickStepMs = 250;

        #define TRY_TICK(name, code)                                                                             \
            try                                                                                                  \
            {                                                                                                    \
                const auto stepStart = std::chrono::steady_clock::now();                                         \
                code;                                                                                            \
                traceRngStep();                                                                                  \
                const auto stepMs = std::chrono::duration_cast<std::chrono::milliseconds>(                       \
                    std::chrono::steady_clock::now() - stepStart)                                                \
                                        .count();                                                                \
                if (stepMs >= kSlowTickStepMs)                                                                   \
                {                                                                                                \
                    Logging::warn("TICK-SLOW: {} took {}ms at tick {}", name, stepMs,                             \
                        ScenarioManager::getScenarioTicks());                                                    \
                }                                                                                                \
            }                                                                                                    \
            catch (const std::exception& e)                                                                      \
            {                                                                                                    \
                Logging::error("TICK-DEBUG: {} threw: {}", name, e.what());                                      \
                throw;                                                                                           \
            }

        // Everything below is world simulation: it runs identically on every instance out
        // of the same synchronised state, so any game command it issues must be applied
        // locally rather than sent over the network. Town growth, tree propagation and the
        // building lifecycle all issue commands, and replicating them had every instance
        // asking the others to build what they were all already building.
        //
        // CompanyManager is left OUTSIDE the scope because it also handles player-facing
        // work. The company AI inside it opens its own WorldSimulationScope around
        // aiThink(); see CompanyManager::update for why the AI has to run on every
        // instance rather than only on the host.
        {
            GameCommands::WorldSimulationScope worldSim;

            TRY_TICK("dateTick", dateTick());
            TRY_TICK("TileManager::update", World::TileManager::update());
            TRY_TICK("WaveManager::update", World::WaveManager::update());
            TRY_TICK("TownManager::update", TownManager::update());
            TRY_TICK("IndustryManager::update", IndustryManager::update());
            TRY_TICK("VehicleManager::update", VehicleManager::update());
            TRY_TICK("StationManager::update", StationManager::update());
            TRY_TICK("EffectsManager::update", EffectsManager::update());
        }

        TRY_TICK("CompanyManager::update", CompanyManager::update());

        {
            GameCommands::WorldSimulationScope worldSim;

            TRY_TICK("AnimationManager::update", World::AnimationManager::update());
            TRY_TICK("Audio::update", Audio::update());
            TRY_TICK("Title::update", Title::update());
        }

        if (traceRng)
        {
            // Columns: preCmd postCmd date tile wave town industry vehicle station effects company animation audio title
            // The trailing v= is a checksum over the vehicle heads. The rng columns only
            // reveal a divergence once it reaches a random draw, while this shows whether
            // the vehicles themselves had already drifted apart beforehand.
            // The balance rides along: it is the one piece of state that has drifted while
            // commands and rng stayed identical, so it needs its own column.
            int64_t controllingCash = 0;
            if (auto* playerCompany = CompanyManager::get(CompanyManager::getControllingId()); playerCompany != nullptr)
            {
                controllingCash = playerCompany->cash.asInt64();
            }

            Logging::info("TICK-TRACE {} {} v={:08x} $={} {}", ScenarioManager::getScenarioTicks(), rngTrace,
                VehicleManager::computeStateChecksum(), controllingCash, VehicleManager::describeState());
        }

        #undef TRY_TICK

        // Self test snapshots are taken here, at the same point of the same tick on every
        // instance, so that the two save files describe exactly the same moment.
        Network::onTickEnd(ScenarioManager::getScenarioTicks());
        Network::SelfTest::onTickEnd(ScenarioManager::getScenarioTicks());

        Scenario::getOptions().madeAnyChanges = userMadeAnyChanges;

        auto& lastLoadError = S5::getLastLoadError();
        if (lastLoadError.errorCode != 0)
        {
            if (lastLoadError.errorCode != -3)
            {
                StringId title = lastLoadError.errorMessage;
                StringId message = StringIds::null;
                Ui::Windows::Error::open(title, message);
            }
            else
            {
                Ui::Windows::ObjectLoadError::open(lastLoadError.objectList);
            }
            S5::resetLastLoadError();
        }
    }

    static void autosaveReset()
    {
        _monthsSinceLastAutosave = 0;
    }

    static void autosaveClean()
    {
        try
        {
            auto autosaveDirectory = Environment::getPath(Environment::PathId::autosave);
            if (fs::is_directory(autosaveDirectory))
            {
                std::vector<fs::path> autosaveFiles;

                // Collect all the autosave files
                for (auto& f : fs::directory_iterator(autosaveDirectory))
                {
                    if (f.is_regular_file())
                    {
                        auto& path = f.path();
                        auto filename = path.filename().u8string();
                        if (Utility::startsWith(filename, "autosave_") && Utility::endsWith(filename, S5::extensionSV5, true))
                        {
                            autosaveFiles.push_back(path);
                        }
                    }
                }

                auto amountToKeep = static_cast<size_t>(std::max(1, Config::get().autosaveAmount));
                if (autosaveFiles.size() > amountToKeep)
                {
                    // Sort them by name (which should correspond to date order)
                    std::sort(autosaveFiles.begin(), autosaveFiles.end());

                    // Delete excess files
                    auto numToDelete = autosaveFiles.size() - amountToKeep;
                    for (size_t i = 0; i < numToDelete; i++)
                    {
                        auto path8 = autosaveFiles[i].u8string();
                        Logging::info("Deleting old autosave: {}", path8.c_str());
                        fs::remove(autosaveFiles[i]);
                    }
                }
            }
        }
        catch (const std::exception& e)
        {
            Logging::error("Unable to clean autosaves: {}", e.what());
        }
    }

    // Set by simulateGame(): a headless run of someone's save must not write into, and above
    // all not clean up, the player's real autosave folder.
    static bool _isSimulating = false;

    static void autosave()
    {
        // The self test runs two instances on the player's own profile, and "simulate" plays a
        // copy of a real save. Both used to autosave into save\autosave, and autosaveClean()
        // then deleted the player's oldest real autosaves (it happened twice on 20.11.2026).
        if (Network::SelfTest::isEnabled() || _isSimulating)
        {
            Logging::info("AUTOSAVE-SKIP: not autosaving in {}", _isSimulating ? "simulate" : "the self test");
            return;
        }

        // Format filename
        auto time = std::time(nullptr);
        auto localTime = std::localtime(&time);
        char filename[64];
        snprintf(
            filename,
            sizeof(filename),
            "autosave_%04u-%02u-%02u_%02u-%02u-%02u%s",
            localTime->tm_year + 1900,
            localTime->tm_mon + 1,
            localTime->tm_mday,
            localTime->tm_hour,
            localTime->tm_min,
            localTime->tm_sec,
            S5::extensionSV5);

        try
        {
            auto autosaveDirectory = Environment::getPath(Environment::PathId::autosave);
            Environment::autoCreateDirectory(autosaveDirectory);

            auto autosaveFullPath = autosaveDirectory / filename;

            auto autosaveFullPath8 = autosaveFullPath.u8string();
            Logging::info("Autosaving game to {}", autosaveFullPath8.c_str());
            S5::exportGameStateToFile(autosaveFullPath, S5::SaveFlags::isAutosave | S5::SaveFlags::noWindowClose);
        }
        catch (const std::exception& e)
        {
            Logging::error("Unable to autosave game: {}", e.what());
        }
    }

    // In a networked game the monthly autosave is replaced by one on the wall clock: on fast
    // forward a game month passes in a few seconds, and both machines then wrote the whole
    // world to disk every eight seconds or so (seen in the logs of the first internet game).
    static void multiplayerAutosaveCheck()
    {
        static uint32_t lastAutosaveMs = 0;
        const auto minutes = Config::get().mpAutosaveMinutes;
        if (!SceneManager::isNetworked() || SceneManager::isTitleMode() || minutes <= 0)
        {
            lastAutosaveMs = 0;
            return;
        }
        const auto now = Platform::getTime();
        if (lastAutosaveMs == 0)
        {
            lastAutosaveMs = now;
            return;
        }
        if (now - lastAutosaveMs >= static_cast<uint32_t>(minutes) * 60 * 1000)
        {
            lastAutosaveMs = now;
            autosave();
            autosaveClean();
        }
    }

    static void autosaveCheck()
    {
        _monthsSinceLastAutosave++;

        if (SceneManager::isNetworked())
        {
            return;
        }

        if (!SceneManager::isTitleMode())
        {
            auto freq = Config::get().autosaveFrequency;
            if (freq > 0 && _monthsSinceLastAutosave >= freq)
            {
                // On fast forward a game month passes in a few seconds. A client that lost its
                // server drops back to a single player game and was still on extra fast forward:
                // it autosaved every eight seconds, and autosaveClean() deleted one real autosave
                // each time until none of them was left (client log of the third internet game).
                // While fast forwarding, the wall clock rule of the network game applies instead.
                static uint32_t lastFastAutosaveMs = 0;
                const auto now = Platform::getTime();
                const auto minutes = std::max(1, Config::get().mpAutosaveMinutes);
                if (SceneManager::getGameSpeed() != GameSpeed::Normal)
                {
                    if (lastFastAutosaveMs != 0 && now - lastFastAutosaveMs < static_cast<uint32_t>(minutes) * 60 * 1000)
                    {
                        Logging::info("AUTOSAVE-SKIP: month due, but the last autosave was {} s ago on fast forward (minimum {} min)",
                            (now - lastFastAutosaveMs) / 1000, minutes);
                        return;
                    }
                }
                lastFastAutosaveMs = now;
                autosave();
                autosaveClean();
                autosaveReset();
            }
        }
    }

    // 0x004968C7
    static void dateTick()
    {
        if (Game::hasFlags(GameStateFlags::tileManagerLoaded) && !SceneManager::isEditorMode())
        {
            if (updateDayCounter())
            {
                StationManager::updateDaily();
                VehicleManager::updateDaily();
                IndustryManager::updateDaily();
                MessageManager::updateDaily();
                WindowManager::updateDaily();

                auto yesterday = calcDate(getCurrentDay() - 1);
                auto today = calcDate(getCurrentDay());
                setDate(today);
                Scenario::updateSnowLine(today.dayOfYear);
                Ui::Windows::TimePanel::invalidateFrame();

                if (today.month != yesterday.month)
                {
                    // End of every month
                    Scenario::getObjectiveProgress().monthsInChallenge++;
                    TownManager::updateMonthly();
                    IndustryManager::updateMonthly();
                    CompanyManager::updateMonthly1();
                    CompanyManager::updateMonthlyHeadquarters();
                    VehicleManager::updateMonthly();

                    if (today.year <= 2029)
                    {
                        Economy::updateMonthly();
                    }

                    // clang-format off
                    if (today.month == MonthId::january ||
                        today.month == MonthId::april ||
                        today.month == MonthId::july ||
                        today.month == MonthId::october)
                    // clang-format on
                    {
                        CompanyManager::updateQuarterly();
                    }

                    if (today.year != yesterday.year)
                    {
                        // End of every year
                        CompanyManager::updateYearly();
                        ObjectManager::updateDefaultLevelCrossingType();
                        ObjectManager::updateYearly2();
                        World::TileManager::updateYearly();
                    }

                    autosaveCheck();
                }

                CompanyManager::updateDaily();
            }
        }
    }

    static void tickWait()
    {
        // Idle loop for a 40 FPS
        do
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while (Platform::getTime() - _last_tick_time < Engine::UpdateRateInMs);
    }

    bool promptTickLoop(std::function<bool()> tickAction)
    {
        while (true)
        {
            _last_tick_time = Platform::getTime();
            _time_since_last_tick = 31;
            if (!Input::processMessages())
            {
                return false;
            }
            // A modal dialog runs its own loop and used to starve the network: pings went
            // unanswered and after 15 s the other side dropped the connection - a player
            // thinking over a confirmation was enough to end the game. Keep the connection
            // alive; game commands still only execute in tickLogic, not in here.
            Network::update();
            HangWatchdog::heartbeat();
            if (!tickAction())
            {
                break;
            }
            Ui::render();
            tickWait();
        }
        return true;
    }

    constexpr auto MaxUpdateTime = static_cast<double>(Engine::MaxTimeDeltaMs) / 1000.0;
    constexpr auto UpdateTime = static_cast<double>(Engine::UpdateRateInMs) / 1000.0;
    constexpr auto TimeScale = 1.0;

    static void variableUpdate()
    {
        auto& tweener = EntityTweener::get();

        const auto alpha = std::min<float>(_accumulator / UpdateTime, 1.0);

        while (_accumulator > UpdateTime)
        {
            tweener.preTick();

            HangWatchdog::setPhase("tick");
            tick();
            _accumulator -= UpdateTime;

            tweener.postTick();
        }

        tweener.tween(alpha);

        HangWatchdog::setPhase("render");
        Ui::render();
    }

    static void fixedUpdate()
    {
        auto& tweener = EntityTweener::get();
        tweener.reset();

        if (_accumulator < UpdateTime)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        else
        {
            HangWatchdog::setPhase("tick");
            tick();
            _accumulator -= UpdateTime;

            HangWatchdog::setPhase("render");
            Ui::render();
        }
    }

    static void update()
    {
        auto timeNow = Clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(timeNow - _lastUpdate).count() / 1'000'000.0;

        elapsed *= TimeScale;

        _accumulator = std::min(_accumulator + elapsed, MaxUpdateTime);
        _lastUpdate = timeNow;

        if (Config::get().uncapFPS)
        {
            variableUpdate();
        }
        else
        {
            fixedUpdate();
        }
    }

    // 0x00406386
    static void run()
    {
#ifdef _WIN32
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
        initialise();
        HangWatchdog::start();

        HangWatchdog::setPhase("messages");
        while (Input::processMessages())
        {
            HangWatchdog::heartbeat();
            update();
            HangWatchdog::setPhase("messages");
        }

#ifdef _WIN32
        CoUninitialize();
#endif
    }

    uint16_t getTimeSinceLastTick()
    {
        return _time_since_last_tick;
    }

    void simulateGame(const fs::path& savePath, int32_t ticks)
    {
        _isSimulating = true;
        Config::read();

        if (getCommandLineOptions().locomotionDataPath.has_value())
        {
            auto& cfg = Config::get();
            cfg.locoInstallPath = getCommandLineOptions().locomotionDataPath.value();
        }

        Environment::resolvePaths();

        try
        {
            initialise();
            loadFile(savePath);
        }
        catch (const std::exception& e)
        {
            Logging::error("Unable to simulate park: {}", e.what());
        }
        catch (const GameException i)
        {
            if (i != GameException::Interrupt)
            {
                Logging::error("Unable to simulate park!");
            }
            else
            {
                Logging::info("File loaded. Starting simulation.");
            }
        }
        HangWatchdog::start();
        HangWatchdog::setPhase("simulate");
        tickLogic(ticks);
    }

    // 0x00406D13
    static int main(const CommandLineOptions& options)
    {
        // Bootstrap the logging system.
        Logging::initialize(options.logLevels);

        // Always print the product name, version, and platform info first.
        Logging::info("{}", Version::getVersionInfo());
        Logging::info("{}", Version::getPlatformInfo());
        Logging::info("MP-VERSION: {} (network version {})", Network::kMultiplayerVersion, Network::kNetworkVersion);

        Environment::setLocale();

        auto ret = runCommandLineOnlyCommand(options);
        if (ret)
        {
            return *ret;
        }

        setCommandLineOptions(options);

        if (!OpenLoco::Platform::isRunningInWine())
        {
            CrashHandler::AppInfo appInfo;
            appInfo.name = "OpenLoco";
            appInfo.version = Version::getVersionInfo();

            _exHandler = CrashHandler::init(appInfo);

            installCrashDiagnostics();
        }
        else
        {
            Logging::warn("Detected wine, not installing crash handler as it doesn't provide useful data. Consider using native builds of OpenLoco instead.");
        }

        try
        {
            Input::Shortcuts::initialize();

            const auto& cfg = Config::read();
            Environment::resolvePaths();

            Ui::createWindow(cfg.display);
            Audio::initialiseDSound();
            run();
            exitCleanly();
        }

	catch (const std::bad_alloc& e)
        {
            Logging::error("=== std::bad_alloc CAUGHT AT TOP LEVEL ===");
            Logging::error("what(): {}", e.what());
            Logging::error("This means a memory allocation failed somewhere.");
            Ui::showMessageBox("Exception (bad_alloc)", e.what());
            exitCleanly();
        }
        catch (const std::exception& e)
        {
            Logging::error("=== std::exception CAUGHT AT TOP LEVEL ===");
            Logging::error("Type: {}", typeid(e).name());
            Logging::error("what(): {}", e.what());
            Logging::error("(where it was thrown: see the last THROW-STACK lines above)");
            Ui::showMessageBox("Exception", e.what());
            exitCleanly();
        }
        catch (...)
        {
            Logging::error("=== unknown exception CAUGHT AT TOP LEVEL ===");
            Ui::showMessageBox("Exception", "Unsure what threw the exception!");
            exitCleanly();
        }
    }

    int main(std::vector<std::string>&& argv)
    {
        auto options = parseCommandLine(std::move(argv));
        if (options)
        {
            return main(*options);
        }
        else
        {
            return 1;
        }
    }
}
