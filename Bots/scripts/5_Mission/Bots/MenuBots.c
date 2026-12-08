// The «Bots» window of the VPPAdminTools panel: faction camps, the loadouts of the factions, common settings.
// Button: VPP permission MenuBots; the server checks Bots:Admin for every command.
modded class VPPAdminHud
{
	override void DefineButtons()
	{
		super.DefineButtons();
		InsertButton("MenuBots", "Bots", "set:dayz_gui_vpp image:vpp_icon_players", "Боты: лагеря, фракции и их снаряжение");
	}
};

class MenuBots extends AdminHudSubMenu
{
	protected static const string DIR = "Bots/gui/layouts/";
	protected static const int TAB_CAMPS = 0;
	protected static const int TAB_GEAR = 1;
	protected static const int TAB_COMMON = 2;
	protected static const int TAB_MAP = 3;
	protected static const string CAMP_ICON = "\\DZ\\gear\\navigation\\data\\map_camp_ca.paa";
	protected static const string ME_ICON = "\\DZ\\gear\\navigation\\data\\map_viewpoint_ca.paa";

	protected bool m_Init;
	protected Widget m_Content;
	protected int m_Tab;
	protected int m_Built = -1;               // the tab whose widgets exist (the engine caps widgets of all mods together)
	protected bool m_WasShown;
	protected ref array<Widget> m_TabWidgets = new array<Widget>();
	protected ButtonWidget m_TabBtnCamps;
	protected ButtonWidget m_TabBtnGear;
	protected ButtonWidget m_TabBtnCommon;
	protected ButtonWidget m_TabBtnMap;
	protected TextWidget m_Status;
	protected int m_DataVer = -1;
	protected int m_MsgVer = -1;
	protected bool m_Requested;
	protected float m_RequestIn;

	// camps
	protected TextListboxWidget m_CampList;
	protected ref array<int> m_CampRowIds = new array<int>();
	protected int m_CampSel;                  // selected camp id, 0 = a new one
	protected int m_LastCampRow = -2;
	protected ButtonWidget m_BtnNewCamp;
	protected ButtonWidget m_BtnDelCamp;
	protected ButtonWidget m_BtnTpCamp;
	protected ButtonWidget m_BtnResetCamp;
	protected EditBoxWidget m_EdName;
	protected ButtonWidget m_BtnFaction;
	protected EditBoxWidget m_EdRiflemen;
	protected EditBoxWidget m_EdSnipers;
	protected EditBoxWidget m_EdHeavies;
	protected EditBoxWidget m_EdDogs;
	protected EditBoxWidget m_EdCompanion;
	protected EditBoxWidget m_EdRadius;
	protected EditBoxWidget m_EdAggro;
	protected EditBoxWidget m_EdRespawn;
	protected ButtonWidget m_BtnEnabled;
	protected ButtonWidget m_BtnHere;
	protected TextWidget m_PosLabel;
	protected ButtonWidget m_BtnSaveCamp;
	protected int m_EdFaction;
	protected bool m_EdEnabled = true;
	protected bool m_EdHere;
	protected vector m_EdPos;
	protected int m_DelArm;

	// loadouts
	protected int m_GearFaction;
	protected int m_GearRole;
	protected ref BotsFaction m_FacDraft;     // what is typed (all three roles) until «Save»
	protected ButtonWidget m_BtnGearFaction;
	protected ButtonWidget m_BtnRole0;
	protected ButtonWidget m_BtnRole1;
	protected ButtonWidget m_BtnRole2;
	protected EditBoxWidget m_EdBodies;
	protected EditBoxWidget m_EdWeapon;
	protected EditBoxWidget m_EdAtts;
	protected EditBoxWidget m_EdAmmo;
	protected EditBoxWidget m_EdGear;
	protected EditBoxWidget m_EdRange;
	protected EditBoxWidget m_EdAccuracy;
	protected ButtonWidget m_BtnSaveGear;
	protected ButtonWidget m_BtnGearReset;
	protected ButtonWidget m_BtnLikeMe;
	protected int m_MeVer = -1;
	protected bool m_WantMe;
	protected ButtonWidget m_BtnNewFaction;
	protected ButtonWidget m_BtnDelFaction;
	protected EditBoxWidget m_EdFacName;
	protected EditBoxWidget m_EdFriends;
	protected ButtonWidget m_BtnMobSafe;
	protected ButtonWidget m_BtnPsiImmune;
	protected int m_DelFacArm = -1;
	protected bool m_PickNewFaction;

	// common
	protected EditBoxWidget m_EdSpawnDist;
	protected EditBoxWidget m_EdDespawnDist;
	protected EditBoxWidget m_EdCorpse;
	protected EditBoxWidget m_EdForget;
	protected EditBoxWidget m_EdMutantRange;
	protected EditBoxWidget m_EdMutants;
	protected EditBoxWidget m_EdPsi;
	protected EditBoxWidget m_EdBullet;
	protected EditBoxWidget m_EdMutantDmg;
	protected EditBoxWidget m_EdFlash;
	protected ButtonWidget m_BtnFight;
	protected ButtonWidget m_BtnSaveCommon;
	protected bool m_EdFight = true;

	protected ref array<ref BotsTextBox> m_Boxes = new array<ref BotsTextBox>();

	// map: the camps of all factions (double click on one opens it)
	protected MapWidget m_Map;
	protected ButtonWidget m_BtnMapMe;
	protected ButtonWidget m_BtnMapCamp;
	protected float m_MapRedrawIn;

