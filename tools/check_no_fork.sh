#!/bin/sh
# The app must never start another program the ordinary way on Linux (fork): the system then write-protects all of the
# app's memory for a moment and the sound thread waits (one late block of 20 to 30 ms on the rig computer, 10 Dec 2026).
# src/Launch.h is the only way; this fails the build if a JUCE call that forks comes back into src/.
# The one allowed line is the Windows-only restart in src/Main.cpp.
cd "$(dirname "$0")/.." || exit 2

found=$(grep -nE 'startAsProcess|launchInDefaultBrowser|revealToUser|juce::ChildProcess|[^_a-zA-Z]fork *\(|popen *\(|std::system *\(' -r src \
        | grep -v '^src/Launch\.\(h\|cpp\):' \
        | grep -v '^src/Main\.cpp:.*--wait-for-window' \
        | grep -v '^src/[A-Za-z]*\.\(cpp\|h\):[0-9]*: *//')

if [ -n "$found" ]; then
    echo "These lines start a program in a way that makes the sound wait. Use launch::open or launch::run (src/Launch.h):"
    echo "$found"
    exit 1
fi

chooser=$(grep -n 'juce::FileChooser> *(' -r src | grep -v 'launch::forkShy')

if [ -n "$chooser" ]; then
    echo "A file chooser must pass '! launch::forkShy' so that Linux uses the app's own chooser (the desktop's is another program):"
    echo "$chooser"
    exit 1
fi

echo "ok: nothing in src/ starts a program the ordinary way"
