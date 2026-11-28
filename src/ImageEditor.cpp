// Orbia : image editor with editable objects. When it closes, the edited picture goes to the clipboard.

#include "stdafx.h"
#include "CP_Main.h"
#include "ImageEditor.h"
#include "HoverPreview.h"
#include "Options.h"
#include <dwmapi.h>
#include <shlobj.h>
#include <math.h>

#pragma comment(lib, "dwmapi.lib")

#define WM_EDITOR_TEXT_DONE   (WM_APP + 101)
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#define ED_TIMER_TOAST 1

static int EdMin(int a, int b) { return a < b ? a : b; }
static int EdMax(int a, int b) { return a > b ? a : b; }
static double EdMinD(double a, double b) { return a < b ? a : b; }
static float EdMinF(float a, float b) { return a < b ? a : b; }
static float EdMaxF(float a, float b) { return a > b ? a : b; }

static const DWORD g_palette[] = {
	0xFFEF4444, 0xFFF97316, 0xFFFACC15, 0xFF22C55E, 0xFF06B6D4,
	0xFF3B82F6, 0xFFA855F7, 0xFFEC4899, 0xFF000000, 0xFFFFFFFF
};
static const int g_paletteCount = sizeof(g_palette) / sizeof(g_palette[0]);

static const WCHAR *g_toolNames[CImageEditorWnd::T_COUNT] = {
	L"Selecionar / mover", L"Caneta", L"Marca-texto", L"Linha", L"Seta", L"Retângulo", L"Elipse", L"Texto", L"Borrar", L"Recortar"
};
static const WCHAR *g_toolKeys[CImageEditorWnd::T_COUNT] = {
	L"V", L"P", L"M", L"L", L"A", L"R", L"E", L"T", L"B", L"C"
};

static Gdiplus::TextureBrush *MakeCheckerBrush(int cell)
{
	if (cell < 2) cell = 2;
	Gdiplus::Bitmap tile(cell * 2, cell * 2, PixelFormat32bppARGB);
	{
		Gdiplus::Graphics g(&tile);
		g.Clear(Gdiplus::Color(255, 44, 44, 48));
		Gdiplus::SolidBrush light(Gdiplus::Color(255, 66, 66, 70));
		g.FillRectangle(&light, 0, 0, cell, cell);
		g.FillRectangle(&light, cell, cell, cell, cell);
	}
	return new Gdiplus::TextureBrush(&tile);
}

static void AddRoundRect(Gdiplus::GraphicsPath &path, Gdiplus::RectF r, float radius)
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

static float DistToSegment(Gdiplus::PointF p, Gdiplus::PointF a, Gdiplus::PointF b)
{
	float dx = b.X - a.X, dy = b.Y - a.Y;
	float len2 = dx * dx + dy * dy;
	float t = 0;
	if (len2 > 0.0001f)
	{
		t = ((p.X - a.X) * dx + (p.Y - a.Y) * dy) / len2;
		if (t < 0) t = 0;
		if (t > 1) t = 1;
	}
	float cx = a.X + t * dx - p.X, cy = a.Y + t * dy - p.Y;
	return sqrtf(cx * cx + cy * cy);
}

static CString EdFontName()
{
	return OrbiaCfg::GetS(_T("Orbia_ImgFont"), _T("Segoe UI"));
}