	override void OnCreate(Widget RootW)
	{
		super.OnCreate(RootW);
		M_SUB_WIDGET = CreateWidgets(DIR + "botsvpp_window.layout");
		if (!M_SUB_WIDGET)
		{
			Print("[Bots] !!! the Bots window was not created (too many widgets of all mods together?)");
			return;
		}
		M_SUB_WIDGET.SetHandler(this);
		m_TitlePanel = M_SUB_WIDGET.FindAnyWidget("Header");
		m_closeButton = ButtonWidget.Cast(M_SUB_WIDGET.FindAnyWidget("BtnClose"));
		m_Content = M_SUB_WIDGET.FindAnyWidget("Content");
		if (m_Content)
		{
			Widget sharedCaret = GetGame().GetWorkspace().CreateWidgets(DIR + "botsvpp_caret.layout", m_Content);
			TextWidget sharedMeasure = TextWidget.Cast(GetGame().GetWorkspace().CreateWidgets(DIR + "botsvpp_measure.layout", m_Content));
			BotsTextBox.SetShared(sharedCaret, sharedMeasure);
		}
		m_TabBtnCamps = MkButton(false, "Лагеря", 0.0, 0.0, 0.15, 0.05);
		m_TabBtnGear = MkButton(false, "Фракции", 0.155, 0.0, 0.15, 0.05);
		m_TabBtnCommon = MkButton(false, "Общее", 0.31, 0.0, 0.15, 0.05);
		m_TabBtnMap = MkButton(false, "Карта", 0.465, 0.0, 0.15, 0.05);
		m_Status = MkLabel(false, "", 0.625, 0.0, 0.375, 0.05);
		if (m_Status)
			m_Status.SetColor(ARGB(255, 233, 163, 61));
		m_Init = true;
		ShowTab(TAB_CAMPS);
		Print("[Bots] Bots window ready");
	}

	// ---------------------------------------------------------------- widget helpers (inTab false = always shown)

	protected Widget Make(bool inTab, string file, float x, float y, float w, float h)
	{
		Widget wd = GetGame().GetWorkspace().CreateWidgets(DIR + file, m_Content);
		if (!wd)
			return null;
		wd.SetPos(x, y);
		wd.SetSize(w, h);
		if (inTab)
			m_TabWidgets.Insert(wd);
		return wd;
	}

	protected TextWidget MkLabel(bool inTab, string text, float x, float y, float w, float h)
	{
		TextWidget t = TextWidget.Cast(Make(inTab, "botsvpp_label.layout", x, y, w, h));
		if (t)
			t.SetText(text);
		return t;
	}

	protected MultilineTextWidget MkText(float x, float y, float w, float h)
	{
		return MultilineTextWidget.Cast(Make(true, "botsvpp_mtext.layout", x, y, w, h));
	}

	protected EditBoxWidget MkEdit(float x, float y, float w, float h)
	{
		return EditBoxWidget.Cast(Make(true, "botsvpp_edit.layout", x, y, w, h));
	}

	// long text: broken into lines inside the box, the mouse wheel scrolls it
	protected EditBoxWidget MkLongEdit(float x, float y, float w, float h)
	{
		Widget root = Make(true, "botsvpp_tbox.layout", x, y, w, h);
		if (!root)
			return MkEdit(x, y, w, h);
		BotsTextBox box = new BotsTextBox(root);
		if (!box.m_Input)
			return null;
		m_Boxes.Insert(box);
		return box.m_Input;
	}

	protected ButtonWidget MkButton(bool inTab, string text, float x, float y, float w, float h)
	{
		ButtonWidget b = ButtonWidget.Cast(Make(inTab, "botsvpp_button.layout", x, y, w, h));
		SetText(b, text);
		return b;
	}

	// the list lives in botsvpp_window.layout itself
	protected TextListboxWidget MkList(string name, float x, float y, float w, float h)
	{
		TextListboxWidget list = null;
		if (m_Content)
			list = TextListboxWidget.Cast(m_Content.FindAnyWidget(name));
		if (!list)
			return TextListboxWidget.Cast(Make(true, "botsvpp_list.layout", x, y, w, h));
		list.SetPos(x, y);
		list.SetSize(w, h);
		list.Show(true);
		m_TabWidgets.Insert(list);
		return list;
	}

	protected void SetText(ButtonWidget b, string text)
	{
		if (!b)
			return;
		TextWidget t = TextWidget.Cast(b.FindAnyWidget("Label"));
		if (t)
			t.SetText(text);
	}

	protected string Val(EditBoxWidget e)
	{
		if (!e)
			return "";
		string t = e.GetText();
		return t.Trim();
	}

	protected void Put(EditBoxWidget e, string text)
	{
		if (e)
			e.SetText(text);
	}

	protected int IntOf(EditBoxWidget e, int def)
	{
		string t = Val(e);
		if (t == "")
			return def;
		return t.ToInt();
	}

	protected float FloatOf(EditBoxWidget e, float def)
	{
		string t = Val(e);
		if (t == "")
			return def;
		t.Replace(",", ".");
		return t.ToFloat();
	}

	protected string Num(float v)
	{
		if (Math.AbsFloat(v - Math.Round(v)) < 0.001)
			return Math.Round(v).ToString();
		return v.ToString();
	}

	override bool OnMouseWheel(Widget w, int x, int y, int wheel)
	{
		foreach (BotsTextBox box : m_Boxes)
		{
			if (!box.Owns(w))
				continue;
			if (wheel > 0)
				box.Scroll(-1);
			else
				box.Scroll(1);
			return true;
		}
		return super.OnMouseWheel(w, x, y, wheel);
	}

	// ---------------------------------------------------------------- tabs: only the open one has widgets

	protected bool IsList(Widget w)
	{
		return TextListboxWidget.Cast(w) != null;
	}

	protected void ShowTab(int tab)
	{
		m_Tab = tab;
		if (!m_Init)
			return;
		if (m_Built != tab)
		{
			LeaveTab(m_Built);
			DestroyTab();
			m_Built = tab;
			if (tab == TAB_GEAR)
				BuildGear();
			else if (tab == TAB_COMMON)
				BuildCommon();
			else if (tab == TAB_MAP)
				BuildMap();
			else
				BuildCamps();
			EnterTab(tab);
		}
	}

	protected void LeaveTab(int tab)
	{
		if (tab == TAB_GEAR)
			StoreRole();
	}

	protected void EnterTab(int tab)
	{
		if (tab == TAB_CAMPS)
		{
			m_LastCampRow = -2;
			FillCampList();
			FillCampFields(SelectedCamp());
		}
		else if (tab == TAB_GEAR)
		{
			if (!m_FacDraft)
				MakeDraft();
			FillGear();
		}
		else if (tab == TAB_MAP)
		{
			FitMap();
			RedrawMap();
		}
		else
		{
			FillCommon();
		}
	}

