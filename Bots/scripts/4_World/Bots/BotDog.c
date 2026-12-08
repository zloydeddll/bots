// A camp's dog (a dobermann): it walks at the side of one of the bots (its handler) and goes for the same
// enemy as he does, biting at close range. The game's own animal mind is overridden the way the game's
// cinematic animal control does it: movement speed, heading and alert level are set every frame.

class BotDog : Managed
{
	AnimalBase m_Dog;
	int m_CampId;
	int m_Faction;
	vector m_Home;
	float m_Radius;

	PlayerBase m_Handler;
	float m_HandlerIn;
	float m_Side = 1;                 // left / right of the handler
	EntityAI m_Target;
	EntityAI m_OwnTarget;             // the one who hurt the dog
	float m_ThinkIn;
	float m_AttackIn;
	float m_BiteIn = -1;
	float m_Yaw;
	vector m_LastPos;
	bool m_HasLast;
	float m_DiagIn = 3;
	int m_DiagLeft = 8;

	ref array<vector> m_Path = new array<vector>();
	int m_PathIdx;
	vector m_PathGoal;
	float m_PathIn;

	void BotDog(AnimalBase dog, BotsCamp camp)
	{
		m_Dog = dog;
		m_CampId = camp.Id;
		m_Faction = camp.Faction;
		m_Home = camp.Pos;
		m_Radius = camp.Radius;
		if (Math.RandomFloat01() < 0.5)
			m_Side = -1;
		m_Yaw = dog.GetOrientation()[0];
	}

	// true: this frame is ours (the game's handler is skipped); false: the game handles it (death, a hit,
	// the end of an attack)
	bool Update(float dt, int cmd, bool finished)
	{
		if (!m_Dog || !m_Dog.IsAlive())
			return false;
		DayZAnimalInputController ic = m_Dog.GetInputController();
		if (!ic || ic.IsDead() || finished || m_Dog.m_DamageHitToProcess)
			return false;

		m_DiagIn -= dt;
		if (m_DiagIn <= 0 && m_DiagLeft > 0)
		{
			m_DiagIn = 10;
			m_DiagLeft--;
			string hName = "none";
			float hDist = -1;
			if (m_Handler)
			{
				hName = m_Handler.GetType();
				hDist = vector.Distance(m_Handler.GetPosition(), m_Dog.GetPosition());
			}
			string tName = "none";
			if (m_Target)
				tName = m_Target.GetType();
			Print("[Bots] dog diag camp " + m_CampId + " " + m_Dog.GetType() + " cmd " + cmd + " handler " + hName + " " + hDist + "m target " + tName + " pos " + m_Dog.GetPosition().ToString());
		}
		m_AttackIn -= dt;
		m_PathIn -= dt;
		m_ThinkIn -= dt;
		if (m_ThinkIn <= 0)
		{
			m_ThinkIn = 0.5;
			Think();
		}
		if (m_BiteIn >= 0)
		{
			m_BiteIn -= dt;
			if (m_BiteIn < 0)
				Bite();
		}

		vector pos = m_Dog.GetPosition();
		// the animal's own movement does not stop at walls: crossed one since the last frame - back
		if (m_HasLast && vector.Distance(m_LastPos, pos) > 0.02)
		{
			if (Solid(m_LastPos + Vector(0, 0.45, 0), pos + Vector(0, 0.45, 0)))
			{
				m_Dog.SetPosition(m_LastPos);
				pos = m_LastPos;
				m_Path.Clear();
				m_PathIn = 0;
			}
		}
		m_LastPos = pos;
		m_HasLast = true;
		float speed = 0;
		float wantYaw = m_Yaw;
		int alert = 0;
		float alertIn = 0;

		if (m_Target)
		{
			alert = 4;
			alertIn = 1;
			vector foePos = m_Target.GetPosition();
			float d = BotsUtil.Dist2D(pos, foePos);
			vector toFoe = foePos - pos;
			// up on a platform / a roof: the dog cannot reach him - it stands below and waits, no jumping
			// and snapping in the air (its bites then hit the bots standing round it)
			bool outOfReach = Math.AbsFloat(foePos[1] - pos[1]) > 1.3;
			if (outOfReach && d < 4)
			{
				wantYaw = toFoe.VectorToAngles()[0];
			}
			else if (d < 1.8)
			{
				wantYaw = toFoe.VectorToAngles()[0];
				if (cmd == DayZAnimalConstants.COMMANDID_MOVE && m_AttackIn <= 0 && Math.AbsFloat(BotsUtil.AngleDiff(wantYaw, m_Yaw)) < 40)
				{
					m_Dog.StartCommand_Attack();
					m_Dog.SignalAIAttackStarted();
					m_AttackIn = Math.RandomFloat(1.3, 1.9);
					m_BiteIn = 0.4;
				}
			}
			else
			{
				speed = 5;                      // a dog at full run
				wantYaw = WayYaw(pos, foePos);
			}
		}
		else
		{
			vector place = m_Home;
			float handlerYaw = m_Yaw;
			if (m_Handler)
			{
				// at the handler's side, a little behind
				vector hp = m_Handler.GetPosition();
				handlerYaw = m_Handler.GetOrientation()[0];
				vector fwd = Vector(handlerYaw, 0, 0).AnglesToVector();
				fwd[1] = 0;
				fwd.Normalize();
				vector side = Vector(fwd[2], 0, -fwd[0]);
				place = hp + side * (1.4 * m_Side) - fwd * 0.8;
				place[1] = GetGame().SurfaceY(place[0], place[2]);
			}
			float dp = BotsUtil.Dist2D(pos, place);
			float stopAt = 1.0;
			if (!m_Handler)
				stopAt = 4;
			if (dp > stopAt)
			{
				speed = 2;
				if (dp > 5)
					speed = 3;
				if (dp > 14)
					speed = 5;
				wantYaw = WayYaw(pos, place);
			}
			else
			{
				wantYaw = handlerYaw;           // standing: looks the way the handler looks
			}
		}

		// turn smoothly (an instant turn looks wrong)
		float diff = BotsUtil.AngleDiff(wantYaw, m_Yaw);
		float step = 300 * dt;
		if (speed >= 5)
			step = 500 * dt;
		m_Yaw = m_Yaw + Math.Clamp(diff, -step, step);
		if (m_Yaw > 180)
			m_Yaw -= 360;
		if (m_Yaw < -180)
			m_Yaw += 360;
		if (Math.AbsFloat(diff) > 100 && speed > 2)
			speed = 2;                          // a sharp turn: slower
		// a wall right ahead: no running into it (the path goes round, a new one is made)
		if (speed > 0)
		{
			vector ahead = Vector(m_Yaw, 0, 0).AnglesToVector();
			ahead[1] = 0;
			ahead.Normalize();
			vector feet = pos + Vector(0, 0.45, 0);
			if (Solid(feet, feet + ahead * 0.9))
			{
				speed = 0;
				m_Path.Clear();
				m_PathIn = 0;
				m_Yaw = m_Yaw + 35 * m_Side * dt * 4;   // turns along the wall until it is free
			}
		}

		ic.OverrideBehaviourSlot(true, DayZAnimalBehaviourSlot.NON_SPECIFIC_THREAT);
		if (speed > 0)
			ic.OverrideBehaviourAction(true, DayZAnimalBehaviourAction.TRAVELING_INPUT);
		else
			ic.OverrideBehaviourAction(true, DayZAnimalBehaviourAction.IDLE1_INPUT);
		ic.OverrideTurnSpeed(true, Math.PI2 / Math.Max(dt, 0.001));
		ic.OverrideMovementSpeed(true, speed);
		ic.OverrideHeading(true, m_Yaw * Math.DEG2RAD);
		ic.OverrideAlertLevel(true, alert > 0, alert, alertIn);
		return true;
	}

