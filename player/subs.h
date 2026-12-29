// Dusk Player subtitles: SRT and ASS/SSA, from a file next to the video or
// from Dusk Splitter's subtitle pin, drawn with GDI over the picture (no
// libass: font, size, bold/italic, colour, outline, shadow, alignment,
// margins and \pos; other override tags are dropped).
#pragma once
#include <streams.h>
#include <string>
#include <vector>

struct SubStyle
{
    std::string name, font;
    double size;
    BOOL bold, italic, underline;
    COLORREF primary, outline, back;
    double outlineW, shadow;
    int align; // numpad layout: 1-3 bottom, 4-6 middle, 7-9 top
    int marginL, marginR, marginV;
};

struct SubEvent
{
    REFERENCE_TIME start, stop;
    int style;
    int align;     // 0: the style's
    BOOL hasPos;   // \pos(x,y), in script coordinates
    double posX, posY;
    int bold, italic; // -1: the style's
    std::wstring text; // lines separated by '\n'
    int marginL, marginR, marginV; // 0: the style's
    int order;
};

class CSubTrack
{
  public:
    CSubTrack();
    void Clear();
    // a .srt, .ass or .ssa file; FALSE if it has no events
    BOOL LoadFile(const char *path);
    // ASS/SSA header ([Script Info], [V4+ Styles]) from a file or the
    // splitter's media type; resets styles and events
    void SetHeader(const char *text, size_t len);
    void SetSrt(); // the default style for SRT
    // one packet from the splitter: SRT text, or an ASS event in the
    // Matroska form ("ReadOrder,Layer,Style,...,Text") or a Dialogue line
    void AddPacket(REFERENCE_TIME start, REFERENCE_TIME stop, const char *data, size_t len, BOOL ass);
    // draw the events shown at time t into dst (the picture's rectangle)
    void Draw(HDC hdc, const RECT &dst, REFERENCE_TIME t);
    BOOL IsEmpty();
    size_t Count();

  private:
    void ParseLine(const std::string &line, int &section, std::vector<std::string> &styleFmt,
                   std::vector<std::string> &eventFmt);
    void AddStyle(const std::vector<std::string> &fmt, const std::string &values);
    void AddDialogue(const std::vector<std::string> &fmt, const std::string &values, REFERENCE_TIME start,
                     REFERENCE_TIME stop, BOOL useTimes);
    void AddEvent(SubEvent &e, const std::string &raw, BOOL srt);
    int FindStyle(const std::string &name);

    CCritSec m_lock;
    std::vector<SubStyle> m_styles;
    std::vector<SubEvent> m_events; // by start time
    int m_playX, m_playY;
    BOOL m_ssa; // v4 (SSA) colours and alignment
    int m_order;
};

// The filter Dusk Splitter's subtitle pin connects to: it renders nothing,
// it hands each packet to a CSubTrack as it arrives.
class CSubSink;
class CSubPin : public CBaseInputPin
{
  public:
    CSubPin(CSubSink *f, CCritSec *lock, HRESULT *phr);
    HRESULT CheckMediaType(const CMediaType *pmt);
    HRESULT SetMediaType(const CMediaType *pmt);
    STDMETHODIMP Receive(IMediaSample *s);
    STDMETHODIMP NewSegment(REFERENCE_TIME tStart, REFERENCE_TIME tStop, double rate);
    STDMETHODIMP EndOfStream() { return S_OK; }

  private:
    void TakeType(const AM_MEDIA_TYPE *mt);
    CSubSink *m_sink;
    REFERENCE_TIME m_segStart;
    double m_rate;
    BOOL m_ass;
};

class CSubSink : public CBaseFilter
{
  public:
    CSubSink(CSubTrack *track, HRESULT *phr);
    ~CSubSink();
    int GetPinCount() { return 1; }
    CBasePin *GetPin(int n) { return n == 0 ? m_pin : NULL; }
    CSubTrack *Track() { return m_track; }

  private:
    CCritSec m_lock;
    CSubPin *m_pin;
    CSubTrack *m_track;
};

BOOL IsSubtitleType(const AM_MEDIA_TYPE *mt);