	protected void DestroyTab()
	{
		if (BotsTextBox.s_Caret)
			BotsTextBox.s_Caret.Show(false);
		foreach (Widget gone : m_TabWidgets)
		{
			if (!gone)
				continue;
			if (IsList(gone))
			{
				TextListboxWidget.Cast(gone).ClearItems();
				gone.Show(false);
			}
			else
			{
				gone.Unlink();
			}
		}
		m_TabWidgets.Clear();
		m_Boxes.Clear();
		m_CampList = null;
		m_BtnNewCamp = null;
		m_BtnDelCamp = null;
		m_BtnTpCamp = null;
		m_BtnResetCamp = null;
		m_EdName = null;
		m_BtnFaction = null;
		m_EdRiflemen = null;
		m_EdSnipers = null;
		m_EdHeavies = null;
		m_EdDogs = null;
		m_EdCompanion = null;
		m_EdRadius = null;
		m_EdAggro = null;
		m_EdRespawn = null;
		m_BtnEnabled = null;
		m_BtnHere = null;
		m_PosLabel = null;
		m_BtnSaveCamp = null;
		m_BtnGearFaction = null;
		m_BtnRole0 = null;
		m_BtnRole1 = null;
		m_BtnRole2 = null;
		m_EdBodies = null;
		m_EdWeapon = null;
		m_EdAtts = null;
		m_EdAmmo = null;
		m_EdGear = null;
		m_EdRange = null;
		m_EdAccuracy = null;
		m_BtnSaveGear = null;
		m_BtnGearReset = null;
		m_BtnLikeMe = null;
		m_BtnNewFaction = null;
		m_BtnDelFaction = null;
		m_EdFacName = null;
		m_EdFriends = null;
		m_BtnMobSafe = null;
		m_BtnPsiImmune = null;
		m_EdSpawnDist = null;
		m_EdDespawnDist = null;
		m_EdCorpse = null;
		m_EdForget = null;
		m_EdMutantRange = null;
		m_EdMutants = null;
		m_EdPsi = null;
		m_EdBullet = null;
		m_EdMutantDmg = null;
		m_EdFlash = null;
		m_BtnFight = null;
		m_BtnSaveCommon = null;
		m_Map = null;
		m_BtnMapMe = null;
		m_BtnMapCamp = null;
		m_Built = -1;
	}

	// ---------------------------------------------------------------- build

	protected void BuildCamps()
	{
		MkLabel(true, "Лагеря (выберите или создайте новый)", 0.0, 0.07, 0.38, 0.04);
		m_CampList = MkList("ListCamps", 0.0, 0.115, 0.38, 0.69);
		m_BtnNewCamp = MkButton(true, "Новый лагерь", 0.0, 0.82, 0.187, 0.055);
		m_BtnDelCamp = MkButton(true, "Удалить", 0.193, 0.82, 0.187, 0.055);
		m_BtnTpCamp = MkButton(true, "Телепорт к лагерю", 0.0, 0.885, 0.187, 0.055);
		m_BtnResetCamp = MkButton(true, "Заселить заново", 0.193, 0.885, 0.187, 0.055);

		float x = 0.41;
		float lw = 0.2;
		float ex = x + lw;
		float ew = 0.37;
		MkLabel(true, "Название", x, 0.07, lw, 0.05);
		m_EdName = MkLongEdit(ex, 0.07, ew, 0.05);
		MkLabel(true, "Фракция", x, 0.13, lw, 0.05);
		m_BtnFaction = MkButton(true, "", ex, 0.13, ew, 0.05);
		MkLabel(true, "Стрелков", x, 0.19, lw, 0.05);
		m_EdRiflemen = MkEdit(ex, 0.19, 0.1, 0.05);
		MkLabel(true, "Снайперов", x, 0.25, lw, 0.05);
		m_EdSnipers = MkEdit(ex, 0.25, 0.1, 0.05);
		MkLabel(true, "Тяжёлых", x, 0.31, lw, 0.05);
		m_EdHeavies = MkEdit(ex, 0.31, 0.1, 0.05);
		MkLabel(true, "Радиус патруля, м", x, 0.37, lw, 0.05);
		m_EdRadius = MkEdit(ex, 0.37, 0.1, 0.05);
		MkLabel(true, "Нападают ближе, м", x, 0.43, lw, 0.05);
		m_EdAggro = MkEdit(ex, 0.43, 0.1, 0.05);
		MkLabel(true, "Возрождение, мин", x, 0.49, lw, 0.05);
		m_EdRespawn = MkEdit(ex, 0.49, 0.1, 0.05);
		MkLabel(true, "Спутники: сколько, кто", x, 0.55, lw, 0.05);
		m_EdDogs = MkEdit(ex, 0.55, 0.06, 0.05);
		m_EdCompanion = MkLongEdit(ex + 0.07, 0.55, ew - 0.07, 0.05);
		m_BtnEnabled = MkButton(true, "", x, 0.62, 0.285, 0.05);
		m_BtnHere = MkButton(true, "", x + 0.295, 0.62, 0.285, 0.05);
		m_PosLabel = MkLabel(true, "", x, 0.68, 0.58, 0.04);
		m_BtnSaveCamp = MkButton(true, "Сохранить лагерь", x, 0.73, 0.58, 0.06);
		MultilineTextWidget hint = MkText(x, 0.81, 0.58, 0.16);
		if (hint)
			hint.SetText("Новый лагерь ставится там, где вы стоите. Спутники: число и класс (пусто — доберманы, можно класс Муты или другого мутанта, «A|B» — случайно). Животное ходит с ботом, мутант на основе заражённого охраняет лагерь. Ночью боты сидят у костра, в дождь и выброс уходят под крышу.");
	}

