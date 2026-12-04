// The brain of one bot (server only): walks around its camp, notices players who come close, attacks them.
// It drives the character through the same input a player gives (HumanInputController overrides): move speed,
// aim change, raise the weapon; shots go through the vanilla WeaponManager.Fire.

class BotBrainState
{
	static const int PATROL = 0;
	static const int COMBAT = 1;
};

class BotBrain : Managed
{
	static const float TURN_SPEED = 320;     // degrees per second the aim may turn
	static const float THINK_TIME = 0.3;

	PlayerBase m_Bot;
	int m_CampId;
	int m_Faction;
	int m_Role;
	vector m_Home;
	float m_Radius;
	float m_Aggro;
	float m_Range;
	float m_Accuracy;
	string m_Ammo;

	int m_State;
	EntityAI m_Target;
	vector m_LastSeenPos;
	float m_SinceSeen;
	bool m_Sees;
	float m_ThinkIn;
	float m_KeepUpIn;

	// walking
	ref array<vector> m_Path = new array<vector>();
	int m_PathIdx;
	float m_WaitIn;
	vector m_StuckPos;
	float m_StuckCheckIn;
	int m_StuckCount;
	static ref PGFilter s_Filter;

	// aiming: the sign of the aim input is learned (if the aim goes the wrong way, the sign flips)
	float m_SignX = 1;
	float m_SignY = 1;
	float m_LastCmdX;
	float m_LastCmdY;
	float m_LastAimYaw;
	float m_LastAimPitch;
	int m_WrongX;
	int m_WrongY;
	int m_StillX;
	bool m_Reported;
	float m_AimErrYaw = 180;
	float m_AimErrPitch = 90;
	float m_AimingFor;

	// shooting
	float m_FireIn;
	int m_BurstLeft;
	float m_ShotGap;
	float m_ReloadIn = -1;
	vector m_Offset;

	void BotBrain(PlayerBase bot, BotsCamp camp, int role, BotsRole cfg)
	{
		m_Bot = bot;
		m_CampId = camp.Id;
		m_Faction = camp.Faction;
		m_Role = role;
		m_Home = camp.Pos;
		m_Radius = Math.Max(5, camp.Radius);
		m_Aggro = Math.Max(10, camp.Aggro);
		m_Range = 150;
		m_Accuracy = 0.6;
		if (cfg)
		{
			m_Range = Math.Max(20, cfg.Range);
			m_Accuracy = Math.Clamp(cfg.Accuracy, 0, 1);
			m_Ammo = BotsUtil.Pick(cfg.Ammo);
		}
		m_State = BotBrainState.PATROL;
		m_WaitIn = Math.RandomFloat(1, 6);
		m_ThinkIn = Math.RandomFloat(0, THINK_TIME);
		if (!s_Filter)
		{
			s_Filter = new PGFilter();
			int incl = PGPolyFlags.WALK | PGPolyFlags.DOOR | PGPolyFlags.INSIDE;
			int excl = PGPolyFlags.DISABLED | PGPolyFlags.SWIM | PGPolyFlags.SWIM_SEA | PGPolyFlags.CLIMB | PGPolyFlags.CRAWL | PGPolyFlags.JUMP_OVER | PGPolyFlags.JUMP_DOWN;
			s_Filter.SetFlags(incl, excl, 0);
		}
	}

	// ---------------------------------------------------------------- every frame (from the bot's CommandHandler)

