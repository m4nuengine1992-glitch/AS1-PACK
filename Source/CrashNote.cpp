#include "CrashNote.h"

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace
{
juce::File& getFile()
{
    static juce::File file;
    return file;
}

#if JUCE_WINDOWS
wchar_t notePath[1024] {};
LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;

/** Writes the path if the address lies in a VST3 file. Works without the heap, which may be broken. */
bool noteModuleOf (const void* address)
{
    HMODULE module = nullptr;
    wchar_t path[1024] {};

    if (! GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR> (address), &module))
        return false;

    const auto length = GetModuleFileNameW (module, path, 1023);

    if (length < 5 || length >= 1023 || CompareStringOrdinal (path + length - 5, 5, L".vst3", 5, TRUE) != CSTR_EQUAL)
        return false;

    const auto file = CreateFileW (notePath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (file == INVALID_HANDLE_VALUE)
        return false;

    DWORD written = 0;
    const wchar_t mark = 0xfeff;
    WriteFile (file, &mark, sizeof (mark), &written, nullptr);
    WriteFile (file, path, length * (DWORD) sizeof (wchar_t), &written, nullptr);
    CloseHandle (file);
    return true;
}

LONG WINAPI handleCrash (EXCEPTION_POINTERS* info)
{
    // Where it happened, otherwise whoever led there: a plugin often crashes inside a function of Windows.
    if (info == nullptr || info->ExceptionRecord == nullptr || ! noteModuleOf (info->ExceptionRecord->ExceptionAddress))
    {
        void* callers[62] {};
        const int count = CaptureStackBackTrace (0, 62, callers, nullptr);

        for (int i = 0; i < count; ++i)
            if (noteModuleOf (callers[i]))
                break;
    }

    return previousFilter != nullptr ? previousFilter (info) : EXCEPTION_CONTINUE_SEARCH;
}
#endif
}

void CrashNote::watch (const juce::File& folder)
{
    getFile() = folder.getChildFile ("Absturz.txt");

   #if JUCE_WINDOWS
    getFile().getFullPathName().copyToUTF16 (notePath, sizeof (notePath));
    previousFilter = SetUnhandledExceptionFilter (handleCrash);
   #endif
}

juce::String CrashNote::take()
{
    const auto file = getFile();
    const auto text = file.existsAsFile() ? file.loadFileAsString().trim() : juce::String();
    file.deleteFile();
    return juce::File::isAbsolutePath (text) ? text : juce::String();
}
