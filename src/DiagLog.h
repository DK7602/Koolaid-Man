#pragma once

#include <juce_core/juce_core.h>

namespace km
{
/** A small diagnostic log (Documents/Koolaid Man/Logs/Koolaid Man log.txt).

    It records what the plug-in is doing when the host asks it for something: being created
    and removed, saving and loading the project, opening and closing its window. Each line is
    handed to the system before the step it describes starts, so if the host ever hangs, the
    last line says where. It's never written from the audio thread.

    The file is kept small: when it passes 1 MB it's renamed to "... log (old).txt" and a new
    one is started. Nothing is written if the folder can't be made. */
namespace diag
{
    void write (const juce::String& line);

    /** Logs "<what> ..." now and "<what> done (N ms)" when it goes out of scope. */
    struct Scope
    {
        Scope (juce::String whatIn) : what (std::move (whatIn)), t0 (juce::Time::getMillisecondCounterHiRes())
        {
            write (what + " ...");
        }
        ~Scope()
        {
            write (what + " done (" + juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 1) + " ms)" + extra);
        }
        juce::String what, extra;   // extra: appended to the "done" line
        double t0;

        JUCE_DECLARE_NON_COPYABLE (Scope)
    };

    /** The log file (for the manual and tests). */
    juce::File logFile();

    /** Tests: write somewhere else (an empty File goes back to the normal place). */
    void setLogFileForTests (const juce::File&);
}
}
