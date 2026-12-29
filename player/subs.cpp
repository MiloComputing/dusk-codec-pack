// Dusk Player subtitles. See subs.h.
#include "subs.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <algorithm>

// the splitter's subtitle types (LAV's moreuuids.h)
static const GUID DUSK_MEDIATYPE_Subtitle = {0xe487eb08, 0x6b26, 0x4be9, {0x9d, 0xd3, 0x99, 0x34, 0x34, 0xd3, 0x13, 0xfd}};
static const GUID DUSK_MEDIASUBTYPE_UTF8 = {0x87c0b230, 0x03a8, 0x4fdf, {0x80, 0x10, 0xb2, 0x7a, 0x58, 0x48, 0x20, 0x0d}};
static const GUID DUSK_MEDIASUBTYPE_SSA = {0x3020560f, 0x255a, 0x4ddc, {0x80, 0x6e, 0x6c, 0x5c, 0xc6, 0xdc, 0xd7, 0x0a}};
static const GUID DUSK_MEDIASUBTYPE_ASS = {0x326444f7, 0x686f, 0x47ff, {0xa4, 0xb2, 0xc8, 0xc9, 0x63, 0x07, 0xb4, 0xc2}};
static const GUID DUSK_FORMAT_SubtitleInfo = {0xa33d2f7d, 0x96bc, 0x4337, {0xb2, 0x3b, 0xa8, 0xb9, 0xfb, 0xc2, 0x95, 0xe9}};
static const GUID CLSID_DuskSubSink = {0x5d2e8b14, 0x7c3a, 0x4f61, {0xa8, 0x0e, 0x3b, 0x91, 0x6c, 0x24, 0xd5, 0x7f}};

struct SUBINFO_HDR
{
    DWORD dwOffset;
    CHAR IsoLang[4];
    WCHAR TrackName[256];
};

BOOL IsSubtitleType(const AM_MEDIA_TYPE *mt)
{
    return mt && mt->majortype == DUSK_MEDIATYPE_Subtitle &&
           (mt->subtype == DUSK_MEDIASUBTYPE_UTF8 || mt->subtype == DUSK_MEDIASUBTYPE_ASS ||
            mt->subtype == DUSK_MEDIASUBTYPE_SSA);
}

// ---- text helpers ----

