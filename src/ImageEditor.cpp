// Ditto+ : simple image editor. When it closes, the edited picture goes to the clipboard.

#include "stdafx.h"
#include "CP_Main.h"
#include "ImageEditor.h"
#include "HoverPreview.h"
#include "Options.h"
#include <dwmapi.h>

#pragma comment(lib, "dwmapi.lib")

#define WM_EDITOR_TEXT_DONE   (WM_APP + 101)
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#define ED_TIMER_TOAST 1

static int EdMin(int a, int b) { return a < b ? a : b; }
static int EdMax(int a, int b) { return a > b ? a : b; }
static double EdMinD(double a, double b) { return a < b ? a : b; }
static double EdMaxD(double a, double b) { return a > b ? a : b; }

static const DWORD g_palette[] = {
	0xFFEF4444, // red
	0xFFF97316, // orange
	0xFFFACC15, // yellow
	0xFF22C55E, // green
	0xFF06B6D4, // cyan
	0xFF3B82F6, // blue
	0xFFA855F7, // purple
	0xFFEC4899, // pink
	0xFF000000, // black
	0xFFFFFFFF  // white
};
static const int g_paletteCount = sizeof(g_palette) / sizeof(g_palette[0]);

static const WCHAR *g_toolNames[CImageEditorWnd::T_COUNT] = {
	L"Caneta", L"Marca-texto", L"Linha", L"Seta", L"Retângulo", L"Elipse", L"Texto", L"Borrar", L"Recortar"
};
static const WCHAR *g_toolKeys[CImageEditorWnd::T_COUNT] = {
	L"P", L"M", L"L", L"A", L"R", L"E", L"T", L"B", L"C"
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
	path.AddArc(r.X, r.Y, d, d, 180, 90);
	path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
	path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
	path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
	path.CloseFigure();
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
	if (!w->CreateEx(WS_EX_APPWINDOW, cls, L"Editor de imagem", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, rc, NULL, 0))
	{
		delete w;
		return false;
	}

	w->ShowWindow(SW_SHOW);
	w->FitToWindow();
	w->UpdateWindow();
	::SetForegroundWindow(w->m_hWnd);
	w->SetFocus();
	return true;
}

CImageEditorWnd::CImageEditorWnd(Gdiplus::Bitmap *bmp)
{
	m_img = bmp;
	m_tool = CGetSetOptions::GetProfileLong(_T("DittoPlus_EditorTool"), T_PEN);
	if (m_tool < 0 || m_tool >= T_COUNT || m_tool == T_CROP)
		m_tool = T_PEN;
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
	m_drawing = false;
	m_panning = false;
	m_panOffX = m_panOffY = 0;
	m_hoverBtn = -1;
	m_pressedBtn = -1;
	m_trackingLeave = false;
	m_cache = NULL;
	m_cacheSize = CSize(0, 0);
	m_cacheZoom = 0;
	m_toastUntil = 0;
	m_textBox.m_pEditor = this;
}

CImageEditorWnd::~CImageEditorWnd()
{
	InvalidateCache();
	delete m_img;
	for (size_t i = 0; i < m_undo.size(); i++) delete m_undo[i];
	for (size_t i = 0; i < m_redo.size(); i++) delete m_redo[i];
}

void CImageEditorWnd::PostNcDestroy()
{
	CGetSetOptions::SetProfileLong(_T("DittoPlus_EditorTool"), m_tool);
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
	t.Format(L"Editor de imagem — %s  (%u × %u)%s", (LPCTSTR)m_title, m_img->GetWidth(), m_img->GetHeight(), m_modified ? L"  •  editada" : L"");
	SetWindowText(t);
}

CRect CImageEditorWnd::CanvasRect()
{
	CRect rc;
	GetClientRect(rc);
	rc.top += S(52);
	rc.left += S(150);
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
	int left = S(150);

	// tools
	int y = top + S(10);
	for (int t = 0; t < T_COUNT; t++)
	{
		Btn b;
		b.rc = CRect(S(8), y, left - S(8), y + S(36));
		b.kind = K_TOOL;
		b.value = t;
		b.label = g_toolNames[t];
		b.key = g_toolKeys[t];
		m_buttons.push_back(b);
		y += S(40);
	}

	// colors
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

	// width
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

	// right side actions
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
		if (b.rc.left > x + S(8))   // only if it fits
			m_buttons.push_back(b);
		rx -= w + S(8);
		if (i == 2)
			rx -= S(10);
	}
}