static Gdiplus::RectF MeasureText(const CString &text, float px)
{
	static Gdiplus::Bitmap *s_measureBmp = NULL;
	if (s_measureBmp == NULL)
		s_measureBmp = new Gdiplus::Bitmap(4, 4, PixelFormat32bppARGB);
	Gdiplus::Graphics g(s_measureBmp);
	g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
	Gdiplus::Font font(EdFontName(), px, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
	Gdiplus::RectF r;
	CString t = text.IsEmpty() ? CString(L" ") : text;
	g.MeasureString(t, -1, &font, Gdiplus::PointF(0, 0), &r);
	return r;
}

////////////////////////////////////////////////////////////////////////////////
// Text box

BEGIN_MESSAGE_MAP(CEditorTextBox, CEdit)
	ON_WM_KEYDOWN()
	ON_WM_CHAR()
END_MESSAGE_MAP()

void CEditorTextBox::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
{
	bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
	if (nChar == VK_RETURN && !shift)
	{
		if (m_pEditor) m_pEditor->PostMessage(WM_EDITOR_TEXT_DONE, 1, 0);
		return;
	}
	if (nChar == VK_ESCAPE)
	{
		if (m_pEditor) m_pEditor->PostMessage(WM_EDITOR_TEXT_DONE, 0, 0);
		return;
	}
	CEdit::OnKeyDown(nChar, nRepCnt, nFlags);
}

void CEditorTextBox::OnChar(UINT nChar, UINT nRepCnt, UINT nFlags)
{
	bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
	if ((nChar == '\r' && !shift) || nChar == 27)
		return;
	CEdit::OnChar(nChar, nRepCnt, nFlags);
}

////////////////////////////////////////////////////////////////////////////////
// Editor window

BEGIN_MESSAGE_MAP(CImageEditorWnd, CWnd)
	ON_WM_CREATE()
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_SIZE()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONDBLCLK()
	ON_WM_LBUTTONUP()
	ON_WM_MOUSEMOVE()
	ON_WM_MBUTTONDOWN()
	ON_WM_MBUTTONUP()
	ON_WM_RBUTTONDOWN()
	ON_WM_MOUSEWHEEL()
	ON_WM_KEYDOWN()
	ON_WM_SETCURSOR()
	ON_WM_CLOSE()
	ON_WM_GETMINMAXINFO()
	ON_WM_CTLCOLOR()
	ON_WM_TIMER()
	ON_WM_CAPTURECHANGED()
	ON_MESSAGE(WM_MOUSELEAVE, &CImageEditorWnd::OnMouseLeave)
	ON_MESSAGE(WM_EDITOR_TEXT_DONE, &CImageEditorWnd::OnTextCommitMsg)
	ON_MESSAGE(WM_DPICHANGED, &CImageEditorWnd::OnDpiChangedMsg)
END_MESSAGE_MAP()

bool CImageEditorWnd::Open(Gdiplus::Bitmap *bmp, const CString &title)
{
	if (bmp == NULL)
		return false;

	CImageEditorWnd *w = new CImageEditorWnd(bmp);
	w->m_title = title;

	CPoint pt;
	::GetCursorPos(&pt);
	MONITORINFO mi;
	mi.cbSize = sizeof(mi);
	CRect work(0, 0, 1280, 800);
	if (::GetMonitorInfo(::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi))
		work = mi.rcWork;

	int W = work.Width() * 82 / 100;
	int H = work.Height() * 86 / 100;
	CRect rc(work.left + (work.Width() - W) / 2, work.top + (work.Height() - H) / 2, 0, 0);
	rc.right = rc.left + W;
	rc.bottom = rc.top + H;

	CString cls = AfxRegisterWndClass(CS_DBLCLKS, ::LoadCursor(NULL, IDC_ARROW), NULL, AfxGetApp()->LoadIcon(IDR_MAINFRAME));
	if (!w->CreateEx(WS_EX_APPWINDOW, cls, L"Orbia — Editor de imagem", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, rc, NULL, 0))
	{
		delete w;
		return false;
	}

	w->ShowWindow(OrbiaCfg::GetL(_T("Orbia_ImgMax"), 0) ? SW_SHOWMAXIMIZED : SW_SHOW);
	w->FitToWindow();
	w->UpdateWindow();
	::SetForegroundWindow(w->m_hWnd);
	w->SetFocus();
	return true;
}

CImageEditorWnd::CImageEditorWnd(Gdiplus::Bitmap *bmp)
{
	m_base.reset(bmp);
	m_sel = -1;
	m_tool = CGetSetOptions::GetProfileLong(_T("DittoPlus_EditorTool2"), T_ARROW);
	if (m_tool < 0 || m_tool >= T_COUNT || m_tool == T_CROP)
		m_tool = T_ARROW;
	m_color = Gdiplus::Color((Gdiplus::ARGB)(DWORD)CGetSetOptions::GetProfileLong(_T("DittoPlus_EditorColor"), (long)0xFFEF4444));
	m_width = CGetSetOptions::GetProfileLong(_T("DittoPlus_EditorWidth"), 4);
	if (m_width < 1 || m_width > 60)
		m_width = 4;
	m_fill = false;
	m_modified = false;
	m_copiedSinceChange = false;
	m_zoom = 1.0;
	m_offX = m_offY = 0;
	m_fitMode = true;
	m_drag = D_NONE;
	m_dragMoved = false;
	m_handle = -1;
	m_panOffX = m_panOffY = 0;
	m_hoverBtn = -1;
	m_pressedBtn = -1;
	m_trackingLeave = false;
	m_textEditIndex = -1;
	m_cache = NULL;
	m_cacheSize = CSize(0, 0);
	m_cacheZoom = 0;
	m_textBox.m_pEditor = this;
}

CImageEditorWnd::~CImageEditorWnd()
{
	InvalidateCache();
}

void CImageEditorWnd::PostNcDestroy()
{
	CGetSetOptions::SetProfileLong(_T("DittoPlus_EditorTool2"), m_tool);
	CGetSetOptions::SetProfileLong(_T("DittoPlus_EditorColor"), (long)m_color.GetValue());
	CGetSetOptions::SetProfileLong(_T("DittoPlus_EditorWidth"), m_width);
	delete this;
}

int CImageEditorWnd::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
	if (CWnd::OnCreate(lpCreateStruct) == -1)
		return -1;

	BOOL dark = TRUE;
	::DwmSetWindowAttribute(m_hWnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
	UpdateTitle();
	return 0;
}

int CImageEditorWnd::S(int v)
{
	int dpi = 96;
	typedef UINT(WINAPI *GetDpiForWindowFn)(HWND);
	static GetDpiForWindowFn fn = (GetDpiForWindowFn)::GetProcAddress(::GetModuleHandle(_T("user32.dll")), "GetDpiForWindow");
	if (fn && m_hWnd)
	{
		UINT d = fn(m_hWnd);
		if (d > 0) dpi = d;
	}
	else
	{
		HDC hdc = ::GetDC(NULL);
		dpi = ::GetDeviceCaps(hdc, LOGPIXELSY);
		::ReleaseDC(NULL, hdc);
	}
	return ::MulDiv(v, dpi, 96);
}

void CImageEditorWnd::UpdateTitle()
{
	if (m_hWnd == NULL)
		return;
	CString t;
	t.Format(L"Orbia — Editor de imagem — %s  (%u × %u)%s", (LPCTSTR)m_title, ImgW(), ImgH(), m_modified ? L"  •  editada" : L"");
	SetWindowText(t);
}

void CImageEditorWnd::Toast(LPCTSTR text)
{
	m_toast = text;
	SetTimer(ED_TIMER_TOAST, 1800, NULL);
	Invalidate(FALSE);
}

CRect CImageEditorWnd::CanvasRect()
{
	CRect rc;
	GetClientRect(rc);
	rc.top += S(52);
	rc.left += S(170);
	rc.bottom -= S(26);
	if (rc.bottom < rc.top) rc.bottom = rc.top;
	if (rc.right < rc.left) rc.right = rc.left;
	return rc;
}

void CImageEditorWnd::Layout()
{
	m_buttons.clear();
	CRect client;
	GetClientRect(client);

	int top = S(52);
	int left = S(170);

	int y = top + S(10);
	for (int t = 0; t < T_COUNT; t++)
	{
		Btn b;
		b.rc = CRect(S(8), y, left - S(8), y + S(34));
		b.kind = K_TOOL;
		b.value = t;
		b.label = g_toolNames[t];
		b.key = g_toolKeys[t];
		m_buttons.push_back(b);
		y += S(38);
		if (t == T_SELECT)
			y += S(8);
	}
	y += S(10);
	{
		Btn b;
		b.rc = CRect(S(8), y, left - S(8), y + S(34));
		b.kind = K_DELETE;
		b.value = 0;
		b.label = L"Apagar selecionado";
		b.key = L"Del";
		m_buttons.push_back(b);
	}

	int cy = top / 2;
	int x = left + S(12);
	for (int i = 0; i < g_paletteCount; i++)
	{
		Btn b;
		b.rc = CRect(x, cy - S(13), x + S(26), cy + S(13));
		b.kind = K_COLOR;
		b.value = i;
		m_buttons.push_back(b);
		x += S(31);
	}
	{
		Btn b;
		b.rc = CRect(x, cy - S(13), x + S(26), cy + S(13));
		b.kind = K_CUSTOMCOLOR;
		b.value = -1;
		b.label = L"+";
		m_buttons.push_back(b);
		x += S(44);
	}
	{
		Btn b;
		b.rc = CRect(x, cy - S(15), x + S(30), cy + S(15));
		b.kind = K_THINNER;
		b.value = 0;
		b.label = L"−";
		m_buttons.push_back(b);
		x += S(30) + S(64);
		Btn c;
		c.rc = CRect(x, cy - S(15), x + S(30), cy + S(15));
		c.kind = K_THICKER;
		c.value = 0;
		c.label = L"+";
		m_buttons.push_back(c);
		x += S(42);
	}
	{
		Btn b;
		b.rc = CRect(x, cy - S(15), x + S(96), cy + S(15));
		b.kind = K_FILL;
		b.value = 0;
		b.label = L"Preencher";
		m_buttons.push_back(b);
		x += S(96);
	}

	struct { int kind; int w; const WCHAR *label; } actions[] = {
		{ K_COPY, 168, L"Copiar e fechar" },
		{ K_DISCARD, 100, L"Descartar" },
		{ K_SAVE, 120, L"Salvar como…" },
		{ K_ROTATE, 68, L"Girar" },
		{ K_REDO, 84, L"Refazer" },
		{ K_UNDO, 90, L"Desfazer" },
		{ K_FIT, 80, L"Ajustar" },
	};
	int rx = client.right - S(12);
	for (int i = 0; i < (int)(sizeof(actions) / sizeof(actions[0])); i++)
	{
		int w = S(actions[i].w);
		Btn b;
		b.rc = CRect(rx - w, cy - S(16), rx, cy + S(16));
		b.kind = actions[i].kind;
		b.value = 0;
		b.label = actions[i].label;
		if (b.rc.left > x + S(8))
			m_buttons.push_back(b);
		rx -= w + S(8);
		if (i == 2)
			rx -= S(10);
	}
}

void CImageEditorWnd::FitToWindow()
{
	CRect c = CanvasRect();
	if (c.Width() <= 0 || c.Height() <= 0 || !m_base)
		return;

	double iw = ImgW(), ih = ImgH();
	double z = EdMinD((c.Width() - S(40)) / iw, (c.Height() - S(40)) / ih);
	if (z > 1.0) z = 1.0;
	if (z < 0.02) z = 0.02;
	m_zoom = z;
	m_offX = (c.Width() - iw * z) / 2;
	m_offY = (c.Height() - ih * z) / 2;
	m_fitMode = true;
	InvalidateCache();
	Invalidate(FALSE);
}

void CImageEditorWnd::SetZoom(double z, CPoint anchorClient)
{
	if (z < 0.02) z = 0.02;
	if (z > 32.0) z = 32.0;
	CRect c = CanvasRect();
	Gdiplus::PointF ip = ScreenToImage(anchorClient);
	m_zoom = z;
	m_offX = anchorClient.x - c.left - ip.X * z;
	m_offY = anchorClient.y - c.top - ip.Y * z;
	m_fitMode = false;
	InvalidateCache();
	Invalidate(FALSE);
}

Gdiplus::PointF CImageEditorWnd::ScreenToImage(CPoint p)
{
	CRect c = CanvasRect();
	return Gdiplus::PointF((Gdiplus::REAL)((p.x - c.left - m_offX) / m_zoom), (Gdiplus::REAL)((p.y - c.top - m_offY) / m_zoom));
}

Gdiplus::PointF CImageEditorWnd::ImageToScreenF(Gdiplus::PointF p)
{
	CRect c = CanvasRect();
	return Gdiplus::PointF((Gdiplus::REAL)(c.left + m_offX + p.X * m_zoom), (Gdiplus::REAL)(c.top + m_offY + p.Y * m_zoom));
}

void CImageEditorWnd::InvalidateCache()
{
	if (m_cache)
	{
		::DeleteObject(m_cache);
		m_cache = NULL;
	}
	m_cacheSize = CSize(0, 0);
}

void CImageEditorWnd::BuildCache()
{
	InvalidateCache();
	UINT iw = ImgW(), ih = ImgH();
	int cw = EdMax(1, (int)(iw * m_zoom + 0.5));
	int ch = EdMax(1, (int)(ih * m_zoom + 0.5));

	BITMAPINFO bi;
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi.bmiHeader.biWidth = cw;
	bi.bmiHeader.biHeight = -ch;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *bits = NULL;
	HBITMAP hbmp = ::CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	if (hbmp == NULL)
		return;

	HDC hdc = ::CreateCompatibleDC(NULL);
	HGDIOBJ old = ::SelectObject(hdc, hbmp);
	{
		Gdiplus::Graphics g(hdc);
		Gdiplus::TextureBrush *checker = MakeCheckerBrush(S(8));
		g.FillRectangle(checker, 0, 0, cw, ch);
		delete checker;
		g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
		g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
		g.DrawImage(m_base.get(), Gdiplus::Rect(0, 0, cw, ch), 0, 0, iw, ih, Gdiplus::UnitPixel);
	}
	::SelectObject(hdc, old);
	::DeleteDC(hdc);

	m_cache = hbmp;
	m_cacheSize = CSize(cw, ch);
	m_cacheZoom = m_zoom;
}

float CImageEditorWnd::TextPixelSize()
{
	return (float)(14 + m_width * 3);
}

Gdiplus::RectF CImageEditorWnd::NormRect(Gdiplus::PointF a, Gdiplus::PointF b)
{
	float x1 = a.X < b.X ? a.X : b.X;
	float y1 = a.Y < b.Y ? a.Y : b.Y;
	float x2 = a.X < b.X ? b.X : a.X;
	float y2 = a.Y < b.Y ? b.Y : a.Y;
	return Gdiplus::RectF(x1, y1, x2 - x1, y2 - y1);
}

Gdiplus::PointF CImageEditorWnd::Constrain(Gdiplus::PointF a, Gdiplus::PointF b, int tool)
{
	float dx = b.X - a.X, dy = b.Y - a.Y;
	if (tool == T_LINE || tool == T_ARROW)
	{
		double ang = atan2((double)dy, (double)dx);
		double step = 3.14159265358979 / 4;
		ang = floor(ang / step + 0.5) * step;
		double len = sqrt((double)dx * dx + (double)dy * dy);
		return Gdiplus::PointF((Gdiplus::REAL)(a.X + cos(ang) * len), (Gdiplus::REAL)(a.Y + sin(ang) * len));
	}
	if (tool == T_RECT || tool == T_ELLIPSE || tool == T_BLUR || tool == T_CROP)
	{
		float m = fabs(dx) > fabs(dy) ? fabs(dx) : fabs(dy);
		return Gdiplus::PointF(a.X + (dx < 0 ? -m : m), a.Y + (dy < 0 ? -m : m));
	}
	return b;
}

////////////////////////////////////////////////////////////////////////////////
// Objects

Gdiplus::RectF CImageEditorWnd::ObjBounds(const Obj &o)
{
	if (o.pts.empty())
		return Gdiplus::RectF(0, 0, 0, 0);

	if (o.tool == T_TEXT)
	{
		Gdiplus::RectF m = MeasureText(o.text, o.width);
		return Gdiplus::RectF(o.pts[0].X, o.pts[0].Y, m.Width, m.Height);
	}

	float x1 = o.pts[0].X, y1 = o.pts[0].Y, x2 = x1, y2 = y1;
	for (size_t i = 1; i < o.pts.size(); i++)
	{
		x1 = EdMinF(x1, o.pts[i].X);
		y1 = EdMinF(y1, o.pts[i].Y);
		x2 = EdMaxF(x2, o.pts[i].X);
		y2 = EdMaxF(y2, o.pts[i].Y);
	}
	return Gdiplus::RectF(x1, y1, x2 - x1, y2 - y1);
}

bool CImageEditorWnd::HitObj(const Obj &o, Gdiplus::PointF p, float tol)
{
	if (o.pts.empty())
		return false;

	float w = o.width;
	if (o.tool == T_MARKER)
		w = w * 3 + 6;

	switch (o.tool)
	{
	case T_PEN:
	case T_MARKER:
		if (o.pts.size() == 1)
			return DistToSegment(p, o.pts[0], o.pts[0]) <= tol + w / 2;
		for (size_t i = 1; i < o.pts.size(); i++)
			if (DistToSegment(p, o.pts[i - 1], o.pts[i]) <= tol + w / 2)
				return true;
		return false;
	case T_LINE:
	case T_ARROW:
		if (o.pts.size() < 2)
			return false;
		return DistToSegment(p, o.pts[0], o.pts[1]) <= tol + w / 2 + 2;
	default:
	{
		Gdiplus::RectF r = ObjBounds(o);
		float grow = tol + (o.tool == T_TEXT ? 0 : w / 2);
		r.Inflate(grow, grow);
		return r.Contains(p) != FALSE;
	}
	}
}

int CImageEditorWnd::HitTestObjects(Gdiplus::PointF p)
{
	float tol = (float)(S(6) / m_zoom);
	for (int i = (int)m_objs.size() - 1; i >= 0; i--)
	{
		if (i == m_textEditIndex)
			continue;
		if (HitObj(m_objs[i], p, tol))
			return i;
	}
	return -1;
}

void CImageEditorWnd::GetHandles(const Obj &o, std::vector<Gdiplus::PointF> &h)
{
	h.clear();
	if (o.tool == T_LINE || o.tool == T_ARROW)
	{
		if (o.pts.size() >= 2)
		{
			h.push_back(o.pts[0]);
			h.push_back(o.pts[1]);
		}
		return;
	}
	Gdiplus::RectF r = ObjBounds(o);
	float l = r.X, t = r.Y, rr = r.X + r.Width, b = r.Y + r.Height;
	float cx = (l + rr) / 2, cy = (t + b) / 2;
	h.push_back(Gdiplus::PointF(l, t));
	h.push_back(Gdiplus::PointF(cx, t));
	h.push_back(Gdiplus::PointF(rr, t));
	h.push_back(Gdiplus::PointF(rr, cy));
	h.push_back(Gdiplus::PointF(rr, b));
	h.push_back(Gdiplus::PointF(cx, b));
	h.push_back(Gdiplus::PointF(l, b));
	h.push_back(Gdiplus::PointF(l, cy));
}

int CImageEditorWnd::HitTestHandle(CPoint client)
{
	if (m_sel < 0 || m_sel >= (int)m_objs.size())
		return -1;
	std::vector<Gdiplus::PointF> hs;
	GetHandles(m_objs[m_sel], hs);
	float r = (float)S(8);
	bool line = m_objs[m_sel].tool == T_LINE || m_objs[m_sel].tool == T_ARROW;
	for (size_t i = 0; i < hs.size(); i++)
	{
		Gdiplus::PointF s = ImageToScreenF(hs[i]);
		if (fabs(s.X - client.x) <= r && fabs(s.Y - client.y) <= r)
			return line ? 10 + (int)i : (int)i;
	}
	return -1;
}

void CImageEditorWnd::MoveObj(Obj &o, float dx, float dy)
{
	for (size_t i = 0; i < o.pts.size(); i++)
	{
		o.pts[i].X += dx;
		o.pts[i].Y += dy;
	}
}

void CImageEditorWnd::ResizeObj(Obj &o, const Obj &orig, int handle, Gdiplus::PointF p, bool keepRatio)
{
	if (handle >= 10)
	{
		o = orig;
		size_t idx = (size_t)(handle - 10);
		if (idx < o.pts.size() && o.pts.size() >= 2)
		{
			if (keepRatio)
				p = Constrain(o.pts[1 - idx], p, o.tool);
			o.pts[idx] = p;
		}
		return;
	}

	Gdiplus::RectF b = ObjBounds(orig);
	float l = b.X, t = b.Y, r = b.X + b.Width, bt = b.Y + b.Height;
	switch (handle)
	{
	case 0: l = p.X; t = p.Y; break;
	case 1: t = p.Y; break;
	case 2: r = p.X; t = p.Y; break;
	case 3: r = p.X; break;
	case 4: r = p.X; bt = p.Y; break;
	case 5: bt = p.Y; break;
	case 6: l = p.X; bt = p.Y; break;
	case 7: l = p.X; break;
	}
	if (r - l < 4) { if (handle == 0 || handle == 6 || handle == 7) l = r - 4; else r = l + 4; }
	if (bt - t < 4) { if (handle == 0 || handle == 1 || handle == 2) t = bt - 4; else bt = t + 4; }

	bool corner = handle == 0 || handle == 2 || handle == 4 || handle == 6;
	if ((keepRatio || orig.tool == T_TEXT) && corner && b.Width > 0 && b.Height > 0)
	{
		float sx = (r - l) / b.Width, sy = (bt - t) / b.Height;
		float s = EdMaxF(sx, sy);
		float nw = b.Width * s, nh = b.Height * s;
		if (handle == 0) { l = r - nw; t = bt - nh; }
		if (handle == 2) { r = l + nw; t = bt - nh; }
		if (handle == 4) { r = l + nw; bt = t + nh; }
		if (handle == 6) { l = r - nw; bt = t + nh; }
	}

	o = orig;
	if (orig.tool == T_TEXT)
	{
		float scale = b.Height > 0 ? (bt - t) / b.Height : 1;
		o.width = EdMaxF(6.0f, orig.width * scale);
		o.pts[0] = Gdiplus::PointF(l, t);
		return;
	}

	float sx = b.Width > 0.001f ? (r - l) / b.Width : 1;
	float sy = b.Height > 0.001f ? (bt - t) / b.Height : 1;
	for (size_t i = 0; i < o.pts.size(); i++)
	{
		o.pts[i].X = l + (orig.pts[i].X - b.X) * sx;
		o.pts[i].Y = t + (orig.pts[i].Y - b.Y) * sy;
	}
}

void CImageEditorWnd::DrawObj(Gdiplus::Graphics &g, const Obj &o, bool preview)
{
	if (o.pts.empty())
		return;

	Gdiplus::Color color((Gdiplus::ARGB)o.color);
	float w = o.width;
	g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

	switch (o.tool)
	{
	case T_PEN:
	case T_MARKER:
	{
		Gdiplus::Color c = color;
		if (o.tool == T_MARKER)
		{
			c = Gdiplus::Color(110, color.GetR(), color.GetG(), color.GetB());
			w = w * 3 + 6;
		}
		if (o.pts.size() == 1)
		{
			Gdiplus::SolidBrush b(c);
			g.FillEllipse(&b, o.pts[0].X - w / 2, o.pts[0].Y - w / 2, w, w);
		}
		else
		{
			Gdiplus::Pen pen(c, w);
			pen.SetStartCap(Gdiplus::LineCapRound);
			pen.SetEndCap(Gdiplus::LineCapRound);
			pen.SetLineJoin(Gdiplus::LineJoinRound);
			g.DrawLines(&pen, &o.pts[0], (INT)o.pts.size());
		}
		break;
	}
	case T_LINE:
	case T_ARROW:
	{
		if (o.pts.size() < 2)
			break;
		Gdiplus::Pen pen(color, w);
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		if (o.tool == T_ARROW)
		{
			float k = w < 3 ? 5.0f : (w < 6 ? 3.5f : (w < 12 ? 2.8f : 2.2f));
			Gdiplus::AdjustableArrowCap cap(k, k, TRUE);
			pen.SetCustomEndCap(&cap);
			g.DrawLine(&pen, o.pts[0], o.pts[1]);
		}
		else
		{
			g.DrawLine(&pen, o.pts[0], o.pts[1]);
		}
		break;
	}
	case T_RECT:
	case T_ELLIPSE:
	{
		if (o.pts.size() < 2)
			break;
		Gdiplus::RectF r = NormRect(o.pts[0], o.pts[1]);
		if (o.fill)
		{
			Gdiplus::SolidBrush b(color);
			if (o.tool == T_RECT) g.FillRectangle(&b, r);
			else g.FillEllipse(&b, r);
		}
		else
		{
			Gdiplus::Pen pen(color, w);
			pen.SetLineJoin(Gdiplus::LineJoinMiter);
			if (o.tool == T_RECT) g.DrawRectangle(&pen, r);
			else g.DrawEllipse(&pen, r);
		}
		break;
	}
	case T_TEXT:
	{
		CString fontName = EdFontName();
		Gdiplus::Font font(fontName, w, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
		Gdiplus::SolidBrush b(color);
		if (OrbiaCfg::GetL(_T("Orbia_ImgOutline"), 0))
		{
			// text with a contrasting outline, readable on any background
			Gdiplus::FontFamily ff;
			font.GetFamily(&ff);
			Gdiplus::GraphicsPath path;
			Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericDefault());
			path.AddString(o.text, -1, &ff, Gdiplus::FontStyleBold, w, o.pts[0], &sf);
			int lum = (color.GetR() * 299 + color.GetG() * 587 + color.GetB() * 114) / 1000;
			Gdiplus::Pen outline(lum > 140 ? Gdiplus::Color(255, 0, 0, 0) : Gdiplus::Color(255, 255, 255, 255), EdMaxF(2.0f, w / 7));
			outline.SetLineJoin(Gdiplus::LineJoinRound);
			g.DrawPath(&outline, &path);
			g.FillPath(&b, &path);
		}
		else
		{
			g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
			g.DrawString(o.text, -1, &font, o.pts[0], &b);
		}
		break;
	}
	case T_BLUR:
	{
		if (o.pts.size() < 2)
			break;
		Gdiplus::RectF r = NormRect(o.pts[0], o.pts[1]);
		int iw = (int)ImgW(), ih = (int)ImgH();
		int x = EdMax(0, (int)r.X);
		int y = EdMax(0, (int)r.Y);
		int x2 = EdMin(iw, (int)(r.X + r.Width + 0.5f));
		int y2 = EdMin(ih, (int)(r.Y + r.Height + 0.5f));
		int bw = x2 - x, bh = y2 - y;
		if (bw >= 2 && bh >= 2)
		{
			int block = EdMax(6, (int)(o.width * 2.5f));
			int sw = EdMax(1, bw / block), sh = EdMax(1, bh / block);
			Gdiplus::Bitmap tiny(sw, sh, PixelFormat32bppARGB);
			{
				Gdiplus::Graphics gs(&tiny);
				gs.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
				gs.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
				gs.DrawImage(m_base.get(), Gdiplus::Rect(0, 0, sw, sh), x, y, bw, bh, Gdiplus::UnitPixel);
			}
			Gdiplus::GraphicsState st = g.Save();
			g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
			g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
			g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
			g.DrawImage(&tiny, Gdiplus::RectF((Gdiplus::REAL)x, (Gdiplus::REAL)y, (Gdiplus::REAL)bw, (Gdiplus::REAL)bh), 0, 0, (Gdiplus::REAL)sw, (Gdiplus::REAL)sh, Gdiplus::UnitPixel);
			g.Restore(st);
		}
		break;
	}
	case T_CROP:
	{
		if (!preview || o.pts.size() < 2)
			break;
		Gdiplus::RectF r = NormRect(o.pts[0], o.pts[1]);
		float px = (float)(1.0 / m_zoom);
		Gdiplus::Region rgn(Gdiplus::RectF(0, 0, (Gdiplus::REAL)ImgW(), (Gdiplus::REAL)ImgH()));
		rgn.Exclude(r);
		Gdiplus::SolidBrush dim(Gdiplus::Color(150, 0, 0, 0));
		g.FillRegion(&dim, &rgn);
		Gdiplus::Pen black(Gdiplus::Color(255, 0, 0, 0), 2 * px);
		Gdiplus::Pen white(Gdiplus::Color(255, 255, 255, 255), px);
		white.SetDashStyle(Gdiplus::DashStyleDash);
		g.DrawRectangle(&black, r);
		g.DrawRectangle(&white, r);
		break;
	}
	}
}

Gdiplus::Bitmap *CImageEditorWnd::Flatten()
{
	UINT w = ImgW(), h = ImgH();
	Gdiplus::Bitmap *out = new Gdiplus::Bitmap(w, h, PixelFormat32bppARGB);
	Gdiplus::Graphics g(out);
	g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
	g.DrawImage(m_base.get(), Gdiplus::Rect(0, 0, w, h), 0, 0, w, h, Gdiplus::UnitPixel);
	g.SetCompositingMode(Gdiplus::CompositingModeSourceOver);
	for (size_t i = 0; i < m_objs.size(); i++)
		DrawObj(g, m_objs[i], false);
	return out;
}

////////////////////////////////////////////////////////////////////////////////
// Undo / changes

void CImageEditorWnd::PushUndo()
{
	State s;
	s.base = m_base;
	s.objs = m_objs;
	m_undo.push_back(s);
	if (m_undo.size() > 80)
		m_undo.erase(m_undo.begin());
	m_redo.clear();
}

void CImageEditorWnd::Changed()
{
	m_modified = true;
	m_copiedSinceChange = false;
	Invalidate(FALSE);
	UpdateTitle();
}

void CImageEditorWnd::Undo()
{
	TextBoxCancel();
	if (m_undo.empty())
		return;
	State cur;
	cur.base = m_base;
	cur.objs = m_objs;
	m_redo.push_back(cur);
	CSize before(ImgW(), ImgH());
	bool baseChanged = m_undo.back().base != m_base;
	m_base = m_undo.back().base;
	m_objs = m_undo.back().objs;
	m_undo.pop_back();
	m_sel = -1;
	if (baseChanged)
	{
		InvalidateCache();
		if (before != CSize(ImgW(), ImgH()))
			FitToWindow();
	}
	Changed();
}

void CImageEditorWnd::Redo()
{
	TextBoxCancel();
	if (m_redo.empty())
		return;
	State cur;
	cur.base = m_base;
	cur.objs = m_objs;
	m_undo.push_back(cur);
	CSize before(ImgW(), ImgH());
	bool baseChanged = m_redo.back().base != m_base;
	m_base = m_redo.back().base;
	m_objs = m_redo.back().objs;
	m_redo.pop_back();
	m_sel = -1;
	if (baseChanged)
	{
		InvalidateCache();
		if (before != CSize(ImgW(), ImgH()))
			FitToWindow();
	}
	Changed();
}

void CImageEditorWnd::Rotate()
{
	TextBoxCommit();
	PushUndo();
	Gdiplus::Bitmap *flat = Flatten();
	flat->RotateFlip(Gdiplus::Rotate90FlipNone);
	m_base.reset(flat);
	m_objs.clear();
	m_sel = -1;
	InvalidateCache();
	FitToWindow();
	Changed();
}

void CImageEditorWnd::Crop(Gdiplus::RectF r)
{
	int iw = (int)ImgW(), ih = (int)ImgH();
	int x = EdMax(0, (int)r.X);
	int y = EdMax(0, (int)r.Y);
	int x2 = EdMin(iw, (int)(r.X + r.Width + 0.5f));
	int y2 = EdMin(ih, (int)(r.Y + r.Height + 0.5f));
	int w = x2 - x, h = y2 - y;
	if (w < 4 || h < 4)
		return;

	PushUndo();
	Gdiplus::Bitmap *n = new Gdiplus::Bitmap(w, h, PixelFormat32bppARGB);
	{
		Gdiplus::Graphics g(n);
		g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
		g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
		g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
		g.DrawImage(m_base.get(), Gdiplus::Rect(0, 0, w, h), x, y, w, h, Gdiplus::UnitPixel);
	}
	m_base.reset(n);
	for (size_t i = 0; i < m_objs.size(); i++)
		MoveObj(m_objs[i], (float)-x, (float)-y);
	m_sel = -1;
	m_tool = T_SELECT;
	InvalidateCache();
	FitToWindow();
	Changed();
}

static void EdAutoSave(Gdiplus::Bitmap *flat)
{
	if (!OrbiaCfg::GetL(_T("Orbia_ImgAutoSave"), 0) || flat == NULL)
		return;
	CString folder = OrbiaCfg::ImageFolder();
	::SHCreateDirectoryEx(NULL, folder, NULL);
	SYSTEMTIME st;
	::GetLocalTime(&st);
	CString path;
	path.Format(L"%s\\Orbia %04d-%02d-%02d %02d.%02d.%02d.png", (LPCTSTR)folder, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
	CLSID clsid;
	if (GetImageEncoderClsid(L"image/png", &clsid))
		flat->Save(path, &clsid, NULL);
}

void CImageEditorWnd::CopyNow()
{
	TextBoxCommit();
	Gdiplus::Bitmap *flat = Flatten();
	bool ok = CopyBitmapToClipboard(m_hWnd, flat);
	EdAutoSave(flat);
	delete flat;
	if (ok)
	{
		m_copiedSinceChange = true;
		Toast(L"Copiado para a área de transferência ✓");
	}
	else
	{
		Toast(L"Não foi possível copiar — tente de novo");
	}
}

void CImageEditorWnd::SaveAs()
{
	TextBoxCommit();
	CFileDialog dlg(FALSE, L"png", L"imagem-editada.png", OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST,
		L"Imagem PNG (*.png)|*.png|Imagem JPEG (*.jpg)|*.jpg;*.jpeg|Bitmap (*.bmp)|*.bmp||", this);
	if (dlg.DoModal() != IDOK)
		return;

	CString path = dlg.GetPathName();
	CString ext = dlg.GetFileExt();
	ext.MakeLower();
	const WCHAR *mime = L"image/png";
	if (ext == L"jpg" || ext == L"jpeg") mime = L"image/jpeg";
	else if (ext == L"bmp") mime = L"image/bmp";

	Gdiplus::Bitmap *flat = Flatten();
	CLSID clsid;
	bool ok = false;
	if (GetImageEncoderClsid(mime, &clsid))
	{
		if (wcscmp(mime, L"image/jpeg") == 0)
		{
			EncoderParameters ep;
			ULONG quality = 92;
			ep.Count = 1;
			ep.Parameter[0].Guid = EncoderQuality;
			ep.Parameter[0].Type = EncoderParameterValueTypeLong;
			ep.Parameter[0].NumberOfValues = 1;
			ep.Parameter[0].Value = &quality;
			ok = flat->Save(path, &clsid, &ep) == Gdiplus::Ok;
		}
		else
		{
			ok = flat->Save(path, &clsid, NULL) == Gdiplus::Ok;
		}
	}
	delete flat;
	Toast(ok ? L"Imagem salva ✓" : L"Não foi possível salvar a imagem");
}

void CImageEditorWnd::CloseEditor(bool copyIfModified)
{
	TextBoxCommit();
	if (copyIfModified && m_modified && !m_copiedSinceChange && OrbiaCfg::GetL(_T("Orbia_ImgAutoCopy"), 1))
	{
		Gdiplus::Bitmap *flat = Flatten();
		CopyBitmapToClipboard(m_hWnd, flat);
		EdAutoSave(flat);
		delete flat;
	}
	DestroyWindow();
}

void CImageEditorWnd::SetTool(int t)
{
	TextBoxCommit();
	m_tool = t;
	if (t != T_SELECT)
		m_sel = -1;
	Invalidate(FALSE);
}

void CImageEditorWnd::ChangeWidth(int delta)
{
	int step = m_width >= 20 ? 4 : (m_width >= 10 ? 2 : 1);
	m_width += delta * step;
	if (m_width < 1) m_width = 1;
	if (m_width > 60) m_width = 60;

	if (m_sel >= 0 && m_sel < (int)m_objs.size())
	{
		PushUndo();
		Obj &o = m_objs[m_sel];
		if (o.tool == T_TEXT)
			o.width = EdMaxF(6.0f, o.width + delta * 4.0f);
		else
			o.width = (float)m_width;
		Changed();
	}
	Invalidate(FALSE);
}

void CImageEditorWnd::ApplyColorToSelection()
{
	if (m_sel >= 0 && m_sel < (int)m_objs.size())
	{
		PushUndo();
		m_objs[m_sel].color = m_color.GetValue();
		Changed();
	}
	if (m_textBox.m_hWnd)
		m_textBox.Invalidate();
}

void CImageEditorWnd::DeleteSelection()
{
	if (m_sel >= 0 && m_sel < (int)m_objs.size())
	{
		PushUndo();
		m_objs.erase(m_objs.begin() + m_sel);
		m_sel = -1;
		Changed();
	}
}

void CImageEditorWnd::ClickButton(const Btn &b)
{
	switch (b.kind)
	{
	case K_TOOL: SetTool(b.value); break;
	case K_COLOR:
		m_color = Gdiplus::Color((Gdiplus::ARGB)g_palette[b.value]);
		ApplyColorToSelection();
		Invalidate(FALSE);
		break;
	case K_CUSTOMCOLOR:
	{
		CColorDialog dlg(RGB(m_color.GetR(), m_color.GetG(), m_color.GetB()), CC_FULLOPEN, this);
		if (dlg.DoModal() == IDOK)
		{
			COLORREF c = dlg.GetColor();
			m_color = Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c));
			ApplyColorToSelection();
		}
		Invalidate(FALSE);
		break;
	}
	case K_THINNER: ChangeWidth(-1); break;
	case K_THICKER: ChangeWidth(+1); break;
	case K_FILL:
		m_fill = !m_fill;
		if (m_sel >= 0 && m_sel < (int)m_objs.size() && (m_objs[m_sel].tool == T_RECT || m_objs[m_sel].tool == T_ELLIPSE))
		{
			PushUndo();
			m_objs[m_sel].fill = m_fill;
			Changed();
		}
		Invalidate(FALSE);
		break;
	case K_DELETE: DeleteSelection(); break;
	case K_UNDO: Undo(); break;
	case K_REDO: Redo(); break;
	case K_ROTATE: Rotate(); break;
	case K_SAVE: SaveAs(); break;
	case K_FIT: FitToWindow(); break;
	case K_DISCARD: DestroyWindow(); break;      // window is gone after this
	case K_COPY:
	{
		TextBoxCommit();
		Gdiplus::Bitmap *flat = Flatten();
		CopyBitmapToClipboard(m_hWnd, flat);
		EdAutoSave(flat);
		delete flat;
		DestroyWindow();                         // window is gone after this
		break;
	}
	}
}