static std::wstring widen_cp(const std::string &s, UINT cp)
{
    if (s.empty())
        return std::wstring();
    int n = MultiByteToWideChar(cp, 0, s.data(), (int)s.size(), NULL, 0);
    if (n <= 0 && cp == CP_UTF8)
        return widen_cp(s, CP_ACP);
    std::wstring w(n > 0 ? n : 0, L' ');
    if (n > 0)
        MultiByteToWideChar(cp, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static BOOL valid_utf8(const std::string &s)
{
    size_t i = 0;
    BOOL high = FALSE;
    while (i < s.size())
    {
        BYTE c = (BYTE)s[i];
        int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (n < 0 || i + n >= s.size() + (n ? 0 : 1))
            return FALSE;
        for (int k = 1; k <= n; k++)
            if (((BYTE)s[i + k] & 0xC0) != 0x80)
                return FALSE;
        if (n)
            high = TRUE;
        i += n + 1;
    }
    (void)high;
    return TRUE;
}

static std::string trim(const std::string &s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n'))
        a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
        b--;
    return s.substr(a, b - a);
}

static std::string lower(std::string s)
{
    for (size_t i = 0; i < s.size(); i++)
        if (s[i] >= 'A' && s[i] <= 'Z')
            s[i] = s[i] - 'A' + 'a';
    return s;
}

// split on commas into at most n fields: the last takes the rest
static std::vector<std::string> split_fields(const std::string &s, size_t n)
{
    std::vector<std::string> out;
    size_t pos = 0;
    while (out.size() + 1 < n)
    {
        size_t c = s.find(',', pos);
        if (c == std::string::npos)
            break;
        out.push_back(s.substr(pos, c - pos));
        pos = c + 1;
    }
    out.push_back(s.substr(pos));
    return out;
}

// "h:mm:ss.cc" (ASS) or "hh:mm:ss,mmm" (SRT) in 100 ns units; -1 if not a time
static REFERENCE_TIME parse_time(const std::string &t)
{
    int h = 0, m = 0, s = 0;
    char sep = 0;
    int consumed = 0;
    if (sscanf(t.c_str(), " %d:%d:%d%c%n", &h, &m, &s, &sep, &consumed) < 3)
        return -1;
    double frac = 0;
    if ((sep == '.' || sep == ',') && consumed > 0)
    {
        const char *p = t.c_str() + consumed;
        double scale = 0.1;
        while (*p >= '0' && *p <= '9')
        {
            frac += (*p - '0') * scale;
            scale /= 10;
            p++;
        }
    }
    return (REFERENCE_TIME)(((h * 60.0 + m) * 60.0 + s + frac) * 10000000.0 + 0.5);
}

// "&HAABBGGRR", "&HBBGGRR&" or a decimal number (SSA)
static COLORREF parse_colour(const std::string &v, BYTE *alpha = NULL)
{
    std::string s = trim(v);
    unsigned long c = 0;
    if (s.size() > 2 && s[0] == '&' && (s[1] == 'H' || s[1] == 'h'))
        c = strtoul(s.c_str() + 2, NULL, 16);
    else
        c = strtoul(s.c_str(), NULL, 10);
    if (alpha)
        *alpha = (BYTE)(c >> 24);
    return (COLORREF)(c & 0xFFFFFF); // BBGGRR is GDI's order
}

static SubStyle default_style()
{
    SubStyle s;
    s.name = "Default";
    s.font = "Arial";
    s.size = 18;
    s.bold = s.italic = s.underline = FALSE;
    s.primary = RGB(255, 255, 255);
    s.outline = RGB(0, 0, 0);
    s.back = RGB(0, 0, 0);
    s.outlineW = 2;
    s.shadow = 1;
    s.align = 2;
    s.marginL = s.marginR = s.marginV = 10;
    return s;
}

// ---- CSubTrack ----

CSubTrack::CSubTrack() : m_playX(384), m_playY(288), m_ssa(FALSE), m_order(0)
{
    SetSrt();
}

void CSubTrack::Clear()
{
    CAutoLock l(&m_lock);
    m_events.clear();
    m_order = 0;
}

void CSubTrack::SetSrt()
{
    CAutoLock l(&m_lock);
    m_styles.assign(1, default_style());
    m_events.clear();
    m_playX = 384;
    m_playY = 288;
    m_ssa = FALSE;
    m_order = 0;
}

BOOL CSubTrack::IsEmpty()
{
    CAutoLock l(&m_lock);
    return m_events.empty();
}

size_t CSubTrack::Count()
{
    CAutoLock l(&m_lock);
    return m_events.size();
}

int CSubTrack::FindStyle(const std::string &name)
{
    std::string n = lower(trim(name));
    if (!n.empty() && n[0] == '*')
        n = n.substr(1); // "*Default" in some SSA files
    for (size_t i = 0; i < m_styles.size(); i++)
        if (lower(m_styles[i].name) == n)
            return (int)i;
    return 0;
}

void CSubTrack::AddStyle(const std::vector<std::string> &fmt, const std::string &values)
{
    std::vector<std::string> v = split_fields(values, fmt.size() ? fmt.size() : 23);
    SubStyle s = default_style();
    for (size_t i = 0; i < fmt.size() && i < v.size(); i++)
    {
        std::string f = lower(trim(fmt[i])), x = trim(v[i]);
        if (f == "name")
            s.name = x;
        else if (f == "fontname")
            s.font = x;
        else if (f == "fontsize")
            s.size = atof(x.c_str());
        else if (f == "primarycolour" || f == "primarycolor")
            s.primary = parse_colour(x);
        else if (f == "outlinecolour" || f == "outlinecolor" || (m_ssa && f == "tertiarycolour"))
            s.outline = parse_colour(x);
        else if (f == "backcolour" || f == "backcolor")
            s.back = parse_colour(x);
        else if (f == "bold")
            s.bold = atoi(x.c_str()) != 0;
        else if (f == "italic")
            s.italic = atoi(x.c_str()) != 0;
        else if (f == "underline")
            s.underline = atoi(x.c_str()) != 0;
        else if (f == "outline")
            s.outlineW = atof(x.c_str());
        else if (f == "shadow")
            s.shadow = atof(x.c_str());
        else if (f == "alignment")
        {
            int a = atoi(x.c_str());
            if (m_ssa) // SSA: 1-3 bottom, 5-7 top, 9-11 middle
                a = a >= 9 ? a - 5 : a >= 5 ? a + 2 : a;
            s.align = a >= 1 && a <= 9 ? a : 2;
        }
        else if (f == "marginl")
            s.marginL = atoi(x.c_str());
        else if (f == "marginr")
            s.marginR = atoi(x.c_str());
        else if (f == "marginv")
            s.marginV = atoi(x.c_str());
    }
    if (s.size <= 0)
        s.size = 18;
    m_styles.push_back(s);
}

// Text with override tags -> what is drawn, and the few tags Dusk follows.
void CSubTrack::AddEvent(SubEvent &e, const std::string &raw, BOOL srt)
{
    std::string out;
    BOOL drawing = FALSE;
    for (size_t i = 0; i < raw.size(); i++)
    {
        char c = raw[i];
        if (c == '{')
        {
            size_t end = raw.find('}', i);
            if (end == std::string::npos)
                break;
            std::string tags = raw.substr(i + 1, end - i - 1);
            size_t p = 0;
            while ((p = tags.find('\\', p)) != std::string::npos)
            {
                p++;
                const char *t = tags.c_str() + p;
                if (!strncmp(t, "an", 2) && t[2] >= '1' && t[2] <= '9')
                    e.align = t[2] - '0';
                else if (t[0] == 'a' && t[1] >= '1' && t[1] <= '9' && strncmp(t, "alpha", 5))
                {
                    int a = atoi(t + 1);
                    e.align = a >= 9 ? a - 5 : a >= 5 ? a + 2 : a;
                }
                else if (!strncmp(t, "pos(", 4))
                {
                    double x = 0, y = 0;
                    if (sscanf(t + 4, "%lf,%lf", &x, &y) == 2)
                    {
                        e.hasPos = TRUE;
                        e.posX = x;
                        e.posY = y;
                    }
                }
                // bold and italic for the whole line: only from tags before
                // its text ("{\\i1}text{\\i0}" is italic, the \\i0 just closes it)
                else if (t[0] == 'b' && (t[1] >= '0' && t[1] <= '9') && out.empty())
                    e.bold = atoi(t + 1) != 0 ? 1 : 0;
                else if (t[0] == 'i' && (t[1] == '0' || t[1] == '1') && out.empty())
                    e.italic = t[1] == '1';
                else if (t[0] == 'p' && t[1] >= '1' && t[1] <= '9')
                    drawing = TRUE; // a vector drawing: nothing to show with GDI text
            }
            i = end;
            continue;
        }
        if (c == '\\' && i + 1 < raw.size())
        {
            char n = raw[i + 1];
            if (n == 'N')
            {
                out += '\n';
                i++;
                continue;
            }
            if (n == 'n' || n == 'h')
            {
                out += ' ';
                i++;
                continue;
            }
        }
        if (srt && c == '<')
        {
            size_t end = raw.find('>', i);
            if (end != std::string::npos)
            {
                std::string tag = lower(raw.substr(i + 1, end - i - 1));
                if (tag == "i" && out.empty())
                    e.italic = 1;
                else if (tag == "b" && out.empty())
                    e.bold = 1;
                if (tag == "i" || tag == "/i" || tag == "b" || tag == "/b" || tag == "u" || tag == "/u" ||
                    tag.compare(0, 4, "font") == 0 || tag == "/font")
                {
                    i = end;
                    continue;
                }
            }
        }
        if (c == '\r')
            continue;
        out += c;
    }
    if (drawing)
        return;
    out = trim(out);
    if (out.empty())
        return;
    e.text = widen_cp(out, valid_utf8(out) ? CP_UTF8 : CP_ACP);
    e.order = m_order++;
    // already have it (the splitter sends events again after a seek)
    for (size_t i = 0; i < m_events.size(); i++)
        if (m_events[i].start == e.start && m_events[i].text == e.text)
            return;
    std::vector<SubEvent>::iterator at = std::upper_bound(
        m_events.begin(), m_events.end(), e, [](const SubEvent &a, const SubEvent &b) { return a.start < b.start; });
    m_events.insert(at, e);
}

static SubEvent new_event(REFERENCE_TIME start, REFERENCE_TIME stop)
{
    SubEvent e;
    e.start = start;
    e.stop = stop;
    e.style = 0;
    e.align = 0;
    e.hasPos = FALSE;
    e.posX = e.posY = 0;
    e.bold = e.italic = -1;
    e.marginL = e.marginR = e.marginV = 0;
    e.order = 0;
    return e;
}

void CSubTrack::AddDialogue(const std::vector<std::string> &fmt, const std::string &values, REFERENCE_TIME start,
                            REFERENCE_TIME stop, BOOL useTimes)
{
    static std::vector<std::string> def;
    if (def.empty())
    {
        const char *d[] = {"Layer", "Start", "End", "Style", "Name", "MarginL", "MarginR", "MarginV", "Effect", "Text"};
        def.assign(d, d + 10);
    }
    const std::vector<std::string> &f = fmt.empty() ? def : fmt;
    std::vector<std::string> v = split_fields(values, f.size());
    SubEvent e = new_event(start, stop);
    std::string text;
    for (size_t i = 0; i < f.size() && i < v.size(); i++)
    {
        std::string n = lower(trim(f[i]));
        if (n == "start" && !useTimes)
            e.start = parse_time(v[i]);
        else if (n == "end" && !useTimes)
            e.stop = parse_time(v[i]);
        else if (n == "style")
            e.style = FindStyle(v[i]);
        else if (n == "marginl")
            e.marginL = atoi(v[i].c_str());
        else if (n == "marginr")
            e.marginR = atoi(v[i].c_str());
        else if (n == "marginv")
            e.marginV = atoi(v[i].c_str());
        else if (n == "text")
            text = v[i];
    }
    if (e.start < 0 || e.stop <= e.start)
        return;
    AddEvent(e, text, FALSE);
}

void CSubTrack::ParseLine(const std::string &l, int &section, std::vector<std::string> &styleFmt,
                          std::vector<std::string> &eventFmt)
{
    std::string line = trim(l);
    if (line.empty() || line[0] == ';')
        return;
    if (line[0] == '[')
    {
        std::string s = lower(line);
        section = s == "[script info]" ? 1 : (s == "[v4+ styles]" || s == "[v4 styles]" || s == "[v4 styles+]") ? 2
                  : s == "[events]" ? 3 : 0;
        if (s == "[v4 styles]")
            m_ssa = TRUE;
        return;
    }
    size_t colon = line.find(':');
    if (colon == std::string::npos)
        return;
    std::string key = lower(trim(line.substr(0, colon))), val = trim(line.substr(colon + 1));
    if (section == 1)
    {
        if (key == "playresx")
            m_playX = atoi(val.c_str());
        else if (key == "playresy")
            m_playY = atoi(val.c_str());
        else if (key == "scripttype" && lower(val) == "v4.00")
            m_ssa = TRUE;
    }
    else if (section == 2)
    {
        if (key == "format")
            styleFmt = split_fields(val, 64);
        else if (key == "style")
            AddStyle(styleFmt, val);
    }
    else if (section == 3)
    {
        if (key == "format")
            eventFmt = split_fields(val, 64);
        else if (key == "dialogue")
            AddDialogue(eventFmt, val, 0, 0, FALSE);
    }
}

void CSubTrack::SetHeader(const char *text, size_t len)
{
    CAutoLock l(&m_lock);
    // the script's styles only: events in the same text (a file) refer to
    // them by index as they are read (run 36: with Dusk's own "Default" in
    // front and removed afterwards, every style was off by one)
    m_styles.clear();
    m_events.clear();
    m_playX = m_playY = 0;
    m_ssa = FALSE;
    m_order = 0;
    std::string all(text, len);
    int section = 0;
    std::vector<std::string> sf, ef;
    size_t pos = 0;
    while (pos < all.size())
    {
        size_t e = all.find('\n', pos);
        if (e == std::string::npos)
            e = all.size();
        ParseLine(all.substr(pos, e - pos), section, sf, ef);
        pos = e + 1;
    }
    // ASS's defaults when the script gives none or one of the two
    if (m_playX <= 0 && m_playY <= 0)
    {
        m_playX = 384;
        m_playY = 288;
    }
    else if (m_playY <= 0)
        m_playY = m_playX == 1280 ? 1024 : m_playX * 3 / 4;
    else if (m_playX <= 0)
        m_playX = m_playY == 1024 ? 1280 : m_playY * 4 / 3;
    if (m_styles.empty())
        m_styles.push_back(default_style());
}

BOOL CSubTrack::LoadFile(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return FALSE;
    std::string data;
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0 && data.size() < 16 * 1024 * 1024)
        data.append(buf, n);
    fclose(f);
    // UTF-16 files: to UTF-8
    if (data.size() >= 2 && (BYTE)data[0] == 0xFF && (BYTE)data[1] == 0xFE)
    {
        std::wstring w((const wchar_t *)(data.data() + 2), (data.size() - 2) / 2);
        int m = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), NULL, 0, NULL, NULL);
        std::string u(m > 0 ? m : 0, ' ');
        if (m > 0)
            WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &u[0], m, NULL, NULL);
        data = u;
    }
    else if (data.size() >= 3 && (BYTE)data[0] == 0xEF && (BYTE)data[1] == 0xBB && (BYTE)data[2] == 0xBF)
        data = data.substr(3);
    const char *ext = strrchr(path, '.');
    BOOL ass = ext && (!lstrcmpiA(ext, ".ass") || !lstrcmpiA(ext, ".ssa"));
    if (ass || data.find("[Script Info]") != std::string::npos)
    {
        SetHeader(data.data(), data.size());
        return !IsEmpty();
    }
    // SRT
    SetSrt();
    CAutoLock l(&m_lock);
    size_t pos = 0;
    SubEvent cur = new_event(-1, -1);
    std::string text;
    BOOL inText = FALSE;
    while (pos <= data.size())
    {
        size_t e = data.find('\n', pos);
        if (e == std::string::npos)
            e = data.size();
        std::string line = data.substr(pos, e - pos);
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        size_t arrow = line.find("-->");
        if (arrow != std::string::npos)
        {
            if (inText && cur.start >= 0)
                AddEvent(cur, text, TRUE);
            cur = new_event(parse_time(line.substr(0, arrow)), parse_time(line.substr(arrow + 3)));
            text.clear();
            inText = cur.start >= 0 && cur.stop > cur.start;
        }
        else if (inText)
        {
            if (trim(line).empty())
            {
                AddEvent(cur, text, TRUE);
                inText = FALSE;
            }
            else
                text += (text.empty() ? "" : "\\N") + line;
        }
        pos = e + 1;
    }
    if (inText && cur.start >= 0)
        AddEvent(cur, text, TRUE);
    return !m_events.empty();
}

