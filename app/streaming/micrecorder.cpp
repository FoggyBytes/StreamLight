#include "micrecorder.h"

#include "micpacket.h"

bool MicRecorder::s_None = false;

#ifdef _WIN32

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <cstdio>

using Microsoft::WRL::ComPtr;

namespace
{
    constexpr REFERENCE_TIME BufferTime = 2000000;      // 200 ms: room for a thread held up

    // PKEY_Device_FriendlyName, spelled out to need no extra library.
    const PROPERTYKEY FriendlyName = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };

    std::string utf8(const wchar_t* w)
    {
        const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
        std::string s(n > 1 ? n - 1 : 0, '\0');
        if (n > 1)
            WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
        return s;
    }

    std::wstring wide(const std::string& s)
    {
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        std::wstring w(n > 1 ? n - 1 : 0, L'\0');
        if (n > 1)
            MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
        return w;
    }

    std::string idOf(IMMDevice* device)
    {
        LPWSTR id = nullptr;
        if (!device || FAILED(device->GetId(&id)))
            return std::string();
        std::string s = utf8(id);
        CoTaskMemFree(id);
        return s;
    }

    ComPtr<IMMDeviceEnumerator> enumerator()
    {
        ComPtr<IMMDeviceEnumerator> e;
        CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&e));
        return e;
    }

    // The chosen one if it is here and working, else the default for calls, else the plain default.
    ComPtr<IMMDevice> choose(const std::string& id)
    {
        ComPtr<IMMDevice> device;
        ComPtr<IMMDeviceEnumerator> all = enumerator();
        if (!all || MicRecorder::s_None)
            return device;
        if (!id.empty()) {
            DWORD state = 0;
            if (SUCCEEDED(all->GetDevice(wide(id).c_str(), &device)) &&
                SUCCEEDED(device->GetState(&state)) && state == DEVICE_STATE_ACTIVE)
                return device;
            device.Reset();
        }
        if (FAILED(all->GetDefaultAudioEndpoint(eCapture, eCommunications, &device)))
            all->GetDefaultAudioEndpoint(eCapture, eConsole, &device);
        return device;
    }

    struct Com
    {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ~Com() { if (SUCCEEDED(hr)) CoUninitialize(); }
    };
}

struct MicRecorder::Parts
{
    // First, so it goes last. A thread already set up another way keeps its own.
    Com com;
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    std::string openId;

    ~Parts() { CloseHandle(ready); }
};

MicRecorder::MicRecorder() : m(new Parts) {}

MicRecorder::~MicRecorder()
{
    close();
}

std::vector<MicRecorder::Device> MicRecorder::devices()
{
    Com com;
    std::vector<Device> found;
    ComPtr<IMMDeviceEnumerator> all = enumerator();
    ComPtr<IMMDeviceCollection> list;
    UINT count = 0;
    if (!all || s_None || FAILED(all->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &list)) || FAILED(list->GetCount(&count)))
        return found;
    for (UINT i = 0; i < count; i++) {
        ComPtr<IMMDevice> device;
        ComPtr<IPropertyStore> store;
        PROPVARIANT name;
        PropVariantInit(&name);
        if (SUCCEEDED(list->Item(i, &device)) && SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store)) &&
            SUCCEEDED(store->GetValue(FriendlyName, &name)) && name.vt == VT_LPWSTR)
            found.push_back({ idOf(device.Get()), utf8(name.pwszVal) });
        PropVariantClear(&name);
    }
    return found;
}

bool MicRecorder::open(const std::string& id, std::string& why)
{
    close();
    ComPtr<IMMDevice> device = choose(id);
    if (!device) {
        why = "there is none";
        return false;
    }

    ComPtr<IAudioClient2> client;
    HRESULT hr = device->Activate(__uuidof(IAudioClient2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()));
    if (SUCCEEDED(hr)) {
        AudioClientProperties as = {};
        as.cbSize = sizeof(as);
        as.eCategory = AudioCategory_GameChat;
        client->SetClientProperties(&as);       // a preference: recording works without it

        WAVEFORMATEX f = {};
        f.wFormatTag = WAVE_FORMAT_PCM;
        f.nChannels = 1;
        f.nSamplesPerSec = MicPacket::SampleRate;
        f.wBitsPerSample = 16;
        f.nBlockAlign = 2;
        f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                BufferTime, 0, &f, nullptr);
    }
    if (SUCCEEDED(hr)) hr = client->SetEventHandle(m->ready);
    if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&m->capture));
    if (SUCCEEDED(hr)) hr = client->Start();
    if (FAILED(hr)) {
        m->capture.Reset();
        char text[64];
        snprintf(text, sizeof(text), hr == E_ACCESSDENIED ? "Windows' privacy settings forbid it" : "error 0x%08lX", hr);
        why = text;
        return false;
    }
    m->client = client;
    m->openId = idOf(device.Get());
    return true;
}

void MicRecorder::close()
{
    if (m->client)
        m->client->Stop();
    m->capture.Reset();
    m->client.Reset();
    m->openId.clear();
}

bool MicRecorder::isOpen() const { return m->client != nullptr; }

void* MicRecorder::event() const { return m->ready; }

bool MicRecorder::read(std::vector<int16_t>& into)
{
    if (!m->capture)
        return false;
    for (;;) {
        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        const HRESULT hr = m->capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
        if (hr == AUDCLNT_S_BUFFER_EMPTY)
            return true;
        if (FAILED(hr))
            return false;
        const int16_t* samples = reinterpret_cast<const int16_t*>(data);
        if (flags & AUDCLNT_BUFFERFLAGS_SILENT)
            into.insert(into.end(), frames, 0);
        else
            into.insert(into.end(), samples, samples + frames);
        m->capture->ReleaseBuffer(frames);
    }
}

bool MicRecorder::shouldReopen(const std::string& id) const
{
    const std::string wanted = idOf(choose(id).Get());
    return !wanted.empty() && wanted != m->openId;
}

#else

struct MicRecorder::Parts {};
MicRecorder::MicRecorder() {}
MicRecorder::~MicRecorder() {}
std::vector<MicRecorder::Device> MicRecorder::devices() { return {}; }
bool MicRecorder::open(const std::string&, std::string& why) { why = "only on Windows"; return false; }
void MicRecorder::close() {}
bool MicRecorder::isOpen() const { return false; }
void* MicRecorder::event() const { return nullptr; }
bool MicRecorder::read(std::vector<int16_t>&) { return false; }
bool MicRecorder::shouldReopen(const std::string&) const { return false; }

#endif
