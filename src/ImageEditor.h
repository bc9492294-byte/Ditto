#pragma once

// Ditto+ : simple image editor. When it closes, the edited picture goes to the clipboard.

#include <vector>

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

	enum Tool { T_PEN, T_MARKER, T_LINE, T_ARROW, T_RECT, T_ELLIPSE, T_TEXT, T_BLUR, T_CROP, T_COUNT };

	void TextBoxCommit();
	void TextBoxCancel();

protected:
	CImageEditorWnd(Gdiplus::Bitmap *bmp);
	virtual ~CImageEditorWnd();
	virtual void PostNcDestroy();

	enum BtnKind { K_TOOL, K_COLOR, K_CUSTOMCOLOR, K_THINNER, K_THICKER, K_FILL, K_UNDO, K_REDO, K_ROTATE, K_SAVE, K_DISCARD, K_COPY, K_FIT };

	struct Btn
	{
		CRect rc;
		int kind;
		int value;
		CString label;
		CString key;
	};

	struct Op
	{
		int tool;
		Gdiplus::Color color;
		float width;
		bool fill;
		std::vector<Gdiplus::PointF> pts;
		CString text;
	};

	int  S(int v);
	void Layout();
	CRect CanvasRect();
	void FitToWindow();
	void SetZoom(double z, CPoint anchorClient);
	Gdiplus::PointF ScreenToImage(CPoint p);
	CPoint ImageToScreen(Gdiplus::PointF p);
	void InvalidateCache();
	void BuildCache();
	void DrawOp(Gdiplus::Graphics &g, const Op &op, bool preview);
	void Commit(Op &op);
	void PushUndo();
	void Undo();
	void Redo();
	void Rotate();
	void Pixelate(Gdiplus::RectF r, int block);
	void Crop(Gdiplus::RectF r);
	void CopyNow();
	void SaveAs();
	void CloseEditor(bool copyIfModified);
	void ClickButton(const Btn &b);
	void SetTool(int t);
	void ChangeWidth(int delta);
	void BeginText(CPoint client);
	float TextPixelSize();
	Gdiplus::RectF NormRect(Gdiplus::PointF a, Gdiplus::PointF b);
	Gdiplus::PointF Constrain(Gdiplus::PointF a, Gdiplus::PointF b, int tool);
	void DrawButton(Gdiplus::Graphics &g, const Btn &b, int index);
	void UpdateTitle();

	Gdiplus::Bitmap *m_img;
	std::vector<Gdiplus::Bitmap *> m_undo;
	std::vector<Gdiplus::Bitmap *> m_redo;

	int m_tool;
	Gdiplus::Color m_color;
	int m_width;
	bool m_fill;
	bool m_modified;
	bool m_copiedSinceChange;
	CString m_title;

	double m_zoom;
	double m_offX, m_offY;   // client position of image origin
	bool m_fitMode;

	bool m_drawing;
	bool m_panning;
	CPoint m_panStart;
	double m_panOffX, m_panOffY;
	Op m_cur;

	std::vector<Btn> m_buttons;
	int m_hoverBtn;
	int m_pressedBtn;
	bool m_trackingLeave;

	CEditorTextBox m_textBox;
	CFont m_textFont;
	Gdiplus::PointF m_textPos;
	CBrush m_textBkBrush;

	HBITMAP m_cache;
	CSize m_cacheSize;
	double m_cacheZoom;

	CString m_toast;
	DWORD m_toastUntil;

	afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC *pDC);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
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
