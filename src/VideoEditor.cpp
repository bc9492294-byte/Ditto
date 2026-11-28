// Orbia : simple video editor (trim, remove sound, capture a frame, save + copy).

#include "stdafx.h"
#include "CP_Main.h"
#include "VideoEditor.h"
#include "ImageEditor.h"
#include "HoverPreview.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <atlbase.h>
// strmif.h (pulled in by mfplay.h) clashes with std::byte; force the Windows one
#define byte ::byte
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mfplay.h>
#undef byte

#pragma comment(lib, "mfplay.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "dwmapi.lib")

#define VE_TIMER_POS     1
#define VE_TIMER_TOAST   2
#define WM_VE_PROGRESS   (WM_APP + 200)
#define WM_VE_DONE       (WM_APP + 201)

static const LONGLONG ONE_SECOND = 10000000LL;

static int VeMax(int a, int b) { return a > b ? a : b; }
static int VeMin(int a, int b) { return a < b ? a : b; }

static void VeAddRoundRect(Gdiplus::GraphicsPath &path, Gdiplus::RectF r, float radius)
{
	float d = radius * 2;
	if (d > r.Width) d = r.Width;
	if (d > r.Height) d = r.Height;
	if (d < 1) d = 1;
	path.AddArc(r.X, r.Y, d, d, 180, 90);
	path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
	path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
	path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
	path.CloseFigure();
}

static void VeEnsureMF()
{
	static bool started = false;
	if (!started)
	{
		::CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
		::MFStartup(MF_VERSION, MFSTARTUP_FULL);
		started = true;
	}
}

////////////////////////////////////////////////////////////////////////////////
// Clipboard: file drop list

bool PutFileOnClipboard(HWND owner, const CString &path)
{
	SIZE_T chars = path.GetLength() + 2;
	HGLOBAL h = ::GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + chars * sizeof(WCHAR));
	if (h == NULL)
		return false;
	DROPFILES *df = (DROPFILES *)::GlobalLock(h);
	df->pFiles = sizeof(DROPFILES);
	df->fWide = TRUE;
	WCHAR *dst = (WCHAR *)((BYTE *)df + sizeof(DROPFILES));
	memcpy(dst, (LPCWSTR)path, path.GetLength() * sizeof(WCHAR));
	::GlobalUnlock(h);

	HGLOBAL hEffect = ::GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
	if (hEffect)
	{
		DWORD *pe = (DWORD *)::GlobalLock(hEffect);
		*pe = DROPEFFECT_COPY;
		::GlobalUnlock(hEffect);
	}

	bool opened = false;
	for (int i = 0; i < 20 && !opened; i++)
	{
		opened = ::OpenClipboard(owner) != FALSE;
		if (!opened)
			::Sleep(25);
	}
	if (!opened)
	{
		::GlobalFree(h);
		if (hEffect) ::GlobalFree(hEffect);
		return false;
	}
	::EmptyClipboard();
	::SetClipboardData(CF_HDROP, h);
	if (hEffect)
		::SetClipboardData(::RegisterClipboardFormat(CFSTR_PREFERREDDROPEFFECT), hEffect);
	::CloseClipboard();
	return true;
}

////////////////////////////////////////////////////////////////////////////////
// Player callback

class CVideoPlayerCallback : public IMFPMediaPlayerCallback
{
public:
	CVideoPlayerCallback(CVideoEditorWnd *owner) : m_ref(1), m_owner(owner) {}
	STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
	{
		if (ppv == NULL)
			return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFPMediaPlayerCallback))
		{
			*ppv = static_cast<IMFPMediaPlayerCallback *>(this);
			AddRef();
			return S_OK;
		}
		*ppv = NULL;
		return E_NOINTERFACE;
	}
	STDMETHODIMP_(ULONG) AddRef() { return ::InterlockedIncrement(&m_ref); }
	STDMETHODIMP_(ULONG) Release()
	{
		ULONG r = ::InterlockedDecrement(&m_ref);
		if (r == 0)
			delete this;
		return r;
	}
	void STDMETHODCALLTYPE OnMediaPlayerEvent(MFP_EVENT_HEADER *pEventHeader)
	{
		if (m_owner)
			m_owner->OnPlayerEvent(pEventHeader);
	}
	LONG m_ref;
	CVideoEditorWnd *m_owner;
};

////////////////////////////////////////////////////////////////////////////////
// Export (runs on a worker thread)

struct VeExportJob
{
	CString in;
	CString out;
	LONGLONG start;
	LONGLONG end;
	bool mute;
	double quality;
	HWND notify;
};

static HRESULT VeFindStreams(IMFSourceReader *reader, DWORD &videoIdx, DWORD &audioIdx)
{
	videoIdx = audioIdx = (DWORD)-1;
	for (DWORD i = 0; i < 32; i++)
	{
		CComPtr<IMFMediaType> t;
		HRESULT hr = reader->GetNativeMediaType(i, 0, &t);
		if (hr == MF_E_INVALIDSTREAMNUMBER)
			break;
		if (FAILED(hr))
			continue;
		GUID major;
		if (FAILED(t->GetGUID(MF_MT_MAJOR_TYPE, &major)))
			continue;
		if (major == MFMediaType_Video && videoIdx == (DWORD)-1)
			videoIdx = i;
		else if (major == MFMediaType_Audio && audioIdx == (DWORD)-1)
			audioIdx = i;
	}
	return videoIdx == (DWORD)-1 ? E_FAIL : S_OK;
}