	protected void Think()
	{
		BotsServer srv = BotsServer.Get();
		// the handler: the nearest living bot of the camp (riflemen first)
		m_HandlerIn -= 0.5;
		if (!m_Handler || !m_Handler.IsAlive() || m_HandlerIn <= 0)
		{
			m_HandlerIn = 10;
			PlayerBase keep = m_Handler;
			if (keep && !keep.IsAlive())
				keep = null;
			m_Handler = keep;
			if (!m_Handler && srv && srv.AliveBots())
			{
				array<PlayerBase> all = srv.AliveBots();
				float best = 1000000;
				for (int i = 0; i < all.Count(); i++)
				{
					PlayerBase b = all.Get(i);
					if (!b || !b.IsAlive())
						continue;
					BotBrain bb = b.Bots_GetBrain();
					if (!bb || bb.m_CampId != m_CampId)
						continue;
					float d = vector.Distance(b.GetPosition(), m_Dog.GetPosition());
					if (bb.m_Role == BotsRoleId.SNIPER)
						d += 1000;
					if (d < best)
					{
						best = d;
						m_Handler = b;
					}
				}
			}
		}

		// the enemy: the handler's (or whoever bit... shot the dog)
		EntityAI want = null;
		if (m_Handler)
		{
			BotBrain hb = m_Handler.Bots_GetBrain();
			if (hb && hb.m_State == BotBrainState.COMBAT && hb.m_Target && hb.m_Target.IsAlive())
				want = hb.m_Target;
			if (want && BotBrain.HoldsFireAt(want, m_Faction))
				want = null;             // a hand up: the dog stays at the handler's side
		}
		if (!want && m_OwnTarget && m_OwnTarget.IsAlive())
			want = m_OwnTarget;
		if (want && BotBrain.Invisible(want))
			want = null;                 // an admin in VPP invisibility
		if (want)
		{
			float fromHome = BotsUtil.Dist2D(want.GetPosition(), m_Home);
			float fromDog = vector.Distance(want.GetPosition(), m_Dog.GetPosition());
			if (fromDog > 80 || fromHome > m_Radius + 120)
				want = null;
		}
		if (!want)
			m_OwnTarget = null;
		if (want != m_Target)
			m_Path.Clear();
		m_Target = want;
	}