	protected void BuildGear()
	{
		m_BtnGearFaction = MkButton(true, "", 0.0, 0.07, 0.5, 0.05);
		m_BtnNewFaction = MkButton(true, "Новая фракция", 0.51, 0.07, 0.24, 0.05);
		m_BtnDelFaction = MkButton(true, "Удалить", 0.76, 0.07, 0.24, 0.05);

		float lw = 0.18;
		float ex = lw;
		float ew = 0.82;
		MkLabel(true, "Название", 0.0, 0.13, lw, 0.05);
		m_EdFacName = MkLongEdit(ex, 0.13, 0.32, 0.05);
		m_BtnMobSafe = MkButton(true, "", 0.51, 0.13, 0.24, 0.05);
		m_BtnPsiImmune = MkButton(true, "", 0.76, 0.13, 0.24, 0.05);
		MkLabel(true, "Не трогают гп КПК", 0.0, 0.19, lw, 0.05);
		m_EdFriends = MkLongEdit(ex, 0.19, ew, 0.05);

		m_BtnRole0 = MkButton(true, BotsDefaults.RoleName(0), 0.0, 0.26, 0.33, 0.05);
		m_BtnRole1 = MkButton(true, BotsDefaults.RoleName(1), 0.335, 0.26, 0.33, 0.05);
		m_BtnRole2 = MkButton(true, BotsDefaults.RoleName(2), 0.67, 0.26, 0.33, 0.05);
		MkLabel(true, "Лица (вся фракция)", 0.0, 0.33, lw, 0.05);
		m_EdBodies = MkLongEdit(ex, 0.33, ew, 0.06);
		MkLabel(true, "Оружие", 0.0, 0.40, lw, 0.05);
		m_EdWeapon = MkLongEdit(ex, 0.40, 0.35, 0.05);
		MkLabel(true, "Магазин", 0.55, 0.40, 0.1, 0.05);
		m_EdAmmo = MkLongEdit(0.65, 0.40, 0.35, 0.05);
		MkLabel(true, "На оружие", 0.0, 0.46, lw, 0.05);
		m_EdAtts = MkLongEdit(ex, 0.46, ew, 0.06);
		MkLabel(true, "Одежда и вещи", 0.0, 0.53, lw, 0.05);
		m_EdGear = MkLongEdit(ex, 0.53, ew, 0.14);
		MkLabel(true, "Дальность, м", 0.0, 0.68, lw, 0.05);
		m_EdRange = MkEdit(ex, 0.68, 0.12, 0.05);
		MkLabel(true, "Меткость, %", 0.34, 0.68, 0.14, 0.05);
		m_EdAccuracy = MkEdit(0.48, 0.68, 0.12, 0.05);
		m_BtnSaveGear = MkButton(true, "Сохранить фракцию", 0.0, 0.75, 0.4, 0.06);
		m_BtnGearReset = MkButton(true, "Отменить правки", 0.42, 0.75, 0.28, 0.06);
		m_BtnLikeMe = MkButton(true, "Одеть «как я»", 0.72, 0.75, 0.28, 0.06);
		MultilineTextWidget hint = MkText(0.0, 0.82, 1.0, 0.17);
		if (hint)
			hint.SetText("Кнопка «Одеть как я» — оружие, обвес, магазин и вся одежда с вещами берутся с вас в выбранную роль. «Не трогают гп КПК» — группировки КПК (id или название через запятую), например: oksop, nii. Классы через запятую, «A|B|C» — один из них случайно. Патроны не кончаются, но перезаряжаются по ёмкости оружия. Сохранение обновляет все лагеря фракции.");
	}

	protected void BuildCommon()
	{
		float lw = 0.4;
		MkLabel(true, "Появляются, когда игрок ближе, м", 0.0, 0.08, lw, 0.05);
		m_EdSpawnDist = MkEdit(lw, 0.08, 0.12, 0.05);
		MkLabel(true, "Исчезают, когда все дальше, м", 0.0, 0.15, lw, 0.05);
		m_EdDespawnDist = MkEdit(lw, 0.15, 0.12, 0.05);
		MkLabel(true, "Тела убитых убираются через, мин", 0.0, 0.22, lw, 0.05);
		m_EdCorpse = MkEdit(lw, 0.22, 0.12, 0.05);
		MkLabel(true, "Бросают цель дальше (× «нападают»)", 0.0, 0.29, lw, 0.05);
		m_EdForget = MkEdit(lw, 0.29, 0.12, 0.05);
		MkLabel(true, "Стреляют в мутантов ближе, м (0 — нет)", 0.0, 0.36, lw, 0.05);
		m_EdMutantRange = MkEdit(lw, 0.36, 0.12, 0.05);
		MkLabel(true, "Мутанты (слова в классе)", 0.0, 0.43, lw, 0.05);
		m_EdMutants = MkLongEdit(lw, 0.43, 0.6, 0.08);
		MkLabel(true, "Пси-урон ботам, HP/с", 0.0, 0.53, lw, 0.05);
		m_EdPsi = MkEdit(lw, 0.53, 0.12, 0.05);
		MkLabel(true, "Урон пуль ботов, % от настоящего", 0.0, 0.60, lw, 0.05);
		m_EdBullet = MkEdit(lw, 0.60, 0.12, 0.05);
		MkLabel(true, "По мутантам, % (без промахов)", 0.55, 0.60, 0.32, 0.05);
		m_EdMutantDmg = MkEdit(0.88, 0.60, 0.12, 0.05);
		MkLabel(true, "Светошумовая: раз в N с на бойца (0 — нет)", 0.0, 0.67, lw, 0.05);
		m_EdFlash = MkEdit(lw, 0.67, 0.12, 0.05);
		m_BtnFight = MkButton(true, "", 0.0, 0.74, 0.52, 0.05);
		m_BtnSaveCommon = MkButton(true, "Сохранить", 0.0, 0.81, 0.52, 0.06);
		MultilineTextWidget hint = MkText(0.0, 0.88, 1.0, 0.11);
		if (hint)
			hint.SetText("Заражённых боты бьют всегда, других существ — если в имени класса есть одно из слов (Wolf, Bear, Bloodsucker...). Пси-поле (мод Psi Zone) ранит фракции, у которых «Пси действует: да».  Права VPP: окно — MenuBots, команды — Bots:Admin. Файл: profiles/Bots/bots.json.");
	}

	protected void BuildMap()
	{
		m_Map = MapWidget.Cast(Make(true, "botsvpp_map.layout", 0.0, 0.07, 1.0, 0.85));
		m_BtnMapMe = MkButton(true, "Ко мне", 0.0, 0.93, 0.18, 0.055);
		m_BtnMapCamp = MkButton(true, "К выбранному лагерю", 0.19, 0.93, 0.26, 0.055);
		MkLabel(true, "Двойной клик по лагерю — открыть его. Цвет — фракция, серый — выключен.", 0.47, 0.93, 0.53, 0.055);
	}

