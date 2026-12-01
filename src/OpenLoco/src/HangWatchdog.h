#pragma once

// Multiplayer edition: diagnostics for a game that stops without crashing.
//
// On 27.11.2026 the host froze in the middle of a game: the window stood still, no crash line,
// nothing in the log after the last command. The crash diagnostics only write when an
// exception is raised, and a hang raises none, so the log could not say where it stood.
//
// The watchdog is a thread of its own. The main loop reports in every frame; when it has not
// done so for 10 seconds the watchdog stops the main thread for a moment, copies its
// registers and stack, lets it run on and writes the stack as HANG-STACK lines (again after
// 30 s and 120 s, to see whether it moves). If the main thread comes back, HANG-END says after
// how long. Nothing here changes what the game does - it only writes.
namespace OpenLoco::HangWatchdog
{
    // From the main thread, before the main loop. Starts the watchdog thread.
    void start();

    // Every frame of the main loop and of modal prompt loops.
    void heartbeat();

    // What the main thread is doing right now, written with every HANG report. Must be a
    // string literal (only the pointer is kept).
    void setPhase(const char* phase);

    // Writes the calling thread's stack to the log, each line starting with the prefix.
    void logCurrentStack(const char* prefix);
}