	void Update(float dt)
	{
		if (!m_Bot || !m_Bot.IsAlive())
			return;
		HumanInputController hic = m_Bot.GetInputController();
		if (!hic)
			return;

		m_KeepUpIn -= dt;
		if (m_KeepUpIn <= 0)
		{
			m_KeepUpIn = 1;
			KeepUp();
		}
		m_ThinkIn -= dt;
		if (m_ThinkIn <= 0)
		{
			m_ThinkIn = THINK_TIME + Math.RandomFloat(0, 0.1);
			Think();
		}
		m_SinceSeen += dt;

		float speed = 0;
		bool raise = false;
		vector pos = m_Bot.GetPosition();
		float wantYaw = m_Bot.GetOrientation()[0];
		bool turn = false;
		float wantPitch = 0;
		bool pitch = false;

		if (m_State == BotBrainState.COMBAT && m_Target)
		{
			vector aimAt = AimPoint(m_Target);
			float dist = vector.Distance(pos, aimAt);
			if (m_Sees && dist <= m_Range)
			{
				// stand and shoot
				raise = true;
				vector shot = aimAt + m_Offset;
				vector eye = EyePos();
				vector toShot = shot - eye;
				wantYaw = toShot.VectorToAngles()[0];
				turn = true;
				float flat = Math.Sqrt(toShot[0] * toShot[0] + toShot[2] * toShot[2]);
				wantPitch = Math.Atan2(toShot[1], flat) * Math.RAD2DEG;
				pitch = true;
				if (dist < 6)
					speed = 0;
			}
			else
			{
				// go where it was seen last (snipers stay at the camp)
				vector toSeen = m_LastSeenPos - pos;
				float seenDist = BotsUtil.Dist2D(pos, m_LastSeenPos);
				if (m_Role != BotsRoleId.SNIPER && seenDist > 2)
				{
					wantYaw = toSeen.VectorToAngles()[0];
					turn = true;
					speed = 2;
					if (seenDist < 25)
					{
						speed = 1;
						raise = true;
					}
				}
				else if (m_Sees)
				{
					wantYaw = toSeen.VectorToAngles()[0];
					turn = true;
				}
			}
		}
		else
		{
			vector wp;
			if (NextWaypoint(pos, wp))
			{
				vector toWp = wp - pos;
				wantYaw = toWp.VectorToAngles()[0];
				turn = true;
				speed = 1;
				if (BotsUtil.Dist2D(pos, m_Home) > m_Radius + 10)
					speed = 2;       // back to the camp after a fight
			}
		}

		Aim(hic, dt, turn, wantYaw, pitch, wantPitch);
		// first turn, then walk (otherwise they walk sideways into walls)
		if (turn && Math.AbsFloat(m_AimErrYaw) > 50 && !raise)
			speed = 0;
		CheckStuck(dt, speed);

		hic.OverrideRaise(HumanInputControllerOverrideType.ENABLED, raise);
		hic.OverrideMovementSpeed(HumanInputControllerOverrideType.ENABLED, speed);
		hic.OverrideMovementAngle(HumanInputControllerOverrideType.ENABLED, 0);

		if (raise && m_Sees && m_State == BotBrainState.COMBAT)
		{
			m_AimingFor += dt;
			Shoot(dt);
		}
		else
		{
			m_AimingFor = 0;
			m_BurstLeft = 0;
		}
		Reload(dt);
	}

	// no hunger, no thirst, never knocked out: they fight until killed
	protected void KeepUp()
	{
		m_Bot.SetHealth("", "Shock", m_Bot.GetMaxHealth("", "Shock"));
		if (m_Bot.GetStatEnergy())
			m_Bot.GetStatEnergy().Set(m_Bot.GetStatEnergy().GetMax());
		if (m_Bot.GetStatWater())
			m_Bot.GetStatWater().Set(m_Bot.GetStatWater().GetMax());
	}

	// ---------------------------------------------------------------- looking around

	protected void Think()
	{
		BotsServer srv = BotsServer.Get();
		BotsGlobal g = null;
		if (srv)
			g = srv.Global();

		// the current target
		if (m_Target)
		{
			if (!IsValidTarget(m_Target))
			{
				DropTarget();
			}
			else
			{
				m_Sees = CanSee(m_Target);
				if (m_Sees)
				{
					m_LastSeenPos = m_Target.GetPosition();
					m_SinceSeen = 0;
				}
				float forgetMul = 1.6;
				if (g)
					forgetMul = g.ForgetDistance;
				float keep = Math.Max(m_Aggro * forgetMul, m_Range);
				float far = vector.Distance(m_Bot.GetPosition(), m_Target.GetPosition());
				float fromHome = BotsUtil.Dist2D(m_Bot.GetPosition(), m_Home);
				if (far > keep || m_SinceSeen > 25 || fromHome > m_Radius + keep)
					DropTarget();
			}
		}
		if (m_Target)
			return;

		// someone new: a player (or a bot of the other faction) close to the camp and in sight
		EntityAI best = null;
		float bestDist = 1000000;
		array<Man> players = new array<Man>();
		GetGame().GetPlayers(players);
		foreach (Man man : players)
		{
			PlayerBase pb = PlayerBase.Cast(man);
			if (!pb || !IsValidTarget(pb))
				continue;
			float d = vector.Distance(m_Bot.GetPosition(), pb.GetPosition());
			if (d > m_Aggro || d >= bestDist)
				continue;
			if (d > 12 && !CanSee(pb))
				continue;
			best = pb;
			bestDist = d;
		}
		if (srv && g && g.FightEachOther)
		{
			foreach (PlayerBase other : srv.AliveBots())
			{
				if (!other || other == m_Bot || !other.Bots_GetBrain())
					continue;
				if (other.Bots_GetBrain().m_Faction == m_Faction)
					continue;
				float od = vector.Distance(m_Bot.GetPosition(), other.GetPosition());
				if (od > m_Aggro || od >= bestDist)
					continue;
				if (!CanSee(other))
					continue;
				best = other;
				bestDist = od;
			}
		}
		if (best)
		{
			SetTarget(best);
			if (srv)
				srv.Alert(m_CampId, best, m_Bot);
		}
	}