	// all camps in sight (or the selected one up close)
	protected void FitMap()
	{
		if (!m_Map)
			return;
		BotsCamp sel = SelectedCamp();
		if (sel)
		{
			m_Map.SetScale(0.12);
			m_Map.SetMapPos(sel.Pos);
			return;
		}
		PlayerBase me = PlayerBase.Cast(GetGame().GetPlayer());
		m_Map.SetScale(0.45);
		if (me)
			m_Map.SetMapPos(me.GetPosition());
	}

	protected void RedrawMap()
	{
		if (!m_Map)
			return;
		m_Map.ClearUserMarks();
		if (Cfg())
		{
			foreach (BotsCamp c : Cfg().Camps)
			{
				int color = FactionColor(c.Faction);
				if (!c.Enabled)
					color = ARGB(255, 140, 140, 150);
				string label = "#" + c.Id + " " + c.Name + " · " + Cfg().FactionName(c.Faction) + " · " + c.Total() + " бот.";
				if (c.Dogs > 0)
					label += " + " + c.Dogs + " спутн.";
				if (c.Id == m_CampSel)
					label = "► " + label;
				m_Map.AddUserMark(c.Pos, label, color, CAMP_ICON);
			}
		}
		PlayerBase me = PlayerBase.Cast(GetGame().GetPlayer());
		if (me)
			m_Map.AddUserMark(me.GetPosition(), "Я", ARGB(255, 255, 255, 255), ME_ICON);
	}

	// the camp whose mark is nearest to a point of the screen (within 40 px)
	protected int CampAtScreen(int mx, int my)
	{
		if (!m_Map || !Cfg())
			return 0;
		int best = 0;
		float bestD = 40;
		foreach (BotsCamp c : Cfg().Camps)
		{
			vector sp = m_Map.MapToScreen(c.Pos);
			float dx = sp[0] - mx;
			float dy = sp[1] - my;
			float d = Math.Sqrt(dx * dx + dy * dy);
			if (d < bestD)
			{
				bestD = d;
				best = c.Id;
			}
		}
		return best;
	}

	override bool OnDoubleClick(Widget w, int x, int y, int button)
	{
		if (button == MouseState.LEFT && m_Map && w == m_Map)
		{
			int mx;
			int my;
			GetMousePos(mx, my);
			int id = CampAtScreen(mx, my);
			if (id <= 0)
			{
				vector at = m_Map.ScreenToMap(Vector(mx, my, 0));
				OnMsg("Здесь нет лагеря (X " + Math.Round(at[0]) + ", Z " + Math.Round(at[2]) + ")");
				return true;
			}
			m_CampSel = id;
			// the map goes with its tab: not while it is still handing out this click
			GetGame().GetCallQueue(CALL_CATEGORY_GUI).CallLater(OpenCampsTab, 1, false);
			OnMsg("Лагерь #" + id + " открыт");
			return true;
		}
		return super.OnDoubleClick(w, x, y, button);
	}

	void OpenCampsTab()
	{
		if (m_Init && IsSubMenuVisible())
			ShowTab(TAB_CAMPS);
	}


	override void HideBrokenWidgets(bool state)
	{
		super.HideBrokenWidgets(state);
		if (m_Map)
			m_Map.Show(!state);
	}

	// ---------------------------------------------------------------- data

	protected BotsConfig Cfg()
	{
		return BotsClient.s_Cfg;
	}

	protected BotsCamp SelectedCamp()
	{
		if (!Cfg() || m_CampSel <= 0)
			return null;
		return Cfg().Camp(m_CampSel);
	}

	protected void FillCampList()
	{
		if (!m_CampList)
			return;
		m_CampList.ClearItems();
		m_CampRowIds.Clear();
		if (!Cfg())
			return;
		int sel = -1;
		foreach (BotsCamp c : Cfg().Camps)
		{
			string row = "#" + c.Id + "  " + c.Name + "  ·  " + Cfg().FactionName(c.Faction) + "  ·  " + c.Riflemen + "/" + c.Snipers + "/" + c.Heavies + "/" + c.Dogs;
			if (!c.Enabled)
				row += "  ·  выкл";
			int r = m_CampList.AddItem(row, null, 0);
			m_CampList.SetItemColor(r, 0, FactionColor(c.Faction));
			if (!c.Enabled)
				m_CampList.SetItemColor(r, 0, ARGB(255, 140, 140, 150));
			m_CampRowIds.Insert(c.Id);
			if (c.Id == m_CampSel)
				sel = r;
		}
		if (sel >= 0)
			m_CampList.SelectRow(sel);
		m_LastCampRow = m_CampList.GetSelectedRow();
	}

	protected int FactionColor(int id)
	{
		int k = id % 5;
		if (k == 1)
			return ARGB(255, 120, 190, 255);
		if (k == 2)
			return ARGB(255, 240, 200, 110);
		if (k == 3)
			return ARGB(255, 230, 130, 130);
		if (k == 4)
			return ARGB(255, 200, 150, 240);
		return ARGB(255, 150, 210, 120);
	}

	protected string FacName(int id)
	{
		if (!Cfg())
			return "?";
		return Cfg().FactionName(id);
	}

	protected void FillCampFields(BotsCamp camp)
	{
		if (!m_EdName)
			return;
		// a new camp shows the defaults (a parameter cannot hold a new object, so a local copy)
		BotsCamp c = camp;
		if (!c)
		{
			c = new BotsCamp();
			c.Faction = m_EdFaction;
			m_EdHere = true;
		}
		else
		{
			m_EdHere = false;
		}
		Put(m_EdName, c.Name);
		m_EdFaction = c.Faction;
		Put(m_EdRiflemen, c.Riflemen.ToString());
		Put(m_EdSnipers, c.Snipers.ToString());
		Put(m_EdHeavies, c.Heavies.ToString());
		Put(m_EdDogs, c.Dogs.ToString());
		Put(m_EdCompanion, c.Companion);
		Put(m_EdRadius, Num(c.Radius));
		Put(m_EdAggro, Num(c.Aggro));
		Put(m_EdRespawn, c.RespawnMinutes.ToString());
		m_EdEnabled = c.Enabled;
		m_EdPos = c.Pos;
		m_DelArm = 0;
		SetText(m_BtnDelCamp, "Удалить");
		UpdateCampButtons();
	}