static HRESULT VeDoExport(VeExportJob *job)
{
	HRESULT hr;
	CComPtr<IMFAttributes> ra;
	MFCreateAttributes(&ra, 2);
	ra->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);

	CComPtr<IMFSourceReader> reader;
	hr = MFCreateSourceReaderFromURL(job->in, ra, &reader);
	if (FAILED(hr))
		return hr;

	DWORD vStream, aStream;
	hr = VeFindStreams(reader, vStream, aStream);
	if (FAILED(hr))
		return hr;

	reader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
	reader->SetStreamSelection(vStream, TRUE);

	CComPtr<IMFMediaType> vReq;
	MFCreateMediaType(&vReq);
	vReq->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
	vReq->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
	hr = reader->SetCurrentMediaType(vStream, NULL, vReq);
	if (FAILED(hr))
		return hr;

	CComPtr<IMFMediaType> vCur;
	hr = reader->GetCurrentMediaType(vStream, &vCur);
	if (FAILED(hr))
		return hr;

	UINT32 w = 0, h = 0, fn = 0, fd = 0;
	MFGetAttributeSize(vCur, MF_MT_FRAME_SIZE, &w, &h);
	if (FAILED(MFGetAttributeRatio(vCur, MF_MT_FRAME_RATE, &fn, &fd)) || fn == 0 || fd == 0)
	{
		fn = 30;
		fd = 1;
		MFSetAttributeRatio(vCur, MF_MT_FRAME_RATE, fn, fd);
	}
	if (w == 0 || h == 0)
		return E_FAIL;

	bool hasAudio = false;
	CComPtr<IMFMediaType> aCur;
	if (!job->mute && aStream != (DWORD)-1)
	{
		reader->SetStreamSelection(aStream, TRUE);
		CComPtr<IMFMediaType> aNat;
		UINT32 sr = 48000;
		if (SUCCEEDED(reader->GetNativeMediaType(aStream, 0, &aNat)))
			sr = MFGetAttributeUINT32(aNat, MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
		if (sr != 44100 && sr != 48000)
			sr = 48000;

		CComPtr<IMFMediaType> aReq;
		MFCreateMediaType(&aReq);
		aReq->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
		aReq->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
		aReq->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
		aReq->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
		aReq->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, sr);
		aReq->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
		aReq->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, sr * 4);
		hr = reader->SetCurrentMediaType(aStream, NULL, aReq);
		if (FAILED(hr))
		{
			CComPtr<IMFMediaType> aReq2;
			MFCreateMediaType(&aReq2);
			aReq2->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
			aReq2->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
			hr = reader->SetCurrentMediaType(aStream, NULL, aReq2);
		}
		if (SUCCEEDED(hr) && SUCCEEDED(reader->GetCurrentMediaType(aStream, &aCur)))
		{
			UINT32 ch = MFGetAttributeUINT32(aCur, MF_MT_AUDIO_NUM_CHANNELS, 0);
			UINT32 rate = MFGetAttributeUINT32(aCur, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
			UINT32 bits = MFGetAttributeUINT32(aCur, MF_MT_AUDIO_BITS_PER_SAMPLE, 0);
			hasAudio = (ch == 1 || ch == 2) && (rate == 44100 || rate == 48000) && bits == 16;
		}
		if (!hasAudio)
			reader->SetStreamSelection(aStream, FALSE);
	}

	CComPtr<IMFAttributes> wa;
	MFCreateAttributes(&wa, 2);
	wa->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
	wa->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);

	CComPtr<IMFSinkWriter> writer;
	hr = MFCreateSinkWriterFromURL(job->out, NULL, wa, &writer);
	if (FAILED(hr))
		return hr;

	double fps = (double)fn / fd;
	double bitrate = (double)w * h * fps * job->quality;
	if (bitrate < 1500000) bitrate = 1500000;
	if (bitrate > 60000000) bitrate = 60000000;

	CComPtr<IMFMediaType> vEnc;
	MFCreateMediaType(&vEnc);
	vEnc->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
	vEnc->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
	vEnc->SetUINT32(MF_MT_AVG_BITRATE, (UINT32)bitrate);
	vEnc->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
	MFSetAttributeSize(vEnc, MF_MT_FRAME_SIZE, w, h);
	MFSetAttributeRatio(vEnc, MF_MT_FRAME_RATE, fn, fd);
	MFSetAttributeRatio(vEnc, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

	DWORD vOut = 0, aOut = 0;
	hr = writer->AddStream(vEnc, &vOut);
	if (FAILED(hr))
		return hr;
	hr = writer->SetInputMediaType(vOut, vCur, NULL);
	if (FAILED(hr))
		return hr;

	if (hasAudio)
	{
		UINT32 ch = MFGetAttributeUINT32(aCur, MF_MT_AUDIO_NUM_CHANNELS, 2);
		UINT32 rate = MFGetAttributeUINT32(aCur, MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
		CComPtr<IMFMediaType> aEnc;
		MFCreateMediaType(&aEnc);
		aEnc->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
		aEnc->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
		aEnc->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
		aEnc->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
		aEnc->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, ch);
		aEnc->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
		if (FAILED(writer->AddStream(aEnc, &aOut)) || FAILED(writer->SetInputMediaType(aOut, aCur, NULL)))
		{
			hasAudio = false;
			reader->SetStreamSelection(aStream, FALSE);
		}
	}

	hr = writer->BeginWriting();
	if (FAILED(hr))
		return hr;

	PROPVARIANT var;
	::PropVariantInit(&var);
	var.vt = VT_I8;
	var.hVal.QuadPart = job->start;
	reader->SetCurrentPosition(GUID_NULL, var);

	bool vDone = false, aDone = !hasAudio;
	int lastPercent = -1;
	LONGLONG span = job->end - job->start;
	if (span <= 0) span = 1;

	while (!vDone || !aDone)
	{
		DWORD idx = 0, flags = 0;
		LONGLONG ts = 0;
		CComPtr<IMFSample> sample;
		hr = reader->ReadSample((DWORD)MF_SOURCE_READER_ANY_STREAM, 0, &idx, &flags, &ts, &sample);
		if (FAILED(hr))
			break;

		bool isVideo = idx == vStream;
		bool isAudio = idx == aStream;

		if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
		{
			if (isVideo) vDone = true;
			if (isAudio) aDone = true;
			if (isVideo || isAudio)
				reader->SetStreamSelection(idx, FALSE);
			continue;
		}
		if (!sample || (!isVideo && !isAudio))
			continue;

		if (ts > job->end)
		{
			if (isVideo) vDone = true;
			if (isAudio) aDone = true;
			reader->SetStreamSelection(idx, FALSE);
			continue;
		}

		LONGLONG dur = 0;
		sample->GetSampleDuration(&dur);
		if (ts + dur <= job->start)
			continue;

		LONGLONG nts = ts - job->start;
		if (nts < 0) nts = 0;
		sample->SetSampleTime(nts);

		hr = writer->WriteSample(isVideo ? vOut : aOut, sample);
		if (FAILED(hr))
			break;

		if (isVideo)
		{
			int pct = (int)((ts - job->start) * 100 / span);
			if (pct < 0) pct = 0;
			if (pct > 100) pct = 100;
			if (pct != lastPercent)
			{
				lastPercent = pct;
				::PostMessage(job->notify, WM_VE_PROGRESS, pct, 0);
			}
		}
	}

	HRESULT hrFinal = writer->Finalize();
	if (FAILED(hr))
		return hr;
	return hrFinal;
}