void CSubTrack::AddPacket(REFERENCE_TIME start, REFERENCE_TIME stop, const char *data, size_t len, BOOL ass)
{
    CAutoLock l(&m_lock);
    std::string s(data, len);
    while (!s.empty() && s[s.size() - 1] == 0)
        s.erase(s.size() - 1);
    if (stop <= start)
        stop = start + 50000000; // no length given: 5 s
    if (!ass)
    {
        // SRT text: line breaks to \N, tags as in a file
        std::string t;
        for (size_t i = 0; i < s.size(); i++)
            if (s[i] == '\n')
                t += "\\N";
            else if (s[i] != '\r')
                t += s[i];
        SubEvent e = new_event(start, stop);
        AddEvent(e, t, TRUE);
        return;
    }
    if (_strnicmp(s.c_str(), "Dialogue:", 9) == 0)
    {
        std::vector<std::string> none;
        AddDialogue(none, trim(s.substr(9)), start, stop, TRUE);
        return;
    }
    // Matroska: ReadOrder, Layer, Style, Name, MarginL, MarginR, MarginV, Effect, Text
    std::vector<std::string> v = split_fields(s, 9);
    if (v.size() < 9)
        return;
    SubEvent e = new_event(start, stop);
    e.style = FindStyle(v[2]);
    e.marginL = atoi(v[4].c_str());
    e.marginR = atoi(v[5].c_str());
    e.marginV = atoi(v[6].c_str());
    AddEvent(e, v[8], FALSE);
}

