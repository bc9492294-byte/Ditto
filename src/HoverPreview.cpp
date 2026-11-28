// Ditto+ : instant hover preview for images and videos.

#include "stdafx.h"
#include "CP_Main.h"
#include "HoverPreview.h"
#include "ImageEditor.h"
#include "VideoEditor.h"
#include "Options.h"
#include "Clip.h"
#include "MainFrm.h"
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>
// strmif.h (pulled in by mfplay.h) clashes with std::byte; force the Windows one
#define byte ::byte
#include <mfapi.h>
#include <mfplay.h>
#undef byte

#pragma comment(lib, "mfplay.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")

#define HP_TIMER_TRACK  7101
#define HP_TIMER_DELAY  7102
#define HP_TIMER_GIF    7103


// ---- temporary diagnostics (Documents\Area de Transferencia\dittoplus_log.txt) ----
#include <shlobj.h>
static int g_hpLogCount = 0;
void HpLog(LPCTSTR fmt, ...)
{
	if (g_hpLogCount > 400)
		return;
	g_hpLogCount++;
	TCHAR docs[MAX_PATH] = { 0 };
	if (FAILED(::SHGetFolderPath(NULL, CSIDL_PERSONAL, NULL, 0, docs)))
		return;
	CString path = CString(docs) + _T("\\Area de Transferencia\\dittoplus_log.txt");
	if (!::PathFileExists(path))
		return;   // diagnostics only when this file exists
	CString msg;
	va_list args;
	va_start(args, fmt);
	msg.FormatV(fmt, args);
	va_end(args);
	CString line;
	line.Format(_T("%u: %s\r\n"), ::GetTickCount(), (LPCTSTR)msg);
	FILE *f = NULL;
	if (_tfopen_s(&f, path, _T("a, ccs=UTF-8")) == 0 && f)
	{
		_fputts(line, f);
		fclose(f);
	}
}

static int HpMin(int a, int b) { return a < b ? a : b; }
static int HpMax(int a, int b) { return a > b ? a : b; }
static double HpMinD(double a, double b) { return a < b ? a : b; }

static const long g_sizeValues[] = { 20, 30, 45, 60, 75, 90, 100 };
static const WCHAR *g_sizeNames[] = { L"Mínimo (20%)", L"Pequeno (30%)", L"Médio (45%)", L"Grande (60%)", L"Muito grande (75%)", L"Enorme (90%)", L"Tela inteira (100%)" };
static const long g_delayValues[] = { 0, 150, 300, 600 };
static const WCHAR *g_delayNames[] = { L"Instantâneo (sem atraso)", L"150 ms", L"300 ms", L"600 ms" };

////////////////////////////////////////////////////////////////////////////////
// Settings