////////////////////////////////////////////////////////////////////////////////
// Text

void CImageEditorWnd::BeginText(CPoint client, int editIndex)
{
	TextBoxCommit();

	m_textEditIndex = editIndex;
	float fontPx = TextPixelSize();
	CString initial;
	if (editIndex >= 0 && editIndex < (int)m_objs.size())
	{
		const Obj &o = m_objs[editIndex];
		fontPx = o.width;
		initial = o.text;
		m_textPos = o.pts[0];
		m_color = Gdiplus::Color((Gdiplus::ARGB)o.color);
		Gdiplus::PointF s = ImageToScreenF(o.pts[0]);
		client = CPoint((int)s.X, (int)s.Y);
	}
	else
	{
		m_textPos = ScreenToImage(client);
	}

	float px = (float)(fontPx * m_zoom);
	if (px < 8) px = 8;

	m_textFont.DeleteObject();
	LOGFONT lf;
	memset(&lf, 0, sizeof(lf));
	lf.lfHeight = -(int)px;
	lf.lfWeight = FW_BOLD;
	lf.lfQuality = CLEARTYPE_QUALITY;
	wcscpy_s(lf.lfFaceName, EdFontName().Left(31));
	m_textFont.CreateFontIndirect(&lf);

	CRect canvas = CanvasRect();
	int w = EdMax(S(280), (int)(px * 14));
	int h = (int)(px * 1.45f) * 3 + S(6);
	CRect r(client.x, client.y, client.x + w, client.y + h);
	if (r.right > canvas.right) r.right = canvas.right;

	m_textBox.Create(WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN, r, this, 1001);
	m_textBox.m_pEditor = this;
	m_textBox.SetFont(&m_textFont);
	m_textBox.SetMargins(0, 0);
	if (!initial.IsEmpty())
	{
		m_textBox.SetWindowText(initial);
		m_textBox.SetSel(0, -1);
	}
	m_textBox.SetFocus();
	Invalidate(FALSE);
}