	protected void UpdateCampButtons()
	{
		SetText(m_BtnFaction, FacName(m_EdFaction) + "  >");
		if (m_EdEnabled)
			SetText(m_BtnEnabled, "Лагерь: включён");
		else
			SetText(m_BtnEnabled, "Лагерь: выключен");
		if (m_EdHere)
			SetText(m_BtnHere, "Место: где я стою");
		else
			SetText(m_BtnHere, "Место: прежнее");
		if (m_PosLabel)
		{
			if (m_CampSel <= 0)
				m_PosLabel.SetText("Новый лагерь: встаньте в центр лагеря и сохраните");
			else
				m_PosLabel.SetText("Центр: " + Math.Round(m_EdPos[0]) + ", " + Math.Round(m_EdPos[2]));
		}
	}

	protected void SaveCamp()
	{
		BotsCamp c = new BotsCamp();
		c.Id = m_CampSel;
		c.Name = Val(m_EdName);
		c.Faction = m_EdFaction;
		c.Riflemen = IntOf(m_EdRiflemen, 4);
		c.Snipers = IntOf(m_EdSnipers, 1);
		c.Heavies = IntOf(m_EdHeavies, 1);
		c.Dogs = IntOf(m_EdDogs, 1);
		c.Companion = Val(m_EdCompanion);
		c.Radius = FloatOf(m_EdRadius, 35);
		c.Aggro = FloatOf(m_EdAggro, 70);
		c.RespawnMinutes = IntOf(m_EdRespawn, 20);
		c.Enabled = m_EdEnabled;
		c.Pos = m_EdPos;
		int here = 0;
		if (m_EdHere || m_CampSel <= 0)
			here = 1;
		string json;
		JsonSerializer js = new JsonSerializer();
		js.WriteToString(c, false, json);
		BotsClient.Send(BotsMsg.SAVE_CAMP, json, here);
		OnMsg("Сохраняю...");
	}

	// loadouts: a copy of the faction is edited, «Save» sends all three roles
	protected void MakeDraft()
	{
		m_FacDraft = null;
		if (!Cfg())
			return;
		BotsFaction f = Cfg().Faction(m_GearFaction);
		if (!f && Cfg().Factions.Count() > 0)
		{
			f = Cfg().Factions[0];
			m_GearFaction = f.Id;
		}
		if (!f)
			return;
		string json;
		JsonSerializer js = new JsonSerializer();
		js.WriteToString(f, false, json);
		BotsFaction copy = new BotsFaction();
		string err;
		if (js.ReadFromString(copy, json, err))
			m_FacDraft = copy;
	}

	protected void StoreRole()
	{
		if (!m_FacDraft || !m_EdWeapon)
			return;
		m_FacDraft.Bodies = Val(m_EdBodies);
		if (m_EdFacName)
			m_FacDraft.Name = Val(m_EdFacName);
		if (m_EdFriends)
			m_FacDraft.FriendGroups = Val(m_EdFriends);
		BotsRole r = m_FacDraft.Role(m_GearRole);
		if (!r)
			return;
		r.Weapon = Val(m_EdWeapon);
		r.Ammo = Val(m_EdAmmo);
		r.Attachments = Val(m_EdAtts);
		r.Gear = Val(m_EdGear);
		r.Range = FloatOf(m_EdRange, r.Range);
		r.Accuracy = FloatOf(m_EdAccuracy, r.Accuracy * 100) / 100.0;
	}

	protected void FillGear()
	{
		if (!m_BtnGearFaction)
			return;
		SetText(m_BtnGearFaction, "Фракция: " + FacName(m_GearFaction) + "  >");
		m_DelFacArm = -1;
		SetText(m_BtnDelFaction, "Удалить");
		UpdateFactionButtons();
		SetText(m_BtnRole0, RoleTitle(0));
		SetText(m_BtnRole1, RoleTitle(1));
		SetText(m_BtnRole2, RoleTitle(2));
		if (!m_FacDraft)
		{
			Put(m_EdBodies, "");
			Put(m_EdWeapon, "");
			Put(m_EdAmmo, "");
			Put(m_EdAtts, "");
			Put(m_EdGear, "");
			return;
		}
		Put(m_EdBodies, m_FacDraft.Bodies);
		Put(m_EdFacName, m_FacDraft.Name);
		Put(m_EdFriends, m_FacDraft.FriendGroups);
		BotsRole r = m_FacDraft.Role(m_GearRole);
		if (!r)
			return;
		Put(m_EdWeapon, r.Weapon);
		Put(m_EdAmmo, r.Ammo);
		Put(m_EdAtts, r.Attachments);
		Put(m_EdGear, r.Gear);
		Put(m_EdRange, Num(r.Range));
		Put(m_EdAccuracy, Math.Round(r.Accuracy * 100).ToString());
	}

	protected void UpdateFactionButtons()
	{
		bool mob = false;
		bool psi = false;
		if (m_FacDraft)
		{
			mob = m_FacDraft.MobSafe;
			psi = m_FacDraft.PsiImmune;
		}
		if (mob)
			SetText(m_BtnMobSafe, "Мобы не трогают: да");
		else
			SetText(m_BtnMobSafe, "Мобы не трогают: нет");
		if (psi)
			SetText(m_BtnPsiImmune, "Пси действует: нет");
		else
			SetText(m_BtnPsiImmune, "Пси действует: да");
	}

	protected string RoleTitle(int role)
	{
		if (role == m_GearRole)
			return "[ " + BotsDefaults.RoleName(role) + " ]";
		return BotsDefaults.RoleName(role);
	}

	protected void PickRole(int role)
	{
		StoreRole();
		m_GearRole = role;
		FillGear();
	}

	// «как я»: what the admin wears and holds goes into the open role (saved with «Сохранить фракцию»)
	protected void ApplyLikeMe()
	{
		m_WantMe = false;
		if (!m_FacDraft || m_Built != TAB_GEAR)
			return;
		BotsRole r = m_FacDraft.Role(m_GearRole);
		if (!r)
			return;
		if (BotsClient.s_MeWeapon == "" && BotsClient.s_MeGear == "")
		{
			OnMsg("На вас нет ни оружия, ни одежды");
			return;
		}
		if (BotsClient.s_MeWeapon != "")
		{
			r.Weapon = BotsClient.s_MeWeapon;
			r.Attachments = BotsClient.s_MeAtts;
			r.Ammo = BotsClient.s_MeAmmo;
		}
		r.Gear = BotsClient.s_MeGear;
		FillGear();
		OnMsg("«" + BotsDefaults.RoleName(m_GearRole) + "» одет как вы: проверьте и нажмите «Сохранить фракцию»");
	}

