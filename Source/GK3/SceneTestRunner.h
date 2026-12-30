//
// Runs scene tests inside the game.
// Each test loads a location and timeblock, then judges the result from actor and camera state.
// --test hides the window. --test-watch shows it, and leaves it open after a failure.
//
#pragma once

namespace SceneTestRunner
{
    // True when the process was started with --test or --test-watch.
    bool IsRequested();

    // True when the process was started with --test-watch.
    bool IsWatching();

    // Read --test and --test-watch from the command line. Call before the engine creates its window.
    void ParseCommandLine(int argc, char* argv[]);

    // Begin the first test. Call after the engine has initialized.
    void Start();

    // Advance the active test. Call once per frame, after the game update.
    void Update();

    bool IsFinished();
    int GetExitCode();

    // After a watched failure, keep the window open until it is closed.
    bool ShouldHoldOpen();
}