void CImageEditorWnd::TextBoxCommit()
{
	if (m_textBox.m_hWnd == NULL)
		return;

	CString t;
	m_textBox.GetWindowText(t);
	m_textBox.DestroyWindow();
	SetFocus();

	int editIndex = m_textEditIndex;
	m_textEditIndex = -1;

	CString trimmed = t;
	trimmed.Trim();

	if (editIndex >= 0 && editIndex < (int)m_objs.size())
	{
		if (trimmed.IsEmpty())
		{
			PushUndo();
			m_objs.erase(m_objs.begin() + editIndex);
			m_sel = -1;
		}
		else if (t != m_objs[editIndex].text || m_objs[editIndex].color != m_color.GetValue())
		{
			PushUndo();
			m_objs[editIndex].text = t;
			m_objs[editIndex].color = m_color.GetValue();
			m_sel = editIndex;
		}
		Changed();
		return;
	}

	if (trimmed.IsEmpty())
	{
		Invalidate(FALSE);
		return;
	}

	Obj o;
	o.tool = T_TEXT;
	o.color = m_color.GetValue();
	o.width = TextPixelSize();
	o.fill = false;
	o.pts.push_back(m_textPos);
	o.text = t;
	PushUndo();
	m_objs.push_back(o);
	m_sel = (int)m_objs.size() - 1;
	Changed();
}