UINT CVideoEditorWnd::ExportThread(LPVOID p)
{
	VeExportJob *job = (VeExportJob *)p;
	::CoInitializeEx(NULL, COINIT_MULTITHREADED);
	::MFStartup(MF_VERSION, MFSTARTUP_FULL);
	HRESULT hr = VeDoExport(job);
	::MFShutdown();
	::CoUninitialize();
	::PostMessage(job->notify, WM_VE_DONE, (WPARAM)hr, 0);
	delete job;
	return 0;
}

////////////////////////////////////////////////////////////////////////////////
// Window

BEGIN_MESSAGE_MAP(CVideoEditorWnd, CWnd)
	ON_WM_CREATE()
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_SIZE()
	ON_WM_TIMER()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONUP()
	ON_WM_MOUSEMOVE()
	ON_WM_KEYDOWN()
	ON_WM_CLOSE()
	ON_WM_GETMINMAXINFO()
	ON_MESSAGE(WM_MOUSELEAVE, &CVideoEditorWnd::OnMouseLeave)
	ON_MESSAGE(WM_VE_PROGRESS, &CVideoEditorWnd::OnExportProgress)
	ON_MESSAGE(WM_VE_DONE, &CVideoEditorWnd::OnExportDone)
END_MESSAGE_MAP()

bool CVideoEditorWnd::Open(const CString &path)
{
	if (!::PathFileExists(path))
		return false;

	VeEnsureMF();
	CVideoEditorWnd *w = new CVideoEditorWnd(path);

	CPoint pt;
	::GetCursorPos(&pt);
	MONITORINFO mi;
	mi.cbSize = sizeof(mi);
	CRect work(0, 0, 1280, 800);
	if (::GetMonitorInfo(::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi))
		work = mi.rcWork;
	int W = work.Width() * 80 / 100, H = work.Height() * 85 / 100;
	CRect rc(work.left + (work.Width() - W) / 2, work.top + (work.Height() - H) / 2, 0, 0);
	rc.right = rc.left + W;
	rc.bottom = rc.top + H;

	CString cls = AfxRegisterWndClass(CS_DBLCLKS, ::LoadCursor(NULL, IDC_ARROW), NULL, AfxGetApp()->LoadIcon(IDR_MAINFRAME));
	CString title;
	title.Format(L"Orbia — Editor de vídeo — %s", ::PathFindFileName(path));
	if (!w->CreateEx(WS_EX_APPWINDOW, cls, title, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, rc, NULL, 0))
	{
		delete w;
		return false;
	}
	w->ShowWindow(OrbiaCfg::GetL(_T("Orbia_VidMax"), 0) ? SW_SHOWMAXIMIZED : SW_SHOW);
	w->UpdateWindow();
	::SetForegroundWindow(w->m_hWnd);
	w->SetFocus();
	return true;
}

CVideoEditorWnd::CVideoEditorWnd(const CString &path)
{
	m_path = path;
	m_player = NULL;
	m_callback = NULL;
	m_duration = 0;
	m_start = 0;
	m_end = 0;
	m_pos = 0;
	m_playing = false;
	m_mute = OrbiaCfg::GetL(_T("Orbia_VidMuted"), 0) != 0;
	m_ready = false;
	m_native = CSize(0, 0);
	m_hover = -1;
	m_dragWhat = 0;
	m_trackingLeave = false;
	m_exporting = false;
	m_exportPercent = 0;
}

CVideoEditorWnd::~CVideoEditorWnd()
{
}

void CVideoEditorWnd::PostNcDestroy()
{
	delete this;
}

int CVideoEditorWnd::S(int v)
{
	int dpi = 96;
	typedef UINT(WINAPI *GetDpiForWindowFn)(HWND);
	static GetDpiForWindowFn fn = (GetDpiForWindowFn)::GetProcAddress(::GetModuleHandle(_T("user32.dll")), "GetDpiForWindow");
	if (fn && m_hWnd)
	{
		UINT d = fn(m_hWnd);
		if (d > 0) dpi = d;
	}
	return ::MulDiv(v, dpi, 96);
}

