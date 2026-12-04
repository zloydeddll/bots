// A text field whose text never runs out of its box: the engine's edit box does not scroll its text, so
// its own text is hidden and the text is drawn over it, broken into lines that fit.
// The cursor is a thin bar drawn at the letter it stands before (arrows, Home, End move it);
// the mouse wheel over the box scrolls the lines. A static box only shows a text (labels, hints).
class BotsTextBox: Managed
{
	Widget m_Root;
	EditBoxWidget m_Input;
	MultilineTextWidget m_View;
	// one cursor bar and one measuring text for all the fields of a window (the engine caps the widgets of
	// all mods together): the window makes them and hands them over with SetShared
	static Widget s_Caret;
	static TextWidget s_Measure;
	static BotsTextBox s_CaretOwner;
	int m_Scroll;
	string m_LastText = "#";
	string m_Shown = "#";
	int m_LineCount;
	int m_Visible = 1;
	// where the engine's (hidden) cursor is, in letters: it cannot be asked, so it is followed: the arrows
	// move it, typing puts it after what was typed / removed
	int m_Caret = -1;
	int m_LastCaret = -2;
	bool m_WasFocused;
	int m_HeldKey;
	int m_HeldSince;
	int m_LastRepeat;
	// the engine does not report the focus of a field inside a VPP window: the field clicked last
	// (or whose text changes) counts as the one being typed in
	bool m_Active;
	bool m_MouseWasDown;
	// a text that is only shown: no input, transparent box
	bool m_Static;
	string m_StaticText;
	// the wheel comes both as an event and from polling: one notch scrolls once
	int m_LastWheel;
	int m_LastScrollTime;
	int m_LastScrollSource;
	// the lines on screen and where each starts in the text (letters)
	ref array<string> m_Lines = new array<string>();
	ref array<int> m_Starts = new array<int>();
	int m_WrapChars;

	void BotsTextBox(Widget root)
	{
		m_Root = root;
		if (!root)
			return;
		m_Input = EditBoxWidget.Cast(root.FindAnyWidget("Input"));
		m_View = MultilineTextWidget.Cast(root.FindAnyWidget("View"));
		if (m_Input)
			m_Input.SetColor(ARGB(0, 0, 0, 0));
	}

	static void SetShared(Widget caret, TextWidget measure)
	{
		s_Caret = caret;
		s_Measure = measure;
		s_CaretOwner = null;
		if (s_Caret)
			s_Caret.Show(false);
		if (s_Measure)
			s_Measure.SetColor(ARGB(0, 0, 0, 0));
	}

	void MakeStatic(string text)
	{
		m_Static = true;
		m_StaticText = text;
		if (m_Input)
			m_Input.Show(false);
		if (m_Root)
			m_Root.SetColor(ARGB(0, 0, 0, 0));
		if (m_View)
			m_View.SetText(text);
		m_Shown = "#";
	}

	void SetStatic(string text)
	{
		m_StaticText = text;
		m_Shown = "#";
		m_LastText = "#";
		m_Scroll = 0;
	}

	bool Owns(Widget w)
	{
		return w && (w == m_Input || w == m_Root || w == m_View);
	}

	void Reset()
	{
		m_Scroll = 0;
		m_LastText = "#";
		m_Shown = "#";
	}

	// source 0: the wheel event of the window, 1: polled in Sync
	void Scroll(int lines, int source = 0)
	{
		int now = GetGame().GetTime();
		if (source != m_LastScrollSource && now - m_LastScrollTime < 80)
			return;
		m_LastScrollSource = source;
		m_LastScrollTime = now;
		m_Scroll += lines;
		m_Shown = "#";
	}

	protected bool MouseOver()
	{
		int mx;
		int my;
		GetMousePos(mx, my);
		float rx;
		float ry;
		float rw;
		float rh;
		m_Root.GetScreenPos(rx, ry);
		m_Root.GetScreenSize(rw, rh);
		return mx >= rx && mx <= rx + rw && my >= ry && my <= ry + rh;
	}

