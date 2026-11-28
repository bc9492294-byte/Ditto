#pragma once

// Orbia : simple video editor (trim start/end, remove sound, capture a frame).
// "Salvar e copiar" writes a new .mp4 and puts it on the clipboard as a file.

#include <vector>

struct IMFPMediaPlayer;
class CVideoPlayerCallback;

class CVideoEditorWnd : public CWnd
{
public:
	static bool Open(const CString &path);

	void OnPlayerEvent(void *pEventHeader);

protected:
	CVideoEditorWnd(const CString &path);
	virtual ~CVideoEditorWnd();
	virtual void PostNcDestroy();

	enum BtnKind { B_PLAY, B_SET_START, B_SET_END, B_TO_START, B_MUTE, B_FRAME, B_SAVE, B_CLOSE };
	struct Btn { CRect rc; int kind; CString label; };

	int  S(int v);
	void Layout();
	CRect VideoRect();
	CRect TrackRect();
	LONGLONG XToTime(int x);
	int  TimeToX(LONGLONG t);
	LONGLONG GetPos();
	void SeekTo(LONGLONG t);
	void TogglePlay();
	void Click(int kind);
	void CaptureFrame();
	void StartExport();
	void Toast(LPCTSTR text);
	CString FormatTime(LONGLONG t);
	static UINT ExportThread(LPVOID p);

	CString m_path;
	IMFPMediaPlayer *m_player;
	CVideoPlayerCallback *m_callback;
	CWnd m_video;
	LONGLONG m_duration;   // 100 ns units
	LONGLONG m_start;
	LONGLONG m_end;
	LONGLONG m_pos;
	bool m_playing;
	bool m_mute;
	bool m_ready;
	CSize m_native;

	std::vector<Btn> m_buttons;
	int m_hover;
	int m_dragWhat;        // 0 none, 1 playhead, 2 start, 3 end
	bool m_trackingLeave;

	bool m_exporting;
	int m_exportPercent;
	CString m_exportOut;
	CString m_toast;

	afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC *pDC);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnMouseMove(UINT nFlags, CPoint point);
	afx_msg LRESULT OnMouseLeave(WPARAM, LPARAM);
	afx_msg void OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags);
	afx_msg void OnClose();
	afx_msg void OnGetMinMaxInfo(MINMAXINFO *lpMMI);
	afx_msg LRESULT OnExportProgress(WPARAM, LPARAM);
	afx_msg LRESULT OnExportDone(WPARAM, LPARAM);
	DECLARE_MESSAGE_MAP()
};

bool PutFileOnClipboard(HWND owner, const CString &path);