// ---- drawing ----

static void wrap_line(HDC hdc, const std::wstring &line, int maxW, std::vector<std::wstring> &out)
{
    SIZE sz;
    GetTextExtentPoint32W(hdc, line.c_str(), (int)line.size(), &sz);
    if (sz.cx <= maxW || maxW <= 0)
    {
        out.push_back(line);
        return;
    }
    // greedy on spaces; a word wider than the line goes on its own
    std::wstring cur;
    size_t pos = 0;
    while (pos < line.size())
    {
        size_t sp = line.find(L' ', pos);
        std::wstring word = line.substr(pos, sp == std::wstring::npos ? std::wstring::npos : sp - pos);
        std::wstring trial = cur.empty() ? word : cur + L" " + word;
        GetTextExtentPoint32W(hdc, trial.c_str(), (int)trial.size(), &sz);
        if (sz.cx > maxW && !cur.empty())
        {
            out.push_back(cur);
            cur = word;
        }
        else
            cur = trial;
        if (sp == std::wstring::npos)
            break;
        pos = sp + 1;
    }
    if (!cur.empty())
        out.push_back(cur);
}

static void draw_text(HDC hdc, int x, int y, const std::wstring &s, COLORREF fill, COLORREF edge, int ow,
                      COLORREF shadowC, int sh)
{
    int n = (int)s.size();
    if (sh > 0)
    {
        SetTextColor(hdc, shadowC);
        for (int dy = -ow; dy <= ow; dy++)
            for (int dx = -ow; dx <= ow; dx++)
                if (dx * dx + dy * dy <= ow * ow + 1)
                    ExtTextOutW(hdc, x + dx + sh, y + dy + sh, 0, NULL, s.c_str(), n, NULL);
    }
    if (ow > 0)
    {
        SetTextColor(hdc, edge);
        for (int dy = -ow; dy <= ow; dy++)
            for (int dx = -ow; dx <= ow; dx++)
                if ((dx || dy) && dx * dx + dy * dy <= ow * ow + 1)
                    ExtTextOutW(hdc, x + dx, y + dy, 0, NULL, s.c_str(), n, NULL);
    }
    SetTextColor(hdc, fill);
    ExtTextOutW(hdc, x, y, 0, NULL, s.c_str(), n, NULL);
}