void CImageEditorWnd::FitToWindow()
{
	CRect c = CanvasRect();
	if (c.Width() <= 0 || c.Height() <= 0 || m_img == NULL)
		return;

	double iw = m_img->GetWidth(), ih = m_img->GetHeight();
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

CPoint CImageEditorWnd::ImageToScreen(Gdiplus::PointF p)
{
	CRect c = CanvasRect();
	return CPoint((int)(c.left + m_offX + p.X * m_zoom), (int)(c.top + m_offY + p.Y * m_zoom));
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
	UINT iw = m_img->GetWidth(), ih = m_img->GetHeight();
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
		g.DrawImage(m_img, Gdiplus::Rect(0, 0, cw, ch), 0, 0, iw, ih, Gdiplus::UnitPixel);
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

void CImageEditorWnd::DrawOp(Gdiplus::Graphics &g, const Op &op, bool preview)
{
	if (op.pts.empty())
		return;

	float w = op.width;
	g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

	switch (op.tool)
	{
	case T_PEN:
	case T_MARKER:
	{
		Gdiplus::Color c = op.color;
		if (op.tool == T_MARKER)
		{
			c = Gdiplus::Color(110, op.color.GetR(), op.color.GetG(), op.color.GetB());
			w = w * 3 + 6;
		}
		if (op.pts.size() == 1)
		{
			Gdiplus::SolidBrush b(c);
			g.FillEllipse(&b, op.pts[0].X - w / 2, op.pts[0].Y - w / 2, w, w);
		}
		else
		{
			Gdiplus::Pen pen(c, w);
			pen.SetStartCap(Gdiplus::LineCapRound);
			pen.SetEndCap(Gdiplus::LineCapRound);
			pen.SetLineJoin(Gdiplus::LineJoinRound);
			g.DrawLines(&pen, &op.pts[0], (INT)op.pts.size());
		}
		break;
	}
	case T_LINE:
	case T_ARROW:
	{
		if (op.pts.size() < 2)
			break;
		Gdiplus::Pen pen(op.color, w);
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		if (op.tool == T_ARROW)
		{
			float k = w < 3 ? 5.0f : (w < 6 ? 3.5f : (w < 12 ? 2.8f : 2.2f));
			Gdiplus::AdjustableArrowCap cap(k, k, TRUE);
			pen.SetCustomEndCap(&cap);
			g.DrawLine(&pen, op.pts[0], op.pts[1]);
		}
		else
		{
			g.DrawLine(&pen, op.pts[0], op.pts[1]);
		}
		break;
	}
	case T_RECT:
	case T_ELLIPSE:
	{
		if (op.pts.size() < 2)
			break;
		Gdiplus::RectF r = NormRect(op.pts[0], op.pts[1]);
		if (op.fill)
		{
			Gdiplus::SolidBrush b(op.color);
			if (op.tool == T_RECT) g.FillRectangle(&b, r);
			else g.FillEllipse(&b, r);
		}
		else
		{
			Gdiplus::Pen pen(op.color, w);
			pen.SetLineJoin(Gdiplus::LineJoinMiter);
			if (op.tool == T_RECT) g.DrawRectangle(&pen, r);
			else g.DrawEllipse(&pen, r);
		}
		break;
	}
	case T_TEXT:
	{
		Gdiplus::Font font(L"Segoe UI", w, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
		Gdiplus::SolidBrush b(op.color);
		g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
		g.DrawString(op.text, -1, &font, op.pts[0], &b);
		break;
	}
	case T_BLUR:
	case T_CROP:
	{
		if (!preview || op.pts.size() < 2)
			break;
		Gdiplus::RectF r = NormRect(op.pts[0], op.pts[1]);
		float px = (float)(1.0 / m_zoom);
		if (op.tool == T_CROP)
		{
			Gdiplus::Region rgn(Gdiplus::RectF(0, 0, (Gdiplus::REAL)m_img->GetWidth(), (Gdiplus::REAL)m_img->GetHeight()));
			rgn.Exclude(r);
			Gdiplus::SolidBrush dim(Gdiplus::Color(150, 0, 0, 0));
			g.FillRegion(&dim, &rgn);
		}
		else
		{
			Gdiplus::SolidBrush tint(Gdiplus::Color(60, 255, 255, 255));
			g.FillRectangle(&tint, r);
		}
		Gdiplus::Pen black(Gdiplus::Color(255, 0, 0, 0), 2 * px);
		Gdiplus::Pen white(Gdiplus::Color(255, 255, 255, 255), px);
		white.SetDashStyle(Gdiplus::DashStyleDash);
		g.DrawRectangle(&black, r);
		g.DrawRectangle(&white, r);
		break;
	}
	}
}

void CImageEditorWnd::PushUndo()
{
	Gdiplus::Bitmap *copy = m_img->Clone(0, 0, (INT)m_img->GetWidth(), (INT)m_img->GetHeight(), PixelFormat32bppARGB);
	if (copy)
	{
		m_undo.push_back(copy);
		if (m_undo.size() > 40)
		{
			delete m_undo.front();
			m_undo.erase(m_undo.begin());
		}
	}
	for (size_t i = 0; i < m_redo.size(); i++) delete m_redo[i];
	m_redo.clear();
}

void CImageEditorWnd::Commit(Op &op)
{
	if (op.tool == T_CROP)
	{
		if (op.pts.size() >= 2)
			Crop(NormRect(op.pts[0], op.pts[1]));
		return;
	}

	if (op.tool == T_BLUR)
	{
		if (op.pts.size() < 2)
			return;
		Gdiplus::RectF r = NormRect(op.pts[0], op.pts[1]);
		if (r.Width < 2 || r.Height < 2)
			return;
		PushUndo();
		Pixelate(r, EdMax(6, (int)(op.width * 2.5)));
	}
	else
	{
		if ((op.tool == T_LINE || op.tool == T_ARROW || op.tool == T_RECT || op.tool == T_ELLIPSE) && op.pts.size() < 2)
			return;
		PushUndo();
		Gdiplus::Graphics g(m_img);
		DrawOp(g, op, false);
	}

	m_modified = true;
	m_copiedSinceChange = false;
	InvalidateCache();
	Invalidate(FALSE);
	UpdateTitle();
}

void CImageEditorWnd::Pixelate(Gdiplus::RectF r, int block)
{
	int iw = (int)m_img->GetWidth(), ih = (int)m_img->GetHeight();
	int x = EdMax(0, (int)r.X);
	int y = EdMax(0, (int)r.Y);
	int x2 = EdMin(iw, (int)(r.X + r.Width + 0.5f));
	int y2 = EdMin(ih, (int)(r.Y + r.Height + 0.5f));
	int w = x2 - x, h = y2 - y;
	if (w < 2 || h < 2)
		return;

	int sw = EdMax(1, w / block), sh = EdMax(1, h / block);
	Gdiplus::Bitmap small(sw, sh, PixelFormat32bppARGB);
	{
		Gdiplus::Graphics gs(&small);
		gs.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
		gs.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
		gs.DrawImage(m_img, Gdiplus::Rect(0, 0, sw, sh), x, y, w, h, Gdiplus::UnitPixel);
	}
	Gdiplus::Graphics g(m_img);
	g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
	g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
	g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
	g.DrawImage(&small, Gdiplus::Rect(x, y, w, h), 0, 0, sw, sh, Gdiplus::UnitPixel);
}

void CImageEditorWnd::Crop(Gdiplus::RectF r)
{
	int iw = (int)m_img->GetWidth(), ih = (int)m_img->GetHeight();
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
		g.DrawImage(m_img, Gdiplus::Rect(0, 0, w, h), x, y, w, h, Gdiplus::UnitPixel);
	}
	delete m_img;
	m_img = n;
	m_modified = true;
	m_copiedSinceChange = false;
	SetTool(T_PEN);
	FitToWindow();
	UpdateTitle();
}

void CImageEditorWnd::Undo()
{
	TextBoxCancel();
	if (m_undo.empty())
		return;
	CSize before(m_img->GetWidth(), m_img->GetHeight());
	m_redo.push_back(m_img);
	m_img = m_undo.back();
	m_undo.pop_back();
	m_modified = true;
	m_copiedSinceChange = false;
	if (before != CSize(m_img->GetWidth(), m_img->GetHeight()))
		FitToWindow();
	InvalidateCache();
	Invalidate(FALSE);
	UpdateTitle();
}

void CImageEditorWnd::Redo()
{
	TextBoxCancel();
	if (m_redo.empty())
		return;
	CSize before(m_img->GetWidth(), m_img->GetHeight());
	m_undo.push_back(m_img);
	m_img = m_redo.back();
	m_redo.pop_back();
	m_modified = true;
	m_copiedSinceChange = false;
	if (before != CSize(m_img->GetWidth(), m_img->GetHeight()))
		FitToWindow();
	InvalidateCache();
	Invalidate(FALSE);
	UpdateTitle();
}

void CImageEditorWnd::Rotate()
{
	TextBoxCommit();
	PushUndo();
	m_img->RotateFlip(Gdiplus::Rotate90FlipNone);
	m_modified = true;
	m_copiedSinceChange = false;
	FitToWindow();
	UpdateTitle();
}

void CImageEditorWnd::CopyNow()
{
	TextBoxCommit();
	if (CopyBitmapToClipboard(m_hWnd, m_img))
	{
		m_copiedSinceChange = true;
		m_toast = L"Copiado para a área de transferência ✓";
	}
	else
	{
		m_toast = L"Não foi possível copiar — tente de novo";
	}
	SetTimer(ED_TIMER_TOAST, 1800, NULL);
	Invalidate(FALSE);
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
			ok = m_img->Save(path, &clsid, &ep) == Gdiplus::Ok;
		}
		else
		{
			ok = m_img->Save(path, &clsid, NULL) == Gdiplus::Ok;
		}
	}

	m_toast = ok ? L"Imagem salva ✓" : L"Não foi possível salvar a imagem";
	SetTimer(ED_TIMER_TOAST, 1800, NULL);
	Invalidate(FALSE);
}

