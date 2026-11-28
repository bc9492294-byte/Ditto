#pragma once

// Ditto+ : instant hover preview for images and videos, plus settings menu.

#include <vector>

struct IMFPMediaPlayer;

// Menu / command ids used by the hover preview and the image editor.
#define ID_HP_EDIT_IMAGE        41000
#define ID_HP_TOGGLE_ENABLED    41001
#define ID_HP_SIZE_FIRST        41010   // 41010 .. 41016
#define ID_HP_SIZE_LAST         41016
#define ID_HP_DELAY_FIRST       41020   // 41020 .. 41023
#define ID_HP_DELAY_LAST        41023
#define ID_HP_TOGGLE_VIDEO      41030
#define ID_HP_TOGGLE_SOUND      41031
#define ID_HP_POS_SIDE          41032
#define ID_HP_POS_CURSOR        41033
#define ID_HP_TOGGLE_UPSCALE    41034
#define ID_HP_TOGGLE_FOOTER     41035
#define ID_HP_OPEN_SETTINGS     41036
#define ID_HP_POS_CENTER        41037
#define ID_HP_FIRST             41000
#define ID_HP_LAST              41049

class CHoverPreviewSettings
{
public:
	static BOOL Enabled();
	static void SetEnabled(BOOL v);
	static long SizePercent();            // 15 .. 100 (percent of the monitor)
	static void SetSizePercent(long v);
	static long DelayMs();
	static void SetDelayMs(long v);
	static BOOL Video();
	static void SetVideo(BOOL v);
	static BOOL VideoSound();
	static void SetVideoSound(BOOL v);
	static long Position();               // 0 = next to Ditto, 1 = next to the mouse
	static void SetPosition(long v);
	static BOOL Upscale();
	static void SetUpscale(BOOL v);
	static BOOL Footer();
	static void SetFooter(BOOL v);
	static long SizeMode();               // 0 = percent of the screen, 1 = pixels
	static void SetSizeMode(long v);
	static long SizeWidth();              // pixels (SizeMode 1)
	static void SetSizeWidth(long v);
	static long SizeHeight();
	static void SetSizeHeight(long v);
	static long FixedX();                 // Position 3
	static void SetFixedX(long v);
	static long FixedY();
	static void SetFixedY(long v);
	static void OpenSettingsWindow();

	// Fills a popup menu with the preview settings items.
	static void FillSettingsMenu(CMenu &menu);
	// Adds "Editar imagem" + a "Pré-visualização" sub menu at the top of a menu.
	static void AppendToMenu(CMenu *pMenu, bool editEnabled);
	// Handles every ID_HP_* command except ID_HP_EDIT_IMAGE. Returns true when handled.
	static bool HandleCommand(UINT id);
};

// What a clip contains, as far as the preview is concerned.
class CClipPreviewSource
{
public:
	CClipPreviewSource() : bitmap(NULL), isVideo(false) {}
	~CClipPreviewSource() { delete bitmap; }

	Gdiplus::Bitmap *bitmap;   // owned
	CString filePath;          // image or video file (copied file clips)
	bool isVideo;

	// Loads the preview data for a clip id. Returns true if there is something to show.
	bool Load(int clipId, bool wantVideo);
	Gdiplus::Bitmap *DetachBitmap() { Gdiplus::Bitmap *b = bitmap; bitmap = NULL; return b; }

	static bool IsImageFile(const CString &path);
	static bool IsVideoFile(const CString &path);
	static Gdiplus::Bitmap *LoadImageFile(const CString &path, bool keepAnimation);
	// Makes an independent 32bpp ARGB copy (so it does not depend on streams/files).
	static Gdiplus::Bitmap *CloneToArgb(Gdiplus::Bitmap *src);
};

class CMediaPlayerCallback;

class CHoverVideoChild : public CWnd
{
protected:
	afx_msg LRESULT OnNcHitTest(CPoint point);
	DECLARE_MESSAGE_MAP()
};

class CHoverPreviewWnd : public CWnd
{
public:
	CHoverPreviewWnd();
	virtual ~CHoverPreviewWnd();

	BOOL CreatePreview();