int CVideoEditorWnd::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
	if (CWnd::OnCreate(lpCreateStruct) == -1)
		return -1;

	BOOL dark = TRUE;
	::DwmSetWindowAttribute(m_hWnd, 20, &dark, sizeof(dark));

	CString vcls = AfxRegisterWndClass(0, ::LoadCursor(NULL, IDC_ARROW), (HBRUSH)::GetStockObject(BLACK_BRUSH), NULL);
	m_video.CreateEx(0, vcls, _T(""), WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, CRect(0, 0, 10, 10), this, 1);

	m_callback = new CVideoPlayerCallback(this);
	HRESULT hr = ::MFPCreateMediaPlayer(m_path, TRUE, MFP_OPTION_NONE, m_callback, m_video.m_hWnd, &m_player);
	if (FAILED(hr) || m_player == NULL)
	{
		m_player = NULL;
		Toast(L"Não foi possível abrir este vídeo");
	}
	else
	{
		m_playing = true;
		m_player->SetMute(m_mute ? TRUE : FALSE);
	}

	SetTimer(VE_TIMER_POS, 40, NULL);
	return 0;
}

void CVideoEditorWnd::OnPlayerEvent(void *pEventHeader)
{
	MFP_EVENT_HEADER *h = (MFP_EVENT_HEADER *)pEventHeader;
	if (h == NULL || m_player == NULL || h->pMediaPlayer != m_player)
		return;

	if (h->eEventType == MFP_EVENT_TYPE_MEDIAITEM_SET)
	{
		if (FAILED(h->hrEvent))
		{
			Toast(L"Não foi possível tocar este vídeo");
			return;
		}
		PROPVARIANT pv;
		::PropVariantInit(&pv);
		if (SUCCEEDED(m_player->GetDuration(GUID_NULL, &pv)))
		{
			m_duration = (LONGLONG)pv.uhVal.QuadPart;
			::PropVariantClear(&pv);
		}
		SIZE v = { 0, 0 }, ar = { 0, 0 };
		if (SUCCEEDED(m_player->GetNativeVideoSize(&v, &ar)))
			m_native = CSize(v.cx, v.cy);
		m_start = 0;
		m_end = m_duration;
		m_ready = true;
		m_player->SetMute(m_mute ? TRUE : FALSE);
		if (!OrbiaCfg::GetL(_T("Orbia_VidAutoplay"), 1))
		{
			m_player->Pause();
			m_playing = false;
		}
		Layout();
		Invalidate(FALSE);
	}
	else if (h->eEventType == MFP_EVENT_TYPE_PLAYBACK_ENDED)
	{
		SeekTo(m_start);
		if (m_playing)
			m_player->Play();
	}
}

LONGLONG CVideoEditorWnd::GetPos()
{
	if (m_player == NULL)
		return 0;
	PROPVARIANT pv;
	::PropVariantInit(&pv);
	LONGLONG t = m_pos;
	if (SUCCEEDED(m_player->GetPosition(GUID_NULL, &pv)))
	{
		t = (LONGLONG)pv.uhVal.QuadPart;
		::PropVariantClear(&pv);
	}
	return t;
}

void CVideoEditorWnd::SeekTo(LONGLONG t)
{
	if (t < 0) t = 0;
	if (m_duration > 0 && t > m_duration) t = m_duration;
	m_pos = t;
	if (m_player)
	{
		PROPVARIANT pv;
		::PropVariantInit(&pv);
		pv.vt = VT_I8;
		pv.hVal.QuadPart = t;
		m_player->SetPosition(GUID_NULL, &pv);
	}
	Invalidate(FALSE);
}

void CVideoEditorWnd::TogglePlay()
{
	if (m_player == NULL)
		return;
	if (m_playing)
	{
		m_player->Pause();
		m_playing = false;
	}
	else
	{
		if (m_pos >= m_end - ONE_SECOND / 20 || m_pos < m_start)
			SeekTo(m_start);
		m_player->Play();
		m_playing = true;
	}
	Layout();
	Invalidate(FALSE);
}

CString CVideoEditorWnd::FormatTime(LONGLONG t)
{
	if (t < 0) t = 0;
	LONGLONG ms = t / 10000;
	int minutes = (int)(ms / 60000);
	double sec = (ms % 60000) / 1000.0;
	CString s;
	s.Format(L"%02d:%04.1f", minutes, sec);
	return s;
}

CRect CVideoEditorWnd::VideoRect()
{
	CRect rc;
	GetClientRect(rc);
	rc.top += S(52);
	rc.bottom -= S(150);
	rc.DeflateRect(S(12), S(10));
	if (rc.bottom < rc.top) rc.bottom = rc.top;
	return rc;
}

CRect CVideoEditorWnd::TrackRect()
{
	CRect rc;
	GetClientRect(rc);
	CRect t(rc.left + S(24), rc.bottom - S(128), rc.right - S(24), rc.bottom - S(96));
	return t;
}

LONGLONG CVideoEditorWnd::XToTime(int x)
{
	CRect t = TrackRect();
	if (m_duration <= 0 || t.Width() <= 0)
		return 0;
	double f = (double)(x - t.left) / t.Width();
	if (f < 0) f = 0;
	if (f > 1) f = 1;
	return (LONGLONG)(f * m_duration);
}

int CVideoEditorWnd::TimeToX(LONGLONG tm)
{
	CRect t = TrackRect();
	if (m_duration <= 0)
		return t.left;
	return t.left + (int)((double)tm / m_duration * t.Width());
}

