#include "Mp3Writer.h"

#include <cmath>
#include <vector>

#if JUCE_WINDOWS

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#if defined (_MSC_VER)
 #pragma comment (lib, "mfuuid.lib")
 #pragma comment (lib, "ole32.lib")
#endif

namespace
{
template <typename Type>
struct Com
{
    Com() = default;
    Com (const Com&) = delete;
    Com& operator= (const Com&) = delete;
    ~Com()                              { reset(); }
    void reset()                        { if (auto* old = std::exchange (pointer, nullptr)) old->Release(); }
    Type* operator->() const noexcept   { return pointer; }

    Type* pointer = nullptr;
};

/** Looked up while running, because editions without media features do not have these files and the program has to start there too. */
struct Functions
{
    Functions()
    {
        const auto platform = LoadLibraryW (L"mfplat.dll"), readWrite = LoadLibraryW (L"mfreadwrite.dll"), media = LoadLibraryW (L"mf.dll");

        const auto find = [this] (HMODULE module, const char* name, auto& function)
        {
            if (module != nullptr)
                function = reinterpret_cast<std::remove_reference_t<decltype (function)>> (reinterpret_cast<void*> (GetProcAddress (module, name)));

            complete = complete && module != nullptr && function != nullptr;
        };
        find (platform, "MFStartup", startup);
        find (platform, "MFCreateMediaType", createMediaType);
        find (platform, "MFCreateMemoryBuffer", createMemoryBuffer);
        find (platform, "MFCreateSample", createSample);
        find (readWrite, "MFCreateSinkWriterFromURL", createSinkWriter);
        find (media, "MFTranscodeGetAudioOutputAvailableTypes", getOutputTypes);
        complete = complete && SUCCEEDED (startup (MF_VERSION, MFSTARTUP_LITE)); // stays on until the program ends
    }

    static const Functions& get()
    {
        static const Functions functions;
        return functions;
    }

    HRESULT (WINAPI* startup) (ULONG, DWORD) = nullptr;
    HRESULT (WINAPI* createMediaType) (IMFMediaType**) = nullptr;
    HRESULT (WINAPI* createMemoryBuffer) (DWORD, IMFMediaBuffer**) = nullptr;
    HRESULT (WINAPI* createSample) (IMFSample**) = nullptr;
    HRESULT (WINAPI* createSinkWriter) (LPCWSTR, IMFByteStream*, IMFAttributes*, IMFSinkWriter**) = nullptr;
    HRESULT (WINAPI* getOutputTypes) (REFGUID, DWORD, IMFAttributes*, IMFCollection**) = nullptr;
    bool complete = true;
};

struct ComScope
{
    ComScope()  : started (SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED))) {}
    ~ComScope() { if (started) CoUninitialize(); }

    const bool started;
};

/** The one of the encoder's formats that comes closest. */
bool findFormat (double rate, int kbps, Com<IMFMediaType>& best)
{
    Com<IMFCollection> all;
    DWORD count = 0;

    if (FAILED (Functions::get().getOutputTypes (MFAudioFormat_MP3, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_LOCALMFT | MFT_ENUM_FLAG_SORTANDFILTER, nullptr, &all.pointer))
         || FAILED (all->GetElementCount (&count)))
        return false;

    int bestDistance = 1 << 30;

    for (DWORD i = 0; i < count; ++i)
    {
        Com<IUnknown> element;
        Com<IMFMediaType> type;
        UINT32 channels = 0, typeRate = 0, bytes = 0;

        if (FAILED (all->GetElement (i, &element.pointer)) || element.pointer == nullptr
             || FAILED (element->QueryInterface (__uuidof (IMFMediaType), reinterpret_cast<void**> (&type.pointer)))
             || FAILED (type->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &channels)) || FAILED (type->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &typeRate))
             || FAILED (type->GetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &bytes)) || channels != 2 || typeRate != (UINT32) std::lround (rate))
            continue;

        if (const int distance = std::abs ((int) bytes - kbps * 125); distance < bestDistance)
        {
            bestDistance = distance;
            best.reset();
            best.pointer = std::exchange (type.pointer, nullptr);
        }
    }

    return best.pointer != nullptr;
}
}

