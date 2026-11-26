/* 64-bit DirectSound test program (Windows x86_64). Each line it prints is one named check; the last line is the count.
   1. DirectSoundCreate8 gives a device; SetCooperativeLevel succeeds.
   2. A secondary buffer (44.1 kHz, 16-bit stereo, one second) is created and reports its size.
   3. Lock hands back a writable pointer for the whole buffer; Unlock takes it back.
   4. The play cursor is 0 before Play.
   5. After Play (looping) and 300 ms, the play cursor has moved.
   6. IDirectSoundNotify: an event set at the half-way point fires within two seconds.
   7. GetStatus reports playing and looping; after Stop, not playing.
   Negative control: with no 64-bit DirectSound the program stops at the first check. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <stdio.h>

#define NCHECK 7
static int passes;
static void check(const char *name, int ok, unsigned got) { printf("%s %s (%u)\n", ok ? "ok  " : "FAIL", name, got); if (ok) passes++; }

int main(void) {
    IDirectSound8 *ds = NULL;
    HRESULT hr = DirectSoundCreate8(NULL, &ds, NULL);
    if (!ds) { printf("FAIL create (0x%08lx)\n0 of %d\n", hr, NCHECK); return 1; }
    hr = IDirectSound8_SetCooperativeLevel(ds, GetDesktopWindow(), DSSCL_PRIORITY);
    check("device and cooperative level", hr == DS_OK, (unsigned)hr);

    WAVEFORMATEX wf = {0}; wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = 44100; wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4; wf.nAvgBytesPerSec = 44100 * 4;
    DSBUFFERDESC bd = {0}; bd.dwSize = sizeof bd; bd.dwFlags = DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_GLOBALFOCUS;
    bd.dwBufferBytes = wf.nAvgBytesPerSec; bd.lpwfxFormat = &wf;
    IDirectSoundBuffer *b = NULL;
    hr = IDirectSound8_CreateSoundBuffer(ds, &bd, &b, NULL);
    DSBCAPS caps = {0}; caps.dwSize = sizeof caps; if (b) IDirectSoundBuffer_GetCaps(b, &caps);
    check("secondary buffer reports its size", b && caps.dwBufferBytes == bd.dwBufferBytes, (unsigned)caps.dwBufferBytes);
    if (!b) { printf("%d of %d\n", passes, NCHECK); return 1; }

    void *p1 = NULL, *p2 = NULL; DWORD n1 = 0, n2 = 0;
    hr = IDirectSoundBuffer_Lock(b, 0, 0, &p1, &n1, &p2, &n2, DSBLOCK_ENTIREBUFFER);
    if (hr == DS_OK && p1) { short *s = p1; for (DWORD i = 0; i < n1 / 2; i++) s[i] = (short)((i / 2 % 100 < 50) ? 2000 : -2000); }
    HRESULT hu = IDirectSoundBuffer_Unlock(b, p1, n1, p2, n2);
    check("Lock gives the whole buffer, Unlock takes it back", hr == DS_OK && hu == DS_OK && p1 && n1 == bd.dwBufferBytes, (unsigned)n1);

    DWORD play = 99, wr = 0; IDirectSoundBuffer_GetCurrentPosition(b, &play, &wr);
    check("play cursor is 0 before Play", play == 0, (unsigned)play);

    IDirectSoundNotify *nt = NULL; HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSoundNotify, (void **)&nt);
    DSBPOSITIONNOTIFY pn = {bd.dwBufferBytes / 2, ev};
    HRESULT hn = nt ? IDirectSoundNotify_SetNotificationPositions(nt, 1, &pn) : E_FAIL;

    IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING);
    Sleep(300); IDirectSoundBuffer_GetCurrentPosition(b, &play, &wr);
    check("play cursor moves while playing", play > 0, (unsigned)play);
    DWORD w = WaitForSingleObject(ev, 2000);
    check("notify event at the half-way point fires", hn == DS_OK && w == WAIT_OBJECT_0, (unsigned)w);

    DWORD st1 = 0, st2 = 0; IDirectSoundBuffer_GetStatus(b, &st1); IDirectSoundBuffer_Stop(b); IDirectSoundBuffer_GetStatus(b, &st2);
    check("status playing+looping, then stopped", (st1 & (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING)) == (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING) && !(st2 & DSBSTATUS_PLAYING), (unsigned)(st1 << 8 | st2));
    printf("%d of %d\n", passes, NCHECK);
    return passes != NCHECK;
}