	// Called by the list when the mouse is over a row.
	void Request(int clipId, int row, CRect rowScreenRect, CWnd *pList);
	void HidePreview();
	bool IsShowing() { return m_hWnd != NULL && ::IsWindowVisible(m_hWnd); }
	int  CurrentClipId() { return m_clipId; }
	void ChangeSize(int deltaPercent);
	void SettingsChanged();

	void OnPlayerEvent(void *pEventHeader);

protected:
	virtual BOOL OnCommand(WPARAM wParam, LPARAM lParam);

	void LoadAndShow();
	void ClearContent();
	void Reposition();
	CSize ContentSize();
	CRect WorkAreaFor(CRect anchor);
	int  FooterHeight();
	int  Scale(int v);
	void StartVideo();
	void StopVideo();
	void LayoutVideo();
	void SetupGifFrames();
	void ShowMenu(CPoint screenPt);
	Gdiplus::Bitmap *GetCached(int clipId);
	void PutCache(int clipId, Gdiplus::Bitmap *bmp);
	void TrackMouse();

	int m_clipId;
	int m_row;
	int m_pendingClipId;
	int m_emptyClipId;
	CRect m_anchorRow;
	CWnd *m_pList;
	bool m_ownsBitmap;
	bool m_menuOpen;
	Gdiplus::Bitmap *m_bitmap;
	CString m_videoPath;
	CString m_caption;
	CString m_status;
	CSize m_videoNative;
	IMFPMediaPlayer *m_player;
	CMediaPlayerCallback *m_callback;
	CHoverVideoChild m_videoWnd;
	bool m_videoPaused;
	bool m_videoReady;

	// animated gif support
	UINT m_gifFrameCount;
	UINT m_gifFrame;
	std::vector<UINT> m_gifDelays;
	GUID m_gifDimension;

	struct CacheEntry { int clipId; Gdiplus::Bitmap *bmp; };
	std::vector<CacheEntry> m_cache;

	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC *pDC);
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg int OnMouseActivate(CWnd *pDesktopWnd, UINT nHitTest, UINT message);
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnRButtonUp(UINT nFlags, CPoint point);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
	DECLARE_MESSAGE_MAP()
};

class CHoverPreviewWnd;
extern CHoverPreviewWnd *g_pHoverPreview;

// Settings window for the preview (built in code, no dialog resource).
class CHoverPreviewSettingsWnd : public CWnd
{
public:
	static void ShowWindowSingleton();
protected:
	CHoverPreviewSettingsWnd();
	virtual void PostNcDestroy();
	virtual BOOL OnCommand(WPARAM wParam, LPARAM lParam);
	void Build();
	void Load();
	void Save();
	void UpdateEnables();
	void ShowTab(int tab);
	HWND Add(LPCTSTR cls, LPCTSTR text, DWORD style, int x, int y, int w, int h, int id, int tab = -1);
	HWND Title(LPCTSTR text, int x, int y, int tab);
	int S(int v);
	CFont m_font;
	CFont m_bold;
	CFont m_big;
	int m_tab;
	std::vector<std::pair<HWND, int> > m_tabControls;
	afx_msg void OnClose();
	afx_msg HBRUSH OnCtlColor(CDC *pDC, CWnd *pWnd, UINT nCtlColor);
	afx_msg BOOL OnEraseBkgnd(CDC *pDC);
	DECLARE_MESSAGE_MAP()
};

// Orbia settings stored in the registry (shared with the editors)
namespace OrbiaCfg
{
	long GetL(LPCTSTR name, long def);
	void SetL(LPCTSTR name, long v);
	CString GetS(LPCTSTR name, LPCTSTR def);
	void SetS(LPCTSTR name, LPCTSTR v);
	CString DefaultImageFolder();
	CString DefaultVideoFolder();
	CString ImageFolder();
	CString VideoFolder();
}

// Opens the image editor for a clip (image clip or copied image file).
// Returns false if the clip has no image.
bool OpenImageEditorForClip(int clipId);
// true when the clip is an image (and not text that also carries a picture).
bool ClipHasEditableImage(int clipId);
// Puts a bitmap on the clipboard as CF_DIB + PNG.
bool CopyBitmapToClipboard(HWND owner, Gdiplus::Bitmap *bmp);
bool GetImageEncoderClsid(const WCHAR *mime, CLSID *pClsid);