void CImageEditorWnd::TextBoxCancel()
{
	if (m_textBox.m_hWnd)
	{
		m_textBox.DestroyWindow();
		m_textEditIndex = -1;
		SetFocus();
		Invalidate(FALSE);
	}
}

LRESULT CImageEditorWnd::OnTextCommitMsg(WPARAM wParam, LPARAM lParam)
{
	if (wParam)
		TextBoxCommit();
	else
		TextBoxCancel();
	return 0;
}

HBRUSH CImageEditorWnd::OnCtlColor(CDC *pDC, CWnd *pWnd, UINT nCtlColor)
{
	if (pWnd && m_textBox.m_hWnd && pWnd->m_hWnd == m_textBox.m_hWnd)
	{
		int lum = (m_color.GetR() * 299 + m_color.GetG() * 587 + m_color.GetB() * 114) / 1000;
		COLORREF bk = lum > 160 ? RGB(40, 40, 44) : RGB(255, 255, 255);
		pDC->SetTextColor(RGB(m_color.GetR(), m_color.GetG(), m_color.GetB()));
		pDC->SetBkColor(bk);
		m_textBkBrush.DeleteObject();
		m_textBkBrush.CreateSolidBrush(bk);
		return (HBRUSH)m_textBkBrush.GetSafeHandle();
	}
	return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

////////////////////////////////////////////////////////////////////////////////
// Painting

void CImageEditorWnd::DrawButton(Gdiplus::Graphics &g, const Btn &b, int index)
{
	bool hover = index == m_hoverBtn;
	bool pressed = index == m_pressedBtn;
	Gdiplus::RectF r((Gdiplus::REAL)b.rc.left, (Gdiplus::REAL)b.rc.top, (Gdiplus::REAL)b.rc.Width(), (Gdiplus::REAL)b.rc.Height());

	if (b.kind == K_COLOR || b.kind == K_CUSTOMCOLOR)
	{
		Gdiplus::Color c = b.kind == K_COLOR ? Gdiplus::Color((Gdiplus::ARGB)g_palette[b.value]) : Gdiplus::Color(255, 60, 62, 68);
		bool selected = b.kind == K_COLOR && c.GetValue() == m_color.GetValue();
		if (b.kind == K_CUSTOMCOLOR)
		{
			bool isCustom = true;
			for (int i = 0; i < g_paletteCount; i++)
				if (g_palette[i] == m_color.GetValue()) isCustom = false;
			if (isCustom)
			{
				c = m_color;
				selected = true;
			}
		}
		Gdiplus::SolidBrush br(c);
		Gdiplus::RectF inner = r;
		inner.Inflate(-(Gdiplus::REAL)S(3), -(Gdiplus::REAL)S(3));
		g.FillEllipse(&br, inner);
		Gdiplus::Pen ring(Gdiplus::Color(255, 90, 90, 96), 1.0f);
		g.DrawEllipse(&ring, inner);
		if (selected || hover)
		{
			Gdiplus::Pen sel(selected ? Gdiplus::Color(255, 255, 255, 255) : Gdiplus::Color(255, 150, 150, 155), (Gdiplus::REAL)S(2));
			Gdiplus::RectF outer = r;
			outer.Inflate(-1.0f, -1.0f);
			g.DrawEllipse(&sel, outer);
		}
		if (b.kind == K_CUSTOMCOLOR)
		{
			Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)S(15), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
			int lum = (c.GetR() * 299 + c.GetG() * 587 + c.GetB() * 114) / 1000;
			Gdiplus::SolidBrush t(lum > 150 ? Gdiplus::Color(255, 0, 0, 0) : Gdiplus::Color(255, 255, 255, 255));
			Gdiplus::StringFormat sf;
			sf.SetAlignment(Gdiplus::StringAlignmentCenter);
			sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
			g.DrawString(L"+", -1, &f, r, &sf, &t);
		}
		return;
	}

	bool selFill = m_sel >= 0 && m_sel < (int)m_objs.size() && m_objs[m_sel].fill;
	bool active = (b.kind == K_TOOL && b.value == m_tool) || (b.kind == K_FILL && (m_sel >= 0 ? selFill : m_fill));
	Gdiplus::Color bg(255, 47, 49, 54);
	Gdiplus::Color fg(255, 232, 232, 235);
	if (b.kind == K_COPY)
	{
		bg = hover ? Gdiplus::Color(255, 34, 197, 94) : Gdiplus::Color(255, 22, 163, 74);
		fg = Gdiplus::Color(255, 255, 255, 255);
	}
	else if (active)
	{
		bg = Gdiplus::Color(255, 124, 58, 237);
		fg = Gdiplus::Color(255, 255, 255, 255);
	}
	else if (hover)
	{
		bg = Gdiplus::Color(255, 62, 65, 72);
	}
	if (pressed)
		bg = Gdiplus::Color(255, (BYTE)EdMax(0, bg.GetR() - 20), (BYTE)EdMax(0, bg.GetG() - 20), (BYTE)EdMax(0, bg.GetB() - 20));

	bool disabled = (b.kind == K_UNDO && m_undo.empty()) || (b.kind == K_REDO && m_redo.empty()) || (b.kind == K_DELETE && m_sel < 0);
	if (disabled)
		fg = Gdiplus::Color(255, 110, 110, 115);

	Gdiplus::GraphicsPath path;
	AddRoundRect(path, r, (Gdiplus::REAL)S(6));
	Gdiplus::SolidBrush br(bg);
	g.FillPath(&br, &path);

	Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)S(b.kind == K_THINNER || b.kind == K_THICKER ? 17 : 13),
		b.kind == K_COPY ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
	Gdiplus::SolidBrush t(fg);
	Gdiplus::StringFormat sf;
	sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
	sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

	if (b.kind == K_TOOL || b.kind == K_DELETE)
	{
		Gdiplus::RectF lr = r;
		lr.X += S(10);
		lr.Width -= S(20);
		g.DrawString(b.label, -1, &f, lr, &sf, &t);
		Gdiplus::StringFormat kf;
		kf.SetAlignment(Gdiplus::StringAlignmentFar);
		kf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
		Gdiplus::SolidBrush kb(active ? Gdiplus::Color(200, 255, 255, 255) : Gdiplus::Color(255, 130, 130, 136));
		Gdiplus::Font kfont(L"Segoe UI", (Gdiplus::REAL)S(11), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
		g.DrawString(b.key, -1, &kfont, lr, &kf, &kb);
	}
	else
	{
		sf.SetAlignment(Gdiplus::StringAlignmentCenter);
		g.DrawString(b.label, -1, &f, r, &sf, &t);
	}
}