	void Sync()
	{
		if (!m_View || !m_Root || !m_Root.IsVisible())
		{
			ShowCaret(false);
			return;
		}
		bool over = MouseOver();
		int wheel = GetMouseState(MouseState.WHEEL);
		if (over && wheel != 0 && wheel != m_LastWheel)
		{
			if (wheel > 0)
				Scroll(-1, 1);
			else
				Scroll(1, 1);
		}
		m_LastWheel = wheel;

		string text = m_StaticText;
		bool focused = false;
		if (!m_Static && m_Input)
		{
			text = m_Input.GetText();
			string cleaned = DropTornTail(text);
			if (cleaned != text)
			{
				m_Input.SetText(cleaned);
				text = cleaned;
			}
			bool down = (GetMouseState(MouseState.LEFT) & MB_PRESSED_MASK) != 0;
			if (down && !m_MouseWasDown)
				m_Active = over;
			m_MouseWasDown = down;
			if (m_LastText != "#" && text != m_LastText && !m_Active)
				m_Active = true;
			// the arrows of a VPP window move the focus to another field: the field being typed in keeps it
			if (m_Active && GetFocus() != m_Input)
				SetFocus(m_Input);
			focused = GetFocus() == m_Input || m_Active;
		}
		int len = text.LengthUtf8();
		if (focused && !m_WasFocused)
		{
			m_Caret = len;
			m_Input.SetText(text);      // the engine's own cursor to the end
		}
		m_WasFocused = focused;
		if (focused)
		{
			if (m_LastText != "#" && text != m_LastText)
			{
				// the engine types at the end of the text: what it typed / removed goes to our cursor
				string edited = PlaceEdit(m_LastText, text);
				if (edited != text)
				{
					m_Input.SetText(edited);
					text = edited;
				}
			}
			else
			{
				int stepped = MoveCaretByKeys(len);
				if (stepped == 5 && m_Caret < len)
				{
					// Delete: the letter after the cursor
					text = text.SubstringUtf8(0, m_Caret) + text.SubstringUtf8(m_Caret + 1, len - m_Caret - 1);
					m_Input.SetText(text);
				}
				else if (stepped > 0)
				{
					m_Input.SetText(text);  // keeps the engine's cursor at the end
				}
			}
			len = text.LengthUtf8();
			m_Caret = Math.Clamp(m_Caret, 0, len);
		}

		float bw;
		float bh;
		m_Root.GetScreenSize(bw, bh);
		if (bw <= 4 || bh <= 4)
			return;
		int sw;
		int sh;
		GetScreenSize(sw, sh);
		if (sh <= 0)
			sh = 1080;
		int chars = bw * 0.93 / (8.6 * sh / 1080.0);
		if (chars < 4)
			chars = 4;
		int visible = bh * 0.92 / (19.0 * sh / 1080.0);
		if (visible < 1)
			visible = 1;
		m_Visible = visible;

		bool textChanged = text != m_LastText;
		if (textChanged || chars != m_WrapChars)
		{
			m_WrapChars = chars;
			m_Lines.Clear();
			m_Starts.Clear();
			WrapInto(text, chars, m_Lines, m_Starts);
		}
		m_LineCount = m_Lines.Count();
		int maxScroll = Math.Max(0, m_Lines.Count() - visible);
		int caretLine = -1;
		int caretCol = 0;
		if (focused)
		{
			caretLine = 0;
			for (int cl = 0; cl < m_Starts.Count(); cl++)
			{
				if (m_Starts[cl] <= m_Caret)
					caretLine = cl;
			}
			if (caretLine < m_Starts.Count())
				caretCol = m_Caret - m_Starts[caretLine];
			if (caretLine < m_Lines.Count())
				caretCol = Math.Clamp(caretCol, 0, m_Lines[caretLine].LengthUtf8());
		}
		// keep the line with the cursor in sight when the cursor moves or the text changes (the wheel is free)
		if (focused && (textChanged || m_Caret != m_LastCaret))
		{
			if (caretLine < m_Scroll)
				m_Scroll = caretLine;
			else if (caretLine >= m_Scroll + visible)
				m_Scroll = caretLine - visible + 1;
		}
		m_LastCaret = m_Caret;
		m_LastText = text;
		m_Scroll = Math.Clamp(m_Scroll, 0, maxScroll);

		string shown = "";
		int last = Math.Min(m_Lines.Count(), m_Scroll + visible);
		for (int i = m_Scroll; i < last; i++)
		{
			if (i > m_Scroll)
				shown += "\n";
			shown += m_Lines[i];
		}
		if (last < m_Lines.Count())
			shown += " ...";
		if (shown != m_Shown)
		{
			m_Shown = shown;
			m_View.SetText(shown);
		}
		PlaceCaret(focused, caretLine, caretCol, sh);
	}

