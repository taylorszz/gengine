#include "Log.h"

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>

namespace
{
    // Helper struct just ensures fclose gets called on the log file when application exits.
    struct LogFile
    {
        FILE* file = nullptr;

        ~LogFile()
        {
            if(file != nullptr)
            {
                fclose(file);
            }
        }
    };

    LogFile& GetLogFileHolder()
    {
        static LogFile logFile;
        return logFile;
    }

    // Function-local statics are initialized on first use, which avoids static initialization
    // order issues when other globals (e.g. SaveManager) log during construction.
    std::mutex& GetLogMutex()
    {
        static std::mutex logMutex;
        return logMutex;
    }

    std::mutex& GetFormatMutex()
    {
        static std::mutex formatMutex;
        return formatMutex;
    }

    std::string& GetFormatBuffer()
    {
        static std::string formatBuffer(1024, '\0');
        return formatBuffer;
    }
}

void Log(const char* message)
{
    std::lock_guard<std::mutex> lock(GetLogMutex());

    LogFile& logFile = GetLogFileHolder();
    if(logFile.file == nullptr)
    {
        logFile.file = fopen("GK3.log", "w");
    }

    // Log to standard output, adding a line break.
    printf("%s\n", message);

    // Log to file, adding a line break.
    if(logFile.file != nullptr)
    {
        fprintf(logFile.file, "%s\n", message);
    }
}

void Logf(const char* format, ...)
{
    std::lock_guard<std::mutex> lock(GetFormatMutex());

    std::string& formatBuffer = GetFormatBuffer();

    va_list args;
    va_start(args, format);
    const int requiredChars = vsnprintf(nullptr, 0, format, args);
    va_end(args);

    if(requiredChars < 0)
    {
        return;
    }

    formatBuffer.resize(static_cast<size_t>(requiredChars) + 1);

    va_start(args, format);
    vsnprintf(formatBuffer.data(), formatBuffer.size(), format, args);
    va_end(args);

    Log(formatBuffer.c_str());
}