void CVideoEditorWnd::Layout()
{
	m_buttons.clear();
	CRect client;
	GetClientRect(client);

	// top bar (right aligned)
	struct { int kind; int w; CString label; } top[] = {
		{ B_SAVE, 170, L"Salvar e copiar" },
		{ B_CLOSE, 90, L"Fechar" },
		{ B_FRAME, 220, L"Capturar quadro (vira imagem)" },
		{ B_MUTE, 110, m_mute ? L"Som: desligado" : L"Som: ligado" },
	};
	int rx = client.right - S(12);
	int cy = S(26);
	for (int i = 0; i < 4; i++)
	{
		int w = S(top[i].w);
		Btn b;
		b.rc = CRect(rx - w, cy - S(16), rx, cy + S(16));
		b.kind = top[i].kind;
		b.label = top[i].label;
		m_buttons.push_back(b);
		rx -= w + S(8);
	}

	// bottom row
	int by = client.bottom - S(52);
	struct { int kind; int w; CString label; } bottom[] = {
		{ B_PLAY, 110, m_playing ? L"Pausar" : L"Tocar" },
		{ B_TO_START, 150, L"Voltar ao início" },
		{ B_SET_START, 200, L"Começar o corte aqui (I)" },
		{ B_SET_END, 200, L"Terminar o corte aqui (O)" },
	};
	int x = client.left + S(24);
	for (int i = 0; i < 4; i++)
	{
		int w = S(bottom[i].w);
		Btn b;
		b.rc = CRect(x, by, x + w, by + S(34));
		b.kind = bottom[i].kind;
		b.label = bottom[i].label;
		m_buttons.push_back(b);
		x += w + S(8);
	}

	if (m_video.m_hWnd)
	{
		CRect vr = VideoRect();
		m_video.MoveWindow(vr, TRUE);
		if (m_player)
			m_player->UpdateVideo();
	}
}

void CVideoEditorWnd::OnSize(UINT nType, int cx, int cy)
{
	CWnd::OnSize(nType, cx, cy);
	Layout();
	Invalidate(FALSE);
}

void CVideoEditorWnd::OnGetMinMaxInfo(MINMAXINFO *lpMMI)
{
	lpMMI->ptMinTrackSize.x = S(980);
	lpMMI->ptMinTrackSize.y = S(560);
	CWnd::OnGetMinMaxInfo(lpMMI);
}

BOOL CVideoEditorWnd::OnEraseBkgnd(CDC *pDC)
{
	return TRUE;
}

void CVideoEditorWnd::Toast(LPCTSTR text)
{
	m_toast = text;
	SetTimer(VE_TIMER_TOAST, 3500, NULL);
	Invalidate(FALSE);
}

void CVideoEditorWnd::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == VE_TIMER_POS)
	{
		if (m_ready && m_dragWhat == 0)
		{
			LONGLONG p = GetPos();
			if (m_playing && p >= m_end && m_end > m_start)
			{
				SeekTo(m_start);
				p = m_start;
			}
			if (p != m_pos)
			{
				m_pos = p;
				CRect client;
				GetClientRect(client);
				CRect bottom(client.left, VideoRect().bottom, client.right, client.bottom);
				InvalidateRect(bottom, FALSE);
			}
		}
		return;
	}
	if (nIDEvent == VE_TIMER_TOAST)
	{
		KillTimer(VE_TIMER_TOAST);
		m_toast.Empty();
		Invalidate(FALSE);
		return;
	}
	CWnd::OnTimer(nIDEvent);
}

