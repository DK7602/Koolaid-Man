#include "DiagLog.h"
#include <juce_events/juce_events.h>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace km::diag
{
namespace
{
    struct Log
    {
        std::mutex lock;
        std::FILE* fp = nullptr;
        juce::File file, testFile;
        bool tried = false;
        int64_t written = 0;

        ~Log()
        {
            // the plug-in file is being unloaded: the last line it can ever write
            if (fp != nullptr)
                put (juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " plug-in file unloaded\n");
            close();
        }

        void close()
        {
            if (fp != nullptr) std::fclose (fp);
            fp = nullptr;
        }

        juce::File target() const
        {
            if (testFile != juce::File()) return testFile;
            return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                       .getChildFile ("Koolaid Man").getChildFile ("Logs").getChildFile ("Koolaid Man log.txt");
        }

        static std::FILE* openAppend (const juce::File& f)
        {
           #if JUCE_WINDOWS
            return _wfopen (f.getFullPathName().toWideCharPointer(), L"ab");
           #else
            return std::fopen (f.getFullPathName().toRawUTF8(), "ab");
           #endif
        }

        bool open()
        {
            if (fp != nullptr) return true;
            if (tried) return false;
            tried = true;
            file = target();
            if (! file.getParentDirectory().createDirectory()) return false;
            if (file.getSize() > maxSize)
                rotate();
            fp = openAppend (file);
            if (fp == nullptr) return false;
            written = file.getSize();
            const auto header = "\n==== Koolaid Man log started " + juce::Time::getCurrentTime().toString (true, true, true, true)
                              + " | " + juce::SystemStats::getOperatingSystemName()
                              + " | host: " + juce::File::getSpecialLocation (juce::File::hostApplicationPath).getFileName() + "\n";
            put (header);
            return true;
        }

        static constexpr int64_t maxSize = 1024 * 1024;

        void rotate()   // the current file becomes "... (old).txt" (the newest lines are what matter)
        {
            close();
            const auto old = file.getSiblingFile (file.getFileNameWithoutExtension() + " (old).txt");
            old.deleteFile();
            file.moveFileTo (old);
        }

        void put (const juce::String& s)
        {
            if (written > maxSize)
            {
                rotate();
                fp = openAppend (file);
                written = 0;
                if (fp == nullptr) return;
            }
            const auto* utf8 = s.toRawUTF8();
            const auto n = std::strlen (utf8);
            std::fwrite (utf8, 1, n, fp);
            std::fflush (fp);   // to the system (not the disk): survives the host being ended in Task Manager
            written += (int64_t) n;
        }
    };

    Log& log()
    {
        static Log l;
        return l;
    }

    juce::String threadName()
    {
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating(); mm != nullptr && mm->isThisTheMessageThread())
            return "ui";
        if (auto* t = juce::Thread::getCurrentThread())
            return t->getThreadName().isNotEmpty() ? t->getThreadName() : juce::String ("thread");
        return "host thread " + juce::String::toHexString ((juce::pointer_sized_int) juce::Thread::getCurrentThreadId());
    }
}

void write (const juce::String& line)
{
    const auto now = juce::Time::getCurrentTime();
    const auto text = now.formatted ("%H:%M:%S.") + juce::String (now.getMilliseconds()).paddedLeft ('0', 3)
                    + " [" + threadName() + "] " + line + "\n";
    auto& l = log();
    const std::lock_guard<std::mutex> g (l.lock);
    if (! l.open()) return;
    l.put (text);
}

juce::File logFile()
{
    auto& l = log();
    const std::lock_guard<std::mutex> g (l.lock);
    return l.target();
}

void setLogFileForTests (const juce::File& f)
{
    auto& l = log();
    const std::lock_guard<std::mutex> g (l.lock);
    l.close();
    l.testFile = f;
    l.tried = false;
}
}
