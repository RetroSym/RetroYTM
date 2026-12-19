# Hi-res 808: PCM-stream backend next to MMF (step 1)

Goal: play local FLAC/ALAC on the 808 while keeping MMF (`CMdaAudioPlayerUtility`)
for MP3/AAC and streaming. Do not change the existing MMF path.

## Where it plugs into `CPlayer`

`player.cpp` talks to audio only through one member, `iAudio`
(`CMdaAudioPlayerUtility`), and callbacks `MapcInitComplete` / `MapcPlayComplete`.
Everything else (queue, cache, downloads, history, volume steps, RemCon keys,
sleep timer, last-position restore, export) stays untouched.

Add a PCM backend behind a small Symbian-only interface in `symbian/pcm_audio.h`:

```cpp
class MPcmAudioObserver
{
public:
    virtual void PcmOpened(TInt aError, TInt aDurMs) = 0;
    virtual void PcmCompleted(TInt aError) = 0;   // natural end or stop error
};

class CPcmAudio : public CBase
{
public:
    static CPcmAudio* NewL(MPcmAudioObserver& aObs, RFs& aFs);
    ~CPcmAudio();
    // Open local FLAC/ALAC file. Async: calls PcmOpened once.
    void Open(const TDesC& aPath);
    void Close();
    void Play();
    void Pause();
    void Stop();
    void SetPositionMs(TInt aMs);
    void SetVolume(TInt aStep /* 0..10 */);
    TInt PositionMs() const;
    TInt DurationMs() const;
    TInt MaxVolume() const;
private:
    // Decoder pump active object, Core reader, DevSound (or MMF stream) sink.
};
```

`CPlayer` owns `CPcmAudio* iPcm` and `CPcmAudio* iPcmDead` (same deferred-delete
rule as `iAudio`). `OpenAudio()` picks the backend from the file extension
(`.flac`, `.m4a`/`.alac`) or a 4-byte magic check; everything else keeps the
existing MMF `CMdaAudioPlayerUtility`. `CloseAudio()` closes both.
`ApplyVolume()`, `Resume()`, `Pause()`, `Seek()`, `PositionMs()`, `DurationMs()`
branch on whether `iPcm` is open; all observer notifications stay identical.

## Data path

```
RFile -> core FLAC/ALAC decoder (portable C++98, no Symbian headers)
      -> s16 interleaved stereo PCM in a core-owned frame buffer
      -> optional core resampler + TPDF dither (only if device rejects rate/depth)
      -> Symbian sink: CMMFDevSound PlayData() buffer, or CMdaAudioOutputStream
```

- **core/flac.*, core/alac.***: decoder API returns format (`rate`, `channels`,
  `bits`, `totalSamples`) and `DecodeFrames(s16* out, TInt maxFrames)`.
  Internal 24-bit samples stay 24/32-bit; conversion/dither happens in the
  resampler/output stage. Host tests compare output against `ffmpeg -f s32le`.
- **core/resample.***: windowed-sinc or polyphase resampler + TPDF dither to
  16-bit, selected only when the device capabilities probe rejects the native
  rate/depth. Decides target rate (44.1/48 kHz family) from `hires_caps.txt`.
- **symbian/pcm_audio.***: owns the decoder, a ~40 ms output period. A
  `CPcmPump` active object feeds the sink: in DevSound mode `BufferToBeFilled()`
  fills the `CMMFBuffer` and calls `PlayData()`; in stream mode `WriteL()` is
  called on `MaoscBufferCopied()`. Keep two buffers in flight so decode jitter
  does not underrun. Decode runs on the UI thread in short slices (the decoder
  is fast enough; if a slice exceeds ~10 ms, move decode to a small RThread with
  a lock-free ring, but start single-threaded).
- Seek: FLAC uses STREAMINFO + seektable / binary search over frame header
  (no full-file scan); ALAC uses the `stco`/`co64` chunk table plus sample
  table. After seek, reopen/reset the pump at the new sample offset.
- Tags/cover: parse Vorbis comment block (FLAC) / `ilst` atoms (MP4) in core,
  fill `TQItem` title/artist/album and artwork path; reuse existing UI cover
  loader. Volume keys: reuse `CVolKeys` unchanged; `SetVolume()` maps 0..10 to
  `CMMFDevSound::MaxVolume()` or stream volume.

## Capability decisions from step 2

`hires_caps.exe` writes `E:\hires_caps.txt` with DevSound
`TMMFCapabilities` (`iRate`, `iEncoding`, `iChannels`, `iBufferSize`), current
config and per-rate/per-encoding `SetConfigL` probes. The output decides:
- native 44.1/48 kHz 16-bit -> direct PCM16 path;
- 88.2/96/192 kHz or 24-bit -> core resampler/TPDF dither to an accepted rate/16-bit
  (the S60 3.2 `TMMFSoundEncoding` enum has only 8/16-bit PCM, no 24-bit).
DevSound sink is preferred (direct control of buffer callbacks and `SamplesPlayed`);
`CMdaAudioOutputStream` is the fallback if DevSound rejects a needed rate.

## Build / test order

1. This plan + step 2 caps probe (`hires_caps.exe`, UID 0xE7A3D511).
2. core FLAC + host tests against ffmpeg (step 3).
3. resampler + dither only if step 2 requires it (step 4).
4. `pcm_audio.*` + `CPlayer` hookup, seek, tags, cover, volume (step 5).
5. ALAC + MP4 parser (step 6).
