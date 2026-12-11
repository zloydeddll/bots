// Server: the camps, their bots (spawn when a player comes near, vanish when everyone is far, killed ones come
// back after a while), bodies, the commands of the VPP window.

class BotsSlot
{
	int Role;
	PlayerBase Bot;
	float BackAt;            // game time (s) when a killed bot of this place may come back; 0 = may now
};

class BotsDogSlot
{
	EntityAI Dog;                // a dog (BotDog) or another companion
	float BackAt;
};

class BotsCampState
{
	int CampId;
	bool Active;
	ref array<ref BotsSlot> Slots = new array<ref BotsSlot>();
	ref array<ref BotsDogSlot> Dogs = new array<ref BotsDogSlot>();
	ItemBase Fire;               // the camp fire at night
	vector FirePos;
};

class BotsCorpse
{
	PlayerBase Body;
	EntityAI Gun;                // the weapon it held: it falls next to the body and goes away with it
	float RemoveAt;
};

class BotsServer
{
	static const string DIR = "$profile:Bots";
	static const string FILE = "$profile:Bots/bots.json";
	static const string PERM_ADMIN = "Bots:Admin";
	static const int TICK_MS = 1000;
	static const float RESPAWN_CLEAR = 150;   // a killed bot comes back only when no player is this close

	protected static ref BotsServer s_Instance;

	protected ref BotsConfig m_Cfg;
	protected ref map<int, ref BotsCampState> m_States = new map<int, ref BotsCampState>();
	protected ref array<PlayerBase> m_Alive = new array<PlayerBase>();
	protected ref array<ref BotsCorpse> m_Corpses = new array<ref BotsCorpse>();
	protected ref map<int, ref BotsNavGrid> m_Nav = new map<int, ref BotsNavGrid>();
	protected float m_Time;

	static BotsServer Get()
	{
		return s_Instance;
	}

	static void Start()
	{
		if (s_Instance)
			return;
		s_Instance = new BotsServer();
		s_Instance.Init();
	}