void CSubTrack::Draw(HDC hdc, const RECT &dst, REFERENCE_TIME t)
{
    CAutoLock l(&m_lock);
    int dw = dst.right - dst.left, dh = dst.bottom - dst.top;
    if (dw <= 0 || dh <= 0 || m_events.empty())
        return;
    double sx = (double)dw / (m_playX > 0 ? m_playX : 384), sy = (double)dh / (m_playY > 0 ? m_playY : 288);
    int stackBottom = 0, stackTop = 0; // pixels taken so far, per edge
    int oldMode = SetBkMode(hdc, TRANSPARENT);
    UINT oldAlign = SetTextAlign(hdc, TA_LEFT | TA_TOP);
    for (size_t i = 0; i < m_events.size() && m_events[i].start <= t; i++)
    {
        const SubEvent &e = m_events[i];
        if (t >= e.stop)
            continue;
        if (m_styles.empty())
            break;
        const SubStyle &st = m_styles[e.style >= 0 && e.style < (int)m_styles.size() ? e.style : 0];
        int px = (int)(st.size * sy + 0.5);
        if (px < 8)
            px = 8;
        BOOL bold = e.bold >= 0 ? e.bold : st.bold, italic = e.italic >= 0 ? e.italic : st.italic;
        HFONT font = CreateFontA(-px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, italic, st.underline, 0, DEFAULT_CHARSET,
                                 OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH,
                                 st.font.c_str());
        HGDIOBJ old = SelectObject(hdc, font);
        TEXTMETRICA tm;
        GetTextMetricsA(hdc, &tm);
        int mL = (int)((e.marginL ? e.marginL : st.marginL) * sx), mR = (int)((e.marginR ? e.marginR : st.marginR) * sx),
            mV = (int)((e.marginV ? e.marginV : st.marginV) * sy);
        int ow = st.outlineW > 0 ? (int)(st.outlineW * sy + 0.5) : 0, sh = st.shadow > 0 ? (int)(st.shadow * sy + 0.5) : 0;
        if (st.outlineW > 0 && ow < 1)
            ow = 1;
        if (ow > 3)
            ow = 3;
        if (st.shadow > 0 && sh < 1)
            sh = 1;
        std::vector<std::wstring> lines;
        size_t pos = 0;
        while (pos <= e.text.size())
        {
            size_t nl = e.text.find(L'\n', pos);
            std::wstring one = e.text.substr(pos, nl == std::wstring::npos ? std::wstring::npos : nl - pos);
            wrap_line(hdc, one, e.hasPos ? dw : dw - mL - mR, lines);
            if (nl == std::wstring::npos)
                break;
            pos = nl + 1;
        }
        int lh = tm.tmHeight, blockH = lh * (int)lines.size();
        int a = e.align ? e.align : st.align;
        int col = (a - 1) % 3; // 0 left, 1 centre, 2 right
        int row = (a - 1) / 3; // 0 bottom, 1 middle, 2 top
        int y, ax;
        if (e.hasPos)
        {
            ax = dst.left + (int)(e.posX * sx);
            int ay = dst.top + (int)(e.posY * sy);
            y = row == 0 ? ay - blockH : row == 1 ? ay - blockH / 2 : ay;
        }
        else
        {
            ax = col == 0 ? dst.left + mL : col == 2 ? dst.right - mR : dst.left + mL + (dw - mL - mR) / 2;
            if (row == 0)
            {
                y = dst.bottom - mV - blockH - stackBottom;
                stackBottom += blockH;
            }
            else if (row == 2)
            {
                y = dst.top + mV + stackTop;
                stackTop += blockH;
            }
            else
                y = dst.top + (dh - blockH) / 2;
        }
        for (size_t k = 0; k < lines.size(); k++)
        {
            SIZE sz;
            GetTextExtentPoint32W(hdc, lines[k].c_str(), (int)lines[k].size(), &sz);
            int x = col == 0 ? ax : col == 2 ? ax - sz.cx : ax - sz.cx / 2;
            draw_text(hdc, x, y + lh * (int)k, lines[k], st.primary, st.outline, ow, st.back, sh);
        }
        SelectObject(hdc, old);
        DeleteObject(font);
    }
    SetTextAlign(hdc, oldAlign);
    SetBkMode(hdc, oldMode);
}