	protected void FillCommon()
	{

		if (!m_EdSpawnDist || !Cfg())
			return;
		BotsGlobal g = Cfg().Global;
		Put(m_EdSpawnDist, Num(g.SpawnDistance));
		Put(m_EdDespawnDist, Num(g.DespawnDistance));
		Put(m_EdCorpse, g.CorpseMinutes.ToString());
		Put(m_EdForget, Num(g.ForgetDistance));
		Put(m_EdMutantRange, Num(g.MutantRange));
		Put(m_EdMutants, g.MutantClasses);
		Put(m_EdPsi, Num(g.PsiDamage));
		Put(m_EdBullet, Num(g.BulletDamage));
		Put(m_EdMutantDmg, Num(g.MutantDamage));
		Put(m_EdFlash, Num(g.FlashSeconds));
		m_EdFight = g.FightEachOther;
		UpdateFightButton();
	}

	protected void UpdateFightButton()
	{
		if (m_EdFight)
			SetText(m_BtnFight, "Разные фракции стреляют друг в друга: да");
		else
			SetText(m_BtnFight, "Разные фракции стреляют друг в друга: нет");
	}

	protected void OnMsg(string text)
	{
		if (m_Status)
			m_Status.SetText(text);
	}

	// ---------------------------------------------------------------- moving the window by its header

	protected bool m_WinDrag;
	protected bool m_WinMouseWas;
	protected int m_WinDragX;
	protected int m_WinDragY;
	protected float m_WinStartX;
	protected float m_WinStartY;

	protected void UpdateWindowDrag()
	{
		if (!M_SUB_WIDGET || !m_TitlePanel)
			return;
		bool down = (GetMouseState(MouseState.LEFT) & MB_PRESSED_MASK) != 0;
		int mx;
		int my;
		GetMousePos(mx, my);
		if (down && !m_WinMouseWas)
		{
			float hx;
			float hy;
			float hw;
			float hh;
			m_TitlePanel.GetScreenPos(hx, hy);
			m_TitlePanel.GetScreenSize(hw, hh);
			if (mx >= hx && mx <= hx + hw - 40 && my >= hy && my <= hy + hh)
			{
				m_WinDrag = true;
				m_WinDragX = mx;
				m_WinDragY = my;
				M_SUB_WIDGET.GetPos(m_WinStartX, m_WinStartY);
			}
		}
		if (!down)
			m_WinDrag = false;
		if (m_WinDrag)
			M_SUB_WIDGET.SetPos(m_WinStartX + mx - m_WinDragX, m_WinStartY + my - m_WinDragY);
		m_WinMouseWas = down;
	}

	override void OnUpdate(float timeslice)
	{
		super.OnUpdate(timeslice);
		if (!m_Init)
			return;
		bool shown = IsSubMenuVisible();
		// a hidden window gives its widgets back, an opened one builds its tab again and asks for fresh data
		if (!shown)
		{
			if (m_WasShown)
			{
				LeaveTab(m_Built);
				DestroyTab();
			}
			m_WasShown = false;
			return;
		}
		if (!m_WasShown)
		{
			m_WasShown = true;
			ShowTab(m_Tab);
			BotsClient.Send(BotsMsg.REQUEST);
			m_RequestIn = 5;
		}
		UpdateWindowDrag();
		foreach (BotsTextBox syncBox : m_Boxes)
			syncBox.Sync();
		if (!BotsClient.s_Cfg)
		{
			m_RequestIn -= timeslice;
			if (m_RequestIn <= 0)
			{
				m_RequestIn = 5;
				BotsClient.Send(BotsMsg.REQUEST);
			}
		}

		if (m_MeVer != BotsClient.s_MeVersion)
		{
			m_MeVer = BotsClient.s_MeVersion;
			if (m_WantMe)
				ApplyLikeMe();
		}
		if (m_MsgVer != BotsClient.s_MsgVersion)
		{
			m_MsgVer = BotsClient.s_MsgVersion;
			OnMsg(BotsClient.s_Msg);
		}
		if (m_DataVer != BotsClient.s_Version)
		{
			m_DataVer = BotsClient.s_Version;
			if (BotsClient.s_SelectCamp > 0)
				m_CampSel = BotsClient.s_SelectCamp;
			m_FacDraft = null;
			if (m_PickNewFaction && Cfg())
			{
				// the faction just made: open it
				m_PickNewFaction = false;
				int newest = m_GearFaction;
				foreach (BotsFaction nf : Cfg().Factions)
				{
					if (nf.Id > newest)
						newest = nf.Id;
				}
				m_GearFaction = newest;
			}
			if (m_Built == TAB_CAMPS)
			{
				FillCampList();
				FillCampFields(SelectedCamp());
			}
			else if (m_Built == TAB_GEAR)
			{
				MakeDraft();
				FillGear();
			}
			else if (m_Built == TAB_COMMON)
			{
				FillCommon();
			}
			else if (m_Built == TAB_MAP)
			{
				RedrawMap();
			}
		}
		if (m_Map)
		{
			// the «Я» mark follows the admin
			m_MapRedrawIn -= timeslice;
			if (m_MapRedrawIn <= 0)
			{
				m_MapRedrawIn = 1;
				RedrawMap();
			}
		}

		if (m_CampList)
		{
			int row = m_CampList.GetSelectedRow();
			if (row != m_LastCampRow)
			{
				m_LastCampRow = row;
				if (row >= 0 && row < m_CampRowIds.Count())
				{
					m_CampSel = m_CampRowIds[row];
					FillCampFields(SelectedCamp());
				}
			}
		}
	}

	// ---------------------------------------------------------------- input

