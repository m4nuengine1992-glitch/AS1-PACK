#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

#include "UpdateCheck.h"

bool UpdateCheck::isNeeded()
{
    static const bool isInstalledBySetup = []
    {
       #if JUCE_WINDOWS
        using Function = LONG (WINAPI*) (UINT32*, PWSTR);

        if (const auto kernel = GetModuleHandleW (L"kernel32.dll"))
        {
            if (const auto getName = reinterpret_cast<Function> (reinterpret_cast<void*> (GetProcAddress (kernel, "GetCurrentPackageFullName"))))
            {
                UINT32 length = 0;
                return getName (&length, nullptr) == 15700; // APPMODEL_ERROR_NO_PACKAGE
            }
        }
       #endif

        return true;
    }();

    return isInstalledBySetup;
}

void UpdateCheck::start (const juce::URL& versionFile, int timeoutMs)
{
    if (answer != nullptr)
        return;

    answer = std::make_shared<Answer>();

    const bool started = juce::Thread::launch (juce::Thread::Priority::low, [shared = answer, versionFile, timeoutMs]
    {
        juce::WebInputStream stream (versionFile, false);
        stream.withConnectionTimeout (timeoutMs).withNumRedirectsToFollow (2);

        if (stream.connect (nullptr) && stream.getStatusCode() == 200)
        {
            char content[65] {};
            int size = 0;

            while (size < 64)
            {
                const int read = stream.read (content + size, 64 - size);

                if (read <= 0)
                    break;

                size += read;
            }

            shared->version = readVersion (juce::String::fromUTF8 (content, size));
        }

        shared->finished = true;
    });

    if (! started)
        answer->finished = true;
}

juce::String UpdateCheck::getAnswer() const
{
    return isFinished() ? answer->version : juce::String();
}

juce::String UpdateCheck::readVersion (const juce::String& content)
{
    const auto version = content.trim();
    const auto parts = juce::StringArray::fromTokens (version, ".", "");

    if (parts.size() != 3)
        return {};

    for (const auto& part : parts)
        if (part.isEmpty() || part.length() > 4 || ! part.containsOnly ("0123456789"))
            return {};

    return version;
}

bool UpdateCheck::isNewer (const juce::String& version, const juce::String& than)
{
    const auto a = juce::StringArray::fromTokens (readVersion (version), ".", ""), b = juce::StringArray::fromTokens (readVersion (than), ".", "");

    if (a.size() != 3 || b.size() != 3)
        return false;

    for (int i = 0; i < 3; ++i)
        if (a[i].getIntValue() != b[i].getIntValue())
            return a[i].getIntValue() > b[i].getIntValue();

    return false;
}