struct Mp3Writer::Session
{
    ComScope com; // first in, last out
    Com<IMFSinkWriter> writer;
    DWORD stream = 0;
    double rate = 44100.0;
    juce::int64 written = 0;
    juce::Random random { 1 };
};

bool Mp3Writer::isAvailable()
{
    static const bool available = []
    {
        const ComScope com;
        Com<IMFMediaType> type;
        return Functions::get().complete && findFormat (44100.0, 320, type);
    }();
    return available;
}

std::unique_ptr<Mp3Writer> Mp3Writer::open (const juce::File& file, double rate, int kbps)
{
    if (! isAvailable())
        return nullptr;

    const auto& functions = Functions::get();
    auto session = std::make_unique<Session>();
    session->rate = rate;
    Com<IMFMediaType> output, input;
    const auto frames = (UINT32) std::lround (rate);

    if (! findFormat (rate, kbps, output)
         || FAILED (functions.createSinkWriter (file.getFullPathName().toWideCharPointer(), nullptr, nullptr, &session->writer.pointer))
         || FAILED (session->writer->AddStream (output.pointer, &session->stream))
         || FAILED (functions.createMediaType (&input.pointer))
         || FAILED (input->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio)) || FAILED (input->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM))
         || FAILED (input->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2)) || FAILED (input->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, frames))
         || FAILED (input->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) || FAILED (input->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, 4))
         || FAILED (input->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, frames * 4)) || FAILED (input->SetUINT32 (MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE))
         || FAILED (session->writer->SetInputMediaType (session->stream, input.pointer, nullptr))
         || FAILED (session->writer->BeginWriting()))
        return nullptr;

    return std::unique_ptr<Mp3Writer> (new Mp3Writer (std::move (session)));
}

bool Mp3Writer::write (const juce::AudioBuffer<float>& audio, int numFrames)
{
    if (numFrames <= 0)
        return true;

    const auto& functions = Functions::get();
    Com<IMFMediaBuffer> buffer;
    Com<IMFSample> sample;
    BYTE* bytes = nullptr;
    const auto size = (DWORD) numFrames * 4;

    if (FAILED (functions.createMemoryBuffer (size, &buffer.pointer)) || FAILED (buffer->Lock (&bytes, nullptr, nullptr)))
        return false;

    auto* out = reinterpret_cast<juce::int16*> (bytes);

    for (int i = 0; i < numFrames; ++i)
        for (int channel = 0; channel < 2; ++channel)
        {
            const float value = audio.getSample (channel, i) * 32767.0f;
            const float dither = juce::exactlyEqual (value, 0.0f) ? 0.0f : session->random.nextFloat() - session->random.nextFloat();
            *out++ = (juce::int16) juce::jlimit (-32768, 32767, juce::roundToInt (value + dither));
        }

    const auto toTime = [this] (juce::int64 frame) { return (LONGLONG) std::llround ((double) frame * 1.0e7 / session->rate); };
    const auto start = toTime (session->written), end = toTime (session->written + numFrames);
    session->written += numFrames;

    return SUCCEEDED (buffer->Unlock()) && SUCCEEDED (buffer->SetCurrentLength (size)) && SUCCEEDED (functions.createSample (&sample.pointer))
        && SUCCEEDED (sample->AddBuffer (buffer.pointer)) && SUCCEEDED (sample->SetSampleTime (start)) && SUCCEEDED (sample->SetSampleDuration (end - start))
        && SUCCEEDED (session->writer->WriteSample (session->stream, sample.pointer));
}

bool Mp3Writer::finish()
{
    const bool done = SUCCEEDED (session->writer->Finalize());
    session->writer.reset();
    return done;
}

#else

struct Mp3Writer::Session {};

bool Mp3Writer::isAvailable()                                                   { return false; }
std::unique_ptr<Mp3Writer> Mp3Writer::open (const juce::File&, double, int)     { return nullptr; }
bool Mp3Writer::write (const juce::AudioBuffer<float>&, int)                    { return false; }
bool Mp3Writer::finish()                                                        { return false; }

#endif

Mp3Writer::Mp3Writer (std::unique_ptr<Session> s)  : session (std::move (s)) {}
Mp3Writer::~Mp3Writer() = default;