	override bool OnClick(Widget w, int x, int y, int button)
	{
		if (super.OnClick(w, x, y, button))
			return true;
		if (w == m_TabBtnCamps) { ShowTab(TAB_CAMPS); return true; }
		if (w == m_TabBtnGear) { ShowTab(TAB_GEAR); return true; }
		if (w == m_TabBtnCommon) { ShowTab(TAB_COMMON); return true; }
		if (w == m_TabBtnMap) { ShowTab(TAB_MAP); return true; }
		if (w == m_BtnMapMe && m_Map)
		{
			PlayerBase meMap = PlayerBase.Cast(GetGame().GetPlayer());
			if (meMap)
				m_Map.SetMapPos(meMap.GetPosition());
			return true;
		}
		if (w == m_BtnMapCamp)
		{
			if (!SelectedCamp())
			{
				OnMsg("Выберите лагерь во вкладке «Лагеря» или двойным кликом на карте");
				return true;
			}
			FitMap();
			return true;
		}


		// camps
		if (w == m_BtnNewCamp)
		{
			m_CampSel = 0;
			if (m_CampList)
				m_CampList.SelectRow(-1);
			m_LastCampRow = -1;
			FillCampFields(null);
			OnMsg("Новый лагерь: заполните и нажмите «Сохранить лагерь»");
			return true;
		}
		if (w == m_BtnFaction)
		{
			if (Cfg())
				m_EdFaction = Cfg().NextFaction(m_EdFaction);
			UpdateCampButtons();
			return true;
		}
		if (w == m_BtnEnabled)
		{
			m_EdEnabled = !m_EdEnabled;
			UpdateCampButtons();
			return true;
		}
		if (w == m_BtnHere)
		{
			if (m_CampSel > 0)
				m_EdHere = !m_EdHere;
			UpdateCampButtons();
			return true;
		}
		if (w == m_BtnSaveCamp)
		{
			SaveCamp();
			return true;
		}
		if (w == m_BtnDelCamp)
		{
			if (m_CampSel <= 0)
			{
				OnMsg("Выберите лагерь");
				return true;
			}
			if (m_DelArm != m_CampSel)
			{
				m_DelArm = m_CampSel;
				SetText(m_BtnDelCamp, "Точно удалить?");
				return true;
			}
			m_DelArm = 0;
			SetText(m_BtnDelCamp, "Удалить");
			BotsClient.Send(BotsMsg.DELETE_CAMP, "", m_CampSel);
			m_CampSel = 0;
			return true;
		}
		if (w == m_BtnTpCamp || w == m_BtnResetCamp)
		{
			if (m_CampSel <= 0)
			{
				OnMsg("Выберите лагерь");
				return true;
			}
			if (w == m_BtnTpCamp)
				BotsClient.Send(BotsMsg.TELEPORT, "", m_CampSel);
			else
				BotsClient.Send(BotsMsg.RESPAWN_CAMP, "", m_CampSel);
			return true;
		}

		// loadouts
		if (w == m_BtnGearFaction)
		{
			StoreRole();
			if (Cfg())
				m_GearFaction = Cfg().NextFaction(m_GearFaction);
			MakeDraft();
			FillGear();
			return true;
		}
		if (w == m_BtnNewFaction)
		{
			StoreRole();
			m_PickNewFaction = true;
			BotsClient.Send(BotsMsg.NEW_FACTION, "", m_GearFaction);
			OnMsg("Создаю фракцию...");
			return true;
		}
		if (w == m_BtnDelFaction)
		{
			if (m_DelFacArm != m_GearFaction)
			{
				m_DelFacArm = m_GearFaction;
				SetText(m_BtnDelFaction, "Точно удалить?");
				return true;
			}
			m_DelFacArm = -1;
			SetText(m_BtnDelFaction, "Удалить");
			BotsClient.Send(BotsMsg.DELETE_FACTION, "", m_GearFaction);
			return true;
		}
		if (w == m_BtnMobSafe || w == m_BtnPsiImmune)
		{
			if (!m_FacDraft)
				return true;
			if (w == m_BtnMobSafe)
				m_FacDraft.MobSafe = !m_FacDraft.MobSafe;
			else
				m_FacDraft.PsiImmune = !m_FacDraft.PsiImmune;
			UpdateFactionButtons();
			return true;
		}
		if (w == m_BtnRole0) { PickRole(0); return true; }
		if (w == m_BtnRole1) { PickRole(1); return true; }
		if (w == m_BtnRole2) { PickRole(2); return true; }
		if (w == m_BtnLikeMe)
		{
			StoreRole();
			m_WantMe = true;
			BotsClient.Send(BotsMsg.COPY_ME);
			OnMsg("Беру ваше снаряжение...");
			return true;
		}
		if (w == m_BtnGearReset)
		{
			MakeDraft();
			FillGear();
			OnMsg("Правки отменены");
			return true;
		}
		if (w == m_BtnSaveGear)
		{
			StoreRole();
			if (!m_FacDraft)
				return true;
			string facJson;
			JsonSerializer fjs = new JsonSerializer();
			fjs.WriteToString(m_FacDraft, false, facJson);
			BotsClient.Send(BotsMsg.SAVE_FACTION, facJson);
			OnMsg("Сохраняю...");
			return true;
		}

		// common
		if (w == m_BtnFight)
		{
			m_EdFight = !m_EdFight;
			UpdateFightButton();
			return true;
		}
		if (w == m_BtnSaveCommon && Cfg())
		{
			BotsGlobal g = new BotsGlobal();
			g.SpawnDistance = FloatOf(m_EdSpawnDist, 700);
			g.DespawnDistance = FloatOf(m_EdDespawnDist, 900);
			g.CorpseMinutes = IntOf(m_EdCorpse, 20);
			g.ForgetDistance = FloatOf(m_EdForget, 1.6);
			g.FightEachOther = m_EdFight;
			g.MutantRange = FloatOf(m_EdMutantRange, 60);
			g.MutantClasses = Val(m_EdMutants);
			g.PsiDamage = FloatOf(m_EdPsi, 2);
			g.BulletDamage = FloatOf(m_EdBullet, 40);
			g.MutantDamage = FloatOf(m_EdMutantDmg, 300);

			g.FlashSeconds = FloatOf(m_EdFlash, 40);
			string gJson;
			JsonSerializer gjs = new JsonSerializer();
			gjs.WriteToString(g, false, gJson);
			BotsClient.Send(BotsMsg.SAVE_GLOBAL, gJson);
			return true;
		}
		return false;
	}
};
