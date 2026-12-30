#!/bin/bash
# Runs a command on a virtual screen with a window manager, as on a real desktop:
#   .github/linux-screen.sh <command> [arguments]
# Without a window manager, JUCE's windows stop the program with "BadAtom".
exec xvfb-run -a -s "-screen 0 1920x1200x24" bash -c 'openbox > /dev/null 2>&1 & sleep 1; "$@"' screen "$@"