void CImageEditorWnd::CloseEditor(bool copyIfModified)
{
	TextBoxCommit();
	if (copyIfModified && m_modified && !m_copiedSinceChange)
		CopyBitmapToClipboard(m_hWnd, m_img);
	DestroyWindow();
}

void CImageEditorWnd::SetTool(int t)
{
	TextBoxCommit();
	m_tool = t;
	Invalidate(FALSE);
}

void CImageEditorWnd::ChangeWidth(int delta)
{
	int step = m_width >= 20 ? 4 : (m_width >= 10 ? 2 : 1);
	m_width += delta * step;
	if (m_width < 1) m_width = 1;
	if (m_width > 60) m_width = 60;
	Invalidate(FALSE);
}

void CImageEditorWnd::ClickButton(const Btn &b)
{
	switch (b.kind)
	{
	case K_TOOL: SetTool(b.value); break;
	case K_COLOR:
		m_color = Gdiplus::Color((Gdiplus::ARGB)g_palette[b.value]);
		if (m_textBox.m_hWnd) m_textBox.Invalidate();
		Invalidate(FALSE);
		break;
	case K_CUSTOMCOLOR:
	{
		CColorDialog dlg(RGB(m_color.GetR(), m_color.GetG(), m_color.GetB()), CC_FULLOPEN, this);
		if (dlg.DoModal() == IDOK)
		{
			COLORREF c = dlg.GetColor();
			m_color = Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c));
			if (m_textBox.m_hWnd) m_textBox.Invalidate();
		}
		Invalidate(FALSE);
		break;
	}
	case K_THINNER: ChangeWidth(-1); break;
	case K_THICKER: ChangeWidth(+1); break;
	case K_FILL: m_fill = !m_fill; Invalidate(FALSE); break;
	case K_UNDO: Undo(); break;
	case K_REDO: Redo(); break;
	case K_ROTATE: Rotate(); break;
	case K_SAVE: SaveAs(); break;
	case K_FIT: FitToWindow(); break;
	case K_DISCARD: DestroyWindow(); break;      // window is gone after this
	case K_COPY:
		TextBoxCommit();
		CopyBitmapToClipboard(m_hWnd, m_img);
		DestroyWindow();                         // window is gone after this
		break;
	}
}