	bool IsValidTarget(EntityAI t)
	{
		if (!t || !t.IsAlive() || t == m_Bot)
			return false;
		PlayerBase pb = PlayerBase.Cast(t);
		if (pb)
		{
			BotBrain other = pb.Bots_GetBrain();
			if (other)
				return other.m_Faction != m_Faction;
			if (!pb.GetIdentity())
				return false;            // quest givers and other characters without a player
			if (pb.IsUnconscious())
				return false;
		}
		return true;
	}

	void SetTarget(EntityAI t)
	{
		if (!IsValidTarget(t))
			return;
		if (m_Target == t)
			return;
		m_Target = t;
		m_State = BotBrainState.COMBAT;
		m_LastSeenPos = t.GetPosition();
		m_SinceSeen = 0;
		m_Sees = CanSee(t);
		m_FireIn = Math.RandomFloat(0.4, 1.2);   // a moment to react
		m_AimingFor = 0;
		NewOffset();
	}

	// a camp mate saw someone: everybody who can reach him joins (a sniper from his range)
	void OnAlert(EntityAI t)
	{
		if (m_Target || !IsValidTarget(t))
			return;
		float d = vector.Distance(m_Bot.GetPosition(), t.GetPosition());
		if (d > Math.Max(m_Range, m_Aggro * 1.5))
			return;
		SetTarget(t);
	}

	// shot at: shoot back at once
	void OnHit(EntityAI source)
	{
		if (!source)
			return;
		EntityAI shooter = EntityAI.Cast(source.GetHierarchyRootPlayer());
		if (!shooter)
			shooter = source;
		if (shooter == m_Bot)
			return;
		if (!IsValidTarget(shooter))
			return;
		if (m_Target && m_Sees && m_Target != shooter)
			return;
		m_Target = null;
		SetTarget(shooter);
		BotsServer srv = BotsServer.Get();
		if (srv)
			srv.Alert(m_CampId, shooter, m_Bot);
	}

	protected void DropTarget()
	{
		m_Target = null;
		m_Sees = false;
		m_State = BotBrainState.PATROL;
		m_Path.Clear();
		m_WaitIn = Math.RandomFloat(2, 5);
	}

	vector EyePos()
	{
		int head = m_Bot.GetBoneIndexByName("Head");
		if (head >= 0)
			return m_Bot.GetBonePositionWS(head);
		return m_Bot.GetPosition() + Vector(0, 1.6, 0);
	}

	protected vector AimPoint(EntityAI t)
	{
		// bones are known by characters and creatures (zombies), not by every entity
		int spine = -1;
		Human human = Human.Cast(t);
		DayZCreature creature = DayZCreature.Cast(t);
		if (human)
			spine = human.GetBoneIndexByName("Spine3");
		else if (creature)
			spine = creature.GetBoneIndexByName("Spine3");
		if (spine >= 0)
			return t.GetBonePositionWS(spine);
		return t.GetPosition() + Vector(0, 1.2, 0);
	}