BOOL CImageEditorWnd::OnEraseBkgnd(CDC *pDC)
{
	return TRUE;
}

void CImageEditorWnd::OnPaint()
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
	CBitmap *oldBmp = mem.SelectObject(&bmp);

	CRect canvas = CanvasRect();
	mem.FillSolidRect(client, RGB(30, 31, 34));
	mem.FillSolidRect(canvas, RGB(43, 45, 49));

	UINT iw = ImgW(), ih = ImgH();
	int ox = canvas.left + (int)floor(m_offX + 0.5);
	int oy = canvas.top + (int)floor(m_offY + 0.5);

	if (m_zoom <= 1.0)
	{
		if (m_cache == NULL || m_cacheZoom != m_zoom)
			BuildCache();
		if (m_cache)
		{
			CDC cdc;
			cdc.CreateCompatibleDC(&dc);
			HGDIOBJ o = ::SelectObject(cdc.m_hDC, m_cache);
			mem.IntersectClipRect(canvas);
			mem.BitBlt(ox, oy, m_cacheSize.cx, m_cacheSize.cy, &cdc, 0, 0, SRCCOPY);
			mem.SelectClipRgn(NULL);
			::SelectObject(cdc.m_hDC, o);
		}
	}

	{
		Gdiplus::Graphics g(mem.m_hDC);
		Gdiplus::Rect clip(canvas.left, canvas.top, canvas.Width(), canvas.Height());

		if (m_zoom > 1.0)
		{
			g.SetClip(clip);
			Gdiplus::TextureBrush *checker = MakeCheckerBrush(S(8));
			Gdiplus::RectF imgRect((Gdiplus::REAL)(canvas.left + m_offX), (Gdiplus::REAL)(canvas.top + m_offY), (Gdiplus::REAL)(iw * m_zoom), (Gdiplus::REAL)(ih * m_zoom));
			g.FillRectangle(checker, imgRect);
			delete checker;

			Gdiplus::PointF a = ScreenToImage(canvas.TopLeft());
			Gdiplus::PointF b = ScreenToImage(canvas.BottomRight());
			int sx = EdMax(0, (int)floor(a.X)), sy = EdMax(0, (int)floor(a.Y));
			int ex = EdMin((int)iw, (int)ceil(b.X) + 1), ey = EdMin((int)ih, (int)ceil(b.Y) + 1);
			if (ex > sx && ey > sy)
			{
				g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
				g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
				Gdiplus::RectF dst((Gdiplus::REAL)(canvas.left + m_offX + sx * m_zoom), (Gdiplus::REAL)(canvas.top + m_offY + sy * m_zoom),
					(Gdiplus::REAL)((ex - sx) * m_zoom), (Gdiplus::REAL)((ey - sy) * m_zoom));
				g.DrawImage(m_base.get(), dst, (Gdiplus::REAL)sx, (Gdiplus::REAL)sy, (Gdiplus::REAL)(ex - sx), (Gdiplus::REAL)(ey - sy), Gdiplus::UnitPixel);
			}
			g.ResetClip();
			g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeDefault);
			g.SetInterpolationMode(Gdiplus::InterpolationModeDefault);
		}

		// objects (in image coordinates)
		{
			Gdiplus::GraphicsState st = g.Save();
			g.SetClip(clip);
			g.TranslateTransform((Gdiplus::REAL)(canvas.left + m_offX), (Gdiplus::REAL)(canvas.top + m_offY));
			g.ScaleTransform((Gdiplus::REAL)m_zoom, (Gdiplus::REAL)m_zoom);
			Gdiplus::Rect imgClip(0, 0, iw, ih);
			g.SetClip(imgClip, Gdiplus::CombineModeIntersect);
			for (size_t i = 0; i < m_objs.size(); i++)
			{
				if ((int)i == m_textEditIndex)
					continue;
				DrawObj(g, m_objs[i], false);
			}
			if (m_drag == D_DRAW)
				DrawObj(g, m_cur, true);
			g.Restore(st);
		}

		g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

		// selection box and handles (screen coordinates)
		if (m_sel >= 0 && m_sel < (int)m_objs.size() && m_sel != m_textEditIndex)
		{
			const Obj &o = m_objs[m_sel];
			Gdiplus::Pen dash(Gdiplus::Color(255, 167, 139, 250), 1.5f);
			dash.SetDashStyle(Gdiplus::DashStyleDash);
			if (!(o.tool == T_LINE || o.tool == T_ARROW))
			{
				Gdiplus::RectF b = ObjBounds(o);
				Gdiplus::PointF p1 = ImageToScreenF(Gdiplus::PointF(b.X, b.Y));
				Gdiplus::PointF p2 = ImageToScreenF(Gdiplus::PointF(b.X + b.Width, b.Y + b.Height));
				g.DrawRectangle(&dash, p1.X, p1.Y, p2.X - p1.X, p2.Y - p1.Y);
			}
			std::vector<Gdiplus::PointF> hs;
			GetHandles(o, hs);
			float hsz = (float)S(5);
			Gdiplus::SolidBrush white(Gdiplus::Color(255, 255, 255, 255));
			Gdiplus::Pen ring(Gdiplus::Color(255, 124, 58, 237), 2.0f);
			for (size_t i = 0; i < hs.size(); i++)
			{
				Gdiplus::PointF s = ImageToScreenF(hs[i]);
				g.FillRectangle(&white, s.X - hsz, s.Y - hsz, hsz * 2, hsz * 2);
				g.DrawRectangle(&ring, s.X - hsz, s.Y - hsz, hsz * 2, hsz * 2);
			}
		}

		g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

		Gdiplus::SolidBrush bar(Gdiplus::Color(255, 32, 33, 36));
		g.FillRectangle(&bar, 0, 0, client.Width(), canvas.top);
		g.FillRectangle(&bar, 0, canvas.top, canvas.left, client.Height() - canvas.top);
		Gdiplus::SolidBrush status(Gdiplus::Color(255, 24, 24, 27));
		g.FillRectangle(&status, canvas.left, canvas.bottom, client.Width() - canvas.left, client.Height() - canvas.bottom);
		Gdiplus::Pen line(Gdiplus::Color(255, 52, 54, 60), 1.0f);
		g.DrawLine(&line, 0, canvas.top - 1, client.Width(), canvas.top - 1);
		g.DrawLine(&line, canvas.left - 1, canvas.top, canvas.left - 1, client.Height());

		{
			Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)S(15), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
			Gdiplus::SolidBrush t(Gdiplus::Color(255, 232, 232, 235));
			Gdiplus::StringFormat sf;
			sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
			g.DrawString(L"Orbia Editor", -1, &f, Gdiplus::RectF((Gdiplus::REAL)S(14), 0, (Gdiplus::REAL)(canvas.left - S(14)), (Gdiplus::REAL)canvas.top), &sf, &t);
		}

		for (size_t i = 0; i < m_buttons.size(); i++)
			DrawButton(g, m_buttons[i], (int)i);

		for (size_t i = 0; i < m_buttons.size(); i++)
		{
			if (m_buttons[i].kind == K_THINNER)
			{
				CRect wr(m_buttons[i].rc.right, m_buttons[i].rc.top, m_buttons[i].rc.right + S(64), m_buttons[i].rc.bottom);
				CString txt;
				if (m_sel >= 0 && m_sel < (int)m_objs.size())
					txt.Format(L"%d px", (int)m_objs[m_sel].width);
				else if (m_tool == T_TEXT)
					txt.Format(L"%d px", (int)TextPixelSize());
				else
					txt.Format(L"%d px", m_width);
				Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)S(13), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
				Gdiplus::SolidBrush t(Gdiplus::Color(255, 232, 232, 235));
				Gdiplus::StringFormat sf;
				sf.SetAlignment(Gdiplus::StringAlignmentCenter);
				sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
				float d = (float)EdMin(m_width, 18) * 0.8f + 2;
				Gdiplus::SolidBrush dot(m_color);
				g.FillEllipse(&dot, (Gdiplus::REAL)(wr.left + S(6)), (Gdiplus::REAL)(wr.CenterPoint().y - d / 2), d, d);
				Gdiplus::RectF tr((Gdiplus::REAL)(wr.left + S(14)), (Gdiplus::REAL)wr.top, (Gdiplus::REAL)(wr.Width() - S(14)), (Gdiplus::REAL)wr.Height());
				g.DrawString(txt, -1, &f, tr, &sf, &t);
				break;
			}
		}

		{
			CString s;
			s.Format(L"%u × %u px   ·   Zoom %d%%   ·   Enter: copiar e fechar   ·   Esc: fechar (copia se editou)   ·   Ctrl+Z: desfazer   ·   Delete: apagar   ·   Ctrl+roda: zoom",
				iw, ih, (int)(m_zoom * 100 + 0.5));
			Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)S(12), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
			Gdiplus::SolidBrush t(Gdiplus::Color(255, 150, 150, 156));
			Gdiplus::StringFormat sf;
			sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
			sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
			sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
			g.DrawString(s, -1, &f, Gdiplus::RectF((Gdiplus::REAL)(canvas.left + S(10)), (Gdiplus::REAL)canvas.bottom, (Gdiplus::REAL)(canvas.Width() - S(20)), (Gdiplus::REAL)(client.bottom - canvas.bottom)), &sf, &t);

			CString hint;
			if (m_sel >= 0)
				hint = L"Arraste para mover. Puxe os quadradinhos para mudar o tamanho. Shift mantém a proporção. Duplo clique no texto para editar.";
			else
			{
				switch (m_tool)
				{
				case T_SELECT: hint = L"Clique num elemento para selecionar, mover ou redimensionar."; break;
				case T_TEXT: hint = L"Clique na imagem e digite. Enter confirma, Shift+Enter pula linha."; break;
				case T_CROP: hint = L"Arraste para escolher a área que vai ficar."; break;
				case T_BLUR: hint = L"Arraste sobre o que quer esconder."; break;
				case T_LINE: case T_ARROW: hint = L"Segure Shift para linha reta."; break;
				case T_RECT: case T_ELLIPSE: hint = L"Segure Shift para forma perfeita."; break;
				default: break;
				}
			}
			if (!hint.IsEmpty())
			{
				Gdiplus::Font hf(L"Segoe UI", (Gdiplus::REAL)S(12), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
				Gdiplus::StringFormat hsf;
				hsf.SetAlignment(Gdiplus::StringAlignmentCenter);
				hsf.SetLineAlignment(Gdiplus::StringAlignmentNear);
				Gdiplus::SolidBrush ht(Gdiplus::Color(255, 160, 160, 166));
				Gdiplus::RectF hr((Gdiplus::REAL)S(8), (Gdiplus::REAL)(client.bottom - S(110)), (Gdiplus::REAL)(canvas.left - S(16)), (Gdiplus::REAL)S(104));
				g.DrawString(hint, -1, &hf, hr, &hsf, &ht);
			}
		}

		if (!m_toast.IsEmpty())
		{
			Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)S(14), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
			Gdiplus::RectF m;
			g.MeasureString(m_toast, -1, &f, Gdiplus::PointF(0, 0), &m);
			Gdiplus::RectF box((Gdiplus::REAL)(canvas.CenterPoint().x - m.Width / 2 - S(18)), (Gdiplus::REAL)(canvas.top + S(16)), m.Width + S(36), (Gdiplus::REAL)S(38));
			Gdiplus::GraphicsPath p;
			AddRoundRect(p, box, (Gdiplus::REAL)S(10));
			Gdiplus::SolidBrush bb(Gdiplus::Color(235, 22, 163, 74));
			g.FillPath(&bb, &p);
			Gdiplus::SolidBrush tb(Gdiplus::Color(255, 255, 255, 255));
			Gdiplus::StringFormat sf;
			sf.SetAlignment(Gdiplus::StringAlignmentCenter);
			sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
			g.DrawString(m_toast, -1, &f, box, &sf, &tb);
		}
	}

	dc.BitBlt(0, 0, client.Width(), client.Height(), &mem, 0, 0, SRCCOPY);
	mem.SelectObject(oldBmp);
}