// ---- the sink filter ----

CSubPin::CSubPin(CSubSink *f, CCritSec *lock, HRESULT *phr)
    : CBaseInputPin(NAME("Dusk Subtitle Input"), f, lock, phr, L"Subtitle"), m_sink(f), m_segStart(0), m_rate(1.0),
      m_ass(FALSE)
{
}

HRESULT CSubPin::CheckMediaType(const CMediaType *pmt)
{
    return IsSubtitleType(pmt) ? S_OK : S_FALSE;
}

void CSubPin::TakeType(const AM_MEDIA_TYPE *mt)
{
    m_ass = mt->subtype == DUSK_MEDIASUBTYPE_ASS || mt->subtype == DUSK_MEDIASUBTYPE_SSA;
    if (m_ass && mt->formattype == DUSK_FORMAT_SubtitleInfo && mt->cbFormat >= sizeof(SUBINFO_HDR))
    {
        const SUBINFO_HDR *si = (const SUBINFO_HDR *)mt->pbFormat;
        if (si->dwOffset > 0 && si->dwOffset < mt->cbFormat)
        {
            m_sink->Track()->SetHeader((const char *)mt->pbFormat + si->dwOffset, mt->cbFormat - si->dwOffset);
            return;
        }
    }
    if (m_ass)
        m_sink->Track()->SetHeader("", 0);
    else
        m_sink->Track()->SetSrt();
}

