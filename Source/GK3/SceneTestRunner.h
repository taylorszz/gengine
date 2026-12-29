//
// Runs scene tests inside the game, with the window hidden.
// Each test loads a location and timeblock, then judges the result from actor and camera state.
//
#pragma once

namespace SceneTestRunner
{
    // True when the process was started with --test.
    bool IsRequested();

    // Read --test from the command line. Call before the engine creates its window.
    void ParseCommandLine(int argc, char* argv[]);

    // Begin the first test. Call after the engine has initialized.
    void Start();

    // Advance the active test. Call once per frame, after the game update.
    void Update();

    bool IsFinished();
    int GetExitCode();
}