void CImageEditorWnd::OnSize(UINT nType, int cx, int cy)
{
	CWnd::OnSize(nType, cx, cy);
	Layout();
	if (m_fitMode)
		FitToWindow();
	Invalidate(FALSE);
}

////////////////////////////////////////////////////////////////////////////////
// Mouse

void CImageEditorWnd::OnLButtonDown(UINT nFlags, CPoint point)
{
	SetFocus();

	for (size_t i = 0; i < m_buttons.size(); i++)
	{
		if (m_buttons[i].rc.PtInRect(point))
		{
			m_pressedBtn = (int)i;
			SetCapture();
			Invalidate(FALSE);
			return;
		}
	}

	CRect canvas = CanvasRect();
	if (!canvas.PtInRect(point))
		return;

	if (m_textBox.m_hWnd)
	{
		TextBoxCommit();
		if (m_tool == T_TEXT)
			return;
	}

	Gdiplus::PointF ip = ScreenToImage(point);
	float tol = (float)(S(6) / m_zoom);
	m_dragStartClient = point;
	m_dragStartImg = ip;
	m_dragMoved = false;

	// work on the selected element
	if (m_sel >= 0 && m_sel < (int)m_objs.size())
	{
		int h = HitTestHandle(point);
		if (h >= 0)
		{
			m_preDrag.base = m_base;
			m_preDrag.objs = m_objs;
			m_origObj = m_objs[m_sel];
			m_handle = h;
			m_drag = D_RESIZE;
			SetCapture();
			return;
		}
		if (HitObj(m_objs[m_sel], ip, tol))
		{
			m_preDrag.base = m_base;
			m_preDrag.objs = m_objs;
			m_origObj = m_objs[m_sel];
			m_drag = D_MOVE;
			SetCapture();
			return;
		}
	}

	// select another element
	int hit = HitTestObjects(ip);
	if (m_tool == T_SELECT || (hit >= 0 && (nFlags & MK_CONTROL)))
	{
		m_sel = hit;
		if (hit >= 0)
		{
			m_preDrag.base = m_base;
			m_preDrag.objs = m_objs;
			m_origObj = m_objs[hit];
			m_drag = D_MOVE;
			SetCapture();
		}
		Invalidate(FALSE);
		return;
	}

	m_sel = -1;

	if (m_tool == T_TEXT)
	{
		BeginText(point, -1);
		return;
	}

	m_cur = Obj();
	m_cur.tool = m_tool;
	m_cur.color = m_color.GetValue();
	m_cur.width = (float)m_width;
	m_cur.fill = m_fill;
	m_cur.pts.push_back(ip);
	m_drag = D_DRAW;
	SetCapture();
	Invalidate(FALSE);
}

void CImageEditorWnd::OnLButtonDblClk(UINT nFlags, CPoint point)
{
	if (!CanvasRect().PtInRect(point))
	{
		OnLButtonDown(nFlags, point);
		return;
	}

	Gdiplus::PointF ip = ScreenToImage(point);
	int hit = HitTestObjects(ip);
	if (hit >= 0 && m_objs[hit].tool == T_TEXT)
	{
		m_sel = hit;
		BeginText(point, hit);
		return;
	}
	if (hit >= 0)
	{
		m_sel = hit;
		m_tool = T_SELECT;
		Invalidate(FALSE);
		return;
	}
	OnLButtonDown(nFlags, point);
}

void CImageEditorWnd::OnLButtonUp(UINT nFlags, CPoint point)
{
	if (m_pressedBtn >= 0)
	{
		int idx = m_pressedBtn;
		m_pressedBtn = -1;
		ReleaseCapture();
		if (idx < (int)m_buttons.size() && m_buttons[idx].rc.PtInRect(point))
		{
			Btn b = m_buttons[idx];
			ClickButton(b);   // may destroy the window
			return;
		}
		Invalidate(FALSE);
		return;
	}

	DragMode mode = m_drag;
	m_drag = D_NONE;
	if (mode != D_NONE && mode != D_PAN)
		ReleaseCapture();

	if (mode == D_MOVE || mode == D_RESIZE)
	{
		if (m_dragMoved)
		{
			m_undo.push_back(m_preDrag);
			m_redo.clear();
			Changed();
		}
		m_preDrag = State();
		Invalidate(FALSE);
		return;
	}

	if (mode == D_DRAW)
	{
		Obj o = m_cur;
		m_cur = Obj();
		if (o.tool == T_CROP)
		{
			if (o.pts.size() >= 2)
				Crop(NormRect(o.pts[0], o.pts[1]));
			Invalidate(FALSE);
			return;
		}

		bool valid = true;
		if (o.tool == T_LINE || o.tool == T_ARROW)
		{
			valid = o.pts.size() >= 2 && DistToSegment(o.pts[0], o.pts[1], o.pts[1]) * m_zoom > 3;
		}
		else if (o.tool == T_RECT || o.tool == T_ELLIPSE || o.tool == T_BLUR)
		{
			if (o.pts.size() < 2)
				valid = false;
			else
			{
				Gdiplus::RectF r = NormRect(o.pts[0], o.pts[1]);
				valid = r.Width * m_zoom > 3 && r.Height * m_zoom > 3;
			}
		}

		if (valid)
		{
			PushUndo();
			m_objs.push_back(o);
			m_sel = (int)m_objs.size() - 1;
			Changed();
		}
		Invalidate(FALSE);
	}
}