void CImageEditorWnd::BeginText(CPoint client)
{
	TextBoxCommit();

	m_textPos = ScreenToImage(client);
	float px = (float)(TextPixelSize() * m_zoom);
	if (px < 8) px = 8;

	m_textFont.DeleteObject();
	LOGFONT lf;
	memset(&lf, 0, sizeof(lf));
	lf.lfHeight = -(int)px;
	lf.lfWeight = FW_BOLD;
	lf.lfQuality = CLEARTYPE_QUALITY;
	wcscpy_s(lf.lfFaceName, L"Segoe UI");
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
	m_textBox.SetFocus();
}

void CImageEditorWnd::TextBoxCommit()
{
	if (m_textBox.m_hWnd == NULL)
		return;

	CString t;
	m_textBox.GetWindowText(t);
	m_textBox.DestroyWindow();
	SetFocus();

	CString trimmed = t;
	trimmed.Trim();
	if (trimmed.IsEmpty())
	{
		Invalidate(FALSE);
		return;
	}

	Op op;
	op.tool = T_TEXT;
	op.color = m_color;
	op.width = TextPixelSize();
	op.fill = false;
	op.pts.push_back(m_textPos);
	op.text = t;
	Commit(op);
}

void CImageEditorWnd::TextBoxCancel()
{
	if (m_textBox.m_hWnd)
	{
		m_textBox.DestroyWindow();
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
			outer.Inflate(-1, -1);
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

	bool active = (b.kind == K_TOOL && b.value == m_tool) || (b.kind == K_FILL && m_fill);
	Gdiplus::Color bg(255, 47, 49, 54);
	Gdiplus::Color fg(255, 232, 232, 235);
	if (b.kind == K_COPY)
	{
		bg = hover ? Gdiplus::Color(255, 34, 197, 94) : Gdiplus::Color(255, 22, 163, 74);
		fg = Gdiplus::Color(255, 255, 255, 255);
	}
	else if (active)
	{
		bg = Gdiplus::Color(255, 59, 130, 246);
		fg = Gdiplus::Color(255, 255, 255, 255);
	}
	else if (hover)
	{
		bg = Gdiplus::Color(255, 62, 65, 72);
	}
	if (pressed)
		bg = Gdiplus::Color(255, (BYTE)EdMax(0, bg.GetR() - 20), (BYTE)EdMax(0, bg.GetG() - 20), (BYTE)EdMax(0, bg.GetB() - 20));

	bool disabled = (b.kind == K_UNDO && m_undo.empty()) || (b.kind == K_REDO && m_redo.empty());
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

	if (b.kind == K_TOOL)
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

	UINT iw = m_img->GetWidth(), ih = m_img->GetHeight();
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

			// draw only the visible part of the picture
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
				g.DrawImage(m_img, dst, (Gdiplus::REAL)sx, (Gdiplus::REAL)sy, (Gdiplus::REAL)(ex - sx), (Gdiplus::REAL)(ey - sy), Gdiplus::UnitPixel);
			}
			g.ResetClip();
			g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeDefault);
		}

		// current stroke / shape preview
		if (m_drawing)
		{
			g.SetClip(clip);
			g.TranslateTransform((Gdiplus::REAL)(canvas.left + m_offX), (Gdiplus::REAL)(canvas.top + m_offY));
			g.ScaleTransform((Gdiplus::REAL)m_zoom, (Gdiplus::REAL)m_zoom);
			if (m_cur.tool == T_BLUR || m_cur.tool == T_CROP)
			{
				Gdiplus::Rect imgClip(0, 0, iw, ih);
				g.SetClip(imgClip, Gdiplus::CombineModeIntersect);
			}
			DrawOp(g, m_cur, true);
			g.ResetTransform();
			g.ResetClip();
		}

		g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

		// bars
		Gdiplus::SolidBrush bar(Gdiplus::Color(255, 32, 33, 36));
		g.FillRectangle(&bar, 0, 0, client.Width(), canvas.top);
		g.FillRectangle(&bar, 0, canvas.top, canvas.left, client.Height() - canvas.top);
		Gdiplus::SolidBrush status(Gdiplus::Color(255, 24, 24, 27));
		g.FillRectangle(&status, canvas.left, canvas.bottom, client.Width() - canvas.left, client.Height() - canvas.bottom);
		Gdiplus::Pen line(Gdiplus::Color(255, 52, 54, 60), 1.0f);
		g.DrawLine(&line, 0, canvas.top - 1, client.Width(), canvas.top - 1);
		g.DrawLine(&line, canvas.left - 1, canvas.top, canvas.left - 1, client.Height());

		// logo-ish title on the top left
		{
			Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)S(14), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
			Gdiplus::SolidBrush t(Gdiplus::Color(255, 232, 232, 235));
			Gdiplus::StringFormat sf;
			sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
			g.DrawString(L"Ditto+ Editor", -1, &f, Gdiplus::RectF((Gdiplus::REAL)S(14), 0, (Gdiplus::REAL)(canvas.left - S(14)), (Gdiplus::REAL)canvas.top), &sf, &t);
		}

		for (size_t i = 0; i < m_buttons.size(); i++)
			DrawButton(g, m_buttons[i], (int)i);

		// width label between - and +
		for (size_t i = 0; i < m_buttons.size(); i++)
		{
			if (m_buttons[i].kind == K_THINNER)
			{
				CRect wr(m_buttons[i].rc.right, m_buttons[i].rc.top, m_buttons[i].rc.right + S(64), m_buttons[i].rc.bottom);
				CString txt;
				if (m_tool == T_TEXT)
					txt.Format(L"%d px", (int)TextPixelSize());
				else
					txt.Format(L"%d px", m_width);
				Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)S(13), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
				Gdiplus::SolidBrush t(Gdiplus::Color(255, 232, 232, 235));
				Gdiplus::StringFormat sf;
				sf.SetAlignment(Gdiplus::StringAlignmentCenter);
				sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
				// small preview dot of the current size and color
				float d = (float)EdMin(m_width, 18) * 0.8f + 2;
				Gdiplus::SolidBrush dot(m_color);
				g.FillEllipse(&dot, (Gdiplus::REAL)(wr.left + S(6)), (Gdiplus::REAL)(wr.CenterPoint().y - d / 2), d, d);
				Gdiplus::RectF tr((Gdiplus::REAL)(wr.left + S(14)), (Gdiplus::REAL)wr.top, (Gdiplus::REAL)(wr.Width() - S(14)), (Gdiplus::REAL)wr.Height());
				g.DrawString(txt, -1, &f, tr, &sf, &t);
				break;
			}
		}

		// status bar
		{
			CString s;
			s.Format(L"%u × %u px   ·   Zoom %d%%   ·   Enter: copiar e fechar   ·   Esc: fechar (copia se editou)   ·   Ctrl+Z: desfazer   ·   Ctrl+roda: zoom   ·   botão do meio: mover",
				iw, ih, (int)(m_zoom * 100 + 0.5));
			Gdiplus::Font f(L"Segoe UI", (Gdiplus::REAL)S(12), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
			Gdiplus::SolidBrush t(Gdiplus::Color(255, 150, 150, 156));
			Gdiplus::StringFormat sf;
			sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
			sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
			sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
			g.DrawString(s, -1, &f, Gdiplus::RectF((Gdiplus::REAL)(canvas.left + S(10)), (Gdiplus::REAL)canvas.bottom, (Gdiplus::REAL)(canvas.Width() - S(20)), (Gdiplus::REAL)(client.bottom - canvas.bottom)), &sf, &t);

			CString hint;
			switch (m_tool)
			{
			case T_TEXT: hint = L"Clique na imagem e digite. Enter confirma, Shift+Enter pula linha."; break;
			case T_CROP: hint = L"Arraste para escolher a área que vai ficar."; break;
			case T_BLUR: hint = L"Arraste sobre o que quer esconder."; break;
			case T_LINE: case T_ARROW: hint = L"Segure Shift para linha reta."; break;
			case T_RECT: case T_ELLIPSE: hint = L"Segure Shift para forma perfeita."; break;
			default: break;
			}
			if (!hint.IsEmpty())
			{
				Gdiplus::Font hf(L"Segoe UI", (Gdiplus::REAL)S(12), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
				Gdiplus::StringFormat hsf;
				hsf.SetAlignment(Gdiplus::StringAlignmentCenter);
				hsf.SetLineAlignment(Gdiplus::StringAlignmentNear);
				Gdiplus::SolidBrush ht(Gdiplus::Color(255, 160, 160, 166));
				Gdiplus::RectF hr((Gdiplus::REAL)S(8), (Gdiplus::REAL)(client.bottom - S(70)), (Gdiplus::REAL)(canvas.left - S(16)), (Gdiplus::REAL)S(64));
				g.DrawString(hint, -1, &hf, hr, &hsf, &ht);
			}
		}

		// toast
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

	if (m_tool == T_TEXT)
	{
		BeginText(point);
		return;
	}

	TextBoxCommit();

	m_cur = Op();
	m_cur.tool = m_tool;
	m_cur.color = m_color;
	m_cur.width = (float)m_width;
	m_cur.fill = m_fill;
	m_cur.pts.push_back(ScreenToImage(point));
	m_drawing = true;
	SetCapture();
	InvalidateRect(canvas, FALSE);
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

	if (m_drawing)
	{
		m_drawing = false;
		ReleaseCapture();
		Op op = m_cur;
		m_cur = Op();
		Commit(op);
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

	if (m_panning)
	{
		m_offX = m_panOffX + (point.x - m_panStart.x);
		m_offY = m_panOffY + (point.y - m_panStart.y);
		m_fitMode = false;
		Invalidate(FALSE);
		return;
	}

	if (m_drawing)
	{
		Gdiplus::PointF p = ScreenToImage(point);
		bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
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
	if (CanvasRect().PtInRect(point))
	{
		m_panning = true;
		m_panStart = point;
		m_panOffX = m_offX;
		m_panOffY = m_offY;
		SetCapture();
	}
}

void CImageEditorWnd::OnMButtonUp(UINT nFlags, CPoint point)
{
	if (m_panning)
	{
		m_panning = false;
		ReleaseCapture();
	}
}

void CImageEditorWnd::OnRButtonDown(UINT nFlags, CPoint point)
{
	// right click cancels the shape being drawn
	if (m_drawing)
	{
		m_drawing = false;
		ReleaseCapture();
		m_cur = Op();
		Invalidate(FALSE);
	}
}

void CImageEditorWnd::OnCaptureChanged(CWnd *pWnd)
{
	if (m_panning)
		m_panning = false;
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
			CopyBitmapToClipboard(m_hWnd, m_img);
			DestroyWindow();     // window is gone after this
			return;
		case VK_ESCAPE:
			if (m_drawing)
			{
				m_drawing = false;
				ReleaseCapture();
				m_cur = Op();
				Invalidate(FALSE);
				return;
			}
			CloseEditor(true);   // window is gone after this
			return;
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
		if (m_panning)
			cur = IDC_SIZEALL;
		else if (CanvasRect().PtInRect(pt))
			cur = m_tool == T_TEXT ? IDC_IBEAM : IDC_CROSS;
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
	lpMMI->ptMinTrackSize.x = S(1080);
	lpMMI->ptMinTrackSize.y = S(560);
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