	protected void Init()
	{
		if (!FileExist(DIR))
			MakeDirectory(DIR);
		Load();
		GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).CallLater(Tick, TICK_MS, true);
		Print("[Bots] server started: camps " + m_Cfg.Camps.Count());
	}

	BotsGlobal Global()
	{
		return m_Cfg.Global;
	}

	BotsFaction FactionData(int id)
	{
		return m_Cfg.Faction(id);
	}

	// the KPK groups a faction spares (lower case, id or name), read once after every save
	protected ref map<int, ref array<string>> m_FriendGroups;

	bool IsFriendGroup(int faction, string groupId, string groupName)
	{
		if (!m_FriendGroups)
		{
			m_FriendGroups = new map<int, ref array<string>>();
			foreach (BotsFaction fac : m_Cfg.Factions)
			{
				array<string> words = new array<string>();
				array<string> typed = BotsUtil.List(fac.FriendGroups);
				foreach (string w : typed)
				{
					string lw = w;
					lw.ToLower();
					lw = lw.Trim();
					if (lw != "")
						words.Insert(lw);
				}
				m_FriendGroups.Set(fac.Id, words);
			}
		}
		array<string> list;
		if (!m_FriendGroups.Find(faction, list) || !list)
			return false;
		string gid = groupId;
		gid.ToLower();
		string gname = groupName;
		gname.ToLower();
		gname = gname.Trim();
		return list.Find(gid) >= 0 || (gname != "" && list.Find(gname) >= 0);
	}

	array<PlayerBase> AliveBots()
	{
		return m_Alive;
	}

	// a player fired: the bots near hear it (the shooter is no secret any more, close by they take cover)
	void OnPlayerShot(Weapon_Base wpn)
	{
		if (!wpn || !m_Alive)
			return;
		PlayerBase shooter = PlayerBase.Cast(wpn.GetHierarchyRootPlayer());
		if (!shooter || shooter.Bots_IsBot() || !shooter.GetIdentity())
			return;
		vector at = shooter.GetPosition();
		for (int i = 0; i < m_Alive.Count(); i++)
		{
			PlayerBase bot = m_Alive.Get(i);
			if (!bot || !bot.IsAlive())
				continue;
			float d = vector.Distance(bot.GetPosition(), at);
			if (d > 150)
				continue;
			BotBrain brain = bot.Bots_GetBrain();
			if (brain)
				brain.HeardShot(shooter, d);
		}
	}

	// ---------------------------------------------------------------- the file

	protected void Load()
	{
		m_Cfg = new BotsConfig();
		bool loadedConfig = false;
		if (FileExist(FILE))
		{
			string err;
			BotsConfig loaded = new BotsConfig();
			if (JsonFileLoader<BotsConfig>.LoadFile(FILE, loaded, err))
			{
				m_Cfg = loaded;
				loadedConfig = true;
				CopyFile(FILE, DIR + "/bots_backup.json");
			}
			else
			{
				Print("[Bots] !!! bots.json has an error, it is kept as bots_broken.json: " + err);
				CopyFile(FILE, DIR + "/bots_broken.json");
			}
		}
		m_Cfg.Complete();
		Save();
		if (loadedConfig)
			PruneNavMaps();
	}

	protected bool Save()
	{
		m_FriendGroups = null;
		string err;
		if (JsonFileLoader<BotsConfig>.SaveFile(FILE, m_Cfg, err))
			return true;
		Print("[Bots] !!! cannot save bots.json: " + err);
		return false;
	}

	// ---------------------------------------------------------------- every second

	protected void Tick()
	{
		m_Time = GetGame().GetTickTime();
		// forget removed / dead bots
		for (int i = m_Alive.Count() - 1; i >= 0; i--)
		{
			if (!m_Alive[i] || !m_Alive[i].IsAlive())
				m_Alive.Remove(i);
		}
		array<Man> players = new array<Man>();
		GetGame().GetPlayers(players);
		UpdateNav(players);

		foreach (BotsCamp camp : m_Cfg.Camps)
		{
			BotsCampState st = State(camp);
			if (!camp.Enabled)
			{
				if (st.Active)
					Deactivate(st);
				continue;
			}
			float nearest = NearestPlayer(camp.Pos, players);
			if (!st.Active)
			{
				if (nearest <= m_Cfg.Global.SpawnDistance)
					Activate(camp, st);
				continue;
			}
			if (nearest > m_Cfg.Global.DespawnDistance)
			{
				Deactivate(st);
				continue;
			}
			UpdateFire(camp, st);
			// killed ones come back when their time is up and nobody is right at the camp
			foreach (BotsSlot slot : st.Slots)
			{
				if (slot.Bot && slot.Bot.IsAlive())
					continue;
				if (slot.Bot)
				{
					slot.Bot = null;
					slot.BackAt = m_Time + camp.RespawnMinutes * 60;
				}
				if (m_Time >= slot.BackAt && nearest > RESPAWN_CLEAR)
					SpawnSlot(camp, slot);
			}
			foreach (BotsDogSlot ds : st.Dogs)
			{
				if (ds.Dog && ds.Dog.IsAlive())
				{
					LeashGuard(ds.Dog, camp, players);
					continue;
				}
				if (ds.Dog)
				{
					Print("[Bots] camp " + camp.Id + ": a dog died");
					ds.Dog = null;          // the body stays (it can be skinned)
					ds.BackAt = m_Time + camp.RespawnMinutes * 60;
				}
				if (m_Time >= ds.BackAt && nearest > RESPAWN_CLEAR)
					SpawnDogSlot(camp, ds);
			}
		}

		for (int c = m_Corpses.Count() - 1; c >= 0; c--)
		{
			BotsCorpse body = m_Corpses[c];
			if (!body.Body)
			{
				// the body is gone some other way (an admin deleted it...): the weapon on the ground goes too
				if (body.Gun && body.Gun.GetHierarchyRoot() == body.Gun)
					GetGame().ObjectDelete(body.Gun);
				m_Corpses.Remove(c);
				continue;
			}
			if (m_Time >= body.RemoveAt)
			{
				// the weapon goes too, unless a player picked it up
				if (body.Gun)
				{
					EntityAI gunRoot = body.Gun.GetHierarchyRoot();
					if (gunRoot == body.Gun || gunRoot == body.Body)
						GetGame().ObjectDelete(body.Gun);
				}
				GetGame().ObjectDelete(body.Body);
				m_Corpses.Remove(c);
			}
		}
	}

	// a companion that guards the camp (not an animal: it cannot be led) and wandered off: back to the camp,
	// when no player is close enough to see it
	protected void LeashGuard(EntityAI e, BotsCamp camp, array<Man> players)
	{
		ZombieBase guard = ZombieBase.Cast(e);
		if (!guard || guard.m_BotsFaction < 0)
			return;
		if (BotsUtil.Dist2D(guard.GetPosition(), camp.Pos) < camp.Radius + 40)
			return;
		if (NearestPlayer(guard.GetPosition(), players) < 80 || NearestPlayer(camp.Pos, players) < 80)
			return;
		vector back = camp.Pos;
		back[1] = GetGame().SurfaceY(back[0], back[2]);
		guard.SetPosition(back);
	}

	protected float NearestPlayer(vector pos, array<Man> players)
	{
		float best = 1000000;
		foreach (Man man : players)
		{
			if (!man || !man.GetIdentity() || !man.IsAlive())
				continue;
			float d = BotsUtil.Dist2D(pos, man.GetPosition());
			if (d < best)
				best = d;
		}
		return best;
	}

	// ---------------------------------------------------------------- walk maps of the camps

	protected void PruneNavMaps()
	{
		string navDir = BotsNavGrid.DIR;
		string name;
		FileAttr attributes;
		FindFileHandle handle = FindFile(navDir + "/camp_*.txt", name, attributes, FindFileFlags.DIRECTORIES);
		if (!handle)
			return;
		array<string> obsolete = new array<string>();
		while (name != "")
		{
			if (attributes != FileAttr.DIRECTORY && name.Length() > 9)
			{
				string idText = name.Substring(5, name.Length() - 9);
				int campId = idText.ToInt();
				if (campId > 0 && name == "camp_" + campId + ".txt")
				{
					string path = navDir + "/" + name;
					if (BotsNavGrid.IsObsoleteCache(path, m_Cfg.Camp(campId)))
						obsolete.Insert(path);
				}
			}
			if (!FindNextFile(handle, name, attributes))
				break;
		}
		CloseFindFile(handle);
		foreach (string stale : obsolete)
		{
			if (DeleteFile(stale))
				Print("[Bots] removed obsolete walk map: " + stale);
			else
				Print("[Bots] could not remove obsolete walk map: " + stale);
		}
	}

	// the walk map of a camp (null while there is none yet)
	BotsNavGrid Nav(int campId)
	{
		BotsNavGrid nav;
		if (m_Nav.Find(campId, nav) && nav.Ready)
			return nav;
		return null;
	}

	// Build one map at a time, with a real player close enough to load the geometry.
	protected void UpdateNav(array<Man> players)
	{
		bool busy = false;
		foreach (int id, BotsNavGrid have : m_Nav)
		{
			if (have.Busy)
				busy = true;
		}
		foreach (BotsCamp camp : m_Cfg.Camps)
		{
			if (!camp.Enabled)
				continue;
			float want = Math.Clamp(camp.Radius + camp.Aggro, 20, 150);
			BotsNavGrid nav = null;
			if (m_Nav.Find(camp.Id, nav))
			{
				bool same = vector.Distance(nav.Center, camp.Pos) <= 1.0 && nav.R == Math.Round(want);
				if (!same)
				{
					nav.NavStop();
					m_Nav.Remove(camp.Id);
					continue;
				}
				if (nav.Ready || nav.Busy || GetGame().GetTime() < nav.RetryAt)
					continue;
			}
			if (!nav)
			{
				nav = new BotsNavGrid(camp.Id, camp.Pos, want);
				m_Nav.Set(camp.Id, nav);
				// Cached navigation does not depend on a nearby player or free camera.
				// Only new collision scans require the geometry to be active.
				if (nav.LoadSaved())
					continue;
			}
			if (busy || NearestPlayer(camp.Pos, players) > want + 60)
				continue;
			nav.NavStart();
			if (nav.Busy)
				busy = true;
		}
	}

	protected BotsCampState State(BotsCamp camp)
	{
		BotsCampState st;
		if (m_States.Find(camp.Id, st))
		{
			if (st.Slots.Count() == camp.Total() && st.Dogs.Count() == BotsUtil.ClampInt(camp.Dogs, 0, 10))
				return st;
			Deactivate(st);
		}
		st = new BotsCampState();
		st.CampId = camp.Id;
		for (int role = 0; role < BotsRoleId.COUNT; role++)
		{
			int n = BotsUtil.ClampInt(camp.Count(role), 0, 30);
			for (int k = 0; k < n; k++)
			{
				BotsSlot slot = new BotsSlot();
				slot.Role = role;
				st.Slots.Insert(slot);
			}
		}
		int dogs = BotsUtil.ClampInt(camp.Dogs, 0, 10);
		Print("[Bots] camp " + camp.Id + ": bots " + st.Slots.Count() + ", dogs " + dogs);
		for (int dg = 0; dg < dogs; dg++)
			st.Dogs.Insert(new BotsDogSlot());
		m_States.Set(camp.Id, st);
		return st;
	}

	protected void Activate(BotsCamp camp, BotsCampState st)
	{
		st.Active = true;
		foreach (BotsSlot slot : st.Slots)
		{
			if (m_Time >= slot.BackAt)
				SpawnSlot(camp, slot);
		}
		foreach (BotsDogSlot ds : st.Dogs)
		{
			if (m_Time >= ds.BackAt)
				SpawnDogSlot(camp, ds);
		}
	}

	// everyone went away: the living bots vanish (they come back when someone comes near)
	protected void Deactivate(BotsCampState st)
	{
		st.Active = false;
		PutOutFire(st);
		foreach (BotsSlot slot : st.Slots)
		{
			if (slot.Bot && slot.Bot.IsAlive())
				GetGame().ObjectDelete(slot.Bot);
			slot.Bot = null;
		}
		DeleteDogs(st);
	}

	protected void DeleteDogs(BotsCampState st)
	{
		foreach (BotsDogSlot ds : st.Dogs)
		{
			if (ds.Dog && ds.Dog.IsAlive())
				GetGame().ObjectDelete(ds.Dog);
			ds.Dog = null;
		}
	}

	// ---------------------------------------------------------------- camp life: the fire at night, shelter

	static bool Raining()
	{
		Weather w = GetGame().GetWeather();
		return w && w.GetRain() && w.GetRain().GetActual() > 0.4;
	}

	static bool EmissionNow()
	{
#ifdef EMISSIONS
		Emission_Server em = Emission_Server.Get();
		return em && em.IsActive();
#else
		return false;
#endif
	}

	// rain or an emission: the bots of the camps go under a roof
	static bool WantShelter()
	{
		return Raining() || EmissionNow();
	}

	// at night (no rain, no emission) a fire burns in the middle of the camp; by day it goes out
	protected void UpdateFire(BotsCamp camp, BotsCampState st)
	{
		bool want = GetGame().GetWorld().IsNight() && !WantShelter();
		if (!want)
		{
			PutOutFire(st);
			return;
		}
		Fireplace fp = Fireplace.Cast(st.Fire);
		if (!fp)
		{
			vector pos;
			if (!FireSpot(camp, pos))
				return;              // no open, flat place near the camp: no fire tonight
			// a fire of this camp left from before (a restart, the old fire burnt out): that one, not a new one
			fp = OldFire(pos);
			if (!fp)
				fp = Fireplace.Cast(GetGame().CreateObjectEx("Fireplace", pos, ECE_PLACE_ON_SURFACE | ECE_NOPERSISTENCY_WORLD));
			if (!fp)
				return;
			fp.SetLifetime(3600);
			st.Fire = fp;
			st.FirePos = pos;
		}
		if (fp.IsBurning())
			return;
		// fuel and a start (again, when the wood burnt down)
		ItemBase wood = ItemBase.Cast(fp.GetInventory().CreateAttachment("Firewood"));
		if (wood)
			wood.SetQuantity(wood.GetQuantityMax());
		fp.GetInventory().CreateAttachment("WoodenStick");
		fp.StartFire(true);
	}

	// fireplaces on the fire's place (always the same place for a camp): the first is kept, the rest removed
	protected Fireplace OldFire(vector pos)
	{
		array<Object> objs = new array<Object>();
		GetGame().GetObjectsAtPosition(pos, 2, objs, null);
		Fireplace keep = null;
		foreach (Object o : objs)
		{
			Fireplace f = Fireplace.Cast(o);
			if (!f)
				continue;
			if (!keep)
				keep = f;
			else
				GetGame().ObjectDelete(f);
		}
		return keep;
	}

	// the place for the fire: the camp's centre or the nearest place round it under the open sky (nothing
	// above: no roof, no platform, no tree), on flat ground the bots can walk to
	protected bool FireSpot(BotsCamp camp, out vector spot)
	{
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		array<float> radii = {0, 3, 6, 9, 13, 18, 24};
		foreach (float r : radii)
		{
			int dirs = 8;
			if (r == 0)
				dirs = 1;
			for (int k = 0; k < dirs; k++)
			{
				float ang = k * Math.PI2 / dirs;
				vector p = camp.Pos + Vector(Math.Cos(ang) * r, 0, Math.Sin(ang) * r);
				if (world && BotBrain.s_Filter)
				{
					vector onMesh;
					if (!world.SampleNavmeshPosition(p, 2, BotBrain.s_Filter, onMesh))
						continue;
					p = onMesh;
				}
				float ground = GetGame().SurfaceY(p[0], p[2]);
				if (Math.AbsFloat(p[1] - ground) > 0.4)
					continue;        // on a floor / a platform, not on the ground
				p[1] = ground;
				vector normal = GetGame().SurfaceGetNormal(p[0], p[2]);
				if (normal[1] < 0.93)
					continue;        // a slope
				if (!OpenSky(p))
					continue;
				spot = p;
				return true;
			}
		}
		return false;
	}

	// nothing above the place (3 rays a little apart, up to 40 m)
	protected bool OpenSky(vector p)
	{
		for (int i = 0; i < 3; i++)
		{
			vector from = p + Vector(0.6 * (i - 1), 0.4, 0.3 * (i - 1));
			vector to = from + Vector(0, 40, 0);
			vector contact;
			vector contactDir;
			int component;
			set<Object> hits = new set<Object>();
			if (DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, null, false, false, ObjIntersectGeom, 0.0))
				return false;
		}
		return true;
	}

	protected void PutOutFire(BotsCampState st)
	{
		if (st.Fire)
			GetGame().ObjectDelete(st.Fire);
		st.Fire = null;
	}

	// where the camp fire burns (for the bots that sit round it)
	bool CampFire(int campId, out vector pos)
	{
		BotsCampState st;
		if (!m_States.Find(campId, st) || !st.Fire)
			return false;
		Fireplace fp = Fireplace.Cast(st.Fire);
		if (!fp || !fp.IsBurning())
			return false;
		pos = st.FirePos;
		return true;
	}

	// ---------------------------------------------------------------- dogs

	protected void SpawnDogSlot(BotsCamp camp, BotsDogSlot ds)
	{
		ds.Dog = SpawnDog(camp);
		ds.BackAt = 0;
		if (!ds.Dog)
			ds.BackAt = m_Time + 300;
	}

	protected EntityAI SpawnDog(BotsCamp camp)
	{
		array<string> kinds = new array<string>();
		array<string> own = BotsUtil.List(camp.Companion);
		foreach (string ownKind : own)
		{
			string picked = BotsUtil.Pick(ownKind);
			if (picked != "")
				kinds.Insert(picked);
		}
		if (kinds.Count() > 0)
		{
			// the camp's own companion (a mutant...)
		}
		else if (camp.Faction % 2 == 0)
		{
			kinds.Insert("Animal_CanisFamiliaris_Dobermann_Vest");
			kinds.Insert("Animal_CanisFamiliaris_Dobermann_Brown");
		}
		else
		{
			kinds.Insert("Animal_CanisFamiliaris_Dobermann_Bloody");
			kinds.Insert("Animal_CanisFamiliaris_Dobermann_Skinny");
			kinds.Insert("Animal_CanisFamiliaris_Dobermann_Bald");
		}
		string kind = kinds.GetRandomElement();
		vector pos = camp.Pos;
		float ang = Math.RandomFloat(0, Math.PI2);
		float r = Math.RandomFloat(1, Math.Max(2, camp.Radius * 0.5));
		pos[0] = pos[0] + Math.Cos(ang) * r;
		pos[2] = pos[2] + Math.Sin(ang) * r;
		pos[1] = GetGame().SurfaceY(pos[0], pos[2]);
		EntityAI made = EntityAI.Cast(GetGame().CreateObject(kind, pos, false, true));
		if (!made)
		{
			Print("[Bots] !!! cannot create the companion " + kind + " (camp «" + camp.Name + "»): no such class?");
			return null;
		}
		AnimalBase dog = AnimalBase.Cast(made);
		if (dog)
		{
			dog.Bots_SetDog(new BotDog(dog, camp));
			Print("[Bots] camp " + camp.Id + ": a companion " + kind + " at " + pos.ToString());
			return dog;
		}
		ZombieBase guard = ZombieBase.Cast(made);
		if (guard)
		{
			// not an animal: it cannot be led, it guards the camp (the bots and it leave each other alone)
			guard.m_BotsFaction = camp.Faction;
			guard.m_BotsHome = camp.Pos;
			Print("[Bots] camp " + camp.Id + ": a companion " + kind + " (guards the camp) at " + pos.ToString());
			return guard;
		}
		Print("[Bots] !!! " + kind + " (camp «" + camp.Name + "») is neither an animal nor a mutant / infected: removed");
		GetGame().ObjectDelete(made);
		return null;
	}

	protected void SpawnSlot(BotsCamp camp, BotsSlot slot)
	{
		slot.Bot = SpawnBot(camp, slot.Role);
		slot.BackAt = 0;
		if (!slot.Bot)
			slot.BackAt = m_Time + 60;   // a broken class: try again later, do not spam
	}

	protected PlayerBase SpawnBot(BotsCamp camp, int role)
	{
		BotsFaction f = m_Cfg.Faction(camp.Faction);
		if (!f)
			return null;
		BotsRole cfg = f.Role(role);
		array<string> bodies = BotsUtil.List(f.Bodies);
		string body = "SurvivorM_Mirek";
		if (bodies.Count() > 0)
			body = BotsUtil.Pick(bodies.GetRandomElement());

		vector pos = camp.Pos;
		float ang = Math.RandomFloat(0, Math.PI2);
		float r = Math.RandomFloat(0, Math.Max(2, camp.Radius * 0.7));
		pos[0] = pos[0] + Math.Cos(ang) * r;
		pos[2] = pos[2] + Math.Sin(ang) * r;
		pos[1] = GetGame().SurfaceY(pos[0], pos[2]);
		if (GetGame().GetWaterDepth(pos) > 0.65)
		{
			for (int dryTry = 0; dryTry < 12; dryTry++)
			{
				float dryAngle = Math.RandomFloat(0, Math.PI2);
				float dryRadius = Math.RandomFloat(0, Math.Max(2, camp.Radius * 0.7));
				vector dryPos = camp.Pos + Vector(Math.Cos(dryAngle) * dryRadius, 0, Math.Sin(dryAngle) * dryRadius);
				dryPos[1] = GetGame().SurfaceY(dryPos[0], dryPos[2]);
				if (GetGame().GetWaterDepth(dryPos) <= 0.65)
				{
					pos = dryPos;
					break;
				}
			}
		}

		PlayerBase bot = PlayerBase.Cast(GetGame().CreateObject(body, pos, false, true, true));
		if (!bot && body != "SurvivorM_Mirek")
		{
			// a face class this server does not have: a default face instead of no bot
			Print("[Bots] !!! no character class " + body + " (camp «" + camp.Name + "», faction list of faces): SurvivorM_Mirek used instead");
			bot = PlayerBase.Cast(GetGame().CreateObject("SurvivorM_Mirek", pos, false, true, true));
		}
		if (!bot)
		{
			Print("[Bots] !!! cannot create a bot of class " + body + " (camp «" + camp.Name + "»): it must be a character class like SurvivorM_Mirek");
			return null;
		}
		bot.SetPosition(pos);
		bot.SetOrientation(Vector(Math.RandomFloat(0, 360), 0, 0));
		if (cfg)
			Dress(bot, cfg, camp);
		BotBrain brain = new BotBrain(bot, camp, role, cfg);
		bot.Bots_SetBrain(brain, camp.Faction);
		m_Alive.Insert(bot);
		brain.StartHighPost();
		return bot;
	}

	protected void Dress(PlayerBase bot, BotsRole cfg, BotsCamp camp)
	{
		array<string> gear = BotsUtil.List(cfg.Gear);
		foreach (string item : gear)
		{
			string cls = BotsUtil.Pick(item);
			if (cls == "")
				continue;
			if (!bot.GetInventory().CreateInInventory(cls))
				Print("[Bots] camp «" + camp.Name + "», " + cfg.Name + ": could not put on " + cls);
		}
		// several weapons (comma or |): each bot gets one of them
		string weaponList = cfg.Weapon;
		weaponList.Replace(",", "|");
		weaponList.Replace("\n", "|");
		bool oneWeapon = !weaponList.Contains("|");
		string weaponCls = BotsUtil.Pick(weaponList);
		if (weaponCls == "")
			return;
		EntityAI inHands = bot.GetHumanInventory().CreateInHands(weaponCls);
		Weapon_Base wpn = Weapon_Base.Cast(inHands);
		if (!wpn)
		{
			Print("[Bots] camp «" + camp.Name + "», " + cfg.Name + ": " + weaponCls + " is not a firearm (or no such class)");
			return;
		}
		array<string> atts = BotsUtil.List(cfg.Attachments);
		foreach (string att : atts)
		{
			string attCls = BotsUtil.Pick(att);
			if (attCls == "")
				continue;
			// with several weapons the attachments of the other ones simply do not go on (no log line)
			if (!wpn.GetInventory().CreateAttachment(attCls) && oneWeapon)
				Print("[Bots] camp «" + camp.Name + "», " + cfg.Name + ": " + attCls + " does not fit " + weaponCls);
		}
		FillWeapon(wpn, FitAmmo(wpn, cfg.Ammo));
	}

	// of the magazines / rounds written (comma or |), one that fits this weapon ("" = any that fits)
	static string FitAmmo(Weapon_Base wpn, string ammoField)
	{
		string norm = ammoField;
		norm.Replace(",", "|");
		norm.Replace("\n", "|");
		array<string> opts = new array<string>();
		norm.Split("|", opts);
		array<string> known = new array<string>();
		GetGame().ConfigGetTextArray("CfgWeapons " + wpn.GetType() + " magazines", known);
		array<string> rounds = new array<string>();
		GetGame().ConfigGetTextArray("CfgWeapons " + wpn.GetType() + " chamberableFrom", rounds);
		foreach (string rnd : rounds)
			known.Insert(rnd);
		array<string> fits = new array<string>();
		foreach (string opt : opts)
		{
			string want = opt.Trim();
			if (want == "")
				continue;
			string wantLow = want;
			wantLow.ToLower();
			foreach (string k : known)
			{
				string kLow = k;
				kLow.ToLower();
				if (kLow == wantLow)
				{
					fits.Insert(want);
					break;
				}
			}
		}
		if (fits.Count() == 0)
			return "";
		return fits.GetRandomElement();
	}

	// a full magazine (or the inner magazine / the chamber) and a round in the chamber
	static void FillWeapon(Weapon_Base wpn, string ammo)
	{
		if (!wpn)
			return;
		int mi = wpn.GetCurrentMuzzle();
		Magazine mag = wpn.GetMagazine(mi);
		if (mag)
		{
			mag.ServerSetAmmoCount(mag.GetAmmoMax());
			string chamberAmmo = ammo;
			if (chamberAmmo == "")
				chamberAmmo = mag.GetType();
			wpn.FillChamber(chamberAmmo);
			return;
		}
		if (!wpn.SpawnAmmo(ammo))
			wpn.SpawnAmmo();
	}

	// ---------------------------------------------------------------- events of the bots

	void Alert(int campId, EntityAI target, PlayerBase from)
	{
		BotsCampState st;
		if (!m_States.Find(campId, st))
			return;
		foreach (BotsSlot slot : st.Slots)
		{
			if (!slot.Bot || slot.Bot == from || !slot.Bot.IsAlive())
				continue;
			BotBrain brain = slot.Bot.Bots_GetBrain();
			if (brain)
				brain.OnAlert(target);
		}
	}

	void OnBotKilled(PlayerBase bot, Object killer)
	{
		m_Alive.RemoveItem(bot);
		// its place in the camp waits for the respawn time
		foreach (int campId, BotsCampState st : m_States)
		{
			foreach (BotsSlot slot : st.Slots)
			{
				if (slot.Bot != bot)
					continue;
				slot.Bot = null;
				int minutes = 20;
				BotsCamp camp = m_Cfg.Camp(campId);
				if (camp)
					minutes = camp.RespawnMinutes;
				slot.BackAt = GetGame().GetTickTime() + minutes * 60;
			}
		}
		BotsCorpse body = new BotsCorpse();
		body.Body = bot;
		body.Gun = bot.m_BotsGun;
		body.RemoveAt = GetGame().GetTickTime() + m_Cfg.Global.CorpseMinutes * 60;
		// a restart forgets this list: the game itself then removes the weapon lying on the ground
		// after the same time (taken by a player, it gets the normal lifetime again)
		if (body.Gun)
			body.Gun.SetLifetime(m_Cfg.Global.CorpseMinutes * 60 + 60);
		m_Corpses.Insert(body);
	}

	// ---------------------------------------------------------------- the VPP window

	protected bool IsAdmin(PlayerIdentity identity)
	{
		if (!identity || !GetPermissionManager())
			return false;
		return GetPermissionManager().VerifyPermission(identity.GetPlainId(), PERM_ADMIN, "", false);
	}

	void OnAdminRPC(PlayerBase p, PlayerIdentity sender, int op, ParamsReadContext ctx)
	{
		if (!IsAdmin(sender))
		{
			Msg(p, "Нет права " + PERM_ADMIN + " (VPP → Permission Editor)");
			return;
		}
		if (op == BotsMsg.REQUEST)
		{
			SendData(p);
			return;
		}
		if (op == BotsMsg.COPY_ME)
		{
			SendLoadout(p);
			return;
		}
		if (op == BotsMsg.SAVE_CAMP)
		{
			string campJson;
			int here;
			if (!BotsUtil.ReadText(ctx, campJson) || !ctx.Read(here))
				return;
			BotsCamp camp = new BotsCamp();
			string err;
			JsonSerializer js = new JsonSerializer();
			if (!js.ReadFromString(camp, campJson, err))
			{
				Msg(p, "Ошибка данных лагеря: " + err);
				return;
			}
			SaveCamp(p, camp, here == 1);
			return;
		}
		if (op == BotsMsg.DELETE_CAMP)
		{
			int delId;
			if (!ctx.Read(delId))
				return;
			BotsCamp gone = m_Cfg.Camp(delId);
			if (!gone)
				return;
			ResetCamp(delId);
			m_States.Remove(delId);
			m_Cfg.Camps.RemoveItem(gone);
			BotsNavGrid removedMap;
			if (m_Nav.Find(delId, removedMap))
			{
				removedMap.NavStop();
				m_Nav.Remove(delId);
			}
			if (Save())
				PruneNavMaps();
			Msg(p, "Лагерь «" + gone.Name + "» удалён");
			SendData(p);
			return;
		}
		if (op == BotsMsg.SAVE_FACTION)
		{
			string facJson;
			if (!BotsUtil.ReadText(ctx, facJson))
				return;
			BotsFaction fac = new BotsFaction();
			string ferr;
			JsonSerializer fjs = new JsonSerializer();
			if (!fjs.ReadFromString(fac, facJson, ferr))
			{
				Msg(p, "Ошибка данных фракции: " + ferr);
				return;
			}
			SaveFaction(p, fac);
			return;
		}
		if (op == BotsMsg.NEW_FACTION)
		{
			int copyId;
			if (!ctx.Read(copyId))
				return;
			NewFaction(p, copyId);
			return;
		}
		if (op == BotsMsg.DELETE_FACTION)
		{
			int delFac;
			if (!ctx.Read(delFac))
				return;
			DeleteFaction(p, delFac);
			return;
		}
		if (op == BotsMsg.SAVE_GLOBAL)
		{
			string gJson;
			if (!BotsUtil.ReadText(ctx, gJson))
				return;
			BotsGlobal glob = new BotsGlobal();
			string gerr;
			JsonSerializer gjs = new JsonSerializer();
			if (!gjs.ReadFromString(glob, gJson, gerr))
				return;
			glob.SpawnDistance = Math.Clamp(glob.SpawnDistance, 100, 3000);
			glob.DespawnDistance = Math.Max(glob.DespawnDistance, glob.SpawnDistance + 50);
			glob.CorpseMinutes = BotsUtil.ClampInt(glob.CorpseMinutes, 1, 600);
			glob.ForgetDistance = Math.Clamp(glob.ForgetDistance, 1, 5);
			glob.MutantRange = Math.Clamp(glob.MutantRange, 0, 300);
			glob.PsiDamage = Math.Clamp(glob.PsiDamage, 0, 100);
			glob.BulletDamage = Math.Clamp(glob.BulletDamage, 0, 300);
			glob.MutantDamage = Math.Clamp(glob.MutantDamage, 0, 3000);

			glob.FlashSeconds = Math.Clamp(glob.FlashSeconds, 0, 3600);
			m_Cfg.Global = glob;
			Save();
			Msg(p, "Общие настройки сохранены");
			SendData(p);
			return;
		}
		if (op == BotsMsg.RESPAWN_CAMP)
		{
			int resId;
			if (!ctx.Read(resId))
				return;
			ResetCamp(resId);
			Msg(p, "Лагерь заселён заново (боты появятся, когда игрок рядом)");
			return;
		}
		if (op == BotsMsg.TELEPORT)
		{
			int tpId;
			if (!ctx.Read(tpId))
				return;
			BotsCamp tp = m_Cfg.Camp(tpId);
			if (!tp)
				return;
			vector to = tp.Pos;
			to[0] = to[0] + tp.Radius + tp.Aggro + 20;
			to[1] = GetGame().SurfaceY(to[0], to[2]);
			p.SetPosition(to);
			Msg(p, "Вы у лагеря «" + tp.Name + "» (за пределом агрессии)");
			return;
		}
	}

	protected void SaveCamp(PlayerBase p, BotsCamp camp, bool here)
	{
		if (!m_Cfg.Faction(camp.Faction) && m_Cfg.Factions.Count() > 0)
			camp.Faction = m_Cfg.Factions[0].Id;
		camp.Radius = Math.Clamp(camp.Radius, 3, 300);
		camp.Aggro = Math.Clamp(camp.Aggro, 5, 500);
		camp.Riflemen = BotsUtil.ClampInt(camp.Riflemen, 0, 30);
		camp.Snipers = BotsUtil.ClampInt(camp.Snipers, 0, 30);
		camp.Heavies = BotsUtil.ClampInt(camp.Heavies, 0, 30);
		camp.Dogs = BotsUtil.ClampInt(camp.Dogs, 0, 10);
		camp.Grenadiers = 0;
		camp.RespawnMinutes = BotsUtil.ClampInt(camp.RespawnMinutes, 1, 1440);
		if (camp.Name == "")
			camp.Name = m_Cfg.FactionName(camp.Faction);
		BotsCamp old = null;
		if (camp.Id > 0)
			old = m_Cfg.Camp(camp.Id);
		if (here || (!old && camp.Pos == vector.Zero))
			camp.Pos = p.GetPosition();
		else if (old && camp.Pos == vector.Zero)
			camp.Pos = old.Pos;
		if (old)
		{
			ResetCamp(old.Id);
			m_States.Remove(old.Id);
			int at = m_Cfg.Camps.Find(old);
			m_Cfg.Camps.Set(at, camp);
		}
		else
		{
			camp.Id = m_Cfg.NextCampId;
			m_Cfg.NextCampId++;
			m_Cfg.Camps.Insert(camp);
		}
		BotsNavGrid previousMap;
		if (m_Nav.Find(camp.Id, previousMap))
		{
			int radius = Math.Round(Math.Clamp(camp.Radius + camp.Aggro, 20, 150));
			if (vector.Distance(previousMap.Center, camp.Pos) > 1.0 || previousMap.R != radius)
			{
				previousMap.NavStop();
				m_Nav.Remove(camp.Id);
			}
		}
		if (Save())
			PruneNavMaps();
		Msg(p, "Лагерь «" + camp.Name + "» сохранён (#" + camp.Id + ")");
		SendData(p, camp.Id);
	}

	// a new faction: the loadouts of another one to start with, no friends, the psi hurts it
	protected void NewFaction(PlayerBase p, int copyId)
	{
		BotsFaction src = m_Cfg.Faction(copyId);
		BotsFaction fac = new BotsFaction();
		if (src)
		{
			string srcJson;
			JsonSerializer cjs = new JsonSerializer();
			cjs.WriteToString(src, false, srcJson);
			string cerr;
			cjs.ReadFromString(fac, srcJson, cerr);
		}
		else
		{
			fac = BotsDefaults.MakeFaction(BotsFactionId.MILITARY);
		}
		fac.Id = m_Cfg.NextFactionId;
		m_Cfg.NextFactionId++;
		fac.Name = "Новая фракция " + fac.Id;
		fac.FriendGroups = "";
		fac.PsiImmune = false;
		fac.MobSafe = false;
		m_Cfg.Factions.Insert(fac);
		Save();
		Msg(p, "Фракция «" + fac.Name + "» создана: впишите название и настройки, сохраните");
		SendData(p);
	}

	protected void DeleteFaction(PlayerBase p, int id)
	{
		BotsFaction fac = m_Cfg.Faction(id);
		if (!fac)
			return;
		if (m_Cfg.Factions.Count() <= 1)
		{
			Msg(p, "Последнюю фракцию удалить нельзя");
			return;
		}
		foreach (BotsCamp camp : m_Cfg.Camps)
		{
			if (camp.Faction == id)
			{
				Msg(p, "Фракцию «" + fac.Name + "» занимает лагерь «" + camp.Name + "»: сначала смените ему фракцию");
				return;
			}
		}
		m_Cfg.Factions.RemoveItem(fac);
		Save();
		Msg(p, "Фракция «" + fac.Name + "» удалена");
		SendData(p);
	}

	protected void SaveFaction(PlayerBase p, BotsFaction fac)
	{
		BotsFaction old = m_Cfg.Faction(fac.Id);
		if (!old)
			return;
		if (fac.Name == "")
			fac.Name = old.Name;
		while (fac.Roles.Count() < BotsRoleId.COUNT)
			fac.Roles.Insert(old.Roles[fac.Roles.Count()]);
		foreach (BotsRole r : fac.Roles)
		{
			r.Health = Math.Clamp(r.Health, 10, 1000);
			r.Range = Math.Clamp(r.Range, 20, 1000);
			r.Accuracy = Math.Clamp(r.Accuracy, 0, 1);
		}
		int at = m_Cfg.Factions.Find(old);
		m_Cfg.Factions.Set(at, fac);
		Save();
		// the camps of this faction put on the new loadout
		foreach (BotsCamp camp : m_Cfg.Camps)
		{
			if (camp.Faction == fac.Id)
				ResetCamp(camp.Id);
		}
		Msg(p, "Фракция «" + fac.Name + "» сохранена, её лагеря обновлены");
		SendData(p);
	}

	// all bots of the camp go, the camp is filled again (now if a player is near)
	protected void ResetCamp(int campId)
	{
		BotsCampState st;
		if (!m_States.Find(campId, st))
			return;
		foreach (BotsSlot slot : st.Slots)
		{
			if (slot.Bot && slot.Bot.IsAlive())
				GetGame().ObjectDelete(slot.Bot);
			slot.Bot = null;
			slot.BackAt = 0;
		}
		DeleteDogs(st);
		foreach (BotsDogSlot dsr : st.Dogs)
			dsr.BackAt = 0;
		st.Active = false;
	}

	// ---------------------------------------------------------------- «как я»: the admin's loadout for a role

	protected void SendLoadout(PlayerBase p)
	{
		if (!p)
			return;
		// the weapon: in the hands, else the first one on the shoulder / back
		Weapon_Base wpn = Weapon_Base.Cast(p.GetHumanInventory().GetEntityInHands());
		array<EntityAI> worn = new array<EntityAI>();
		int n = p.GetInventory().AttachmentCount();
		for (int i = 0; i < n; i++)
		{
			EntityAI att = p.GetInventory().GetAttachmentFromIndex(i);
			if (!att)
				continue;
			if (!wpn && Weapon_Base.Cast(att))
			{
				wpn = Weapon_Base.Cast(att);
				continue;
			}
			worn.Insert(att);
		}
		// gear: the clothes first, then what is on them (pouches, a visor...), then what is inside
		array<string> clothes = new array<string>();
		array<string> inner = new array<string>();
		foreach (EntityAI w : worn)
		{
			clothes.Insert(w.GetType());
			AddInner(w, inner);
		}
		foreach (string it : inner)
		{
			if (clothes.Count() >= 60)
				break;
			clothes.Insert(it);
		}
		string weapon = "";
		string atts = "";
		string ammo = "";
		if (wpn)
		{
			weapon = wpn.GetType();
			int mi = wpn.GetCurrentMuzzle();
			int wn = wpn.GetInventory().AttachmentCount();
			for (int k = 0; k < wn; k++)
			{
				EntityAI wa = wpn.GetInventory().GetAttachmentFromIndex(k);
				if (!wa)
					continue;
				if (Magazine.Cast(wa))
				{
					ammo = wa.GetType();
					continue;
				}
				if (atts != "")
					atts += ", ";
				atts += wa.GetType();
			}
			Magazine mag = wpn.GetMagazine(mi);
			if (mag)
				ammo = mag.GetType();
			if (ammo == "" && !wpn.IsChamberEmpty(mi))
			{
				// a double barrel / bolt-action: the round in the chamber, as the box of rounds it comes from
				string bullet = wpn.GetChamberAmmoTypeName(mi);
				if (bullet != "")
					ammo = GetGame().ConfigGetTextOut("CfgAmmo " + bullet + " spawnPileType");
			}
		}
		string gear = "";
		foreach (string c : clothes)
		{
			if (gear != "")
				gear += ", ";
			gear += c;
		}
		ScriptRPC rpc = new ScriptRPC();
		rpc.Write(BotsMsg.LOADOUT);
		BotsUtil.WriteText(rpc, weapon);
		BotsUtil.WriteText(rpc, atts);
		BotsUtil.WriteText(rpc, ammo);
		BotsUtil.WriteText(rpc, gear);
		rpc.Send(p, BOTS_RPC, true, p.GetIdentity());
	}

	// the attachments and the cargo of a worn item (one level deeper too: the things in a pouch of a vest)
	protected void AddInner(EntityAI item, array<string> into, int depth = 0)
	{
		if (!item || depth > 1)
			return;
		GameInventory inv = item.GetInventory();
		if (!inv)
			return;
		int an = inv.AttachmentCount();
		for (int i = 0; i < an; i++)
		{
			EntityAI a = inv.GetAttachmentFromIndex(i);
			if (!a)
				continue;
			into.Insert(a.GetType());
			AddInner(a, into, depth + 1);
		}
		CargoBase cargo = inv.GetCargo();
		if (!cargo)
			return;
		int cn = cargo.GetItemCount();
		for (int c = 0; c < cn; c++)
		{
			EntityAI ci = cargo.GetItem(c);
			if (ci)
				into.Insert(ci.GetType());
		}
	}

	protected void SendData(PlayerBase p, int selectCamp = 0)

	{
		string json;
		JsonSerializer js = new JsonSerializer();
		js.WriteToString(m_Cfg, false, json);
		ScriptRPC rpc = new ScriptRPC();
		rpc.Write(BotsMsg.DATA);
		rpc.Write(selectCamp);
		BotsUtil.WriteText(rpc, json);
		rpc.Send(p, BOTS_RPC, true, p.GetIdentity());
	}

	protected void Msg(PlayerBase p, string text)
	{
		if (!p || !p.GetIdentity())
			return;
		ScriptRPC rpc = new ScriptRPC();
		rpc.Write(BotsMsg.MSG);
		rpc.Write(text);
		rpc.Send(p, BOTS_RPC, true, p.GetIdentity());
	}
};