void CImageEditorWnd::OnMouseMove(UINT nFlags, CPoint point)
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

	bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;

	if (m_drag == D_PAN)
	{
		m_offX = m_panOffX + (point.x - m_dragStartClient.x);
		m_offY = m_panOffY + (point.y - m_dragStartClient.y);
		m_fitMode = false;
		Invalidate(FALSE);
		return;
	}

	if (m_drag == D_MOVE || m_drag == D_RESIZE)
	{
		if (abs(point.x - m_dragStartClient.x) + abs(point.y - m_dragStartClient.y) >= 2)
			m_dragMoved = true;
		if (!m_dragMoved || m_sel < 0 || m_sel >= (int)m_objs.size())
			return;

		Gdiplus::PointF ip = ScreenToImage(point);
		if (m_drag == D_MOVE)
		{
			float dx = ip.X - m_dragStartImg.X, dy = ip.Y - m_dragStartImg.Y;
			if (shift)
			{
				if (fabs(dx) > fabs(dy)) dy = 0; else dx = 0;
			}
			Obj o = m_origObj;
			MoveObj(o, dx, dy);
			m_objs[m_sel] = o;
		}
		else
		{
			ResizeObj(m_objs[m_sel], m_origObj, m_handle, ip, shift);
		}
		Invalidate(FALSE);
		return;
	}

	if (m_drag == D_DRAW)
	{
		Gdiplus::PointF p = ScreenToImage(point);
		if (m_cur.tool == T_PEN || m_cur.tool == T_MARKER)
		{
			Gdiplus::PointF last = m_cur.pts.back();
			float dx = p.X - last.X, dy = p.Y - last.Y;
			float minDist = (float)(0.75 / m_zoom);
			if (dx * dx + dy * dy >= minDist * minDist)
				m_cur.pts.push_back(p);
		}
		else
		{
			if (shift)
				p = Constrain(m_cur.pts[0], p, m_cur.tool);
			if (m_cur.pts.size() < 2)
				m_cur.pts.push_back(p);
			else
				m_cur.pts[1] = p;
		}
		InvalidateRect(CanvasRect(), FALSE);
		return;
	}

	int hover = -1;
	for (size_t i = 0; i < m_buttons.size(); i++)
	{
		if (m_buttons[i].rc.PtInRect(point))
		{
			hover = (int)i;
			break;
		}
	}
	if (hover != m_hoverBtn)
	{
		m_hoverBtn = hover;
		Invalidate(FALSE);
	}
}

LRESULT CImageEditorWnd::OnMouseLeave(WPARAM, LPARAM)
{
	m_trackingLeave = false;
	if (m_hoverBtn != -1)
	{
		m_hoverBtn = -1;
		Invalidate(FALSE);
	}
	return 0;
}

void CImageEditorWnd::OnMButtonDown(UINT nFlags, CPoint point)
{
	if (CanvasRect().PtInRect(point) && m_drag == D_NONE)
	{
		m_drag = D_PAN;
		m_dragStartClient = point;
		m_panOffX = m_offX;
		m_panOffY = m_offY;
		SetCapture();
	}
}

void CImageEditorWnd::OnMButtonUp(UINT nFlags, CPoint point)
{
	if (m_drag == D_PAN)
	{
		m_drag = D_NONE;
		ReleaseCapture();
	}
}

void CImageEditorWnd::OnRButtonDown(UINT nFlags, CPoint point)
{
	if (m_drag == D_DRAW)
	{
		m_drag = D_NONE;
		ReleaseCapture();
		m_cur = Obj();
		Invalidate(FALSE);
	}
}

void CImageEditorWnd::OnCaptureChanged(CWnd *pWnd)
{
	if (m_drag == D_PAN)
		m_drag = D_NONE;
	CWnd::OnCaptureChanged(pWnd);
}

BOOL CImageEditorWnd::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	CPoint client = pt;
	ScreenToClient(&client);
	CRect canvas = CanvasRect();
	if (!canvas.PtInRect(client))
		client = canvas.CenterPoint();

	if (nFlags & MK_CONTROL)
	{
		double factor = zDelta > 0 ? 1.15 : 1.0 / 1.15;
		SetZoom(m_zoom * factor, client);
		return TRUE;
	}

	double step = (double)zDelta / WHEEL_DELTA * S(80);
	if (nFlags & MK_SHIFT)
		m_offX += step;
	else
		m_offY += step;
	m_fitMode = false;
	Invalidate(FALSE);
	return TRUE;
}

void CImageEditorWnd::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
{
	bool ctrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
	bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;

	if (ctrl)
	{
		switch (nChar)
		{
		case 'Z': if (shift) Redo(); else Undo(); return;
		case 'Y': Redo(); return;
		case 'C': CopyNow(); return;
		case 'S': SaveAs(); return;
		case 'D':
			if (m_sel >= 0 && m_sel < (int)m_objs.size())
			{
				PushUndo();
				Obj o = m_objs[m_sel];
				MoveObj(o, 12, 12);
				m_objs.push_back(o);
				m_sel = (int)m_objs.size() - 1;
				Changed();
			}
			return;
		case '0': case VK_NUMPAD0: SetZoom(1.0, CanvasRect().CenterPoint()); return;
		case VK_OEM_PLUS: case VK_ADD: SetZoom(m_zoom * 1.25, CanvasRect().CenterPoint()); return;
		case VK_OEM_MINUS: case VK_SUBTRACT: SetZoom(m_zoom / 1.25, CanvasRect().CenterPoint()); return;
		}
	}
	else
	{
		switch (nChar)
		{
		case VK_RETURN:
		{
			Gdiplus::Bitmap *flat = Flatten();
			CopyBitmapToClipboard(m_hWnd, flat);
			EdAutoSave(flat);
			delete flat;
			DestroyWindow();     // window is gone after this
			return;
		}
		case VK_ESCAPE:
			if (m_drag == D_DRAW)
			{
				m_drag = D_NONE;
				ReleaseCapture();
				m_cur = Obj();
				Invalidate(FALSE);
				return;
			}
			if (m_sel >= 0)
			{
				m_sel = -1;
				Invalidate(FALSE);
				return;
			}
			CloseEditor(true);   // window is gone after this
			return;
		case VK_DELETE:
		case VK_BACK:
			DeleteSelection();
			return;
		case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
			if (m_sel >= 0 && m_sel < (int)m_objs.size())
			{
				float d = shift ? 10.0f : 1.0f;
				PushUndo();
				MoveObj(m_objs[m_sel], nChar == VK_LEFT ? -d : (nChar == VK_RIGHT ? d : 0), nChar == VK_UP ? -d : (nChar == VK_DOWN ? d : 0));
				Changed();
			}
			return;
		case 'V': SetTool(T_SELECT); return;
		case 'P': SetTool(T_PEN); return;
		case 'M': SetTool(T_MARKER); return;
		case 'L': SetTool(T_LINE); return;
		case 'A': SetTool(T_ARROW); return;
		case 'R': SetTool(T_RECT); return;
		case 'E': SetTool(T_ELLIPSE); return;
		case 'T': SetTool(T_TEXT); return;
		case 'B': SetTool(T_BLUR); return;
		case 'C': SetTool(T_CROP); return;
		case 'F': FitToWindow(); return;
		case VK_OEM_PLUS: case VK_ADD: case VK_OEM_6: ChangeWidth(+1); return;
		case VK_OEM_MINUS: case VK_SUBTRACT: case VK_OEM_4: ChangeWidth(-1); return;
		}
	}

	CWnd::OnKeyDown(nChar, nRepCnt, nFlags);
}

BOOL CImageEditorWnd::OnSetCursor(CWnd *pWnd, UINT nHitTest, UINT message)
{
	if (nHitTest == HTCLIENT && pWnd == this)
	{
		CPoint pt;
		::GetCursorPos(&pt);
		ScreenToClient(&pt);
		LPCTSTR cur = IDC_ARROW;
		if (m_drag == D_PAN || m_drag == D_MOVE)
			cur = IDC_SIZEALL;
		else if (CanvasRect().PtInRect(pt))
		{
			int h = HitTestHandle(pt);
			Gdiplus::PointF ip = ScreenToImage(pt);
			float tol = (float)(S(6) / m_zoom);
			if (h >= 10)
				cur = IDC_CROSS;
			else if (h == 0 || h == 4)
				cur = IDC_SIZENWSE;
			else if (h == 2 || h == 6)
				cur = IDC_SIZENESW;
			else if (h == 1 || h == 5)
				cur = IDC_SIZENS;
			else if (h == 3 || h == 7)
				cur = IDC_SIZEWE;
			else if (m_sel >= 0 && m_sel < (int)m_objs.size() && HitObj(m_objs[m_sel], ip, tol))
				cur = IDC_SIZEALL;
			else if (m_tool == T_SELECT)
				cur = HitTestObjects(ip) >= 0 ? IDC_HAND : IDC_ARROW;
			else
				cur = m_tool == T_TEXT ? IDC_IBEAM : IDC_CROSS;
		}
		else
		{
			for (size_t i = 0; i < m_buttons.size(); i++)
				if (m_buttons[i].rc.PtInRect(pt)) cur = IDC_HAND;
		}
		::SetCursor(::LoadCursor(NULL, cur));
		return TRUE;
	}
	return CWnd::OnSetCursor(pWnd, nHitTest, message);
}

void CImageEditorWnd::OnClose()
{
	CloseEditor(true);
}

void CImageEditorWnd::OnGetMinMaxInfo(MINMAXINFO *lpMMI)
{
	lpMMI->ptMinTrackSize.x = S(1100);
	lpMMI->ptMinTrackSize.y = S(620);
	CWnd::OnGetMinMaxInfo(lpMMI);
}

LRESULT CImageEditorWnd::OnDpiChangedMsg(WPARAM wParam, LPARAM lParam)
{
	RECT *r = (RECT *)lParam;
	if (r)
		SetWindowPos(NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
	Layout();
	InvalidateCache();
	if (m_fitMode)
		FitToWindow();
	Invalidate(FALSE);
	return 0;
}

void CImageEditorWnd::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == ED_TIMER_TOAST)
	{
		KillTimer(ED_TIMER_TOAST);
		m_toast.Empty();
		Invalidate(FALSE);
		return;
	}
	CWnd::OnTimer(nIDEvent);
}