	protected void ShowCaret(bool show)
	{
		if (!s_Caret)
			return;
		if (show)
		{
			s_CaretOwner = this;
			if (!s_Caret.IsVisible())
				s_Caret.Show(true);
		}
		else if (s_CaretOwner == this)
		{
			if (s_Caret.IsVisible())
				s_Caret.Show(false);
		}
	}

	// the bar before the letter the cursor stands at; it blinks
	protected void PlaceCaret(bool focused, int caretLine, int caretCol, int sh)
	{
		if (!s_Caret)
			return;
		int row = caretLine - m_Scroll;
		bool blinkOn = (GetGame().GetTime() / 530) % 2 == 0;
		if (!focused || row < 0 || row >= m_Visible || !blinkOn)
		{
			ShowCaret(false);
			return;
		}
		float lineH = 19.0 * sh / 1080.0;
		float before = 0;
		if (s_Measure && caretLine >= 0 && caretLine < m_Lines.Count() && caretCol > 0)
		{
			string part = m_Lines[caretLine].SubstringUtf8(0, caretCol);
			// trailing spaces are not measured: a dot stands for each
			string measured = part;
			measured.Replace(" ", ".");
			s_Measure.SetText(measured);
			int tw;
			int th;
			s_Measure.GetTextSize(tw, th);
			before = tw;
			if (tw <= 0)
				before = caretCol * 8.6 * sh / 1080.0;
		}
		// the bar lives in the window: its position is relative to its parent
		float px = 0;
		float py = 0;
		Widget parent = s_Caret.GetParent();
		if (parent)
			parent.GetScreenPos(px, py);
		float vx;
		float vy;
		m_View.GetScreenPos(vx, vy);
		s_Caret.SetPos(vx - px + before, vy - py + row * lineH + 1);
		s_Caret.SetSize(2, lineH - 2);
		ShowCaret(true);
	}

	// where the cursor stands after the text changed: right after the part that differs
	static int CaretAfterEdit(string before, string after)
	{
		int lenB = before.LengthUtf8();
		int lenA = after.LengthUtf8();
		int pre = 0;
		while (pre < lenB && pre < lenA && before.SubstringUtf8(pre, 1) == after.SubstringUtf8(pre, 1))
			pre++;
		int suf = 0;
		while (suf < lenB - pre && suf < lenA - pre && before.SubstringUtf8(lenB - 1 - suf, 1) == after.SubstringUtf8(lenA - 1 - suf, 1))
			suf++;
		return lenA - suf;
	}

	// the text changed from "before" to "after" by the engine, whose cursor is at the end: letters added at
	// the end are moved to our cursor, letters removed at the end (Backspace) are removed before our cursor
	protected string PlaceEdit(string before, string after)
	{
		int lenB = before.LengthUtf8();
		int lenA = after.LengthUtf8();
		int c = Math.Clamp(m_Caret, 0, lenB);
		if (lenA > lenB && after.IndexOf(before) == 0)
		{
			string added = after.Substring(before.Length(), after.Length() - before.Length());
			m_Caret = c + lenA - lenB;
			return before.SubstringUtf8(0, c) + added + before.SubstringUtf8(c, lenB - c);
		}
		if (lenA < lenB && before.IndexOf(after) == 0)
		{
			int removed = lenB - lenA;
			if (removed > c)
				removed = c;
			m_Caret = c - removed;
			return before.SubstringUtf8(0, c - removed) + before.SubstringUtf8(c, lenB - c);
		}
		// anything else (pasted in the middle, cleared...): the cursor after the changed part
		m_Caret = CaretAfterEdit(before, after);
		return after;
	}