	protected bool CanSee(EntityAI t)
	{
		vector from = EyePos();
		vector to = AimPoint(t);
		vector contact;
		vector contactDir;
		int component;
		set<Object> hits = new set<Object>();
		bool hit = DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, m_Bot, false, false, ObjIntersectView, 0.0);
		if (!hit)
			return true;
		for (int i = 0; i < hits.Count(); i++)
		{
			Object o = hits.Get(i);
			if (!o)
				continue;
			if (o == t)
				return true;
			EntityAI e = EntityAI.Cast(o);
			if (e && e.GetHierarchyRoot() == t)
				return true;
		}
		return vector.Distance(contact, to) < 0.8;
	}

	// ---------------------------------------------------------------- walking around the camp

	protected bool NextWaypoint(vector pos, out vector wp)
	{
		while (m_PathIdx < m_Path.Count())
		{
			wp = m_Path[m_PathIdx];
			if (BotsUtil.Dist2D(pos, wp) > 1.2)
				return true;
			m_PathIdx++;
		}
		if (m_Path.Count() > 0)
		{
			// arrived: stand a while
			m_Path.Clear();
			m_WaitIn = Math.RandomFloat(4, 15);
		}
		return false;
	}

	void TickWait(float dt)
	{
		if (m_State != BotBrainState.PATROL || m_Path.Count() > 0)
			return;
		m_WaitIn -= dt;
		if (m_WaitIn > 0)
			return;
		PlanPatrol();
	}

	protected void PlanPatrol()
	{
		vector from = m_Bot.GetPosition();
		vector to = m_Home;
		float dist = BotsUtil.Dist2D(from, m_Home);
		if (dist <= m_Radius + 10)
		{
			float ang = Math.RandomFloat(0, Math.PI2);
			float r = Math.RandomFloat(0.2, 1.0) * m_Radius;
			to[0] = m_Home[0] + Math.Cos(ang) * r;
			to[2] = m_Home[2] + Math.Sin(ang) * r;
		}
		to[1] = GetGame().SurfaceY(to[0], to[2]);
		m_Path.Clear();
		m_PathIdx = 0;
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		array<vector> found = new array<vector>();
		if (world && world.FindPath(from, to, s_Filter, found) && found.Count() > 0)
		{
			foreach (vector p : found)
				m_Path.Insert(p);
			m_PathIdx = 1;
		}
		else
		{
			m_Path.Insert(to);
		}
		m_WaitIn = Math.RandomFloat(4, 15);
	}

	protected void CheckStuck(float dt, float speed)
	{
		TickWait(dt);
		m_StuckCheckIn -= dt;
		if (m_StuckCheckIn > 0)
			return;
		m_StuckCheckIn = 2;
		vector pos = m_Bot.GetPosition();
		if (speed > 0 && BotsUtil.Dist2D(pos, m_StuckPos) < 0.4)
		{
			m_StuckCount++;
			if (m_StuckCount >= 2 && m_State == BotBrainState.PATROL)
			{
				// another way
				m_StuckCount = 0;
				m_Path.Clear();
				m_WaitIn = 0.5;
			}
		}
		else
		{
			m_StuckCount = 0;
		}
		m_StuckPos = pos;
	}

	// ---------------------------------------------------------------- aiming

	protected void Aim(HumanInputController hic, float dt, bool turn, float wantYaw, bool pitch, float wantPitch)
	{
		float aimYaw = -hic.GetHeadingAngle() * Math.RAD2DEG;
		float aimPitch = 0;
		HumanCommandWeapons hcw = m_Bot.GetCommandModifier_Weapons();
		if (hcw)
			aimPitch = hcw.GetBaseAimingAngleUD();

		// did the last input move the aim the way it was meant to?
		float movedX = BotsUtil.AngleDiff(aimYaw, m_LastAimYaw);
		if (Math.AbsFloat(m_LastCmdX) > 0.5)
		{
			if (movedX * m_LastCmdX < 0 && Math.AbsFloat(movedX) > 0.1)
				m_WrongX++;
			else if (movedX * m_LastCmdX > 0)
				m_WrongX = 0;
			if (Math.AbsFloat(movedX) < 0.02)
				m_StillX++;
			else
				m_StillX = 0;
			if (m_WrongX >= 8)
			{
				m_SignX = -m_SignX;
				m_WrongX = 0;
			}
		}
		float movedY = aimPitch - m_LastAimPitch;
		if (Math.AbsFloat(m_LastCmdY) > 0.5)
		{
			if (movedY * m_LastCmdY < 0 && Math.AbsFloat(movedY) > 0.1)
				m_WrongY++;
			else if (movedY * m_LastCmdY > 0)
				m_WrongY = 0;
			if (m_WrongY >= 8)
			{
				m_SignY = -m_SignY;
				m_WrongY = 0;
			}
		}

		float stepX = 0;
		m_AimErrYaw = 0;
		if (turn)
		{
			m_AimErrYaw = BotsUtil.AngleDiff(wantYaw, aimYaw);
			float maxStep = TURN_SPEED * dt;
			stepX = Math.Clamp(m_AimErrYaw * Math.Min(1, 12 * dt), -maxStep, maxStep);
			if (Math.AbsFloat(m_AimErrYaw) > 0.3 && Math.AbsFloat(stepX) < 0.3)
			{
				if (m_AimErrYaw > 0)
					stepX = Math.Min(0.3, m_AimErrYaw);
				else
					stepX = Math.Max(-0.3, m_AimErrYaw);
			}
		}
		float stepY = 0;
		m_AimErrPitch = 0;
		if (pitch)
		{
			m_AimErrPitch = Math.Clamp(wantPitch, -80, 80) - aimPitch;
			float maxStepY = TURN_SPEED * 0.5 * dt;
			stepY = Math.Clamp(m_AimErrPitch * Math.Min(1, 12 * dt), -maxStepY, maxStepY);
		}
		hic.OverrideAimChangeX(HumanInputControllerOverrideType.ENABLED, m_SignX * stepX * Math.DEG2RAD);
		hic.OverrideAimChangeY(HumanInputControllerOverrideType.ENABLED, m_SignY * stepY * Math.DEG2RAD);
		m_LastCmdX = stepX;
		m_LastCmdY = stepY;
		m_LastAimYaw = aimYaw;
		m_LastAimPitch = aimPitch;

		// the aim input does nothing on this server: turn the body directly
		if (m_StillX > 120 && turn)
		{
			if (!m_Reported)
			{
				m_Reported = true;
				Print("[Bots] the aim input does not turn the bots, turning them directly");
			}
			m_Bot.SetOrientation(Vector(wantYaw, 0, 0));
		}
	}

	// ---------------------------------------------------------------- shooting

	protected void NewOffset()
	{
		float dist = 50;
		if (m_Target)
			dist = vector.Distance(m_Bot.GetPosition(), m_Target.GetPosition());
		float spread = (1.0 - m_Accuracy) * 0.03 * dist + 0.1;
		m_Offset = Vector(Math.RandomFloat(-spread, spread), Math.RandomFloat(-spread, spread) * 0.7, Math.RandomFloat(-spread, spread));
	}

	protected void Shoot(float dt)
	{
		Weapon_Base wpn = Weapon_Base.Cast(m_Bot.GetHumanInventory().GetEntityInHands());
		if (!wpn || m_ReloadIn >= 0)
			return;
		float dist = 0;
		if (m_Target)
			dist = vector.Distance(m_Bot.GetPosition(), m_Target.GetPosition());
		if (m_Role == BotsRoleId.GRENADIER && dist < 20)
			return;                               // too close for a grenade
		bool aimed = Math.AbsFloat(m_AimErrYaw) < 4 && Math.AbsFloat(m_AimErrPitch) < 4;
		if (!aimed && m_AimingFor < 2.5)
			return;

		m_FireIn -= dt;
		if (m_FireIn > 0)
			return;
		if (!m_Bot.GetWeaponManager().CanFire(wpn))
			return;
		int mi = wpn.GetCurrentMuzzle();
		if (wpn.IsChamberEmpty(mi) || wpn.IsChamberFiredOut(mi) || wpn.IsJammed())
		{
			if (m_ReloadIn < 0)
				m_ReloadIn = Math.RandomFloat(2.5, 4);
			return;
		}
		m_Bot.GetWeaponManager().Fire(wpn);
		NewOffset();

		if (m_Role == BotsRoleId.SNIPER)
		{
			m_FireIn = Math.RandomFloat(2.5, 4.5);
			return;
		}
		if (m_Role == BotsRoleId.GRENADIER)
		{
			m_FireIn = Math.RandomFloat(4, 7);
			return;
		}
		if (m_BurstLeft <= 0)
			m_BurstLeft = Math.RandomIntInclusive(2, 5);
		m_BurstLeft--;
		if (m_BurstLeft > 0)
			m_FireIn = 0.12;
		else
			m_FireIn = Math.RandomFloat(0.8, 1.8);
	}

	// they never run dry: an empty gun is filled again after a short pause (like a reload)
	protected void Reload(float dt)
	{
		if (m_ReloadIn < 0)
			return;
		m_ReloadIn -= dt;
		if (m_ReloadIn > 0)
			return;
		m_ReloadIn = -1;
		Weapon_Base wpn = Weapon_Base.Cast(m_Bot.GetHumanInventory().GetEntityInHands());
		if (!wpn)
			return;
		BotsServer.FillWeapon(wpn, m_Ammo);
	}
};