void CVideoEditorWnd::OnPaint()
{
	CPaintDC dc(this);
	CRect client;
	GetClientRect(client);
	if (client.Width() <= 0 || client.Height() <= 0)
		return;

	CDC mem;
	mem.CreateCompatibleDC(&dc);
	CBitmap bmp;
	bmp.CreateCompatibleBitmap(&dc, client.Width(), client.Height());
	CBitmap *old = mem.SelectObject(&bmp);
	mem.FillSolidRect(client, RGB(30, 31, 34));

	{
		Gdiplus::Graphics g(mem.m_hDC);
		g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

		Gdiplus::SolidBrush bar(Gdiplus::Color(255, 24, 24, 27));
		g.FillRectangle(&bar, 0, 0, client.Width(), S(52));
		g.FillRectangle(&bar, 0, VideoRect().bottom + S(10), client.Width(), client.Height());

		Gdiplus::Font title(L"Segoe UI", (Gdiplus::REAL)S(15), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
		Gdiplus::SolidBrush white(Gdiplus::Color(255, 232, 232, 235));
		Gdiplus::SolidBrush gray(Gdiplus::Color(255, 150, 150, 156));
		Gdiplus::StringFormat left;
		left.SetLineAlignment(Gdiplus::StringAlignmentCenter);
		left.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
		left.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
		g.DrawString(L"Orbia — Editor de vídeo", -1, &title, Gdiplus::RectF((Gdiplus::REAL)S(14), 0, (Gdiplus::REAL)S(300), (Gdiplus::REAL)S(52)), &left, &white);

		// buttons
		Gdiplus::Font bf(L"Segoe UI", (Gdiplus::REAL)S(13), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
		Gdiplus::Font bfb(L"Segoe UI", (Gdiplus::REAL)S(13), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
		Gdiplus::StringFormat center;
		center.SetAlignment(Gdiplus::StringAlignmentCenter);
		center.SetLineAlignment(Gdiplus::StringAlignmentCenter);
		for (size_t i = 0; i < m_buttons.size(); i++)
		{
			const Btn &b = m_buttons[i];
			Gdiplus::RectF r((Gdiplus::REAL)b.rc.left, (Gdiplus::REAL)b.rc.top, (Gdiplus::REAL)b.rc.Width(), (Gdiplus::REAL)b.rc.Height());
			Gdiplus::Color bg = (int)i == m_hover ? Gdiplus::Color(255, 62, 65, 72) : Gdiplus::Color(255, 47, 49, 54);
			if (b.kind == B_SAVE)
				bg = (int)i == m_hover ? Gdiplus::Color(255, 34, 197, 94) : Gdiplus::Color(255, 22, 163, 74);
			else if (b.kind == B_PLAY)
				bg = (int)i == m_hover ? Gdiplus::Color(255, 139, 92, 246) : Gdiplus::Color(255, 124, 58, 237);
			else if (b.kind == B_MUTE && m_mute)
				bg = Gdiplus::Color(255, 185, 28, 28);
			if (m_exporting && b.kind == B_SAVE)
				bg = Gdiplus::Color(255, 70, 70, 76);
			Gdiplus::GraphicsPath path;
			VeAddRoundRect(path, r, (Gdiplus::REAL)S(6));
			Gdiplus::SolidBrush br(bg);
			g.FillPath(&br, &path);
			g.DrawString(b.label, -1, b.kind == B_SAVE ? &bfb : &bf, r, &center, &white);
		}

		// timeline
		CRect t = TrackRect();
		Gdiplus::RectF tr((Gdiplus::REAL)t.left, (Gdiplus::REAL)t.top, (Gdiplus::REAL)t.Width(), (Gdiplus::REAL)t.Height());
		{
			Gdiplus::GraphicsPath p;
			VeAddRoundRect(p, tr, (Gdiplus::REAL)S(6));
			Gdiplus::SolidBrush tb(Gdiplus::Color(255, 47, 49, 54));
			g.FillPath(&tb, &p);
		}
		if (m_duration > 0)
		{
			int xs = TimeToX(m_start), xe = TimeToX(m_end);
			Gdiplus::SolidBrush sel(Gdiplus::Color(150, 124, 58, 237));
			g.FillRectangle(&sel, (Gdiplus::REAL)xs, tr.Y, (Gdiplus::REAL)(xe - xs), tr.Height);

			Gdiplus::SolidBrush handle(Gdiplus::Color(255, 196, 181, 253));
			g.FillRectangle(&handle, (Gdiplus::REAL)(xs - S(3)), tr.Y - S(6), (Gdiplus::REAL)S(6), tr.Height + S(12));
			g.FillRectangle(&handle, (Gdiplus::REAL)(xe - S(3)), tr.Y - S(6), (Gdiplus::REAL)S(6), tr.Height + S(12));

			int xp = TimeToX(m_pos);
			Gdiplus::Pen ph(Gdiplus::Color(255, 255, 255, 255), (Gdiplus::REAL)S(2));
			g.DrawLine(&ph, (Gdiplus::REAL)xp, tr.Y - S(8), (Gdiplus::REAL)xp, tr.Y + tr.Height + S(8));
			g.FillEllipse(&white, (Gdiplus::REAL)(xp - S(6)), tr.Y - S(14), (Gdiplus::REAL)S(12), (Gdiplus::REAL)S(12));
		}

		// time labels
		Gdiplus::Font smallFont(L"Segoe UI", (Gdiplus::REAL)S(13), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
		CString info;
		info.Format(L"Posição %s / %s      Corte: %s → %s  (%s)", (LPCTSTR)FormatTime(m_pos), (LPCTSTR)FormatTime(m_duration),
			(LPCTSTR)FormatTime(m_start), (LPCTSTR)FormatTime(m_end), (LPCTSTR)FormatTime(m_end - m_start));
		g.DrawString(info, -1, &smallFont, Gdiplus::RectF(tr.X, tr.Y + tr.Height + S(6), tr.Width, (Gdiplus::REAL)S(24)), &left, &gray);

		CString help = L"Espaço: tocar/pausar   ·   ← →: andar 1 s   ·   I / O: marcar início e fim   ·   Arraste as barrinhas roxas para cortar   ·   Enter: salvar e copiar";
		Gdiplus::StringFormat right;
		right.SetAlignment(Gdiplus::StringAlignmentFar);
		right.SetLineAlignment(Gdiplus::StringAlignmentCenter);
		right.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
		right.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
		int helpLeft = m_buttons.empty() ? S(24) : m_buttons.back().rc.right + S(16);
		g.DrawString(help, -1, &smallFont, Gdiplus::RectF((Gdiplus::REAL)helpLeft, (Gdiplus::REAL)(client.bottom - S(52)), (Gdiplus::REAL)(client.right - S(24) - helpLeft), (Gdiplus::REAL)S(34)), &right, &gray);

		if (m_exporting)
		{
			CRect vr = VideoRect();
			Gdiplus::RectF box((Gdiplus::REAL)(vr.CenterPoint().x - S(200)), (Gdiplus::REAL)(S(60)), (Gdiplus::REAL)S(400), (Gdiplus::REAL)S(56));
			Gdiplus::GraphicsPath p;
			VeAddRoundRect(p, box, (Gdiplus::REAL)S(10));
			Gdiplus::SolidBrush bb(Gdiplus::Color(240, 32, 33, 36));
			g.FillPath(&bb, &p);
			CString txt;
			txt.Format(L"Salvando vídeo… %d%%", m_exportPercent);
			g.DrawString(txt, -1, &bfb, Gdiplus::RectF(box.X, box.Y, box.Width, box.Height - S(14)), &center, &white);
			Gdiplus::SolidBrush pbg(Gdiplus::Color(255, 60, 60, 66));
			Gdiplus::SolidBrush pfg(Gdiplus::Color(255, 124, 58, 237));
			g.FillRectangle(&pbg, box.X + S(16), box.Y + box.Height - S(14), box.Width - S(32), (Gdiplus::REAL)S(6));
			g.FillRectangle(&pfg, box.X + S(16), box.Y + box.Height - S(14), (box.Width - S(32)) * m_exportPercent / 100.0f, (Gdiplus::REAL)S(6));
		}

		if (!m_toast.IsEmpty())
		{
			Gdiplus::RectF m;
			g.MeasureString(m_toast, -1, &bfb, Gdiplus::PointF(0, 0), &m);
			CRect vr = VideoRect();
			Gdiplus::RectF box((Gdiplus::REAL)(vr.CenterPoint().x - m.Width / 2 - S(18)), (Gdiplus::REAL)(S(60)), m.Width + S(36), (Gdiplus::REAL)S(38));
			Gdiplus::GraphicsPath p;
			VeAddRoundRect(p, box, (Gdiplus::REAL)S(10));
			Gdiplus::SolidBrush bb(Gdiplus::Color(235, 22, 163, 74));
			g.FillPath(&bb, &p);
			g.DrawString(m_toast, -1, &bfb, box, &center, &white);
		}
	}

	dc.BitBlt(0, 0, client.Width(), client.Height(), &mem, 0, 0, SRCCOPY);
	mem.SelectObject(old);
}

void CVideoEditorWnd::Click(int kind)
{
	switch (kind)
	{
	case B_PLAY: TogglePlay(); break;
	case B_TO_START: SeekTo(m_start); break;
	case B_SET_START:
		if (m_pos < m_end - ONE_SECOND / 10)
			m_start = m_pos;
		Invalidate(FALSE);
		break;
	case B_SET_END:
		if (m_pos > m_start + ONE_SECOND / 10)
			m_end = m_pos;
		Invalidate(FALSE);
		break;
	case B_MUTE:
		m_mute = !m_mute;
		if (m_player)
			m_player->SetMute(m_mute ? TRUE : FALSE);
		Layout();
		Invalidate(FALSE);
		break;
	case B_FRAME: CaptureFrame(); break;
	case B_SAVE: StartExport(); break;
	case B_CLOSE: SendMessage(WM_CLOSE); break;
	}
}

void CVideoEditorWnd::OnLButtonDown(UINT nFlags, CPoint point)
{
	SetFocus();
	for (size_t i = 0; i < m_buttons.size(); i++)
	{
		if (m_buttons[i].rc.PtInRect(point))
		{
			Click(m_buttons[i].kind);   // may close the window
			return;
		}
	}

	CRect t = TrackRect();
	CRect hit = t;
	hit.InflateRect(S(8), S(16));
	if (m_duration > 0 && hit.PtInRect(point))
	{
		int xs = TimeToX(m_start), xe = TimeToX(m_end);
		if (abs(point.x - xs) <= S(8))
			m_dragWhat = 2;
		else if (abs(point.x - xe) <= S(8))
			m_dragWhat = 3;
		else
		{
			m_dragWhat = 1;
			SeekTo(XToTime(point.x));
		}
		SetCapture();
	}
}

void CVideoEditorWnd::OnMouseMove(UINT nFlags, CPoint point)
{
	if (!m_trackingLeave)
	{
		TRACKMOUSEEVENT tme;
		tme.cbSize = sizeof(tme);
		tme.dwFlags = TME_LEAVE;
		tme.hwndTrack = m_hWnd;
		tme.dwHoverTime = 0;
		::TrackMouseEvent(&tme);
		m_trackingLeave = true;
	}

	if (m_dragWhat != 0)
	{
		LONGLONG tm = XToTime(point.x);
		if (m_dragWhat == 1)
			SeekTo(tm);
		else if (m_dragWhat == 2)
		{
			if (tm > m_end - ONE_SECOND / 10) tm = m_end - ONE_SECOND / 10;
			m_start = tm < 0 ? 0 : tm;
			SeekTo(m_start);
		}
		else if (m_dragWhat == 3)
		{
			if (tm < m_start + ONE_SECOND / 10) tm = m_start + ONE_SECOND / 10;
			m_end = tm > m_duration ? m_duration : tm;
			SeekTo(m_end);
		}
		Invalidate(FALSE);
		return;
	}

	int hover = -1;
	for (size_t i = 0; i < m_buttons.size(); i++)
		if (m_buttons[i].rc.PtInRect(point)) hover = (int)i;
	if (hover != m_hover)
	{
		m_hover = hover;
		Invalidate(FALSE);
	}

	CRect hit = TrackRect();
	hit.InflateRect(S(8), S(16));
	LPCTSTR cur = IDC_ARROW;
	if (hover >= 0)
		cur = IDC_HAND;
	else if (m_duration > 0 && hit.PtInRect(point))
	{
		int xs = TimeToX(m_start), xe = TimeToX(m_end);
		cur = (abs(point.x - xs) <= S(8) || abs(point.x - xe) <= S(8)) ? IDC_SIZEWE : IDC_HAND;
	}
	::SetCursor(::LoadCursor(NULL, cur));
}

void CVideoEditorWnd::OnLButtonUp(UINT nFlags, CPoint point)
{
	if (m_dragWhat != 0)
	{
		m_dragWhat = 0;
		ReleaseCapture();
		Invalidate(FALSE);
	}
}

LRESULT CVideoEditorWnd::OnMouseLeave(WPARAM, LPARAM)
{
	m_trackingLeave = false;
	if (m_hover != -1)
	{
		m_hover = -1;
		Invalidate(FALSE);
	}
	return 0;
}

void CVideoEditorWnd::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
{
	switch (nChar)
	{
	case VK_SPACE: TogglePlay(); return;
	case 'I': Click(B_SET_START); return;
	case 'O': Click(B_SET_END); return;
	case VK_LEFT: SeekTo(m_pos - ((::GetKeyState(VK_SHIFT) & 0x8000) ? ONE_SECOND / 10 : ONE_SECOND)); return;
	case VK_RIGHT: SeekTo(m_pos + ((::GetKeyState(VK_SHIFT) & 0x8000) ? ONE_SECOND / 10 : ONE_SECOND)); return;
	case VK_HOME: SeekTo(m_start); return;
	case VK_RETURN: StartExport(); return;
	case VK_ESCAPE: SendMessage(WM_CLOSE); return;
	}
	CWnd::OnKeyDown(nChar, nRepCnt, nFlags);
}

void CVideoEditorWnd::CaptureFrame()
{
	VeEnsureMF();
	CComPtr<IMFAttributes> ra;
	MFCreateAttributes(&ra, 2);
	ra->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
	CComPtr<IMFSourceReader> reader;
	if (FAILED(MFCreateSourceReaderFromURL(m_path, ra, &reader)))
	{
		Toast(L"Não foi possível capturar o quadro");
		return;
	}
	reader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
	reader->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

	CComPtr<IMFMediaType> req;
	MFCreateMediaType(&req);
	req->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
	req->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
	if (FAILED(reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, req)))
	{
		Toast(L"Não foi possível capturar o quadro");
		return;
	}
	CComPtr<IMFMediaType> cur;
	reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur);
	UINT32 w = 0, h = 0;
	MFGetAttributeSize(cur, MF_MT_FRAME_SIZE, &w, &h);
	LONG stride = (LONG)MFGetAttributeUINT32(cur, MF_MT_DEFAULT_STRIDE, w * 4);
	if (w == 0 || h == 0)
		return;

	LONGLONG target = GetPos();
	PROPVARIANT var;
	::PropVariantInit(&var);
	var.vt = VT_I8;
	var.hVal.QuadPart = target;
	reader->SetCurrentPosition(GUID_NULL, var);

	CComPtr<IMFSample> chosen;
	for (int i = 0; i < 600; i++)
	{
		DWORD idx = 0, flags = 0;
		LONGLONG ts = 0;
		CComPtr<IMFSample> s;
		if (FAILED(reader->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &idx, &flags, &ts, &s)))
			break;
		if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
			break;
		if (!s)
			continue;
		chosen = s;
		LONGLONG dur = 0;
		s->GetSampleDuration(&dur);
		if (ts + dur >= target)
			break;
	}
	if (!chosen)
	{
		Toast(L"Não foi possível capturar o quadro");
		return;
	}

	CComPtr<IMFMediaBuffer> buf;
	if (FAILED(chosen->ConvertToContiguousBuffer(&buf)))
		return;
	BYTE *data = NULL;
	DWORD len = 0;
	if (FAILED(buf->Lock(&data, NULL, &len)))
		return;

	Gdiplus::Bitmap *bmp = new Gdiplus::Bitmap(w, h, PixelFormat32bppARGB);
	Gdiplus::BitmapData bd;
	Gdiplus::Rect r(0, 0, w, h);
	if (bmp->LockBits(&r, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &bd) == Gdiplus::Ok)
	{
		LONG absStride = stride < 0 ? -stride : stride;
		for (UINT y = 0; y < h; y++)
		{
			const BYTE *src = stride > 0 ? data + (SIZE_T)y * absStride : data + (SIZE_T)(h - 1 - y) * absStride;
			if ((SIZE_T)(src - data) + w * 4 > len)
				break;
			BYTE *dst = (BYTE *)bd.Scan0 + (SIZE_T)y * bd.Stride;
			for (UINT x = 0; x < w; x++)
			{
				dst[x * 4 + 0] = src[x * 4 + 0];
				dst[x * 4 + 1] = src[x * 4 + 1];
				dst[x * 4 + 2] = src[x * 4 + 2];
				dst[x * 4 + 3] = 255;
			}
		}
		bmp->UnlockBits(&bd);
	}
	buf->Unlock();

	if (m_playing)
		TogglePlay();

	CString title;
	title.Format(L"Quadro de %s em %s", ::PathFindFileName(m_path), (LPCTSTR)FormatTime(target));
	CImageEditorWnd::Open(bmp, title);
}

void CVideoEditorWnd::StartExport()
{
	if (m_exporting || !m_ready)
		return;

	CString folder = OrbiaCfg::VideoFolder();
	::SHCreateDirectoryEx(NULL, folder, NULL);

	CString base = ::PathFindFileName(m_path);
	::PathRemoveExtension(base.GetBuffer());
	base.ReleaseBuffer();

	CString out;
	out.Format(L"%s\\%s_editado.mp4", (LPCTSTR)folder, (LPCTSTR)base);
	for (int i = 2; ::PathFileExists(out) && i < 1000; i++)
		out.Format(L"%s\\%s_editado (%d).mp4", (LPCTSTR)folder, (LPCTSTR)base, i);

	if (m_playing)
		TogglePlay();

	VeExportJob *job = new VeExportJob();
	job->in = m_path;
	job->out = out;
	job->start = m_start;
	job->end = m_end > m_start ? m_end : m_duration;
	job->mute = m_mute;
	long q = OrbiaCfg::GetL(_T("Orbia_VidQuality"), 1);
	job->quality = q <= 0 ? 0.08 : (q == 1 ? 0.14 : 0.25);
	job->notify = m_hWnd;

	m_exportOut = out;
	m_exporting = true;
	m_exportPercent = 0;
	Invalidate(FALSE);
	AfxBeginThread(ExportThread, job);
}

LRESULT CVideoEditorWnd::OnExportProgress(WPARAM wParam, LPARAM lParam)
{
	m_exportPercent = (int)wParam;
	Invalidate(FALSE);
	return 0;
}

LRESULT CVideoEditorWnd::OnExportDone(WPARAM wParam, LPARAM lParam)
{
	m_exporting = false;
	HRESULT hr = (HRESULT)wParam;
	if (SUCCEEDED(hr) && ::PathFileExists(m_exportOut))
	{
		if (OrbiaCfg::GetL(_T("Orbia_VidCopy"), 1))
		{
			PutFileOnClipboard(m_hWnd, m_exportOut);
			Toast(L"Vídeo salvo e copiado ✓  (cole com Ctrl+V)");
		}
		else
		{
			Toast(L"Vídeo salvo ✓");
		}
	}
	else
	{
		CString msg;
		msg.Format(L"Não foi possível salvar o vídeo (erro 0x%08X)", (unsigned)hr);
		Toast(msg);
	}
	return 0;
}

void CVideoEditorWnd::OnClose()
{
	if (m_exporting)
	{
		Toast(L"Espere terminar de salvar o vídeo");
		return;
	}
	KillTimer(VE_TIMER_POS);
	if (m_player)
	{
		m_player->Shutdown();
		m_player->Release();
		m_player = NULL;
	}
	if (m_callback)
	{
		m_callback->m_owner = NULL;
		m_callback->Release();
		m_callback = NULL;
	}
	DestroyWindow();
}