BOOL CHoverPreviewSettings::Enabled() { return CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverEnabled"), TRUE); }
void CHoverPreviewSettings::SetEnabled(BOOL v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverEnabled"), v); }
long CHoverPreviewSettings::SizePercent()
{
	long v = CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverSize"), 60);
	if (v < 15) v = 15;
	if (v > 100) v = 100;
	return v;
}
void CHoverPreviewSettings::SetSizePercent(long v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverSize"), v); }
long CHoverPreviewSettings::DelayMs() { return CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverDelay"), 0); }
void CHoverPreviewSettings::SetDelayMs(long v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverDelay"), v); }
BOOL CHoverPreviewSettings::Video() { return CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverVideo"), TRUE); }
void CHoverPreviewSettings::SetVideo(BOOL v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverVideo"), v); }
BOOL CHoverPreviewSettings::VideoSound() { return CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverVideoSound"), FALSE); }
void CHoverPreviewSettings::SetVideoSound(BOOL v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverVideoSound"), v); }
long CHoverPreviewSettings::Position() { return CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverPosition"), 0); }
void CHoverPreviewSettings::SetPosition(long v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverPosition"), v); }
BOOL CHoverPreviewSettings::Upscale() { return CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverUpscale"), TRUE); }
void CHoverPreviewSettings::SetUpscale(BOOL v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverUpscale"), v); }
BOOL CHoverPreviewSettings::Footer() { return CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverFooter"), TRUE); }
void CHoverPreviewSettings::SetFooter(BOOL v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverFooter"), v); }
long CHoverPreviewSettings::SizeMode() { return CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverSizeMode"), 0); }
void CHoverPreviewSettings::SetSizeMode(long v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverSizeMode"), v); }
long CHoverPreviewSettings::SizeWidth() { long v = CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverW"), 1200); return v < 100 ? 100 : v; }
void CHoverPreviewSettings::SetSizeWidth(long v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverW"), v); }
long CHoverPreviewSettings::SizeHeight() { long v = CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverH"), 900); return v < 100 ? 100 : v; }
void CHoverPreviewSettings::SetSizeHeight(long v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverH"), v); }
long CHoverPreviewSettings::FixedX() { return CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverX"), 100); }
void CHoverPreviewSettings::SetFixedX(long v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverX"), v); }
long CHoverPreviewSettings::FixedY() { return CGetSetOptions::GetProfileLong(_T("DittoPlus_HoverY"), 100); }
void CHoverPreviewSettings::SetFixedY(long v) { CGetSetOptions::SetProfileLong(_T("DittoPlus_HoverY"), v); }
void CHoverPreviewSettings::OpenSettingsWindow() { CHoverPreviewSettingsWnd::ShowWindowSingleton(); }

void CHoverPreviewSettings::FillSettingsMenu(CMenu &menu)
{
	menu.AppendMenu(MF_STRING, ID_HP_OPEN_SETTINGS, L"Configurações do Orbia (prévia, editores, histórico)…");
	menu.AppendMenu(MF_SEPARATOR);
	menu.AppendMenu(MF_STRING | (Enabled() ? MF_CHECKED : 0), ID_HP_TOGGLE_ENABLED, L"Mostrar prévia ao passar o mouse");
	menu.AppendMenu(MF_SEPARATOR);

	long size = SizeMode() == 0 ? SizePercent() : -1;
	CString current;
	if (SizeMode() == 0)
		current.Format(L"Tamanho atual: %d%% da tela  (Ctrl + roda do mouse muda)", size);
	else
		current.Format(L"Tamanho atual: %d × %d pixels  (Ctrl + roda do mouse muda)", SizeWidth(), SizeHeight());
	menu.AppendMenu(MF_STRING | MF_GRAYED, 0, current);
	for (int i = 0; i <= ID_HP_SIZE_LAST - ID_HP_SIZE_FIRST; i++)
	{
		menu.AppendMenu(MF_STRING | (size == g_sizeValues[i] ? MF_CHECKED : 0), ID_HP_SIZE_FIRST + i, CString(L"Tamanho: ") + g_sizeNames[i]);
	}
	menu.AppendMenu(MF_SEPARATOR);

	long delay = DelayMs();
	for (int i = 0; i <= ID_HP_DELAY_LAST - ID_HP_DELAY_FIRST; i++)
	{
		menu.AppendMenu(MF_STRING | (delay == g_delayValues[i] ? MF_CHECKED : 0), ID_HP_DELAY_FIRST + i, CString(L"Tempo para abrir: ") + g_delayNames[i]);
	}
	menu.AppendMenu(MF_SEPARATOR);

	menu.AppendMenu(MF_STRING | (Position() == 0 ? MF_CHECKED : 0), ID_HP_POS_SIDE, L"Posição: ao lado da janela do Orbia");
	menu.AppendMenu(MF_STRING | (Position() == 1 ? MF_CHECKED : 0), ID_HP_POS_CURSOR, L"Posição: perto do mouse");
	menu.AppendMenu(MF_STRING | (Position() == 2 ? MF_CHECKED : 0), ID_HP_POS_CENTER, L"Posição: centro da tela");
	menu.AppendMenu(MF_SEPARATOR);
	menu.AppendMenu(MF_STRING | (Upscale() ? MF_CHECKED : 0), ID_HP_TOGGLE_UPSCALE, L"Ampliar imagens pequenas até o tamanho escolhido");
	menu.AppendMenu(MF_STRING | (Footer() ? MF_CHECKED : 0), ID_HP_TOGGLE_FOOTER, L"Mostrar barra de informações embaixo da prévia");
	menu.AppendMenu(MF_SEPARATOR);
	menu.AppendMenu(MF_STRING | (Video() ? MF_CHECKED : 0), ID_HP_TOGGLE_VIDEO, L"Prévia de vídeos (arquivos de vídeo copiados)");
	menu.AppendMenu(MF_STRING | (VideoSound() ? MF_CHECKED : 0), ID_HP_TOGGLE_SOUND, L"Tocar o som dos vídeos na prévia");
}

void CHoverPreviewSettings::AppendToMenu(CMenu *pMenu, bool editEnabled)
{
	if (pMenu == NULL)
		return;

	CMenu sub;
	sub.CreatePopupMenu();
	FillSettingsMenu(sub);

	pMenu->InsertMenu(0, MF_BYPOSITION | MF_SEPARATOR);
	pMenu->InsertMenu(0, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)sub.Detach(), L"Pré-visualização (imagens e vídeos)");
	pMenu->InsertMenu(0, MF_BYPOSITION | MF_STRING, ID_HP_OPEN_SETTINGS, L"Configurações do Orbia…");
	pMenu->InsertMenu(0, MF_BYPOSITION | MF_STRING | (editEnabled ? 0 : MF_GRAYED), ID_HP_EDIT_IMAGE, L"Editar imagem / vídeo");
}

bool CHoverPreviewSettings::HandleCommand(UINT id)
{
	if (id == ID_HP_TOGGLE_ENABLED) { SetEnabled(!Enabled()); return true; }
	if (id >= ID_HP_SIZE_FIRST && id <= ID_HP_SIZE_LAST) { SetSizeMode(0); SetSizePercent(g_sizeValues[id - ID_HP_SIZE_FIRST]); return true; }
	if (id == ID_HP_OPEN_SETTINGS) { OpenSettingsWindow(); return true; }
	if (id == ID_HP_POS_CENTER) { SetPosition(2); return true; }
	if (id >= ID_HP_DELAY_FIRST && id <= ID_HP_DELAY_LAST) { SetDelayMs(g_delayValues[id - ID_HP_DELAY_FIRST]); return true; }
	if (id == ID_HP_TOGGLE_VIDEO) { SetVideo(!Video()); return true; }
	if (id == ID_HP_TOGGLE_SOUND) { SetVideoSound(!VideoSound()); return true; }
	if (id == ID_HP_POS_SIDE) { SetPosition(0); return true; }
	if (id == ID_HP_POS_CURSOR) { SetPosition(1); return true; }
	if (id == ID_HP_TOGGLE_UPSCALE) { SetUpscale(!Upscale()); return true; }
	if (id == ID_HP_TOGGLE_FOOTER) { SetFooter(!Footer()); return true; }
	return false;
}

////////////////////////////////////////////////////////////////////////////////
// Clip source

static CString HpExtension(const CString &path)
{
	int dot = path.ReverseFind('.');
	if (dot < 0)
		return CString();
	CString ext = path.Mid(dot + 1);
	ext.MakeLower();
	return ext;
}

bool CClipPreviewSource::IsImageFile(const CString &path)
{
	CString e = HpExtension(path);
	return e == L"png" || e == L"jpg" || e == L"jpeg" || e == L"jpe" || e == L"bmp" || e == L"gif" ||
		e == L"tif" || e == L"tiff" || e == L"ico" || e == L"jfif" || e == L"dib";
}

bool CClipPreviewSource::IsVideoFile(const CString &path)
{
	CString e = HpExtension(path);
	return e == L"mp4" || e == L"m4v" || e == L"mov" || e == L"wmv" || e == L"avi" || e == L"mkv" ||
		e == L"webm" || e == L"3gp" || e == L"mpg" || e == L"mpeg" || e == L"ts" || e == L"m2ts" || e == L"asf";
}

Gdiplus::Bitmap *CClipPreviewSource::CloneToArgb(Gdiplus::Bitmap *src)
{
	if (src == NULL || src->GetLastStatus() != Gdiplus::Ok)
		return NULL;

	UINT w = src->GetWidth();
	UINT h = src->GetHeight();
	if (w == 0 || h == 0)
		return NULL;

	Gdiplus::Bitmap *dst = new Gdiplus::Bitmap(w, h, PixelFormat32bppARGB);
	if (dst->GetLastStatus() != Gdiplus::Ok)
	{
		delete dst;
		return NULL;
	}

	{
		Gdiplus::Graphics g(dst);
		g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
		g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
		g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
		g.DrawImage(src, Gdiplus::Rect(0, 0, w, h), 0, 0, w, h, Gdiplus::UnitPixel);
	}
	return dst;
}

Gdiplus::Bitmap *CClipPreviewSource::LoadImageFile(const CString &path, bool keepAnimation)
{
	Gdiplus::Bitmap *file = Gdiplus::Bitmap::FromFile(path);
	if (file == NULL)
		return NULL;
	if (file->GetLastStatus() != Gdiplus::Ok)
	{
		delete file;
		return NULL;
	}

	if (keepAnimation)
	{
		UINT dims = file->GetFrameDimensionsCount();
		if (dims > 0)
		{
			GUID dim;
			file->GetFrameDimensionsList(&dim, 1);
			if (file->GetFrameCount(&dim) > 1)
				return file;   // keep it as is so the frames can be played
		}
	}

	Gdiplus::Bitmap *copy = CloneToArgb(file);
	delete file;   // releases the file lock
	return copy;
}

static bool HpGetFiles(int clipId, CStringArray &files)
{
	CClipFormat cf;
	cf.m_cfType = CF_HDROP;
	if (theApp.GetClipData(clipId, cf) == FALSE || cf.m_hgData == NULL)
		return false;

	HDROP drop = (HDROP)cf.m_hgData;
	UINT count = ::DragQueryFile(drop, 0xFFFFFFFF, NULL, 0);
	for (UINT i = 0; i < count && i < 50; i++)
	{
		TCHAR path[MAX_PATH * 4] = { 0 };
		if (::DragQueryFile(drop, i, path, _countof(path)) > 0)
			files.Add(path);
	}
	return files.GetCount() > 0;
}

static Gdiplus::Bitmap *HpLoadClipBitmap(int clipId)
{
	Gdiplus::Bitmap *result = NULL;

	CClipFormat png;
	png.m_cfType = theApp.m_PNG_Format;
	if (theApp.GetClipData(clipId, png) && png.m_hgData)
	{
		Gdiplus::Bitmap *b = png.CreateGdiplusBitmap();
		result = CClipPreviewSource::CloneToArgb(b);
		delete b;
	}

	if (result == NULL)
	{
		CClipFormat dib;
		dib.m_cfType = CF_DIB;
		if (theApp.GetClipData(clipId, dib) && dib.m_hgData)
		{
			Gdiplus::Bitmap *b = dib.CreateGdiplusBitmap();
			result = CClipPreviewSource::CloneToArgb(b);
			delete b;
		}
	}

	return result;
}

bool CClipPreviewSource::Load(int clipId, bool wantVideo)
{
	bitmap = HpLoadClipBitmap(clipId);
	if (bitmap != NULL)
		return true;

	CStringArray files;
	if (HpGetFiles(clipId, files))
	{
		for (int i = 0; i < files.GetCount(); i++)
		{
			const CString &f = files[i];
			if (IsImageFile(f) && ::PathFileExists(f))
			{
				bitmap = LoadImageFile(f, true);
				if (bitmap)
				{
					filePath = f;
					return true;
				}
			}
			else if (wantVideo && IsVideoFile(f) && ::PathFileExists(f))
			{
				filePath = f;
				isVideo = true;
				return true;
			}
		}
	}

	return false;
}

bool ClipHasEditableImage(int clipId)
{
	if (clipId <= 0)
		return false;

	bool hasImage = false;
	{
		CClipFormat png;
		png.m_cfType = theApp.m_PNG_Format;
		if (theApp.GetClipData(clipId, png) && png.m_hgData)
			hasImage = true;
	}
	if (!hasImage)
	{
		CClipFormat dib;
		dib.m_cfType = CF_DIB;
		if (theApp.GetClipData(clipId, dib) && dib.m_hgData)
			hasImage = true;
	}

	if (hasImage)
	{
		// Things like spreadsheet cells carry text and a picture: those are text to edit.
		CClipFormat text;
		text.m_cfType = CF_UNICODETEXT;
		if (theApp.GetClipData(clipId, text) && text.m_hgData && text.GetAsCString().Trim().GetLength() > 0)
			return false;
		return true;
	}

	CStringArray files;
	if (HpGetFiles(clipId, files))
	{
		for (int i = 0; i < files.GetCount(); i++)
		{
			if (CClipPreviewSource::IsImageFile(files[i]) || CClipPreviewSource::IsVideoFile(files[i]))
				return true;
		}
	}
	return false;
}

bool OpenImageEditorForClip(int clipId)
{
	Gdiplus::Bitmap *bmp = HpLoadClipBitmap(clipId);
	CString title = L"Imagem do Orbia";

	if (bmp == NULL)
	{
		CStringArray files;
		if (HpGetFiles(clipId, files))
		{
			for (int i = 0; i < files.GetCount() && bmp == NULL; i++)
			{
				if (CClipPreviewSource::IsImageFile(files[i]))
				{
					bmp = CClipPreviewSource::LoadImageFile(files[i], false);
					if (bmp)
						title = ::PathFindFileName(files[i]);
				}
			}
		}
	}

	if (bmp == NULL)
	{
		CStringArray files;
		if (HpGetFiles(clipId, files))
		{
			for (int i = 0; i < files.GetCount(); i++)
			{
				if (CClipPreviewSource::IsVideoFile(files[i]) && ::PathFileExists(files[i]))
					return CVideoEditorWnd::Open(files[i]);
			}
		}
		return false;
	}

	return CImageEditorWnd::Open(bmp, title);
}

////////////////////////////////////////////////////////////////////////////////
// Clipboard helpers

bool GetImageEncoderClsid(const WCHAR *mime, CLSID *pClsid)
{
	UINT num = 0, size = 0;
	Gdiplus::GetImageEncodersSize(&num, &size);
	if (size == 0)
		return false;

	std::vector<BYTE> buffer(size);
	Gdiplus::ImageCodecInfo *info = (Gdiplus::ImageCodecInfo *)&buffer[0];
	Gdiplus::GetImageEncoders(num, size, info);
	for (UINT i = 0; i < num; i++)
	{
		if (wcscmp(info[i].MimeType, mime) == 0)
		{
			*pClsid = info[i].Clsid;
			return true;
		}
	}
	return false;
}

bool CopyBitmapToClipboard(HWND owner, Gdiplus::Bitmap *bmp)
{
	if (bmp == NULL)
		return false;

	UINT w = bmp->GetWidth();
	UINT h = bmp->GetHeight();
	if (w == 0 || h == 0)
		return false;

	// CF_DIB (32 bit, transparent areas blended on white so every program shows it right)
	Gdiplus::BitmapData bd;
	Gdiplus::Rect r(0, 0, w, h);
	if (bmp->LockBits(&r, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok)
		return false;

	SIZE_T stride = (SIZE_T)w * 4;
	SIZE_T dibSize = sizeof(BITMAPINFOHEADER) + stride * h;
	HGLOBAL hDib = ::GlobalAlloc(GMEM_MOVEABLE, dibSize);
	if (hDib)
	{
		BYTE *p = (BYTE *)::GlobalLock(hDib);
		BITMAPINFOHEADER *bih = (BITMAPINFOHEADER *)p;
		memset(bih, 0, sizeof(BITMAPINFOHEADER));
		bih->biSize = sizeof(BITMAPINFOHEADER);
		bih->biWidth = w;
		bih->biHeight = h;   // bottom-up
		bih->biPlanes = 1;
		bih->biBitCount = 32;
		bih->biCompression = BI_RGB;
		bih->biSizeImage = (DWORD)(stride * h);
		BYTE *bits = p + sizeof(BITMAPINFOHEADER);
		for (UINT y = 0; y < h; y++)
		{
			BYTE *src = (BYTE *)bd.Scan0 + (SIZE_T)y * bd.Stride;
			BYTE *dst = bits + (SIZE_T)(h - 1 - y) * stride;
			for (UINT x = 0; x < w; x++)
			{
				BYTE b = src[x * 4 + 0], g = src[x * 4 + 1], rr = src[x * 4 + 2], a = src[x * 4 + 3];
				if (a < 255)
				{
					b = (BYTE)((b * a + 255 * (255 - a)) / 255);
					g = (BYTE)((g * a + 255 * (255 - a)) / 255);
					rr = (BYTE)((rr * a + 255 * (255 - a)) / 255);
				}
				dst[x * 4 + 0] = b;
				dst[x * 4 + 1] = g;
				dst[x * 4 + 2] = rr;
				dst[x * 4 + 3] = 255;
			}
		}
		::GlobalUnlock(hDib);
	}
	bmp->UnlockBits(&bd);

	// PNG (keeps transparency)
	HGLOBAL hPng = NULL;
	CLSID pngClsid;
	if (GetImageEncoderClsid(L"image/png", &pngClsid))
	{
		IStream *stream = NULL;
		if (SUCCEEDED(::CreateStreamOnHGlobal(NULL, FALSE, &stream)))
		{
			if (bmp->Save(stream, &pngClsid, NULL) == Gdiplus::Ok)
			{
				::GetHGlobalFromStream(stream, &hPng);
			}
			stream->Release();
		}
	}

	bool opened = false;
	for (int i = 0; i < 20; i++)
	{
		if (::OpenClipboard(owner))
		{
			opened = true;
			break;
		}
		::Sleep(25);
	}

	if (!opened)
	{
		if (hDib) ::GlobalFree(hDib);
		if (hPng) ::GlobalFree(hPng);
		return false;
	}

	::EmptyClipboard();
	if (hDib)
		::SetClipboardData(CF_DIB, hDib);
	if (hPng)
		::SetClipboardData(theApp.m_PNG_Format, hPng);
	::CloseClipboard();
	return hDib != NULL || hPng != NULL;
}

////////////////////////////////////////////////////////////////////////////////
// Media Foundation player callback

class CMediaPlayerCallback : public IMFPMediaPlayerCallback
{
public:
	CMediaPlayerCallback(CHoverPreviewWnd *owner) : m_ref(1), m_owner(owner) {}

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
	CHoverPreviewWnd *m_owner;
};

////////////////////////////////////////////////////////////////////////////////
// Video child: lets mouse clicks fall through to the preview window

BEGIN_MESSAGE_MAP(CHoverVideoChild, CWnd)
	ON_WM_NCHITTEST()
END_MESSAGE_MAP()

LRESULT CHoverVideoChild::OnNcHitTest(CPoint point)
{
	return HTTRANSPARENT;
}

////////////////////////////////////////////////////////////////////////////////
// Preview window

BEGIN_MESSAGE_MAP(CHoverPreviewWnd, CWnd)
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_TIMER()
	ON_WM_MOUSEACTIVATE()
	ON_WM_LBUTTONUP()
	ON_WM_RBUTTONUP()
	ON_WM_MOUSEWHEEL()
END_MESSAGE_MAP()

CHoverPreviewWnd::CHoverPreviewWnd()
{
	m_clipId = -1;
	m_row = -1;
	m_pendingClipId = -1;
	m_emptyClipId = -1;
	m_pList = NULL;
	m_ownsBitmap = false;
	m_menuOpen = false;
	m_bitmap = NULL;
	m_videoNative = CSize(0, 0);
	m_player = NULL;
	m_callback = NULL;
	m_videoPaused = false;
	m_videoReady = false;
	m_gifFrameCount = 0;
	m_gifFrame = 0;
	memset(&m_gifDimension, 0, sizeof(m_gifDimension));
}

CHoverPreviewWnd::~CHoverPreviewWnd()
{
	if (g_pHoverPreview == this)
		g_pHoverPreview = NULL;
	StopVideo();
	ClearContent();
	for (size_t i = 0; i < m_cache.size(); i++)
		delete m_cache[i].bmp;
	m_cache.clear();
}

CHoverPreviewWnd *g_pHoverPreview = NULL;

BOOL CHoverPreviewWnd::CreatePreview()
{
	g_pHoverPreview = this;
	CString cls = AfxRegisterWndClass(CS_DBLCLKS, ::LoadCursor(NULL, IDC_HAND), NULL, NULL);
	if (!CreateEx(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, cls, _T("DittoPlusPreview"), WS_POPUP, CRect(0, 0, 10, 10), NULL, 0))
		return FALSE;

	CString vcls = AfxRegisterWndClass(0, ::LoadCursor(NULL, IDC_HAND), (HBRUSH)::GetStockObject(BLACK_BRUSH), NULL);
	m_videoWnd.CreateEx(0, vcls, _T(""), WS_CHILD | WS_CLIPSIBLINGS, CRect(0, 0, 10, 10), this, 1);
	return TRUE;
}

int CHoverPreviewWnd::Scale(int v)
{
	int dpi = 96;
	CClientDC dc(this);
	dpi = dc.GetDeviceCaps(LOGPIXELSY);
	typedef UINT(WINAPI *GetDpiForWindowFn)(HWND);
	static GetDpiForWindowFn fn = (GetDpiForWindowFn)::GetProcAddress(::GetModuleHandle(_T("user32.dll")), "GetDpiForWindow");
	if (fn && m_hWnd)
	{
		UINT d = fn(m_hWnd);
		if (d > 0)
			dpi = d;
	}
	return ::MulDiv(v, dpi, 96);
}

int CHoverPreviewWnd::FooterHeight()
{
	return CHoverPreviewSettings::Footer() ? Scale(24) : 0;
}

CRect CHoverPreviewWnd::WorkAreaFor(CRect anchor)
{
	HMONITOR mon = ::MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST);
	MONITORINFO mi;
	mi.cbSize = sizeof(mi);
	if (::GetMonitorInfo(mon, &mi))
		return CRect(mi.rcWork);
	CRect r;
	::SystemParametersInfo(SPI_GETWORKAREA, 0, &r, 0);
	return r;
}

void CHoverPreviewWnd::Request(int clipId, int row, CRect rowScreenRect, CWnd *pList)
{
	if (m_hWnd == NULL)
		return;

	m_pList = pList;
	m_anchorRow = rowScreenRect;
	m_row = row;
	HpLog(_T("Request clip=%d row=%d cur=%d pending=%d empty=%d showing=%d rect=%d,%d,%d,%d"), clipId, row, m_clipId, m_pendingClipId, m_emptyClipId, IsShowing() ? 1 : 0, rowScreenRect.left, rowScreenRect.top, rowScreenRect.right, rowScreenRect.bottom);

	if (clipId <= 0)
	{
		HidePreview();
		return;
	}

	if (clipId == m_clipId && IsShowing())
		return;
	if (clipId == m_pendingClipId)
		return;
	if (clipId == m_emptyClipId && !IsShowing())
		return;

	m_pendingClipId = clipId;
	SetTimer(HP_TIMER_TRACK, 40, NULL);

	long delay = CHoverPreviewSettings::DelayMs();
	if (delay <= 0 || IsShowing())
	{
		LoadAndShow();
	}
	else
	{
		KillTimer(HP_TIMER_DELAY);
		SetTimer(HP_TIMER_DELAY, delay, NULL);
	}
}

void CHoverPreviewWnd::ClearContent()
{
	KillTimer(HP_TIMER_GIF);
	if (m_ownsBitmap && m_bitmap)
		delete m_bitmap;
	m_bitmap = NULL;
	m_ownsBitmap = false;
	m_videoPath.Empty();
	m_caption.Empty();
	m_status.Empty();
	m_videoNative = CSize(0, 0);
	m_gifFrameCount = 0;
	m_gifFrame = 0;
	m_gifDelays.clear();
}

Gdiplus::Bitmap *CHoverPreviewWnd::GetCached(int clipId)
{
	for (size_t i = 0; i < m_cache.size(); i++)
	{
		if (m_cache[i].clipId == clipId)
		{
			CacheEntry e = m_cache[i];
			m_cache.erase(m_cache.begin() + i);
			m_cache.push_back(e);   // most recent at the end
			return e.bmp;
		}
	}
	return NULL;
}

void CHoverPreviewWnd::PutCache(int clipId, Gdiplus::Bitmap *bmp)
{
	CacheEntry e;
	e.clipId = clipId;
	e.bmp = bmp;
	m_cache.push_back(e);

	while (m_cache.size() > 16)
	{
		size_t victim = 0;
		while (victim < m_cache.size() && m_cache[victim].bmp == m_bitmap)
			victim++;
		if (victim >= m_cache.size())
			break;
		delete m_cache[victim].bmp;
		m_cache.erase(m_cache.begin() + victim);
	}
}

void CHoverPreviewWnd::LoadAndShow()
{
	int id = m_pendingClipId;
	m_pendingClipId = -1;
	KillTimer(HP_TIMER_DELAY);

	if (id <= 0)
		return;

	StopVideo();
	ClearContent();

	Gdiplus::Bitmap *cached = GetCached(id);
	if (cached)
	{
		m_bitmap = cached;
		m_ownsBitmap = false;
	}
	else
	{
		CClipPreviewSource src;
		bool loaded = src.Load(id, CHoverPreviewSettings::Video() != FALSE);
		HpLog(_T("Load clip=%d ok=%d bmp=%d video=%d file=%s"), id, loaded ? 1 : 0, src.bitmap ? 1 : 0, src.isVideo ? 1 : 0, (LPCTSTR)src.filePath);
		if (!loaded)
		{
			m_emptyClipId = id;
			m_clipId = -1;
			ShowWindow(SW_HIDE);
			KillTimer(HP_TIMER_TRACK);
			return;
		}

		if (src.isVideo)
		{
			m_videoPath = src.filePath;
		}
		else
		{
			Gdiplus::Bitmap *b = src.DetachBitmap();
			bool animated = false;
			if (b->GetFrameDimensionsCount() > 0)
			{
				GUID dim;
				b->GetFrameDimensionsList(&dim, 1);
				animated = b->GetFrameCount(&dim) > 1;
			}
			m_bitmap = b;
			if (animated)
			{
				m_ownsBitmap = true;
			}
			else
			{
				m_ownsBitmap = false;
				PutCache(id, b);
			}
		}

		if (src.filePath.IsEmpty() == FALSE)
			m_caption = ::PathFindFileName(src.filePath);
	}

	m_clipId = id;
	m_emptyClipId = -1;

	if (m_bitmap)
	{
		CString dims;
		dims.Format(L"%u × %u", m_bitmap->GetWidth(), m_bitmap->GetHeight());
		m_caption = m_caption.IsEmpty() ? dims : (m_caption + L"   " + dims);
	}

	SetupGifFrames();
	Reposition();
	if (!IsWindowVisible())
		SetWindowPos(&wndTopMost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
	Invalidate(FALSE);
	SetTimer(HP_TIMER_TRACK, 40, NULL);

	if (m_videoPath.IsEmpty() == FALSE)
		StartVideo();
	else
		m_videoWnd.ShowWindow(SW_HIDE);
}

void CHoverPreviewWnd::SetupGifFrames()
{
	m_gifFrameCount = 0;
	m_gifDelays.clear();
	if (m_bitmap == NULL || m_bitmap->GetFrameDimensionsCount() == 0)
		return;

	m_bitmap->GetFrameDimensionsList(&m_gifDimension, 1);
	UINT count = m_bitmap->GetFrameCount(&m_gifDimension);
	if (count <= 1)
		return;

	m_gifFrameCount = count;
	m_gifFrame = 0;

	UINT size = m_bitmap->GetPropertyItemSize(PropertyTagFrameDelay);
	if (size > 0)
	{
		std::vector<BYTE> buf(size);
		Gdiplus::PropertyItem *item = (Gdiplus::PropertyItem *)&buf[0];
		if (m_bitmap->GetPropertyItem(PropertyTagFrameDelay, size, item) == Gdiplus::Ok)
		{
			UINT *delays = (UINT *)item->value;
			UINT n = item->length / sizeof(UINT);
			for (UINT i = 0; i < n; i++)
				m_gifDelays.push_back(delays[i] * 10);
		}
	}

	m_bitmap->SelectActiveFrame(&m_gifDimension, 0);
	UINT d = m_gifDelays.size() > 0 ? m_gifDelays[0] : 100;
	SetTimer(HP_TIMER_GIF, d < 20 ? 100 : d, NULL);
}

CSize CHoverPreviewWnd::ContentSize()
{
	if (m_bitmap)
		return CSize(m_bitmap->GetWidth(), m_bitmap->GetHeight());
	if (m_videoNative.cx > 0 && m_videoNative.cy > 0)
		return m_videoNative;
	return CSize(1280, 720);
}

void CHoverPreviewWnd::Reposition()
{
	if (m_pList == NULL || m_hWnd == NULL)
		return;

	// Always use the monitor where the mouse is.
	CPoint cur;
	::GetCursorPos(&cur);
	CRect work;
	{
		MONITORINFO mi;
		mi.cbSize = sizeof(mi);
		if (::GetMonitorInfo(::MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST), &mi))
			work = mi.rcWork;
		else
			work = WorkAreaFor(m_anchorRow);
	}

	long posMode = CHoverPreviewSettings::Position();
	if (posMode == 3)
	{
		CPoint fp(CHoverPreviewSettings::FixedX(), CHoverPreviewSettings::FixedY());
		MONITORINFO mi;
		mi.cbSize = sizeof(mi);
		if (::GetMonitorInfo(::MonitorFromPoint(fp, MONITOR_DEFAULTTONEAREST), &mi))
			work = mi.rcWork;
	}

	long pct = CHoverPreviewSettings::SizePercent();
	int footer = FooterHeight();
	int border = 1;
	int gap = Scale(12);

	int maxW, maxH;
	if (CHoverPreviewSettings::SizeMode() == 1)
	{
		maxW = HpMin((int)CHoverPreviewSettings::SizeWidth(), work.Width());
		maxH = HpMin((int)CHoverPreviewSettings::SizeHeight(), work.Height());
	}
	else
	{
		maxW = work.Width() * pct / 100;
		maxH = work.Height() * pct / 100;
	}

	CSize cs = ContentSize();
	if (cs.cx <= 0) cs.cx = 1;
	if (cs.cy <= 0) cs.cy = 1;
	int minW = footer > 0 ? Scale(260) : Scale(120);

	// fits the content into an outer box of boxW x boxH (window size)
	int W = 0, H = 0;
	auto fit = [&](int boxW, int boxH)
	{
		int innerW = HpMax(80, boxW - 2 * border);
		int innerH = HpMax(60, boxH - 2 * border - footer);
		double sc = HpMinD((double)innerW / cs.cx, (double)innerH / cs.cy);
		if (!CHoverPreviewSettings::Upscale())
			sc = HpMinD(sc, 1.0);
		else
			sc = HpMinD(sc, 6.0);
		int cw = HpMax(1, (int)(cs.cx * sc + 0.5));
		int ch = HpMax(1, (int)(cs.cy * sc + 0.5));
		W = HpMin(HpMax(cw + 2 * border, minW), boxW);
		H = ch + 2 * border + footer;
	};
	fit(maxW, maxH);

	CRect owner = m_anchorRow;
	CWnd *top = CWnd::FromHandle(::GetAncestor(m_pList->m_hWnd, GA_ROOT));
	if (top)
		top->GetWindowRect(owner);
	CRect ownerOnMon;
	if (!ownerOnMon.IntersectRect(owner, work))
		ownerOnMon = CRect(cur.x, cur.y, cur.x, cur.y);

	int x = work.left, y = work.top;
	if (posMode == 2)
	{
		x = work.left + (work.Width() - W) / 2;
		y = work.top + (work.Height() - H) / 2;
	}
	else if (posMode == 3)
	{
		x = CHoverPreviewSettings::FixedX();
		y = CHoverPreviewSettings::FixedY();
	}
	else if (posMode == 1)
	{
		x = cur.x + Scale(24);
		if (x + W > work.right)
			x = cur.x - Scale(24) - W;
		y = cur.y - H / 2;
	}
	else
	{
		int spaceR = work.right - ownerOnMon.right;
		int spaceL = ownerOnMon.left - work.left;
		if (spaceR >= W)
			x = ownerOnMon.right;
		else if (spaceL >= W)
			x = ownerOnMon.left - W;
		else if (HpMax(spaceR, spaceL) >= minW)
		{
			// not enough room: shrink the preview to the bigger free side of this monitor
			if (spaceR >= spaceL)
			{
				fit(spaceR, maxH);
				x = ownerOnMon.right;
			}
			else
			{
				fit(spaceL, maxH);
				x = ownerOnMon.left - W;
			}
		}
		else
		{
			// the list fills the screen: use the half away from the mouse
			int roomR = work.right - cur.x - gap;
			int roomL = cur.x - work.left - gap;
			if (roomR >= roomL)
			{
				fit(HpMin(roomR, maxW), maxH);
				x = cur.x + gap;
			}
			else
			{
				fit(HpMin(roomL, maxW), maxH);
				x = cur.x - gap - W;
			}
		}
		y = (m_anchorRow.top + m_anchorRow.bottom) / 2 - H / 2;
	}

	if (x + W > work.right) x = work.right - W;
	if (x < work.left) x = work.left;
	if (y + H > work.bottom) y = work.bottom - H;
	if (y < work.top) y = work.top;

	// never cover the mouse (it would hide the list row being hovered)
	CRect me(x, y, x + W, y + H);
	if (posMode != 3 && me.PtInRect(cur))
	{
		int roomR = work.right - cur.x - gap;
		int roomL = cur.x - work.left - gap;
		if (roomR >= roomL)
		{
			fit(HpMin(roomR, maxW), maxH);
			x = cur.x + gap;
		}
		else
		{
			fit(HpMin(roomL, maxW), maxH);
			x = cur.x - gap - W;
		}
		y = cur.y - H / 2;
		if (y + H > work.bottom) y = work.bottom - H;
		if (y < work.top) y = work.top;
	}

	SetWindowPos(&wndTopMost, x, y, W, H, SWP_NOACTIVATE);
	LayoutVideo();
}

void CHoverPreviewWnd::LayoutVideo()
{
	if (m_videoWnd.m_hWnd == NULL)
		return;

	if (m_videoPath.IsEmpty())
	{
		m_videoWnd.ShowWindow(SW_HIDE);
		return;
	}

	CRect rc;
	GetClientRect(rc);
	rc.DeflateRect(1, 1);
	rc.bottom -= FooterHeight();
	m_videoWnd.MoveWindow(rc, FALSE);
	if (m_videoReady)
		m_videoWnd.ShowWindow(SW_SHOWNA);
	if (m_player)
		m_player->UpdateVideo();
}

void CHoverPreviewWnd::StartVideo()
{
	static bool mfStarted = false;
	if (!mfStarted)
	{
		::CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
		::MFStartup(MF_VERSION, MFSTARTUP_LITE);
		mfStarted = true;
	}

	m_videoReady = false;
	m_videoPaused = false;
	m_status = L"Carregando vídeo…";
	LayoutVideo();

	m_callback = new CMediaPlayerCallback(this);
	HRESULT hr = ::MFPCreateMediaPlayer(m_videoPath, FALSE, MFP_OPTION_NONE, m_callback, m_videoWnd.m_hWnd, &m_player);
	if (FAILED(hr) || m_player == NULL)
	{
		m_player = NULL;
		m_callback->m_owner = NULL;
		m_callback->Release();
		m_callback = NULL;
		m_status = L"Não foi possível tocar este vídeo";
		Invalidate(FALSE);
	}
}

void CHoverPreviewWnd::StopVideo()
{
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
	m_videoReady = false;
	if (m_videoWnd.m_hWnd)
		m_videoWnd.ShowWindow(SW_HIDE);
}

void CHoverPreviewWnd::OnPlayerEvent(void *pEventHeader)
{
	MFP_EVENT_HEADER *h = (MFP_EVENT_HEADER *)pEventHeader;
	if (h == NULL || m_player == NULL || h->pMediaPlayer != m_player)
		return;

	switch (h->eEventType)
	{
	case MFP_EVENT_TYPE_MEDIAITEM_CREATED:
		if (FAILED(h->hrEvent))
		{
			m_status = L"Não foi possível abrir este vídeo";
			Invalidate(FALSE);
		}
		break;

	case MFP_EVENT_TYPE_MEDIAITEM_SET:
		if (FAILED(h->hrEvent))
		{
			m_status = L"Não foi possível tocar este vídeo";
			Invalidate(FALSE);
			break;
		}
		{
			SIZE v = { 0, 0 }, ar = { 0, 0 };
			if (SUCCEEDED(m_player->GetNativeVideoSize(&v, &ar)) && v.cx > 0 && v.cy > 0)
			{
				CSize display(v.cx, v.cy);
				if (ar.cx > 0 && ar.cy > 0)
				{
					int w = ::MulDiv(v.cy, ar.cx, ar.cy);
					double ratio = (double)w / v.cy;
					if (ratio > 0.2 && ratio < 5.0)
						display.cx = w;
				}
				m_videoNative = display;
			}
			m_player->SetMute(CHoverPreviewSettings::VideoSound() ? FALSE : TRUE);
			m_videoReady = true;
			m_status.Empty();
			CString dims;
			if (m_videoNative.cx > 0)
			{
				dims.Format(L"   %d × %d", m_videoNative.cx, m_videoNative.cy);
				m_caption = ::PathFindFileName(m_videoPath) + dims;
			}
			Reposition();
			m_videoWnd.ShowWindow(SW_SHOWNA);
			LayoutVideo();
			m_player->Play();
			Invalidate(FALSE);
		}
		break;

	case MFP_EVENT_TYPE_PLAYBACK_ENDED:
		{
			PROPVARIANT pv;
			::PropVariantInit(&pv);
			pv.vt = VT_I8;
			pv.hVal.QuadPart = 0;
			m_player->SetPosition(GUID_NULL, &pv);
			m_player->Play();
		}
		break;

	default:
		break;
	}
}

void CHoverPreviewWnd::HidePreview()
{
	if (IsShowing() || m_pendingClipId > 0)
	{
		CPoint cp;
		::GetCursorPos(&cp);
		HpLog(_T("HidePreview cursor=%d,%d clip=%d"), cp.x, cp.y, m_clipId);
	}
	KillTimer(HP_TIMER_TRACK);
	KillTimer(HP_TIMER_DELAY);
	KillTimer(HP_TIMER_GIF);
	m_pendingClipId = -1;
	StopVideo();
	if (m_hWnd && IsWindowVisible())
		ShowWindow(SW_HIDE);
	if (m_ownsBitmap)
		ClearContent();
	m_clipId = -1;
}

void CHoverPreviewWnd::ChangeSize(int deltaPercent)
{
	if (CHoverPreviewSettings::SizeMode() == 1)
	{
		double f = deltaPercent > 0 ? 1.1 : 1.0 / 1.1;
		long w = (long)(CHoverPreviewSettings::SizeWidth() * f);
		long h = (long)(CHoverPreviewSettings::SizeHeight() * f);
		if (w < 150) w = 150;
		if (h < 120) h = 120;
		if (w > 8000) w = 8000;
		if (h > 8000) h = 8000;
		CHoverPreviewSettings::SetSizeWidth(w);
		CHoverPreviewSettings::SetSizeHeight(h);
	}
	else
	{
		long v = CHoverPreviewSettings::SizePercent() + deltaPercent;
		if (v < 15) v = 15;
		if (v > 100) v = 100;
		CHoverPreviewSettings::SetSizePercent(v);
	}
	if (IsShowing())
	{
		Reposition();
		Invalidate(FALSE);
	}
}

void CHoverPreviewWnd::SettingsChanged()
{
	if (CHoverPreviewSettings::Enabled() == FALSE)
	{
		HidePreview();
		return;
	}
	m_emptyClipId = -1;
	if (IsShowing())
	{
		if (m_player)
			m_player->SetMute(CHoverPreviewSettings::VideoSound() ? FALSE : TRUE);
		Reposition();
		Invalidate(FALSE);
	}
}

void CHoverPreviewWnd::TrackMouse()
{
	if (m_menuOpen)
		return;

	if (m_pList == NULL || ::IsWindow(m_pList->m_hWnd) == FALSE || ::IsWindowVisible(m_pList->m_hWnd) == FALSE)
	{
		HidePreview();
		return;
	}

	CPoint pt;
	::GetCursorPos(&pt);

	if (IsShowing())
	{
		CRect me;
		GetWindowRect(me);
		if (me.PtInRect(pt))
			return;
	}

	CPoint c = pt;
	m_pList->ScreenToClient(&c);
	CRect client;
	m_pList->GetClientRect(client);
	if (client.PtInRect(c))
	{
		int item = ((CListCtrl *)m_pList)->HitTest(c);
		if (item != m_row)
		{
			// the list scrolled under a still mouse; let the list pick the new row
			m_pList->SendMessage(WM_MOUSEMOVE, 0, MAKELPARAM(c.x, c.y));
		}
		return;
	}

	// small grace area: the border between the list and the preview
	CWnd *top = CWnd::FromHandle(::GetAncestor(m_pList->m_hWnd, GA_ROOT));
	if (top && IsShowing())
	{
		CRect owner;
		top->GetWindowRect(owner);
		if (owner.PtInRect(pt))
			return;
	}

	HidePreview();
}

void CHoverPreviewWnd::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == HP_TIMER_TRACK)
	{
		TrackMouse();
	}
	else if (nIDEvent == HP_TIMER_DELAY)
	{
		KillTimer(HP_TIMER_DELAY);
		LoadAndShow();
	}
	else if (nIDEvent == HP_TIMER_GIF)
	{
		if (m_bitmap && m_gifFrameCount > 1)
		{
			m_gifFrame = (m_gifFrame + 1) % m_gifFrameCount;
			m_bitmap->SelectActiveFrame(&m_gifDimension, m_gifFrame);
			Invalidate(FALSE);
			UINT d = m_gifFrame < m_gifDelays.size() ? m_gifDelays[m_gifFrame] : 100;
			SetTimer(HP_TIMER_GIF, d < 20 ? 100 : d, NULL);
		}
		else
		{
			KillTimer(HP_TIMER_GIF);
		}
	}
	else
	{
		CWnd::OnTimer(nIDEvent);
	}
}

BOOL CHoverPreviewWnd::OnEraseBkgnd(CDC *pDC)
{
	return TRUE;
}

void CHoverPreviewWnd::OnPaint()
{
	CPaintDC dc(this);
	CRect rc;
	GetClientRect(rc);
	if (rc.Width() <= 0 || rc.Height() <= 0)
		return;

	CDC mem;
	mem.CreateCompatibleDC(&dc);
	CBitmap bmp;
	bmp.CreateCompatibleBitmap(&dc, rc.Width(), rc.Height());
	CBitmap *old = mem.SelectObject(&bmp);

	int footer = FooterHeight();
	CRect content(rc);
	content.DeflateRect(1, 1);
	content.bottom -= footer;

	{
		Gdiplus::Graphics g(mem.m_hDC);
		g.Clear(Gdiplus::Color(255, 24, 24, 27));

		if (m_bitmap)
		{
			// checkerboard for transparent pictures
			int cell = Scale(8);
			Gdiplus::SolidBrush light(Gdiplus::Color(255, 58, 58, 62));
			for (int yy = content.top; yy < content.bottom; yy += cell)
			{
				for (int xx = content.left + (((yy - content.top) / cell) % 2) * cell; xx < content.right; xx += cell * 2)
				{
					g.FillRectangle(&light, xx, yy, HpMin(cell, content.right - xx), HpMin(cell, content.bottom - yy));
				}
			}

			UINT iw = m_bitmap->GetWidth();
			UINT ih = m_bitmap->GetHeight();
			double sc = HpMinD((double)content.Width() / iw, (double)content.Height() / ih);
			int dw = (int)(iw * sc + 0.5);
			int dh = (int)(ih * sc + 0.5);
			int dx = content.left + (content.Width() - dw) / 2;
			int dy = content.top + (content.Height() - dh) / 2;

			g.SetInterpolationMode(sc < 1.0 ? Gdiplus::InterpolationModeHighQualityBicubic : (sc >= 2.0 ? Gdiplus::InterpolationModeNearestNeighbor : Gdiplus::InterpolationModeHighQualityBicubic));
			g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
			g.DrawImage(m_bitmap, Gdiplus::Rect(dx, dy, dw, dh), 0, 0, iw, ih, Gdiplus::UnitPixel);
		}
		else
		{
			Gdiplus::SolidBrush black(Gdiplus::Color(255, 0, 0, 0));
			g.FillRectangle(&black, content.left, content.top, content.Width(), content.Height());
		}

		if (m_status.IsEmpty() == FALSE)
		{
			Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)Scale(14), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
			Gdiplus::SolidBrush white(Gdiplus::Color(255, 230, 230, 230));
			Gdiplus::StringFormat sf;
			sf.SetAlignment(Gdiplus::StringAlignmentCenter);
			sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
			g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
			g.DrawString(m_status, -1, &f, Gdiplus::RectF((Gdiplus::REAL)content.left, (Gdiplus::REAL)content.top, (Gdiplus::REAL)content.Width(), (Gdiplus::REAL)content.Height()), &sf, &white);
		}

		if (footer > 0)
		{
			Gdiplus::SolidBrush bar(Gdiplus::Color(255, 32, 33, 36));
			g.FillRectangle(&bar, 1, rc.bottom - footer - 1, rc.Width() - 2, footer);

			Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)Scale(12), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
			Gdiplus::SolidBrush txt(Gdiplus::Color(255, 220, 220, 220));
			Gdiplus::SolidBrush hint(Gdiplus::Color(255, 150, 150, 155));
			Gdiplus::StringFormat left, right;
			left.SetLineAlignment(Gdiplus::StringAlignmentCenter);
			left.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
			left.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
			right.SetAlignment(Gdiplus::StringAlignmentFar);
			right.SetLineAlignment(Gdiplus::StringAlignmentCenter);
			right.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
			g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

			CString help = m_videoPath.IsEmpty() ? L"Clique: editar   ·   Ctrl+roda: tamanho   ·   Botão direito: opções"
				: L"Clique: editar vídeo   ·   Ctrl+roda: tamanho   ·   Botão direito: opções";

			Gdiplus::RectF rf((Gdiplus::REAL)Scale(8), (Gdiplus::REAL)(rc.bottom - footer - 1), (Gdiplus::REAL)(rc.Width() - Scale(16)), (Gdiplus::REAL)footer);
			Gdiplus::RectF measured;
			g.MeasureString(help, -1, &f, Gdiplus::PointF(0, 0), &measured);
			bool showHelp = measured.Width + Scale(140) < rf.Width;
			if (showHelp)
				g.DrawString(help, -1, &f, rf, &right, &hint);

			Gdiplus::RectF capRect = rf;
			if (showHelp)
				capRect.Width = rf.Width - measured.Width - Scale(12);
			g.DrawString(m_caption, -1, &f, capRect, &left, &txt);
		}

		Gdiplus::Pen border(Gdiplus::Color(255, 59, 130, 246), 1.0f);
		g.DrawRectangle(&border, 0, 0, rc.Width() - 1, rc.Height() - 1);
	}

	dc.BitBlt(0, 0, rc.Width(), rc.Height(), &mem, 0, 0, SRCCOPY);
	mem.SelectObject(old);
}

int CHoverPreviewWnd::OnMouseActivate(CWnd *pDesktopWnd, UINT nHitTest, UINT message)
{
	return MA_NOACTIVATE;
}

void CHoverPreviewWnd::OnLButtonUp(UINT nFlags, CPoint point)
{
	if (m_videoPath.IsEmpty() == FALSE)
	{
		CString path = m_videoPath;
		HidePreview();
		CVideoEditorWnd::Open(path);
		return;
	}

	if (m_bitmap && m_clipId > 0)
	{
		int id = m_clipId;
		HidePreview();
		OpenImageEditorForClip(id);
	}
}

void CHoverPreviewWnd::ShowMenu(CPoint screenPt)
{
	CMenu menu;
	menu.CreatePopupMenu();
	bool canEdit = m_bitmap != NULL || !m_videoPath.IsEmpty();
	menu.AppendMenu(MF_STRING | (canEdit ? 0 : MF_GRAYED), ID_HP_EDIT_IMAGE, L"Editar imagem / vídeo");
	menu.AppendMenu(MF_SEPARATOR);
	CHoverPreviewSettings::FillSettingsMenu(menu);

	CWnd *owner = m_pList ? CWnd::FromHandle(::GetAncestor(m_pList->m_hWnd, GA_ROOT)) : this;
	m_menuOpen = true;
	UINT cmd = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN, screenPt.x, screenPt.y, owner);
	m_menuOpen = false;

	if (cmd == ID_HP_EDIT_IMAGE)
	{
		int id = m_clipId;
		HidePreview();
		if (id > 0)
			OpenImageEditorForClip(id);
	}
	else if (cmd != 0 && CHoverPreviewSettings::HandleCommand(cmd))
	{
		SettingsChanged();
	}
}

void CHoverPreviewWnd::OnRButtonUp(UINT nFlags, CPoint point)
{
	CPoint pt = point;
	ClientToScreen(&pt);
	ShowMenu(pt);
}

BOOL CHoverPreviewWnd::OnCommand(WPARAM wParam, LPARAM lParam)
{
	UINT id = LOWORD(wParam);
	if (id >= ID_HP_FIRST && id <= ID_HP_LAST)
	{
		if (CHoverPreviewSettings::HandleCommand(id))
			SettingsChanged();
		return TRUE;
	}
	return CWnd::OnCommand(wParam, lParam);
}

BOOL CHoverPreviewWnd::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	if (nFlags & MK_CONTROL)
	{
		ChangeSize(zDelta > 0 ? 5 : -5);
		return TRUE;
	}
	return CWnd::OnMouseWheel(nFlags, zDelta, pt);
}


////////////////////////////////////////////////////////////////////////////////
// Orbia settings helpers

namespace OrbiaCfg
{
	long GetL(LPCTSTR name, long def) { return CGetSetOptions::GetProfileLong(name, def); }
	void SetL(LPCTSTR name, long v) { CGetSetOptions::SetProfileLong(name, v); }
	CString GetS(LPCTSTR name, LPCTSTR def) { return CGetSetOptions::GetProfileString(name, def); }
	void SetS(LPCTSTR name, LPCTSTR v) { CGetSetOptions::SetProfileString(name, v); }

	static CString KnownFolder(REFKNOWNFOLDERID id)
	{
		PWSTR p = NULL;
		CString s;
		if (SUCCEEDED(::SHGetKnownFolderPath(id, 0, NULL, &p)))
		{
			s = p;
			::CoTaskMemFree(p);
		}
		return s;
	}
	CString DefaultImageFolder() { return KnownFolder(FOLDERID_Pictures) + L"\\Orbia"; }
	CString DefaultVideoFolder() { return KnownFolder(FOLDERID_Videos) + L"\\Orbia"; }
	CString ImageFolder()
	{
		CString f = GetS(_T("Orbia_ImgFolder"), _T(""));
		return f.IsEmpty() ? DefaultImageFolder() : f;
	}
	CString VideoFolder()
	{
		CString f = GetS(_T("Orbia_VidFolder"), _T(""));
		return f.IsEmpty() ? DefaultVideoFolder() : f;
	}
}

////////////////////////////////////////////////////////////////////////////////
// Settings window (Orbia settings: preview, image editor, video editor, general)

enum
{
	IDS_TAB0 = 90, IDS_TAB1, IDS_TAB2, IDS_TAB3,
	IDS_ENABLED = 100, IDS_MODE_PCT, IDS_PCT, IDS_MODE_PX, IDS_W, IDS_H, IDS_UPSCALE, IDS_POS, IDS_X, IDS_Y,
	IDS_DELAY, IDS_FOOTER, IDS_VIDEO, IDS_SOUND, IDS_SAVE, IDS_CANCEL, IDS_APPLY, IDS_HERE,
	IDS_IMG_TOOL = 140, IDS_IMG_WIDTH, IDS_IMG_COLOR, IDS_IMG_FONT, IDS_IMG_OUTLINE, IDS_IMG_AUTOCOPY, IDS_IMG_AUTOSAVE,
	IDS_IMG_FOLDER, IDS_IMG_BROWSE, IDS_IMG_MAX,
	IDS_VID_FOLDER = 170, IDS_VID_BROWSE, IDS_VID_QUALITY, IDS_VID_AUTOPLAY, IDS_VID_MUTED, IDS_VID_MAX, IDS_VID_COPY,
	IDS_GEN_UNLIMITED = 200, IDS_GEN_LIMIT, IDS_GEN_EXPIRE, IDS_GEN_DAYS, IDS_GEN_OLDOPTIONS
};

static const WCHAR *g_toolChoices[] = { L"Selecionar / mover", L"Caneta", L"Marca-texto", L"Linha", L"Seta", L"Retângulo", L"Elipse", L"Texto", L"Borrar" };
static const WCHAR *g_fontChoices[] = { L"Segoe UI", L"Arial", L"Impact", L"Verdana", L"Tahoma", L"Calibri", L"Consolas", L"Comic Sans MS", L"Georgia" };

static CHoverPreviewSettingsWnd *g_settingsWnd = NULL;
static DWORD g_pickedColor = 0xFFEF4444;

BEGIN_MESSAGE_MAP(CHoverPreviewSettingsWnd, CWnd)
	ON_WM_CLOSE()
	ON_WM_CTLCOLOR()
	ON_WM_ERASEBKGND()
END_MESSAGE_MAP()

CHoverPreviewSettingsWnd::CHoverPreviewSettingsWnd()
{
	m_tab = 0;
}

void CHoverPreviewSettingsWnd::ShowWindowSingleton()
{
	if (g_settingsWnd && ::IsWindow(g_settingsWnd->m_hWnd))
	{
		g_settingsWnd->ShowWindow(SW_SHOWNORMAL);
		::SetForegroundWindow(g_settingsWnd->m_hWnd);
		return;
	}

	CHoverPreviewSettingsWnd *w = new CHoverPreviewSettingsWnd();
	CString cls = AfxRegisterWndClass(0, ::LoadCursor(NULL, IDC_ARROW), (HBRUSH)(COLOR_WINDOW + 1), AfxGetApp()->LoadIcon(IDR_MAINFRAME));
	CRect rc(0, 0, 10, 10);
	if (!w->CreateEx(WS_EX_APPWINDOW | WS_EX_CONTROLPARENT, cls, L"Orbia — Configurações", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, rc, NULL, 0))
	{
		delete w;
		return;
	}
	g_settingsWnd = w;

	CPoint pt;
	::GetCursorPos(&pt);
	MONITORINFO mi;
	mi.cbSize = sizeof(mi);
	CRect work(0, 0, 1280, 800);
	if (::GetMonitorInfo(::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi))
		work = mi.rcWork;

	CRect cr(0, 0, w->S(780), w->S(600));
	::AdjustWindowRectEx(&cr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_APPWINDOW);
	w->SetWindowPos(NULL, work.left + (work.Width() - cr.Width()) / 2, work.top + (work.Height() - cr.Height()) / 2, cr.Width(), cr.Height(), SWP_NOZORDER);
	w->Build();
	w->Load();
	w->ShowTab(0);
	w->ShowWindow(SW_SHOW);
	::SetForegroundWindow(w->m_hWnd);
}

void CHoverPreviewSettingsWnd::PostNcDestroy()
{
	if (g_settingsWnd == this)
		g_settingsWnd = NULL;
	delete this;
}

int CHoverPreviewSettingsWnd::S(int v)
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

HWND CHoverPreviewSettingsWnd::Add(LPCTSTR cls, LPCTSTR text, DWORD style, int x, int y, int w, int h, int id, int tab)
{
	DWORD ex = 0;
	if (_tcscmp(cls, _T("EDIT")) == 0)
		ex = WS_EX_CLIENTEDGE;
	HWND h1 = ::CreateWindowEx(ex, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), m_hWnd, (HMENU)(INT_PTR)id, AfxGetInstanceHandle(), NULL);
	::SendMessage(h1, WM_SETFONT, (WPARAM)m_font.GetSafeHandle(), TRUE);
	if (tab >= 0)
		m_tabControls.push_back(std::make_pair(h1, tab));
	return h1;
}

HWND CHoverPreviewSettingsWnd::Title(LPCTSTR text, int x, int y, int tab)
{
	HWND h = Add(_T("STATIC"), text, 0, x, y, 560, 24, 0, tab);
	::SendMessage(h, WM_SETFONT, (WPARAM)m_bold.GetSafeHandle(), TRUE);
	return h;
}

void CHoverPreviewSettingsWnd::Build()
{
	LOGFONT lf;
	memset(&lf, 0, sizeof(lf));
	lf.lfHeight = -S(14);
	lf.lfWeight = FW_NORMAL;
	lf.lfQuality = CLEARTYPE_QUALITY;
	wcscpy_s(lf.lfFaceName, L"Segoe UI");
	m_font.CreateFontIndirect(&lf);
	lf.lfWeight = FW_BOLD;
	m_bold.CreateFontIndirect(&lf);
	lf.lfHeight = -S(20);
	m_big.CreateFontIndirect(&lf);

	// left navigation
	HWND logo = Add(_T("STATIC"), L"Orbia", 0, 20, 16, 150, 30, 0);
	::SendMessage(logo, WM_SETFONT, (WPARAM)m_big.GetSafeHandle(), TRUE);
	Add(_T("BUTTON"), L"Prévia", BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_GROUP | WS_TABSTOP, 16, 60, 160, 40, IDS_TAB0);
	Add(_T("BUTTON"), L"Editor de imagem", BS_AUTORADIOBUTTON | BS_PUSHLIKE, 16, 106, 160, 40, IDS_TAB1);
	Add(_T("BUTTON"), L"Editor de vídeo", BS_AUTORADIOBUTTON | BS_PUSHLIKE, 16, 152, 160, 40, IDS_TAB2);
	Add(_T("BUTTON"), L"Geral", BS_AUTORADIOBUTTON | BS_PUSHLIKE, 16, 198, 160, 40, IDS_TAB3);

	const int L0 = 200;   // content left
	int y;

	// ---------------- tab 0: preview
	y = 16;
	Title(L"Prévia de imagens e vídeos ao passar o mouse", L0, y, 0); y += 32;
	Add(_T("BUTTON"), L"Mostrar a prévia", BS_AUTOCHECKBOX | WS_TABSTOP | WS_GROUP, L0 + 8, y, 300, 24, IDS_ENABLED, 0); y += 36;
	Title(L"Tamanho", L0, y, 0); y += 28;
	Add(_T("BUTTON"), L"Porcentagem da tela:", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, L0 + 8, y, 180, 24, IDS_MODE_PCT, 0);
	Add(_T("EDIT"), L"", ES_NUMBER | WS_TABSTOP, L0 + 196, y, 70, 26, IDS_PCT, 0);
	Add(_T("STATIC"), L"%  (15 a 100)", 0, L0 + 274, y + 3, 200, 22, 0, 0); y += 34;
	Add(_T("BUTTON"), L"Tamanho em pixels:", BS_AUTORADIOBUTTON | WS_TABSTOP, L0 + 8, y, 180, 24, IDS_MODE_PX, 0);
	Add(_T("EDIT"), L"", ES_NUMBER | WS_TABSTOP, L0 + 196, y, 80, 26, IDS_W, 0);
	Add(_T("STATIC"), L"×", 0, L0 + 282, y + 3, 16, 22, 0, 0);
	Add(_T("EDIT"), L"", ES_NUMBER | WS_TABSTOP, L0 + 302, y, 80, 26, IDS_H, 0);
	Add(_T("STATIC"), L"largura × altura", 0, L0 + 390, y + 3, 150, 22, 0, 0); y += 34;
	Add(_T("BUTTON"), L"Ampliar imagens pequenas até esse tamanho", BS_AUTOCHECKBOX | WS_TABSTOP | WS_GROUP, L0 + 8, y, 420, 24, IDS_UPSCALE, 0); y += 30;
	Add(_T("STATIC"), L"Dica: com a prévia aberta, Ctrl + roda do mouse muda o tamanho na hora.", 0, L0 + 8, y, 540, 22, 0, 0); y += 34;
	Title(L"Onde a prévia aparece (sempre na tela onde está o mouse)", L0, y, 0); y += 28;
	HWND combo = Add(_T("COMBOBOX"), L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, L0 + 8, y, 320, 200, IDS_POS, 0);
	::SendMessage(combo, CB_ADDSTRING, 0, (LPARAM)L"Ao lado da janela do Orbia");
	::SendMessage(combo, CB_ADDSTRING, 0, (LPARAM)L"Perto do mouse");
	::SendMessage(combo, CB_ADDSTRING, 0, (LPARAM)L"No centro da tela");
	::SendMessage(combo, CB_ADDSTRING, 0, (LPARAM)L"Numa posição fixa (X e Y)");
	y += 36;
	Add(_T("STATIC"), L"X:", 0, L0 + 24, y + 3, 20, 22, 0, 0);
	Add(_T("EDIT"), L"", WS_TABSTOP, L0 + 46, y, 80, 26, IDS_X, 0);
	Add(_T("STATIC"), L"Y:", 0, L0 + 138, y + 3, 20, 22, 0, 0);
	Add(_T("EDIT"), L"", WS_TABSTOP, L0 + 160, y, 80, 26, IDS_Y, 0);
	Add(_T("BUTTON"), L"Usar onde o mouse está agora", BS_PUSHBUTTON | WS_TABSTOP, L0 + 254, y - 1, 240, 28, IDS_HERE, 0); y += 42;
	Title(L"Outros", L0, y, 0); y += 28;
	Add(_T("STATIC"), L"Tempo para abrir (milissegundos, 0 = na hora):", 0, L0 + 8, y + 3, 320, 22, 0, 0);
	Add(_T("EDIT"), L"", ES_NUMBER | WS_TABSTOP, L0 + 336, y, 70, 26, IDS_DELAY, 0); y += 32;
	Add(_T("BUTTON"), L"Mostrar barra de informações embaixo da prévia", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 440, 24, IDS_FOOTER, 0); y += 28;
	Add(_T("BUTTON"), L"Prévia de vídeos copiados", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 300, 24, IDS_VIDEO, 0); y += 28;
	Add(_T("BUTTON"), L"Tocar o som dos vídeos na prévia", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 300, 24, IDS_SOUND, 0);

	// ---------------- tab 1: image editor
	y = 16;
	Title(L"Editor de imagem", L0, y, 1); y += 32;
	Add(_T("STATIC"), L"Ferramenta ao abrir:", 0, L0 + 8, y + 3, 170, 22, 0, 1);
	HWND tool = Add(_T("COMBOBOX"), L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, L0 + 186, y, 220, 300, IDS_IMG_TOOL, 1);
	for (int i = 0; i < _countof(g_toolChoices); i++)
		::SendMessage(tool, CB_ADDSTRING, 0, (LPARAM)g_toolChoices[i]);
	y += 36;
	Add(_T("STATIC"), L"Espessura ao abrir (px):", 0, L0 + 8, y + 3, 170, 22, 0, 1);
	Add(_T("EDIT"), L"", ES_NUMBER | WS_TABSTOP, L0 + 186, y, 70, 26, IDS_IMG_WIDTH, 1); y += 36;
	Add(_T("STATIC"), L"Cor ao abrir:", 0, L0 + 8, y + 3, 170, 22, 0, 1);
	Add(_T("BUTTON"), L"Escolher cor…", BS_PUSHBUTTON | WS_TABSTOP, L0 + 186, y - 1, 140, 28, IDS_IMG_COLOR, 1); y += 40;
	Add(_T("STATIC"), L"Fonte do texto:", 0, L0 + 8, y + 3, 170, 22, 0, 1);
	HWND font = Add(_T("COMBOBOX"), L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, L0 + 186, y, 220, 300, IDS_IMG_FONT, 1);
	for (int i = 0; i < _countof(g_fontChoices); i++)
		::SendMessage(font, CB_ADDSTRING, 0, (LPARAM)g_fontChoices[i]);
	y += 36;
	Add(_T("BUTTON"), L"Texto com contorno (fica legível em qualquer fundo)", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 480, 24, IDS_IMG_OUTLINE, 1); y += 40;
	Title(L"Ao terminar de editar", L0, y, 1); y += 28;
	Add(_T("BUTTON"), L"Copiar a imagem automaticamente ao fechar o editor", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 480, 24, IDS_IMG_AUTOCOPY, 1); y += 28;
	Add(_T("BUTTON"), L"Também salvar uma cópia em arquivo PNG nesta pasta:", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 480, 24, IDS_IMG_AUTOSAVE, 1); y += 30;
	Add(_T("EDIT"), L"", ES_AUTOHSCROLL | WS_TABSTOP, L0 + 28, y, 380, 26, IDS_IMG_FOLDER, 1);
	Add(_T("BUTTON"), L"Procurar…", BS_PUSHBUTTON | WS_TABSTOP, L0 + 416, y - 1, 100, 28, IDS_IMG_BROWSE, 1); y += 44;
	Add(_T("BUTTON"), L"Abrir o editor de imagem em tela cheia (maximizado)", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 480, 24, IDS_IMG_MAX, 1);

	// ---------------- tab 2: video editor
	y = 16;
	Title(L"Editor de vídeo", L0, y, 2); y += 32;
	Add(_T("STATIC"), L"Pasta onde salvar os vídeos editados:", 0, L0 + 8, y, 400, 22, 0, 2); y += 26;
	Add(_T("EDIT"), L"", ES_AUTOHSCROLL | WS_TABSTOP, L0 + 8, y, 400, 26, IDS_VID_FOLDER, 2);
	Add(_T("BUTTON"), L"Procurar…", BS_PUSHBUTTON | WS_TABSTOP, L0 + 416, y - 1, 100, 28, IDS_VID_BROWSE, 2); y += 42;
	Add(_T("STATIC"), L"Qualidade do vídeo salvo:", 0, L0 + 8, y + 3, 180, 22, 0, 2);
	HWND q = Add(_T("COMBOBOX"), L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, L0 + 196, y, 260, 200, IDS_VID_QUALITY, 2);
	::SendMessage(q, CB_ADDSTRING, 0, (LPARAM)L"Normal (arquivo menor)");
	::SendMessage(q, CB_ADDSTRING, 0, (LPARAM)L"Alta");
	::SendMessage(q, CB_ADDSTRING, 0, (LPARAM)L"Máxima (arquivo maior)");
	y += 40;
	Add(_T("BUTTON"), L"Começar a tocar sozinho ao abrir", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 400, 24, IDS_VID_AUTOPLAY, 2); y += 28;
	Add(_T("BUTTON"), L"Abrir com o som desligado", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 400, 24, IDS_VID_MUTED, 2); y += 28;
	Add(_T("BUTTON"), L"Copiar o vídeo salvo para colar com Ctrl+V", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 400, 24, IDS_VID_COPY, 2); y += 28;
	Add(_T("BUTTON"), L"Abrir o editor de vídeo em tela cheia (maximizado)", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 440, 24, IDS_VID_MAX, 2);

	// ---------------- tab 3: general
	y = 16;
	Title(L"Histórico de colagens", L0, y, 3); y += 32;
	Add(_T("BUTTON"), L"Guardar colagens sem limite (nunca apagar sozinho)", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 8, y, 480, 24, IDS_GEN_UNLIMITED, 3); y += 32;
	Add(_T("STATIC"), L"Se tiver limite, guardar no máximo:", 0, L0 + 28, y + 3, 240, 22, 0, 3);
	Add(_T("EDIT"), L"", ES_NUMBER | WS_TABSTOP, L0 + 276, y, 90, 26, IDS_GEN_LIMIT, 3);
	Add(_T("STATIC"), L"colagens", 0, L0 + 374, y + 3, 100, 22, 0, 3); y += 34;
	Add(_T("BUTTON"), L"Apagar colagens que não uso há mais de", BS_AUTOCHECKBOX | WS_TABSTOP, L0 + 28, y, 300, 24, IDS_GEN_EXPIRE, 3);
	Add(_T("EDIT"), L"", ES_NUMBER | WS_TABSTOP, L0 + 334, y - 1, 60, 26, IDS_GEN_DAYS, 3);
	Add(_T("STATIC"), L"dias", 0, L0 + 402, y + 3, 60, 22, 0, 3); y += 46;
	Title(L"Mais opções", L0, y, 3); y += 30;
	Add(_T("BUTTON"), L"Abrir as opções completas (atalhos, aparência, tipos de cópia…)", BS_PUSHBUTTON | WS_TABSTOP, L0 + 8, y, 480, 32, IDS_GEN_OLDOPTIONS, 3);

	// bottom buttons (all tabs)
	Add(_T("BUTTON"), L"Salvar", BS_DEFPUSHBUTTON | WS_TABSTOP, 450, 548, 100, 34, IDS_SAVE);
	Add(_T("BUTTON"), L"Aplicar", BS_PUSHBUTTON | WS_TABSTOP, 558, 548, 100, 34, IDS_APPLY);
	Add(_T("BUTTON"), L"Cancelar", BS_PUSHBUTTON | WS_TABSTOP, 666, 548, 100, 34, IDS_CANCEL);
}

void CHoverPreviewSettingsWnd::ShowTab(int tab)
{
	m_tab = tab;
	for (size_t i = 0; i < m_tabControls.size(); i++)
		::ShowWindow(m_tabControls[i].first, m_tabControls[i].second == tab ? SW_SHOW : SW_HIDE);
	for (int i = 0; i < 4; i++)
		::CheckDlgButton(m_hWnd, IDS_TAB0 + i, i == tab ? BST_CHECKED : BST_UNCHECKED);
	Invalidate();
}

static void HpSetInt(HWND parent, int id, long v)
{
	CString s;
	s.Format(L"%d", v);
	::SetDlgItemText(parent, id, s);
}

static long HpGetInt(HWND parent, int id, long def)
{
	TCHAR buf[64] = { 0 };
	::GetDlgItemText(parent, id, buf, 63);
	if (buf[0] == 0)
		return def;
	return _ttol(buf);
}

static CString HpGetText(HWND parent, int id)
{
	TCHAR buf[1024] = { 0 };
	::GetDlgItemText(parent, id, buf, 1023);
	return CString(buf);
}

void CHoverPreviewSettingsWnd::Load()
{
	HWND h = m_hWnd;
	// preview
	::CheckDlgButton(h, IDS_ENABLED, CHoverPreviewSettings::Enabled() ? BST_CHECKED : BST_UNCHECKED);
	::CheckDlgButton(h, IDS_MODE_PCT, CHoverPreviewSettings::SizeMode() == 0 ? BST_CHECKED : BST_UNCHECKED);
	::CheckDlgButton(h, IDS_MODE_PX, CHoverPreviewSettings::SizeMode() == 1 ? BST_CHECKED : BST_UNCHECKED);
	HpSetInt(h, IDS_PCT, CHoverPreviewSettings::SizePercent());
	HpSetInt(h, IDS_W, CHoverPreviewSettings::SizeWidth());
	HpSetInt(h, IDS_H, CHoverPreviewSettings::SizeHeight());
	::CheckDlgButton(h, IDS_UPSCALE, CHoverPreviewSettings::Upscale() ? BST_CHECKED : BST_UNCHECKED);
	::SendDlgItemMessage(h, IDS_POS, CB_SETCURSEL, CHoverPreviewSettings::Position(), 0);
	HpSetInt(h, IDS_X, CHoverPreviewSettings::FixedX());
	HpSetInt(h, IDS_Y, CHoverPreviewSettings::FixedY());
	HpSetInt(h, IDS_DELAY, CHoverPreviewSettings::DelayMs());
	::CheckDlgButton(h, IDS_FOOTER, CHoverPreviewSettings::Footer() ? BST_CHECKED : BST_UNCHECKED);
	::CheckDlgButton(h, IDS_VIDEO, CHoverPreviewSettings::Video() ? BST_CHECKED : BST_UNCHECKED);
	::CheckDlgButton(h, IDS_SOUND, CHoverPreviewSettings::VideoSound() ? BST_CHECKED : BST_UNCHECKED);

	// image editor
	long tool = OrbiaCfg::GetL(_T("DittoPlus_EditorTool2"), 4);
	if (tool < 0 || tool >= _countof(g_toolChoices)) tool = 4;
	::SendDlgItemMessage(h, IDS_IMG_TOOL, CB_SETCURSEL, tool, 0);
	HpSetInt(h, IDS_IMG_WIDTH, OrbiaCfg::GetL(_T("DittoPlus_EditorWidth"), 4));
	g_pickedColor = (DWORD)OrbiaCfg::GetL(_T("DittoPlus_EditorColor"), (long)0xFFEF4444);
	CString fontName = OrbiaCfg::GetS(_T("Orbia_ImgFont"), _T("Segoe UI"));
	int fi = (int)::SendDlgItemMessage(h, IDS_IMG_FONT, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)(LPCTSTR)fontName);
	::SendDlgItemMessage(h, IDS_IMG_FONT, CB_SETCURSEL, fi < 0 ? 0 : fi, 0);
	::CheckDlgButton(h, IDS_IMG_OUTLINE, OrbiaCfg::GetL(_T("Orbia_ImgOutline"), 0) ? BST_CHECKED : BST_UNCHECKED);
	::CheckDlgButton(h, IDS_IMG_AUTOCOPY, OrbiaCfg::GetL(_T("Orbia_ImgAutoCopy"), 1) ? BST_CHECKED : BST_UNCHECKED);
	::CheckDlgButton(h, IDS_IMG_AUTOSAVE, OrbiaCfg::GetL(_T("Orbia_ImgAutoSave"), 0) ? BST_CHECKED : BST_UNCHECKED);
	::SetDlgItemText(h, IDS_IMG_FOLDER, OrbiaCfg::ImageFolder());
	::CheckDlgButton(h, IDS_IMG_MAX, OrbiaCfg::GetL(_T("Orbia_ImgMax"), 0) ? BST_CHECKED : BST_UNCHECKED);

	// video editor
	::SetDlgItemText(h, IDS_VID_FOLDER, OrbiaCfg::VideoFolder());
	::SendDlgItemMessage(h, IDS_VID_QUALITY, CB_SETCURSEL, OrbiaCfg::GetL(_T("Orbia_VidQuality"), 1), 0);
	::CheckDlgButton(h, IDS_VID_AUTOPLAY, OrbiaCfg::GetL(_T("Orbia_VidAutoplay"), 1) ? BST_CHECKED : BST_UNCHECKED);
	::CheckDlgButton(h, IDS_VID_MUTED, OrbiaCfg::GetL(_T("Orbia_VidMuted"), 0) ? BST_CHECKED : BST_UNCHECKED);
	::CheckDlgButton(h, IDS_VID_COPY, OrbiaCfg::GetL(_T("Orbia_VidCopy"), 1) ? BST_CHECKED : BST_UNCHECKED);
	::CheckDlgButton(h, IDS_VID_MAX, OrbiaCfg::GetL(_T("Orbia_VidMax"), 0) ? BST_CHECKED : BST_UNCHECKED);

	// general
	BOOL unlimited = !CGetSetOptions::GetCheckForMaxEntries();
	::CheckDlgButton(h, IDS_GEN_UNLIMITED, unlimited ? BST_CHECKED : BST_UNCHECKED);
	HpSetInt(h, IDS_GEN_LIMIT, CGetSetOptions::GetMaxEntries());
	::CheckDlgButton(h, IDS_GEN_EXPIRE, CGetSetOptions::GetCheckForExpiredEntries() ? BST_CHECKED : BST_UNCHECKED);
	HpSetInt(h, IDS_GEN_DAYS, CGetSetOptions::GetExpiredEntries());

	UpdateEnables();
}

void CHoverPreviewSettingsWnd::UpdateEnables()
{
	HWND h = m_hWnd;
	bool px = ::IsDlgButtonChecked(h, IDS_MODE_PX) == BST_CHECKED;
	::EnableWindow(::GetDlgItem(h, IDS_PCT), !px);
	::EnableWindow(::GetDlgItem(h, IDS_W), px);
	::EnableWindow(::GetDlgItem(h, IDS_H), px);
	bool fixed = ::SendDlgItemMessage(h, IDS_POS, CB_GETCURSEL, 0, 0) == 3;
	::EnableWindow(::GetDlgItem(h, IDS_X), fixed);
	::EnableWindow(::GetDlgItem(h, IDS_Y), fixed);
	::EnableWindow(::GetDlgItem(h, IDS_HERE), fixed);
	bool autosave = ::IsDlgButtonChecked(h, IDS_IMG_AUTOSAVE) == BST_CHECKED;
	::EnableWindow(::GetDlgItem(h, IDS_IMG_FOLDER), autosave);
	::EnableWindow(::GetDlgItem(h, IDS_IMG_BROWSE), autosave);
	bool unlimited = ::IsDlgButtonChecked(h, IDS_GEN_UNLIMITED) == BST_CHECKED;
	::EnableWindow(::GetDlgItem(h, IDS_GEN_LIMIT), !unlimited);
	::EnableWindow(::GetDlgItem(h, IDS_GEN_EXPIRE), !unlimited);
	::EnableWindow(::GetDlgItem(h, IDS_GEN_DAYS), !unlimited && ::IsDlgButtonChecked(h, IDS_GEN_EXPIRE) == BST_CHECKED);
}

void CHoverPreviewSettingsWnd::Save()
{
	HWND h = m_hWnd;
	// preview
	CHoverPreviewSettings::SetEnabled(::IsDlgButtonChecked(h, IDS_ENABLED) == BST_CHECKED);
	CHoverPreviewSettings::SetSizeMode(::IsDlgButtonChecked(h, IDS_MODE_PX) == BST_CHECKED ? 1 : 0);
	long pct = HpGetInt(h, IDS_PCT, 60);
	if (pct < 15) pct = 15;
	if (pct > 100) pct = 100;
	CHoverPreviewSettings::SetSizePercent(pct);
	long w = HpGetInt(h, IDS_W, 1200), hh = HpGetInt(h, IDS_H, 900);
	if (w < 100) w = 100;
	if (hh < 100) hh = 100;
	CHoverPreviewSettings::SetSizeWidth(w);
	CHoverPreviewSettings::SetSizeHeight(hh);
	CHoverPreviewSettings::SetUpscale(::IsDlgButtonChecked(h, IDS_UPSCALE) == BST_CHECKED);
	long pos = (long)::SendDlgItemMessage(h, IDS_POS, CB_GETCURSEL, 0, 0);
	if (pos < 0) pos = 0;
	CHoverPreviewSettings::SetPosition(pos);
	CHoverPreviewSettings::SetFixedX(HpGetInt(h, IDS_X, 100));
	CHoverPreviewSettings::SetFixedY(HpGetInt(h, IDS_Y, 100));
	long d = HpGetInt(h, IDS_DELAY, 0);
	if (d < 0) d = 0;
	if (d > 5000) d = 5000;
	CHoverPreviewSettings::SetDelayMs(d);
	CHoverPreviewSettings::SetFooter(::IsDlgButtonChecked(h, IDS_FOOTER) == BST_CHECKED);
	CHoverPreviewSettings::SetVideo(::IsDlgButtonChecked(h, IDS_VIDEO) == BST_CHECKED);
	CHoverPreviewSettings::SetVideoSound(::IsDlgButtonChecked(h, IDS_SOUND) == BST_CHECKED);

	// image editor
	long tool = (long)::SendDlgItemMessage(h, IDS_IMG_TOOL, CB_GETCURSEL, 0, 0);
	if (tool >= 0) OrbiaCfg::SetL(_T("DittoPlus_EditorTool2"), tool);
	long iw = HpGetInt(h, IDS_IMG_WIDTH, 4);
	if (iw < 1) iw = 1;
	if (iw > 60) iw = 60;
	OrbiaCfg::SetL(_T("DittoPlus_EditorWidth"), iw);
	OrbiaCfg::SetL(_T("DittoPlus_EditorColor"), (long)g_pickedColor);
	int fsel = (int)::SendDlgItemMessage(h, IDS_IMG_FONT, CB_GETCURSEL, 0, 0);
	if (fsel >= 0 && fsel < _countof(g_fontChoices)) OrbiaCfg::SetS(_T("Orbia_ImgFont"), g_fontChoices[fsel]);
	OrbiaCfg::SetL(_T("Orbia_ImgOutline"), ::IsDlgButtonChecked(h, IDS_IMG_OUTLINE) == BST_CHECKED);
	OrbiaCfg::SetL(_T("Orbia_ImgAutoCopy"), ::IsDlgButtonChecked(h, IDS_IMG_AUTOCOPY) == BST_CHECKED);
	OrbiaCfg::SetL(_T("Orbia_ImgAutoSave"), ::IsDlgButtonChecked(h, IDS_IMG_AUTOSAVE) == BST_CHECKED);
	OrbiaCfg::SetS(_T("Orbia_ImgFolder"), HpGetText(h, IDS_IMG_FOLDER));
	OrbiaCfg::SetL(_T("Orbia_ImgMax"), ::IsDlgButtonChecked(h, IDS_IMG_MAX) == BST_CHECKED);

	// video editor
	OrbiaCfg::SetS(_T("Orbia_VidFolder"), HpGetText(h, IDS_VID_FOLDER));
	long q = (long)::SendDlgItemMessage(h, IDS_VID_QUALITY, CB_GETCURSEL, 0, 0);
	OrbiaCfg::SetL(_T("Orbia_VidQuality"), q < 0 ? 1 : q);
	OrbiaCfg::SetL(_T("Orbia_VidAutoplay"), ::IsDlgButtonChecked(h, IDS_VID_AUTOPLAY) == BST_CHECKED);
	OrbiaCfg::SetL(_T("Orbia_VidMuted"), ::IsDlgButtonChecked(h, IDS_VID_MUTED) == BST_CHECKED);
	OrbiaCfg::SetL(_T("Orbia_VidCopy"), ::IsDlgButtonChecked(h, IDS_VID_COPY) == BST_CHECKED);
	OrbiaCfg::SetL(_T("Orbia_VidMax"), ::IsDlgButtonChecked(h, IDS_VID_MAX) == BST_CHECKED);

	// general
	bool unlimited = ::IsDlgButtonChecked(h, IDS_GEN_UNLIMITED) == BST_CHECKED;
	if (unlimited)
	{
		CGetSetOptions::SetCheckForMaxEntries(FALSE);
		CGetSetOptions::SetCheckForExpiredEntries(FALSE);
	}
	else
	{
		long limit = HpGetInt(h, IDS_GEN_LIMIT, 500);
		if (limit < 10) limit = 10;
		CGetSetOptions::SetCheckForMaxEntries(TRUE);
		CGetSetOptions::SetMaxEntries(limit);
		CGetSetOptions::SetCheckForExpiredEntries(::IsDlgButtonChecked(h, IDS_GEN_EXPIRE) == BST_CHECKED);
		long days = HpGetInt(h, IDS_GEN_DAYS, 30);
		if (days < 1) days = 1;
		CGetSetOptions::SetExpiredEntries(days);
	}

	if (g_pHoverPreview && ::IsWindow(g_pHoverPreview->m_hWnd))
		g_pHoverPreview->SettingsChanged();
}

static int CALLBACK HpBrowseCallback(HWND hwnd, UINT msg, LPARAM lParam, LPARAM data)
{
	if (msg == BFFM_INITIALIZED && data)
		::SendMessage(hwnd, BFFM_SETSELECTION, TRUE, data);
	return 0;
}

static void HpBrowseFolder(HWND owner, int editId)
{
	CString cur = HpGetText(owner, editId);
	BROWSEINFO bi;
	memset(&bi, 0, sizeof(bi));
	bi.hwndOwner = owner;
	bi.lpszTitle = L"Escolha a pasta";
	bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
	bi.lpfn = HpBrowseCallback;
	bi.lParam = (LPARAM)(LPCTSTR)cur;
	PIDLIST_ABSOLUTE pidl = ::SHBrowseForFolder(&bi);
	if (pidl)
	{
		TCHAR path[MAX_PATH] = { 0 };
		if (::SHGetPathFromIDList(pidl, path))
			::SetDlgItemText(owner, editId, path);
		::CoTaskMemFree(pidl);
	}
}

BOOL CHoverPreviewSettingsWnd::OnCommand(WPARAM wParam, LPARAM lParam)
{
	UINT id = LOWORD(wParam);
	UINT code = HIWORD(wParam);
	switch (id)
	{
	case IDS_TAB0: case IDS_TAB1: case IDS_TAB2: case IDS_TAB3:
		ShowTab(id - IDS_TAB0);
		return TRUE;
	case IDS_MODE_PCT:
	case IDS_MODE_PX:
	case IDS_IMG_AUTOSAVE:
	case IDS_GEN_UNLIMITED:
	case IDS_GEN_EXPIRE:
		UpdateEnables();
		return TRUE;
	case IDS_POS:
		if (code == CBN_SELCHANGE)
			UpdateEnables();
		return TRUE;
	case IDS_HERE:
	{
		CPoint pt;
		::GetCursorPos(&pt);
		HpSetInt(m_hWnd, IDS_X, pt.x);
		HpSetInt(m_hWnd, IDS_Y, pt.y);
		return TRUE;
	}
	case IDS_IMG_COLOR:
	{
		Gdiplus::Color c((Gdiplus::ARGB)g_pickedColor);
		CColorDialog dlg(RGB(c.GetR(), c.GetG(), c.GetB()), CC_FULLOPEN, this);
		if (dlg.DoModal() == IDOK)
		{
			COLORREF r = dlg.GetColor();
			g_pickedColor = Gdiplus::Color(255, GetRValue(r), GetGValue(r), GetBValue(r)).GetValue();
			Invalidate();
		}
		return TRUE;
	}
	case IDS_IMG_BROWSE:
		HpBrowseFolder(m_hWnd, IDS_IMG_FOLDER);
		return TRUE;
	case IDS_VID_BROWSE:
		HpBrowseFolder(m_hWnd, IDS_VID_FOLDER);
		return TRUE;
	case IDS_GEN_OLDOPTIONS:
		if (theApp.m_pMainFrame && ::IsWindow(theApp.m_pMainFrame->m_hWnd))
			theApp.m_pMainFrame->PostMessage(WM_COMMAND, ID_FIRST_OPTION, 0);
		return TRUE;
	case IDS_APPLY:
		Save();
		return TRUE;
	case IDS_SAVE:
	case IDOK:
		Save();
		DestroyWindow();
		return TRUE;
	case IDS_CANCEL:
	case IDCANCEL:
		DestroyWindow();
		return TRUE;
	}
	return CWnd::OnCommand(wParam, lParam);
}

void CHoverPreviewSettingsWnd::OnClose()
{
	DestroyWindow();
}

BOOL CHoverPreviewSettingsWnd::OnEraseBkgnd(CDC *pDC)
{
	CRect rc;
	GetClientRect(rc);
	pDC->FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
	CRect nav(rc.left, rc.top, rc.left + S(190), rc.bottom);
	pDC->FillSolidRect(nav, RGB(243, 240, 255));
	if (m_tab == 1)
	{
		// show the chosen start color next to the button
		Gdiplus::Color c((Gdiplus::ARGB)g_pickedColor);
		CRect sw(S(200 + 334), S(16 + 32 + 36 + 36), S(200 + 334 + 26), S(16 + 32 + 36 + 36 + 26));
		pDC->FillSolidRect(sw, RGB(c.GetR(), c.GetG(), c.GetB()));
		pDC->Draw3dRect(sw, RGB(120, 120, 120), RGB(120, 120, 120));
	}
	return TRUE;
}

HBRUSH CHoverPreviewSettingsWnd::OnCtlColor(CDC *pDC, CWnd *pWnd, UINT nCtlColor)
{
	if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN)
	{
		CRect r;
		pWnd->GetWindowRect(r);
		ScreenToClient(r);
		if (r.left < S(190))
		{
			static CBrush navBrush(RGB(243, 240, 255));
			pDC->SetBkColor(RGB(243, 240, 255));
			return (HBRUSH)navBrush.GetSafeHandle();
		}
		pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
		return ::GetSysColorBrush(COLOR_WINDOW);
	}
	return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}
