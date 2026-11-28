#pragma once

// Orbia : image editor with editable objects (arrows, shapes, text, strokes...).
// When it closes, the edited picture goes to the clipboard.

#include <vector>
#include <memory>

class CImageEditorWnd;

class CEditorTextBox : public CEdit
{
public:
	CImageEditorWnd *m_pEditor;
protected:
	afx_msg void OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags);
	afx_msg void OnChar(UINT nChar, UINT nRepCnt, UINT nFlags);
	DECLARE_MESSAGE_MAP()
};

class CImageEditorWnd : public CWnd
{
public:
	// Takes ownership of bmp.
	static bool Open(Gdiplus::Bitmap *bmp, const CString &title);

	enum Tool { T_SELECT, T_PEN, T_MARKER, T_LINE, T_ARROW, T_RECT, T_ELLIPSE, T_TEXT, T_BLUR, T_CROP, T_COUNT };

	void TextBoxCommit();
	void TextBoxCancel();

protected:
	CImageEditorWnd(Gdiplus::Bitmap *bmp);
	virtual ~CImageEditorWnd();
	virtual void PostNcDestroy();

	enum BtnKind { K_TOOL, K_COLOR, K_CUSTOMCOLOR, K_THINNER, K_THICKER, K_FILL, K_UNDO, K_REDO, K_ROTATE, K_SAVE, K_DISCARD, K_COPY, K_FIT, K_DELETE };

	struct Btn
	{
		CRect rc;
		int kind;
		int value;
		CString label;
		CString key;
	};

	struct Obj
	{
		int tool;
		Gdiplus::ARGB color;
		float width;      // stroke width, or font size in pixels for text
		bool fill;
		std::vector<Gdiplus::PointF> pts;
		CString text;
	};

	struct State
	{
		std::shared_ptr<Gdiplus::Bitmap> base;
		std::vector<Obj> objs;
	};

	enum DragMode { D_NONE, D_DRAW, D_MOVE, D_RESIZE, D_PAN };

	int  S(int v);
	void Layout();
	CRect CanvasRect();
	void FitToWindow();
	void SetZoom(double z, CPoint anchorClient);
	Gdiplus::PointF ScreenToImage(CPoint p);
	Gdiplus::PointF ImageToScreenF(Gdiplus::PointF p);
	void InvalidateCache();
	void BuildCache();
	UINT ImgW() { return m_base->GetWidth(); }
	UINT ImgH() { return m_base->GetHeight(); }

	void DrawObj(Gdiplus::Graphics &g, const Obj &o, bool preview);
	Gdiplus::RectF ObjBounds(const Obj &o);
	bool HitObj(const Obj &o, Gdiplus::PointF p, float tol);
	int  HitTestObjects(Gdiplus::PointF p);
	int  HitTestHandle(CPoint client);   // -1 none, 0..7 box handles, 10/11 line ends
	void GetHandles(const Obj &o, std::vector<Gdiplus::PointF> &handles);
	void MoveObj(Obj &o, float dx, float dy);
	void ResizeObj(Obj &o, const Obj &orig, int handle, Gdiplus::PointF p, bool keepRatio);

	Gdiplus::Bitmap *Flatten();
	void PushUndo();
	void Undo();
	void Redo();
	void Changed();
	void Rotate();
	void Crop(Gdiplus::RectF r);
	void CopyNow();
	void SaveAs();
	void CloseEditor(bool copyIfModified);
	void ClickButton(const Btn &b);
	void SetTool(int t);
	void ChangeWidth(int delta);
	void ApplyColorToSelection();
	void DeleteSelection();
	void BeginText(CPoint client, int editIndex);
	float TextPixelSize();
	Gdiplus::RectF NormRect(Gdiplus::PointF a, Gdiplus::PointF b);
	Gdiplus::PointF Constrain(Gdiplus::PointF a, Gdiplus::PointF b, int tool);
	void DrawButton(Gdiplus::Graphics &g, const Btn &b, int index);
	void UpdateTitle();
	void Toast(LPCTSTR text);

	std::shared_ptr<Gdiplus::Bitmap> m_base;
	std::vector<Obj> m_objs;
	std::vector<State> m_undo;
	std::vector<State> m_redo;
	int m_sel;

	int m_tool;
	Gdiplus::Color m_color;
	int m_width;
	bool m_fill;
	bool m_modified;
	bool m_copiedSinceChange;
	CString m_title;

	double m_zoom;
	double m_offX, m_offY;   // canvas position of image origin
	bool m_fitMode;

	DragMode m_drag;
	CPoint m_dragStartClient;
	Gdiplus::PointF m_dragStartImg;
	bool m_dragMoved;
	State m_preDrag;
	Obj m_origObj;
	int m_handle;
	double m_panOffX, m_panOffY;
	Obj m_cur;

	std::vector<Btn> m_buttons;
	int m_hoverBtn;
	int m_pressedBtn;
	bool m_trackingLeave;

	CEditorTextBox m_textBox;
	CFont m_textFont;
	Gdiplus::PointF m_textPos;
	int m_textEditIndex;
	CBrush m_textBkBrush;

	HBITMAP m_cache;
	CSize m_cacheSize;
	double m_cacheZoom;

	CString m_toast;

	afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC *pDC);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnLButtonDblClk(UINT nFlags, CPoint point);
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnMouseMove(UINT nFlags, CPoint point);
	afx_msg void OnMButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnMButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnRButtonDown(UINT nFlags, CPoint point);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
	afx_msg void OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags);
	afx_msg BOOL OnSetCursor(CWnd *pWnd, UINT nHitTest, UINT message);
	afx_msg void OnClose();
	afx_msg void OnGetMinMaxInfo(MINMAXINFO *lpMMI);
	afx_msg HBRUSH OnCtlColor(CDC *pDC, CWnd *pWnd, UINT nCtlColor);
	afx_msg LRESULT OnMouseLeave(WPARAM, LPARAM);
	afx_msg LRESULT OnTextCommitMsg(WPARAM, LPARAM);
	afx_msg LRESULT OnDpiChangedMsg(WPARAM, LPARAM);
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnCaptureChanged(CWnd *pWnd);
	DECLARE_MESSAGE_MAP()
};