	// the direction to go: along the navmesh (round fences and houses), straight when close
	protected float WayYaw(vector pos, vector goal)
	{
		vector straight = goal - pos;
		if (BotsUtil.Dist2D(pos, goal) < 6 && !Solid(pos + Vector(0, 0.45, 0), goal + Vector(0, 0.45, 0)))
			return straight.VectorToAngles()[0];   // close and nothing between: straight
		if (m_PathIn <= 0 || m_Path.Count() == 0 || BotsUtil.Dist2D(m_PathGoal, goal) > 3)
		{
			m_PathIn = 1.5;
			m_PathGoal = goal;
			m_Path.Clear();
			m_PathIdx = 0;
			AIWorld world = GetGame().GetWorld().GetAIWorld();
			if (world && BotBrain.s_Filter)
			{
				array<vector> found = new array<vector>();
				if (world.FindPath(pos, goal, BotBrain.s_Filter, found) && found.Count() > 1)
				{
					foreach (vector p : found)
						m_Path.Insert(p);
					m_PathIdx = 1;
				}
			}
		}
		while (m_PathIdx < m_Path.Count() && BotsUtil.Dist2D(pos, m_Path[m_PathIdx]) < 1.2)
			m_PathIdx++;
		if (m_PathIdx >= m_Path.Count())
			return straight.VectorToAngles()[0];
		vector toWp = m_Path[m_PathIdx] - pos;
		return toWp.VectorToAngles()[0];
	}

	// a wall, a fence, a house between (people, animals and gear do not count)
	protected bool Solid(vector from, vector to)
	{
		vector contact;
		vector contactDir;
		int component;
		set<Object> hits = new set<Object>();
		if (!DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, m_Dog, false, false, ObjIntersectGeom, 0.0))
			return false;
		for (int i = 0; i < hits.Count(); i++)
		{
			Object o = hits.Get(i);
			if (!o)
				continue;                 // the ground (a slope) is no wall
			if (o.IsMan() || DayZCreature.Cast(o))
				continue;
			if (o.IsInherited(ItemBase))
				continue;
			return true;
		}
		return false;
	}

	// the bite lands in the middle of the attack, if the enemy is still in reach
	protected void Bite()
	{
		if (!m_Target || !m_Target.IsAlive() || !m_Dog || !m_Dog.IsAlive())
			return;
		if (vector.Distance(m_Target.GetPosition(), m_Dog.GetPosition()) > 2.6)
			return;
		string zone = "";
		if (m_Target.IsMan())
		{
			float r = Math.RandomFloat01();
			if (r < 0.35)
				zone = "LeftLeg";
			else if (r < 0.7)
				zone = "RightLeg";
			else if (r < 0.85)
				zone = "LeftArm";
			else
				zone = "Torso";
		}
		vector at = m_Target.WorldToModel(m_Target.GetPosition() + Vector(0, 0.6, 0));
		m_Target.ProcessDirectDamage(DamageType.CLOSE_COMBAT, m_Dog, zone, "MeleeWolf", at, 1.0);
	}

	// hurt: goes for the attacker, and the handler hears about it too
	void OnHit(EntityAI source)
	{
		if (!source)
			return;
		EntityAI who = source.GetHierarchyRootPlayer();
		if (!who)
			who = source.GetHierarchyRoot();
		PlayerBase pb = PlayerBase.Cast(who);
		if (!pb || !pb.IsAlive())
			return;
		BotBrain other = pb.Bots_GetBrain();
		if (other && other.m_Faction == m_Faction)
			return;
		if (!other && !pb.GetIdentity())
			return;
		if (BotBrain.Invisible(pb))
			return;

		if (!other)
			BotBrain.EndPeace(pb);   // hurt the dog with a hand up: no peace any more
		if (!other && BotBrain.KpkFriendOf(pb, m_Faction))
			BotBrain.MarkTraitor(pb, m_Faction);   // one of the own group hurt the dog: an enemy for a while
		m_OwnTarget = pb;
		if (m_Handler && m_Handler.Bots_GetBrain())
			m_Handler.Bots_GetBrain().SetTarget(pb);
	}
}

modded class AnimalBase
{
	protected ref BotDog m_BotsDog;

	void Bots_SetDog(BotDog dog)
	{
		m_BotsDog = dog;
	}

	BotDog Bots_GetDog()
	{
		return m_BotsDog;
	}

	override bool ModCommandHandlerBefore(float pDt, int pCurrentCommandID, bool pCurrentCommandFinished)
	{
		if (m_BotsDog && GetGame().IsServer())
		{
			if (m_BotsDog.Update(pDt, pCurrentCommandID, pCurrentCommandFinished))
				return true;
		}
		return super.ModCommandHandlerBefore(pDt, pCurrentCommandID, pCurrentCommandFinished);
	}

	override void EEHitBy(TotalDamageResult damageResult, int damageType, EntityAI source, int component, string dmgZone, string ammo, vector modelPos, float speedCoef)
	{
		super.EEHitBy(damageResult, damageType, source, component, dmgZone, ammo, modelPos, speedCoef);
		if (m_BotsDog && GetGame().IsServer() && IsAlive())
			m_BotsDog.OnHit(source);
	}
}