	// arrows / Home / End / Delete; a held key repeats like in the engine's box. Returns the key stepped (0 none)
	protected int MoveCaretByKeys(int len)
	{
		int key = 0;
		if (KeyState(KeyCode.KC_LEFT))
			key = 1;
		else if (KeyState(KeyCode.KC_RIGHT))
			key = 2;
		else if (KeyState(KeyCode.KC_HOME))
			key = 3;
		else if (KeyState(KeyCode.KC_END))
			key = 4;
		else if (KeyState(KeyCode.KC_DELETE))
			key = 5;
		int now = GetGame().GetTime();
		bool step = false;
		if (key != m_HeldKey)
		{
			m_HeldKey = key;
			m_HeldSince = now;
			m_LastRepeat = now;
			step = key != 0;
		}
		else if (key != 0 && now - m_HeldSince > 450 && now - m_LastRepeat > 40)
		{
			m_LastRepeat = now;
			step = true;
		}
		if (!step)
			return 0;
		if (key == 1)
			m_Caret--;
		else if (key == 2)
			m_Caret++;
		else if (key == 3)
			m_Caret = 0;
		else if (key == 4)
			m_Caret = len;
		return key;
	}

	// the last letter cut in half (Backspace in the engine's edit box removes one byte, a Russian letter is two)
	static string DropTornTail(string text)
	{
		int len = text.Length();
		if (len == 0)
			return text;
		int lastByte = text.Substring(len - 1, 1).ToAscii();
		if (lastByte < 0)
			lastByte += 256;
		if (lastByte >= 192)
			return text.Substring(0, len - 1);
		if (lastByte >= 128)
		{
			int i = len - 1;
			int tail = 0;
			while (i >= 0 && tail < 4)
			{
				int c = text.Substring(i, 1).ToAscii();
				if (c < 0)
					c += 256;
				if (c < 128 || c >= 192)
					break;
				tail++;
				i--;
			}
			if (i < 0)
				return "";
			int lead = text.Substring(i, 1).ToAscii();
			if (lead < 0)
				lead += 256;
			int need = 0;
			if (lead >= 240)
				need = 3;
			else if (lead >= 224)
				need = 2;
			else if (lead >= 192)
				need = 1;
			if (tail < need)
				return text.Substring(0, i);
		}
		return text;
	}

	// lines of the text (its own line breaks kept), each broken to fit; starts: where each line begins (letters)
	static void WrapInto(string text, int chars, array<string> lines, array<int> starts)
	{
		int len = text.LengthUtf8();
		int pos = 0;
		int paraStart = 0;
		while (pos <= len)
		{
			// one paragraph: up to the next line break or the end
			int paraEnd = paraStart;
			while (paraEnd < len && text.SubstringUtf8(paraEnd, 1) != "\n")
				paraEnd++;
			int lineStart = paraStart;
			while (paraEnd - lineStart > chars)
			{
				int cut = -1;
				for (int k = chars; k > chars / 2; k--)
				{
					if (text.SubstringUtf8(lineStart + k, 1) == " ")
					{
						cut = k;
						break;
					}
				}
				if (cut < 0)
				{
					lines.Insert(text.SubstringUtf8(lineStart, chars));
					starts.Insert(lineStart);
					lineStart += chars;
				}
				else
				{
					lines.Insert(text.SubstringUtf8(lineStart, cut));
					starts.Insert(lineStart);
					lineStart += cut + 1;
				}
			}
			lines.Insert(text.SubstringUtf8(lineStart, paraEnd - lineStart));
			starts.Insert(lineStart);
			paraStart = paraEnd + 1;
			pos = paraStart;
			if (paraEnd >= len)
				break;
		}
	}

	// the lines alone
	static array<string> Wrap(string text, int chars)
	{
		array<string> lines = new array<string>();
		array<int> starts = new array<int>();
		WrapInto(text, chars, lines, starts);
		return lines;
	}
};