HRESULT CSubPin::SetMediaType(const CMediaType *pmt)
{
    HRESULT hr = CBaseInputPin::SetMediaType(pmt);
    if (SUCCEEDED(hr))
        TakeType(pmt);
    return hr;
}

STDMETHODIMP CSubPin::NewSegment(REFERENCE_TIME tStart, REFERENCE_TIME tStop, double rate)
{
    m_segStart = tStart;
    m_rate = rate > 0 ? rate : 1.0;
    return CBaseInputPin::NewSegment(tStart, tStop, rate);
}

STDMETHODIMP CSubPin::Receive(IMediaSample *s)
{
    HRESULT hr = CBaseInputPin::Receive(s);
    if (hr != S_OK)
        return hr;
    // another track chosen: the type comes with the sample
    // (the same type again, as some splitters send after a seek, keeps the
    // lines already collected)
    if ((m_SampleProps.dwSampleFlags & AM_SAMPLE_TYPECHANGED) && m_SampleProps.pMediaType &&
        !(m_mt == *(CMediaType *)m_SampleProps.pMediaType))
    {
        SetMediaType((CMediaType *)m_SampleProps.pMediaType);
    }
    REFERENCE_TIME ts = 0, te = 0;
    if (FAILED(s->GetTime(&ts, &te)))
        return S_OK;
    BYTE *p = NULL;
    if (FAILED(s->GetPointer(&p)) || !p)
        return S_OK;
    long n = s->GetActualDataLength();
    if (n <= 0)
        return S_OK;
    REFERENCE_TIME start = m_segStart + (REFERENCE_TIME)(ts * m_rate), stop = m_segStart + (REFERENCE_TIME)(te * m_rate);
    m_sink->Track()->AddPacket(start, stop, (const char *)p, (size_t)n, m_ass);
    return S_OK;
}

CSubSink::CSubSink(CSubTrack *track, HRESULT *phr)
    : CBaseFilter(NAME("Dusk Subtitle Sink"), NULL, &m_lock, CLSID_DuskSubSink), m_pin(NULL), m_track(track)
{
    m_pin = new CSubPin(this, &m_lock, phr);
}

CSubSink::~CSubSink()
{
    delete m_pin;
}
