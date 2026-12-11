// The brain of one bot (server only): walks around its camp, notices players (and mutants) who come close,
// attacks them. It drives the character through the same input a player gives (HumanInputController overrides):
// move speed, aim change, raise the weapon; shots go through the vanilla WeaponManager.Fire.

class BotBrainState
{
	static const int PATROL = 0;
	static const int COMBAT = 1;
};

// what a fighting bot is doing besides shooting
class BotTactic
{
	static const int NONE = 0;     // stands and shoots / goes after the enemy
	static const int MOVE = 1;     // runs to a place (cover, hiding spot, the sniper's position)
	static const int COVER = 2;    // behind cover: ducks, stands up, fires a few shots, ducks again
	static const int HIDE = 3;     // badly hurt: hides where the enemy cannot see him, bandages a bit
	static const int HOLD = 4;     // the sniper on his position behind the others
};

class BotsClimbEntry
{
	vector Foot;
	vector Landing;
	float Yaw;
	int Expires;
};

class BotBrain : Managed
{
	static const float TURN_SPEED = 320;     // degrees per second the aim may turn
	static const float THINK_TIME = 0.3;
	static int s_Reports;                    // diagnostics printed (a few, not for every bot)
	static bool s_PathReported;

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
	float m_RaiseHold;
	int m_ThinkCount;

	// walking: a path over the navmesh (patrol point, or where the enemy was seen)
	ref array<vector> m_Path = new array<vector>();
	int m_PathIdx;
	vector m_PathGoal;
	float m_ReplanIn;
	float m_WaitIn;
	vector m_StuckPos;
	float m_StuckCheckIn;
	int m_StuckCount;
	int m_StuckTimes;                         // stuck again and again on the way to the same place
	float m_FeelIn;
	float m_AvoidFor;                        // > 0: walking round an obstacle in the direction m_AvoidYaw
	float m_AvoidYaw;
	bool m_NeedReplan;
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

	// tactics: cover, hiding when hurt, the sniper's place behind the others
	static const float LOW_HEALTH = 0.35;    // part of the health: below it the bot runs to hide
	int m_Tactic;
	int m_TacticAfter;                       // what MOVE turns into on arrival
	vector m_TacticPos;
	bool m_TacticPlanned;
	float m_TacticIn;                        // the next search for a place
	float m_MoveFor;
	float m_PhaseFor;                        // in cover: what is left of this peek / duck
	bool m_PeekUp;
	float m_UnseenUp;
	float m_CoverCheckIn;
	float m_HideFor;
	float m_HoldBlind;
	bool m_Hurt;                             // has run to hide (again only after healing)
	bool m_Crouched;

	// shooting
	float m_FireIn;
	float m_DeckFireRetryIn;
	int m_BurstLeft;
	float m_ReloadIn = -1;
	float m_BlockedFor;
	bool m_FireReported;
	vector m_Offset;

	float m_Toughness = 1;            // role health / 100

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
			string ammoList = cfg.Ammo;
			ammoList.Replace(",", "|");
			m_Ammo = BotsUtil.Pick(ammoList);
			m_Toughness = Math.Max(1, cfg.Health / 100);
		}
		m_State = BotBrainState.PATROL;
		m_WaitIn = Math.RandomFloat(1, 6);
		m_ThinkIn = Math.RandomFloat(0, THINK_TIME);
		if (!s_Filter)
		{
			// everything walkable, over fences and low walls too; no swimming / crawling
			s_Filter = new PGFilter();
			// low passages (crouch / crawl) are allowed: the bot ducks or goes prone where the way is low
			int excl = PGPolyFlags.DISABLED | PGPolyFlags.SWIM | PGPolyFlags.SWIM_SEA | PGPolyFlags.JUMP_DOWN;   // fences and low walls: over them (the bot vaults / climbs)
			s_Filter.SetFlags(PGPolyFlags.ALL, excl, PGPolyFlags.NONE);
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

		if (m_ClimbStarted)
		{
			if (m_Bot.GetCurrentCommandID() != DayZPlayerConstants.COMMANDID_MOVE)
				return;
			ResumeAfterClimb();
		}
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
		if (m_ThrowStage > 0)
		{
			ThrowStep(dt, hic);
			return;
		}
		if (m_Bot.GetCommand_Ladder())
		{
			LadderStep(dt, hic);
			return;
		}
		m_UpSearchIn -= dt;
		m_NavUpCool -= dt;
		m_SinceSeen += dt;
		m_ReplanIn -= dt;
		m_UnderFire -= dt;
		m_FlashIn -= dt;
		if (m_State == BotBrainState.COMBAT && m_Target)
		{
			m_FireIn = Math.Max(0, m_FireIn - dt);
			m_DeckFireRetryIn = Math.Max(0, m_DeckFireRetryIn - dt);
			Siege(dt);
			TryFlash();
		}

		float speed = 0;
		bool raise = false;
		m_AtStep = false;
		vector pos = m_Bot.GetPosition();
		float aboveGround = pos[1] - GetGame().SurfaceY(pos[0], pos[2]);
		m_UpBit = false;
		if (m_State == BotBrainState.COMBAT && m_Target)
		{
			float upBy = m_LastSeenPos[1] - pos[1];
			float upDist = BotsUtil.Dist2D(pos, m_LastSeenPos);
			m_UpBit = upBy > 0.5 && upDist < 25;   // he stands higher close by (a deck, a step, a platform)
		}
		float wantYaw = m_Bot.GetOrientation()[0];
		bool turn = false;
		float wantPitch = 0;
		bool pitch = false;
		bool walking = false;
		bool aimToShoot = false;
		bool fireFromAscent = false;

		bool crouch = false;
		bool postScanning = false;
		bool inDeepWater = m_Bot.IsSwimming() || DeepWater(pos);
		bool highPost = !inDeepWater && (m_Role == BotsRoleId.SNIPER || m_Role == BotsRoleId.RIFLEMAN) && MaintainHighPost(dt, pos);
		if (inDeepWater)
		{
			vector exitWater;
			if (FindWaterExit(pos, dt, exitWater))
			{
				speed = 2;
				wantYaw = (exitWater - pos).VectorToAngles()[0];
				turn = true;
			}
			m_Path.Clear();
			m_PathIdx = 0;
			m_NavUp = false;
			m_ReplanIn = 0;
			m_WaitIn = 0;
		}
		else if (highPost)
		{
			if (m_PostRecoveryFor > 0)
			{
				walking = true;
				speed = 1;
			}
			else if (m_Perched)
			{
				if (m_Target && m_Sees)
				{
					m_PostScanReady = false;
					vector postShot = AimPoint(m_Target) + m_Offset - EyePos();
					wantYaw = postShot.VectorToAngles()[0];
					wantPitch = Math.Atan2(postShot[1], Math.Max(0.1, BotsUtil.Dist2D(postShot, vector.Zero))) * Math.RAD2DEG;
					turn = true;
					pitch = true;
					raise = true;
				}
				else
				{
					wantYaw = ScanHighPost(dt);
					wantPitch = -3;
					turn = true;
					pitch = true;
					postScanning = true;
				}
			}
			else if (m_PostProvenClimb && m_ClimbPlan)
			{
				walking = true;
				speed = 2;
				m_ClimbGoFor += dt;
				float approachDistance = BotsUtil.Dist2D(pos, m_ClimbFoot);
				if (approachDistance < 2)
					speed = 1;
				if (m_ClimbGoFor > 18)
				{
					AbandonLift();
					RememberFailedPostEntrance();
				}
				else if (approachDistance < 0.5 && Math.AbsFloat(pos[1] - m_ClimbFoot[1]) < 0.7)
				{
					speed = 0;
					m_Path.Clear();
					wantYaw = m_LearnedClimbYaw;
					turn = true;
					if (Math.AbsFloat(BotsUtil.AngleDiff(wantYaw, m_Bot.GetOrientation()[0])) <= 12)
					{
						vector liftForward = Vector(wantYaw, 0, 0).AnglesToVector();
						if (!MateInLane(pos, liftForward, dt))
							StartLift(wantYaw);
					}
				}
				else if (m_Path.Count() == 0 && m_ReplanIn <= 0)
				{
					m_ReplanIn = 1;
					array<vector> entryApproach = new array<vector>();
					if (HighPostEntryPath(pos, m_ClimbFoot, entryApproach))
					{
						foreach (vector entryPoint : entryApproach)
							m_Path.Insert(entryPoint);
						m_PathIdx = 0;
						m_PathGoal = m_ClimbFoot;
					}
					else
					{
						AbandonLift();
						RememberFailedPostEntrance();
					}
				}
			}
			else if (m_NavUp)
			{
				walking = true;
				speed = 2;
				NavUpStep(dt, pos);
			}
			else if (m_LadderIdx >= 0)
			{
				walking = true;
				speed = 1;
				bool ladderBusy = PostLadderBusy();
				if (!ladderBusy)
					m_LadderApproachFor += dt;
				if (m_LadderApproachFor > 18)
				{
					m_LadderFailed = m_Ladder;
					ClearLadder();
					m_HighPostActive = false;
					m_HighPostRetry = 4;
				}
				else
				{
					speed = 0;
					m_Path.Clear();
					vector postLadder = m_LadderTop - pos;
					// Vertical ladders can have matching X/Z coordinates at their ends.
					if (BotsUtil.Dist2D(pos, m_LadderBottom) > 0.15)
						postLadder = m_LadderBottom - pos;
					wantYaw = postLadder.VectorToAngles()[0];
					turn = true;
					if (!ladderBusy && Math.AbsFloat(BotsUtil.AngleDiff(wantYaw, m_Bot.GetOrientation()[0])) < 25)
						TryLadder();
				}
			}
		}
		else if (m_State == BotBrainState.COMBAT && m_Target)
		{
			m_Suppressing = false;
			m_LeaderCheckIn -= dt;
			if (m_LeaderCheckIn <= 0)
			{
				m_SquadLeader = SquadLeader(pos);
				m_LeaderCheckIn = 0.4;
			}
			PlayerBase leader = m_SquadLeader;
			bool follow = false;
			bool hasAscent = m_NavUp || m_LadderIdx >= 0 || m_ClimbPlan;
			if (leader && leader.IsAlive())
			{
				float heightGap = Math.AbsFloat(leader.GetPosition()[1] - pos[1]);
				BotBrain leadBrain = leader.Bots_GetBrain();
				bool heavyLeads = leadBrain && leadBrain.m_Role == BotsRoleId.HEAVY;
				if (heavyLeads && heightGap <= 1.2 && (!m_Above || (!hasAscent && leadBrain.m_Path.Count() > 0)))
				{
					follow = true;
					if (hasAscent)
					{
						m_NavUp = false;
						m_ClimbPlan = false;
						ClearLadder();
						m_Path.Clear();
						m_ReplanIn = 0;
						hasAscent = false;
					}
				}
				else if (!heavyLeads && !m_Searching && !hasAscent && !m_Above)
					follow = heightGap < 0.8 || (m_FollowingLeader && heightGap < 1.2);
			}
			if (follow != m_FollowingLeader)
			{
				m_FollowingLeader = follow;
				m_FollowMoving = false;
				if (!hasAscent)
				{
					m_ReplanIn = 0;
					m_Path.Clear();
					m_AvoidFor = 0;
					m_Tactic = BotTactic.NONE;
					m_UpSearchIn = 0;
				}
			}
			if (!follow && !m_Searching && !m_Above && !hasAscent)
			{
				Tactics(dt, pos);
				UpdateEntry(dt, pos);
			}
			vector aimAt = AimPoint(m_Target);
			float dist = vector.Distance(pos, aimAt);
			if ((hasAscent || follow) && aboveGround > 1.5 && m_DeckFireRetryIn <= 0 && m_Sees && dist <= m_Range && m_Tactic != BotTactic.HIDE && HasGun())
			{
				// Fire from the landing while the target is exposed. Keep the route for when it goes out of sight.
				fireFromAscent = true;
				aimToShoot = true;
				m_NavUpStall = 0;
			}
			else if (m_Searching && !m_Above && !m_Sees && !follow)
			{
				SearchStep(dt, pos);
				walking = true;
				speed = 2;
				raise = true;
			}
			else if (follow)
			{
				vector leadPos = leader.GetPosition();
				float leadGap = BotsUtil.Dist2D(pos, leadPos);
				m_FollowMoving = leadGap > 3.1 || (m_FollowMoving && leadGap > 2.0);
				if (m_FollowMoving)
				{
					walking = true;
					speed = 2;
					if (m_DetourFor <= 0 && m_ReplanIn <= 0 && (m_Path.Count() == 0 || vector.Distance(m_PathGoal, leadPos) > 1.5))
						PlanPath(leadPos);
				}
				else
				{
					m_Path.Clear();
					m_AvoidFor = 0;
					vector coverAt = m_LastSeenPos + Vector(0, 1, 0);
					if (m_Sees)
						coverAt = aimAt + m_Offset;
					vector coverEye = EyePos();
					vector toCover = coverAt - coverEye;
					wantYaw = toCover.VectorToAngles()[0];
					wantPitch = Math.Atan2(toCover[1], Math.Max(0.1, BotsUtil.Dist2D(coverAt, coverEye))) * Math.RAD2DEG;
					turn = true;
					pitch = true;
					raise = true;
				}
			}
			else if (m_Role == BotsRoleId.HEAVY && aboveGround > 1.5 && !hasAscent && !m_Above && !m_Sees && BotsUtil.Dist2D(pos, m_LastSeenPos) > 2)
			{
				// Continue across the landing towards the last known position.
				m_ChaseHold = 0;
				m_Tactic = BotTactic.NONE;
				if (m_ReplanIn <= 0 && (m_Path.Count() == 0 || vector.Distance(m_PathGoal, m_LastSeenPos) > 1.0))
					PlanPath(m_LastSeenPos);
				walking = true;
				speed = 2;
			}
			else if (m_Tactic == BotTactic.MOVE && !m_Above)
			{
				// run to the cover / hiding spot / sniper position, the gun down (faster)
				if (!m_TacticPlanned)
				{
					m_TacticPlanned = true;
					PlanPath(m_TacticPos);
				}
				walking = true;
				speed = 1;         // to the next position: a steady walk with the gun up, not a run
				if (m_TacticAfter == BotTactic.HIDE || m_TacticAfter == BotTactic.HOLD || BotsUtil.Dist2D(pos, m_TacticPos) > 15)
					speed = 2;
				if (m_Rush)
					speed = 3;     // under fire in the open: sprint to the cover
			}
			else if (m_NavUp)
			{
				// the enemy up high and the navmesh knows a way up there (stairs, a ramp, a plank):
				// along it, running
				walking = true;
				speed = 2;
				if (m_Role == BotsRoleId.HEAVY)
					speed = 3;
				NavUpStep(dt, pos);
			}
			else if (m_ClimbPlan)
			{
				// up onto the platform / roof: to the foot of its edge, then up
				walking = true;              // (not standing: no aim pose, the climb needs the usual movement)
				speed = 2;
				m_ClimbGoFor += dt;
				if (BotsUtil.Dist2D(pos, m_ClimbFoot) < 2)
					speed = 1;
				float footReach = 0.9;
				if (m_LearnedClimb)
					footReach = 0.4;
				if (m_ClimbGoFor > 12)
				{
					m_ClimbFailed = m_ClimbTop;
					m_ClimbPlan = false;     // could not get to it
					m_Path.Clear();
					m_UpSearchIn = 0;
				}
				else if (BotsUtil.Dist2D(pos, m_ClimbFoot) < footReach && Math.AbsFloat(pos[1] - m_ClimbFoot[1]) < 0.8)
				{
					speed = 0;
					m_Path.Clear();
					vector toEdge = m_ClimbTop - pos;
					wantYaw = toEdge.VectorToAngles()[0];
					if (m_LearnedClimb)
						wantYaw = m_LearnedClimbYaw;
					turn = true;
					if (Math.AbsFloat(BotsUtil.AngleDiff(wantYaw, m_Bot.GetOrientation()[0])) <= 12)
					{
						vector takeoffDir = Vector(wantYaw, 0, 0).AnglesToVector();
						if (!MateInLane(pos, takeoffDir, dt))
							StartLift(wantYaw);
					}
				}
				else if (m_ReplanIn <= 0 && (m_Path.Count() == 0 || BotsUtil.Dist2D(m_PathGoal, m_ClimbFoot) > 1))
				{
					PlanPath(m_ClimbFoot);
					if (aboveGround < 1.5 && (m_Path.Count() == 0 || vector.Distance(m_Path[m_Path.Count() - 1], m_ClimbFoot) > 0.15))
						m_Path.Insert(m_ClimbFoot);
				}
			}
			else if (m_LadderIdx >= 0)
			{
				// the enemy is up on a platform: to the foot of the ladder, then up
				walking = true;              // (not standing still: no aim pose, the ladder needs the usual movement)
				speed = 2;
				m_LadderApproachFor += dt;
				if (m_LadderApproachFor > 30)
				{
					m_LadderFailed = m_Ladder;
					ClearLadder();
					m_Path.Clear();
					m_UpSearchIn = 0;
				}
				else if (BotsUtil.Dist2D(pos, m_LadderBottom) < 1.2 && Math.AbsFloat(pos[1] - m_LadderBottom[1]) < 1.2)
				{
					speed = 0;
					m_Path.Clear();
					vector toLadder = m_LadderTop - pos;
					wantYaw = toLadder.VectorToAngles()[0];
					turn = true;
					if (Math.AbsFloat(BotsUtil.AngleDiff(wantYaw, m_Bot.GetOrientation()[0])) < 25)
						TryLadder();
				}
				else if (m_Path.Count() == 0 || BotsUtil.Dist2D(m_PathGoal, m_LadderBottom) > 1)
				{
					PlanPath(m_LadderBottom);
					if (m_Path.Count() == 0)
						m_Path.Insert(m_LadderBottom);
				}
			}
			else if (m_Above && (!m_Sees || dist > m_Range))
			{
				vector toUpper = m_LastSeenPos - pos;
				wantYaw = toUpper.VectorToAngles()[0];
				turn = true;
				raise = true;
			}

			else if (m_Tactic == BotTactic.HIDE || (m_Tactic == BotTactic.COVER && !m_PeekUp))
			{
				// down behind the cover, facing the enemy
				crouch = true;
				vector toFoe = m_LastSeenPos - pos;
				wantYaw = toFoe.VectorToAngles()[0];
				turn = true;
			}
			else if (m_Sees && dist <= m_Range)
			{
				aimToShoot = true;
				if (m_Role == BotsRoleId.RIFLEMAN && m_Tactic == BotTactic.NONE)
					crouch = true;
				m_Path.Clear();
			}
			else if (m_Tactic == BotTactic.COVER || m_Tactic == BotTactic.HOLD)
			{
				// up in the cover / on the position, the enemy not in sight: look where he was
				raise = m_Tactic == BotTactic.COVER;
				vector toLast = m_LastSeenPos - pos;
				wantYaw = toLast.VectorToAngles()[0];
				turn = true;
			}
			else if (WantsSuppress(dt, pos))
			{
				// the heavy: keeps firing at the place the enemy vanished, a couple of seconds, then a few
				// steps on, and again
				raise = true;
				vector supAt = m_LastSeenPos + Vector(0, 1.1, 0) + m_Offset;
				vector supEye = EyePos();
				vector toSup = supAt - supEye;
				wantYaw = toSup.VectorToAngles()[0];
				turn = true;
				float supFlat = Math.Sqrt(toSup[0] * toSup[0] + toSup[2] * toSup[2]);
				wantPitch = Math.Atan2(toSup[1], supFlat) * Math.RAD2DEG;
				pitch = true;
				m_Path.Clear();
			}
			else if (m_ChaseHold > 0 && !m_Sees && !m_Above)
			{
				// the way to him leads nowhere (a fence, a closed yard): a position here, the gun at where
				// he is, instead of running up and down the wall
				m_ChaseHold -= dt;
				raise = true;
				vector toHeld = m_LastSeenPos - pos;
				wantYaw = toHeld.VectorToAngles()[0];
				turn = true;
				m_Path.Clear();
			}
			else if (m_Role != BotsRoleId.SNIPER && !m_Searching && BotsUtil.Dist2D(pos, ChaseGoal()) > 2)
			{
				ChaseProgress(dt, pos);
				// run where it was seen last, along the navmesh, each to his own side of it (no crowd);
				// the last metres walking with the weapon up (snipers stay at the camp)
				vector goal = ChaseGoal();
				// a new path only when the goal moved, or a clearly shorter one: otherwise, with the enemy
				// behind a long fence, the way flips from one end of it to the other and back (pacing)
				if (m_EntryStage == 2)
				{
					// through the door and inside: straight on (the navmesh would lead back out)
					if (m_Path.Count() == 0 || (m_PathIdx >= m_Path.Count() - 1 && BotsUtil.Dist2D(m_PathGoal, goal) > 1.5))
					{
						if (m_PathIdx >= m_Path.Count())
						{
							m_Path.Clear();
							m_PathIdx = 0;
						}
						m_Path.Insert(goal);
						m_PathGoal = goal;
					}
				}
				else if (m_DetourFor > 0 && m_Path.Count() > 0)
					m_ReplanIn = 1;      // round a wall the navmesh does not know: no new path now
				else if (m_Path.Count() == 0 || BotsUtil.Dist2D(m_PathGoal, goal) > 5)
					PlanPath(goal);
				else if (m_ReplanIn <= 0)
					ReplanIfBetter(goal);
				walking = true;
				speed = 2;
				raise = true;
				float toGoal = BotsUtil.Dist2D(pos, goal);
				if (toGoal > 90 && AheadOfGroup(pos) < 8)
					speed = 3;          // very far: running there
				if (BotsUtil.Dist2D(pos, m_LastSeenPos) < 6)
				{
					speed = 1;
					raise = true;
				}
				else if (AheadOfGroup(pos) > 14)
				{
					speed = 1;          // far ahead of the others: slower, so the group stays together
					raise = true;
				}
			}
			else if (m_Role != BotsRoleId.SNIPER && !m_Sees && !m_Above)
			{
				// where he was seen last and he is gone: combing the place round it, the gun up
				SearchStep(dt, pos);
				walking = true;
				speed = 2;
				raise = true;
			}
			else if (m_Sees)
			{
				vector toSeen = m_LastSeenPos - pos;
				wantYaw = toSeen.VectorToAngles()[0];
				turn = true;
			}
			if (aimToShoot)
			{
				vector toShot = ShotPoint() + m_Offset - EyePos();
				wantYaw = toShot.VectorToAngles()[0];
				wantPitch = Math.Atan2(toShot[1], Math.Max(0.1, BotsUtil.Dist2D(toShot, vector.Zero))) * Math.RAD2DEG;
				turn = true;
				pitch = true;
				raise = true;
			}
		}
		else
		{
			walking = true;
			speed = 1;
			if (BotsUtil.Dist2D(pos, m_Home) > m_Radius + 10)
				speed = 2;       // back to the camp after a fight
			LifeThink(dt, pos);
			if (m_Life != LIFE_PATROL)
			{
				if (m_Life == LIFE_SHELTER)
					speed = 2;   // out of the rain / the emission: hurrying
				if (BotsUtil.Dist2D(pos, m_LifeSpot) < 1.0)
				{
					walking = false;
					speed = 0;
					m_Path.Clear();
					if (m_Life == LIFE_FIRE)
					{
						// at the fire: facing it, sitting down
						vector toFire = m_FirePos - pos;
						wantYaw = toFire.VectorToAngles()[0];
						turn = true;
						if (m_SitFailed)
							crouch = true;   // the game would not let him sit: squats by the fire
						else if (Math.AbsFloat(BotsUtil.AngleDiff(wantYaw, m_Bot.GetOrientation()[0])) < 20)
							SitDown();
					}
				}
				else if (m_Path.Count() == 0 && m_LifeIn <= 0)
				{
					m_LifeIn = 3;
					PlanPath(m_LifeSpot);
				}
			}
		}
		if (m_Sitting)
		{
			// sitting at the fire: nothing else (the emote holds the pose)
			hic.OverrideRaise(HumanInputControllerOverrideType.ENABLED, false);
			hic.OverrideMovementSpeed(HumanInputControllerOverrideType.ENABLED, 0);
			return;
		}

		if (walking)
			OpenNearDoors(dt);
		if (walking)
		{
			if (m_DetourFor > 0)
			{
				m_DetourFor -= dt;
				m_NeedReplan = false;    // going round the end of the wall: the navmesh path would lead back into it
			}
			if (m_EntryStage == 2)
				m_NeedReplan = false;    // inside the house: no navmesh path out again
			if (m_NeedReplan && m_AvoidFor <= 0 && m_Path.Count() > 0)
			{
				m_NeedReplan = false;
				if (!m_NavUp)
					PlanPath(m_PathGoal);
			}
			vector wp;
			if (NextWaypoint(pos, wp))
			{
				vector toWp = wp - pos;
				float flatWp = Math.Max(0.5, BotsUtil.Dist2D(pos, wp));
				m_WpSlope = Math.Clamp(toWp[1] / flatWp, -1.2, 1.2);   // stairs, a ramp: up or down
				wantYaw = toWp.VectorToAngles()[0];
				if (m_PostRecoveryFor <= 0 && (!m_NavUp || m_HighPostActive) && aboveGround < 1.5)
					wantYaw = KeepApart(pos, wantYaw, dt);
				turn = true;
				// on the way up, at the foot of a step to climb: against it, no walking round it
				bool stepUp = m_NavUp && toWp[1] > 0.8 && BotsUtil.Dist2D(pos, wp) < 2.0;
				m_StepFor += dt;
				if (!stepUp)
					m_StepFor = 0;
				m_LowIn -= dt;
				if (m_LowIn <= 0)
				{
					m_LowIn = 0.2;
					int observedLow = LowAhead(wantYaw);
					if (observedLow == m_LowStance)
					{
						m_LowCandidate = observedLow;
						m_LowConfirm = 0;
					}
					else
					{
						if (observedLow != m_LowCandidate)
						{
							m_LowCandidate = observedLow;
							m_LowConfirm = 0;
						}
						m_LowConfirm++;
						int needed = 2;
						if (observedLow == 0)
							needed = 3;
						if (m_LowConfirm >= needed)
						{
							m_LowStance = observedLow;
							m_LowConfirm = 0;
						}
					}
				}
				bool postStep = m_HighPostActive && stepUp && m_PathIdx > 0;
				m_AtStep = stepUp && m_StepFor < 4 && (postStep || (m_LowStance == 0 && m_LowCandidate == 0));
				if (m_AtStep)
				{
					wantYaw = toWp.VectorToAngles()[0];
					speed = Math.Min(speed, 1);
					if (postStep)
					{
						speed = 0;
						m_LowStance = 0;
						m_LowCandidate = 0;
						m_LowConfirm = 0;
					}
				}
				// a wall / fence right ahead: walk round it
				m_FeelIn -= dt;
				if (m_FeelIn <= 0)
				{
					m_FeelIn = 0.25;
					if (m_AvoidFor <= 0 && m_DoorWait <= 0)
					{
						if (OpenDoorAhead(wantYaw))
						{
							m_DoorWait = 0.9;                // the door swings open: wait
						}
						else
						{
							bool blockedAhead = m_LowStance == 0 && m_LowCandidate == 0 && Blocked(wantYaw);
							bool canTryClimb = m_PostRecoveryFor <= 0 && (m_AtStep || (blockedAhead && (m_UpBit || ((!m_NavUp || m_HighPostActive) && aboveGround <= 1.5))));
							if (!m_ClimbPlan && canTryClimb && TryClimb(wantYaw))
								return;                      // let the climb command control movement
							if (blockedAhead && !m_AtStep && m_PostRecoveryFor <= 0)
							{
								if (aboveGround > 1.5)
								{
									if (m_DetourFor <= 0)
										StartDeckDetour(pos, wantYaw);
								}
								else if ((!m_NavUp || m_HighPostActive) && m_DetourFor <= 0 && (m_EntryStage == 2 || !StartDetour(pos, wantYaw)))
								{
									StartAvoid(wantYaw);
								}
							}
						}
					}
				}
				if (m_AvoidFor > 0)
				{
					m_AvoidFor -= dt;
					wantYaw = m_AvoidYaw;
					if (m_AvoidFor <= 0)
						m_NeedReplan = true;  // a new path from where it stands now
				}
			}
			else
			{
				speed = 0;
			}
		}

		if (m_ClimbStarted)
			return;
		bool prone = false;
		if (walking && m_LowCandidate > 0)
			speed = Math.Min(speed, 1);
		if (walking && !m_AtStep && m_LowStance > 0)
		{
			prone = m_LowStance == 2;
			crouch = !prone;
			speed = Math.Min(speed, 1);
		}
		if (m_DoorWait > 0)
		{
			m_DoorWait -= dt;
			speed = 0;
		}
		if (m_ClimbWait > 0)
			m_ClimbWait -= dt;
		Aim(hic, dt, turn, wantYaw, pitch, wantPitch, postScanning);
		// first turn, then walk (otherwise they walk sideways into walls)
		if (turn && Math.AbsFloat(m_AimErrYaw) > 45 && !raise)
			speed = 0;
		bool stalledAtEdge = false;
		if (walking && speed > 0 && (aboveGround > 1.5 || m_AtStep))
		{
			float bodyYaw = m_Bot.GetOrientation()[0];
			vector forward = Vector(bodyYaw, 0, 0).AnglesToVector();
			if ((turn && Math.AbsFloat(m_AimErrYaw) > 20) || MateInLane(pos, forward, dt))
			{
				speed = 0;
			}
			else if (aboveGround > 1.5)
			{
				vector nearStep = pos + forward * 0.45;
				vector nextStep = pos + forward * 0.8;
				float nearFloor;
				float nextFloor;
				bool nearSupport = FloorAt(nearStep[0], nearStep[2], pos[1] + 0.65, pos[1] - 0.85, nearFloor);
				bool nextSupport = FloorAt(nextStep[0], nextStep[2], pos[1] + 0.75, pos[1] - 0.85, nextFloor);
				stalledAtEdge = !nearSupport && !nextSupport;
				if (stalledAtEdge)
					speed = 0;
				else
				{
					float deckSpeed = 1;
					if (m_State == BotBrainState.COMBAT && speed > 1 && nearSupport && nextSupport && Math.AbsFloat(nextFloor - pos[1]) < 0.25)
					{
						vector jogStep = pos + forward * 1.3;
						float jogFloor;
						if (FloorAt(jogStep[0], jogStep[2], pos[1] + 0.25, pos[1] - 0.3, jogFloor))
							deckSpeed = 2;
					}
					speed = Math.Min(speed, deckSpeed);
				}
			}
		}
		if (!inDeepWater && walking && speed > 0)
		{
			vector waterAhead = pos + Vector(wantYaw, 0, 0).AnglesToVector() * 0.8;
			waterAhead[1] = pos[1] + m_WpSlope * 0.8;
			if (DeepWater(waterAhead))
			{
				speed = 0;
				m_BlockedAscent = waterAhead;
				m_BlockedAscentUntil = GetGame().GetTime() + 18000;
				m_Path.Clear();
				m_PathIdx = 0;
				m_NavUp = false;
				m_ReplanIn = 0;
				m_UpSearchIn = 0;
				m_WaitIn = 0;
			}
		}
		if (!inDeepWater)
		{
			if (m_HighPostActive && !m_Perched)
			{
				if (CheckHighPostMotion(dt, pos, walking, speed, wantYaw))
					speed = 0;
			}
			else
				CheckStuck(dt, speed, wantYaw, stalledAtEdge);
		}

		// in a fight the gun stays up the whole time (also crouched and on the run), and it is not lowered
		// for a short moment: every lowering and raising again is a long animation with the gun down
		if (m_State == BotBrainState.COMBAT && m_Target && m_Tactic != BotTactic.HIDE)
			raise = true;
		if (raise)
			m_RaiseHold = 5;
		else
			m_RaiseHold -= dt;
		bool preparingClimb = m_AtStep || (m_ClimbPlan && vector.Distance(pos, m_ClimbFoot) < 1.2);
		if (preparingClimb)
		{
			crouch = false;
			prone = false;
			m_LowIn = 0;
			m_LowStance = 0;
			 m_LowCandidate = 0;
			 m_LowConfirm = 0;
		}
		raise = m_RaiseHold > 0 && HasGun() && speed < 3 && !prone && !preparingClimb && !(walking && m_LowStance > 0) && !(m_HighPostActive && !m_Perched) && !inDeepWater;   // sprinting / crawling: the gun down
		if (m_ReloadIn >= 0 && m_State == BotBrainState.COMBAT && !walking)
			crouch = true;            // reloading: down on one knee, a smaller target
		bool aimPose = AimPose(raise && speed == 0 && !walking, crouch, dt);
		if (!aimPose)
			ApplyStance(crouch, raise, dt, prone);   // the aim command holds the pose itself
		hic.OverrideRaise(HumanInputControllerOverrideType.ENABLED, raise);   // held, not a click
		hic.OverrideMovementSpeed(HumanInputControllerOverrideType.ENABLED, speed);
		hic.OverrideMovementAngle(HumanInputControllerOverrideType.ENABLED, 0);

		if (raise && (m_Sees || m_Suppressing) && m_State == BotBrainState.COMBAT)
		{
			m_AimingFor += dt;
			Shoot(fireFromAscent);
		}
		else
		{
			m_AimingFor = 0;
			m_BurstLeft = 0;
			m_BlockedFor = 0;
		}
		Reload(dt);
		Diag(dt, raise, speed);
	}

	// a status line now and then (a bot that fights or has a player near), so the server log shows why
	// a bot does not shoot: the state, the target, sees, raised... At most 80 lines a server run.
	static int s_DiagLines;
	float m_DiagIn = 3;

	protected void Diag(float dt, bool raise, float speed)
	{
		m_DiagIn -= dt;
		if (m_DiagIn > 0 || s_DiagLines >= 80)
			return;
		m_DiagIn = 4;
		bool near = m_State == BotBrainState.COMBAT;
		float nearest = -1;
		array<Man> players = new array<Man>();
		GetGame().GetPlayers(players);
		foreach (Man man : players)
		{
			if (!man || !man.GetIdentity())
				continue;
			float pd = vector.Distance(m_Bot.GetPosition(), man.GetPosition());
			if (nearest < 0 || pd < nearest)
				nearest = pd;
		}
		if (nearest >= 0 && nearest < m_Aggro)
			near = true;
		if (!near)
			return;
		s_DiagLines++;
		string tgt = "none";
		float td = -1;
		if (m_Target)
		{
			tgt = m_Target.GetType();
			td = vector.Distance(m_Bot.GetPosition(), m_Target.GetPosition());
		}
		string wpnName = "nothing";
		string chamber = "";
		Weapon_Base wpn = Weapon_Base.Cast(m_Bot.GetHumanInventory().GetEntityInHands());
		if (wpn)
		{
			wpnName = wpn.GetType();
			int mi = wpn.GetCurrentMuzzle();
			chamber = " chamberEmpty=" + B(wpn.IsChamberEmpty(mi)) + " firedOut=" + B(wpn.IsChamberFiredOut(mi)) + " jammed=" + B(wpn.IsJammed());
		}
		else if (m_Bot.GetHumanInventory().GetEntityInHands())
		{
			wpnName = m_Bot.GetHumanInventory().GetEntityInHands().GetType();
		}
		string line = "[Bots] diag camp " + m_CampId + " role " + m_Role + " state " + m_State + " nearestPlayer " + Math.Round(nearest) + "m aggro " + m_Aggro;
		line += " target " + tgt + " " + Math.Round(td) + "m sees=" + B(m_Sees) + " wantRaise=" + B(raise) + " raised=" + B(m_Bot.IsRaised());
		line += " raiseDone=" + B(m_Bot.IsWeaponRaiseCompleted()) + " cmd " + m_Bot.GetCurrentCommandID() + " speed " + speed;
		line += " moveCmd=" + B(m_Bot.GetCommand_Move() != null) + " aimCmd=" + B(BotsAimCommand.Cast(m_Bot.GetCommand_Script()) != null) + " stance " + m_StanceIdx;
		line += " tactic " + m_Tactic + " crouched=" + B(m_Crouched) + " hp " + Math.Round(m_Bot.GetHealth("", "Health"));
		line += " aimErr " + Math.Round(m_AimErrYaw) + "/" + Math.Round(m_AimErrPitch) + " hands " + wpnName + chamber;
		line += " fireIn " + m_FireIn + " reloadIn " + m_ReloadIn + " rounds " + m_MagLeft + "/" + m_Capacity;
		line += " above=" + B(m_Above) + " ladder " + m_LadderIdx + " low " + m_LowStance;
		line += " navUp=" + B(m_NavUp) + " climb=" + B(m_ClimbPlan) + " knownClimb=" + B(m_ClimbPlan && m_LearnedClimb);
		line += " path " + m_PathIdx + "/" + m_Path.Count() + " climbTests " + m_ClimbTests + " last " + m_ClimbLast;
		Print(line);
	}

	// no hunger, no thirst, never knocked out: they fight until killed. The psi field hurts the military,
	// the Monolith does not feel it
	protected void KeepUp()
	{
		m_Bot.SetHealth("", "Shock", m_Bot.GetMaxHealth("", "Shock"));
		if (m_Bot.GetStatEnergy())
			m_Bot.GetStatEnergy().Set(m_Bot.GetStatEnergy().GetMax());
		if (m_Bot.GetStatWater())
			m_Bot.GetStatWater().Set(m_Bot.GetStatWater().GetMax());
		#ifdef PSIZONE
		BotsFaction psiFac = null;
		if (BotsServer.Get())
			psiFac = BotsServer.Get().FactionData(m_Faction);
		if (!psiFac || !psiFac.PsiImmune)
		{
			float psi = PsiAt(m_Bot.GetPosition());
			BotsServer psiSrv = BotsServer.Get();
			if (psi > 0 && psiSrv && psiSrv.Global().PsiDamage > 0)
				m_Bot.AddHealth("", "Health", -psiSrv.Global().PsiDamage * psi);
		}
		#endif
	}

	#ifdef PSIZONE
	// the psi strength at a point, read straight from the zones (works with any Psi Zone version)
	protected float PsiAt(vector pos)
	{
		if (!PsiZoneApi.IsRunning())
			return 0;
		PsiZone_Server psz = PsiZone_Server.Get();
		float pzNow = psz.Now();
		float pzEdge = psz.GetSettings().EdgeFade;
		float best = 0;
		foreach (PsiZoneData pz : psz.GetZones())
		{
			float field = pz.FieldAt(pos, pzNow, pzEdge);
			if (field <= 0)
				continue;
			float st = field * pz.Strength;
			if (st > best)
				best = st;
		}
		return best;
	}
	#endif

	// ---------------------------------------------------------------- looking around

	protected void Think()
	{
		m_ThinkCount++;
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
				bool vis = CanSee(m_Target);
				if (vis)
				{
					m_LastSeenPos = m_Target.GetPosition();
					m_SinceSeen = 0;
					m_Searching = false;
				}
				else
				{
					ShareIntel();
				}
				// up on a platform / roof: right under him (through the gaps of the floor) no standing and aiming
				// upwards - a way up to him, or a place farther off where he can really be shot
				vector current = m_Bot.GetPosition();
				float above = m_LastSeenPos[1] - current[1];
				float horizontal = BotsUtil.Dist2D(current, m_LastSeenPos);
				bool ascending = m_Above && (m_NavUp || m_LadderIdx >= 0 || m_ClimbPlan);
				float nearLevel = 0.8;
				if (current[1] - GetGame().SurfaceY(current[0], current[2]) > 1.5)
					nearLevel = 1.2;
				m_Above = above > 2.2 || (m_Above && above > nearLevel);
				m_Sees = vis;
				if (vis && m_Above && horizontal < above * 1.4)
				{
					float ground = GetGame().SurfaceY(current[0], current[2]);
					m_Sees = current[1] - ground > 1.5;
				}
				if (!m_Above && !m_HighPostActive)
				{
					if (!vis && !m_Searching && Math.AbsFloat(above) < 1.0 && horizontal < 8)
					{
						vector lastContact;
						if (!SolidHit(EyePos(), m_LastSeenPos + Vector(0, 1, 0), null, lastContact, true))
						{
							m_Searching = true;
							m_SearchFor = 0;
							m_ChaseHold = 0;
							m_Tactic = BotTactic.NONE;
							m_Path.Clear();
						}
					}
					if (ascending)
						m_Path.Clear();
					if (!m_TowerClimb)
						ClearLadder();
					m_NavUp = false;
					if (!m_ClimbForSniper)
						m_ClimbPlan = false;
				}
				else if (!m_HighPostActive && (!m_Sees || horizontal < 25))
				{
					PlanWayUp();
				}
				float forgetMul = 1.6;
				if (g)
					forgetMul = g.ForgetDistance;
				float keep = Math.Max(m_Aggro * forgetMul, m_Range);
				float far = vector.Distance(m_Bot.GetPosition(), m_Target.GetPosition());
				float fromHome = BotsUtil.Dist2D(m_Bot.GetPosition(), m_Home);
				float forget = 25;
				if (far < 35)
					forget = 70;      // hiding close by (in a house, behind a wall): they wait for him longer
				if (far > keep || m_SinceSeen > forget || fromHome > m_Radius + keep)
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
			if (!Hears(pb, d) && !CanSee(pb))
				continue;
			best = pb;
			bestDist = d;
		}
		if (srv && g && g.FightEachOther)
		{
			array<PlayerBase> alive = srv.AliveBots();
			int aliveCount = 0;
			if (alive)
				aliveCount = alive.Count();
			for (int ai = 0; ai < aliveCount; ai++)
			{
				PlayerBase other = alive.Get(ai);
				if (!other || other == m_Bot || !other.IsAlive())
					continue;
				BotBrain otherBrain = other.Bots_GetBrain();
				if (!otherBrain || otherBrain.m_Faction == m_Faction)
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
		// mutants and infected near the bot (looked for about once a second: a search around is not cheap)
		if (!best && g && g.MutantRange > 0 && m_ThinkCount % 3 == 0 && !MobSafe())
			best = FindMutant(g, bestDist);
		if (best)
		{
			SetTarget(best);
			if (srv)
				srv.Alert(m_CampId, best, m_Bot);
		}
	}

	// infected and mutants leave this faction alone, and it leaves them alone
	bool MobSafe()
	{
		BotsServer srv = BotsServer.Get();
		if (!srv)
			return false;
		BotsFaction fac = srv.FactionData(m_Faction);
		return fac && fac.MobSafe;
	}

	protected EntityAI FindMutant(BotsGlobal g, float maxDist)
	{
		array<Object> objs = new array<Object>();
		GetGame().GetObjectsAtPosition(m_Bot.GetPosition(), g.MutantRange, objs, null);
		array<string> keys = BotsUtil.List(g.MutantClasses);
		EntityAI found = null;
		float foundDist = maxDist;
		foreach (Object o : objs)
		{
			EntityAI e = EntityAI.Cast(o);
			if (!e || !e.IsAlive() || !IsMutant(e, keys))
				continue;
			float d = vector.Distance(m_Bot.GetPosition(), e.GetPosition());
			if (d >= foundDist)
				continue;
			if (d > 15 && !CanSee(e))
				continue;
			found = e;
			foundDist = d;
		}
		return found;
	}

	// infected always; animals / creatures whose class name has one of the words of «MutantClasses»
	protected bool IsMutant(EntityAI e, array<string> keys)
	{
		#ifdef PSIZONE
		if (PsiPhantom_Zombie.Cast(e))
			return false;                // a psi phantom is the player's hallucination
		#endif
		ZombieBase campGuard = ZombieBase.Cast(e);
		if (campGuard && campGuard.m_BotsFaction == m_Faction)
			return false;                // our own companion
		if (DayZInfected.Cast(e))
			return true;
		if (!DayZCreature.Cast(e))
			return false;
		AnimalBase campDog = AnimalBase.Cast(e);
		if (campDog && campDog.Bots_GetDog())
			return false;                // a camp's dog is no mutant
		string type = e.GetType();
		type.ToLower();
		foreach (string key : keys)
		{
			string k = key;
			k.ToLower();
			if (k != "" && type.Contains(k))
				return true;
		}
		return false;
	}

	bool IsValidTarget(EntityAI t)
	{
		if (!t || !t.IsAlive() || t == m_Bot)
			return false;
		if (!t.IsMan() && !DayZCreature.Cast(t))
			return false;                // a fire, a barbed wire, a car...: nothing to shoot at
		AnimalBase tDog = AnimalBase.Cast(t);
		if (tDog && tDog.Bots_GetDog() && tDog.Bots_GetDog().m_Faction == m_Faction)
			return false;                // our own camp's dog
		ZombieBase tGuard = ZombieBase.Cast(t);
		if (tGuard && tGuard.m_BotsFaction == m_Faction)
			return false;                // our own camp's companion mutant
		PlayerBase pb = PlayerBase.Cast(t);
		if (pb)
		{
			BotBrain other = pb.Bots_GetBrain();
			if (other)
				return other.m_Faction != m_Faction;
			if (!pb.GetIdentity())
				return false;            // quest givers and other characters without a player
			if (Invisible(pb))
				return false;            // an admin in VPP invisibility: not seen, not heard, not shot
			if (pb.IsUnconscious())
				return false;
			if (KpkFriend(pb))
				return false;            // a member of the own group in the KPK (ОКСОП / Монолит)
		}
		return true;
	}

	// VPPAdminTools invisibility (the admin's «Invisible»): the bots and their dogs do not notice him at all
	static bool Invisible(EntityAI t)
	{
		PlayerBase pb = PlayerBase.Cast(t);
		return pb && pb.GetIdentity() && pb.InvisibilityStatus();
	}

	// the KPK mod (if it is on the server): military bots spare the members of the military group (ОКСОП)

	// and the scientists, Monolith bots the members of Monolith (the group ids from the KPK settings)
	static ref map<string, int> s_Traitors;      // faction:steamId -> until (ms of game time)
	static const int TRAITOR_MS = 600000;        // 10 minutes

	static void MarkTraitor(PlayerBase pb, int faction)
	{
		if (!pb || !pb.GetIdentity())
			return;
		if (!s_Traitors)
			s_Traitors = new map<string, int>();
		string key = faction.ToString() + ":" + pb.GetIdentity().GetPlainId();
		int until;
		if (!s_Traitors.Find(key, until) || until < GetGame().GetTime())
			Print("[Bots] " + pb.GetIdentity().GetName() + " shot at his own (faction " + faction + "): an enemy for 10 minutes");
		s_Traitors.Set(key, GetGame().GetTime() + TRAITOR_MS);
	}

	static bool IsTraitor(PlayerBase pb, int faction)
	{
		if (!s_Traitors || !pb || !pb.GetIdentity())
			return false;
		int until;
		if (!s_Traitors.Find(faction.ToString() + ":" + pb.GetIdentity().GetPlainId(), until))
			return false;
		return until > GetGame().GetTime();
	}

	// a player with a hand raised (F1) or hands up: the bots stay on him (aim, follow) but do not shoot,
	// until 15 s after he lowers it; one shot at a bot ends it
	static ref map<string, int> s_PeaceUntil;
	static const int PEACE_MS = 15000;

	// only for one of the own KPK group (who angered the bots by mistake): strangers get no peace
	static bool HoldsFireAt(EntityAI t, int faction)
	{
		PlayerBase pb = PlayerBase.Cast(t);
		if (!pb || !pb.GetIdentity() || pb.Bots_GetBrain())
			return false;
		if (!KpkMemberOf(pb, faction))
			return false;
		if (!s_PeaceUntil)
			s_PeaceUntil = new map<string, int>();
		string id = pb.GetIdentity().GetPlainId();
		int now = GetGame().GetTime();
		EmoteManager em = pb.GetEmoteManager();
		if (em)
		{
			int gesture = em.Bots_Gesture();
			if (gesture == EmoteConstants.ID_EMOTE_GREETING || gesture == EmoteConstants.ID_EMOTE_SURRENDER)
			{
				int was;
				if (!s_PeaceUntil.Find(id, was) || was < now)
					Print("[Bots] " + pb.GetIdentity().GetName() + " raised a hand: the bots hold fire");
				s_PeaceUntil.Set(id, now + PEACE_MS);
				return true;
			}
		}
		int until;
		if (s_PeaceUntil.Find(id, until))
			return until > now;
		return false;
	}

	static void EndPeace(PlayerBase pb)
	{
		if (s_PeaceUntil && pb && pb.GetIdentity())
			s_PeaceUntil.Remove(pb.GetIdentity().GetPlainId());
	}

	static bool KpkFriendOf(PlayerBase pb, int faction)
	{
		if (IsTraitor(pb, faction))
			return false;                 // shot at the bots: no friend for now
		return KpkMemberOf(pb, faction);
	}

	// in the KPK group that is friendly to this bot faction (whatever he did)
	static bool KpkMemberOf(PlayerBase pb, int faction)
	{
#ifdef KPK
		KPK_Server kpk = KPK_Server.Get();
		if (!kpk || !kpk.m_Settings || !pb || !pb.GetIdentity())
			return false;
		KPK_Faction f = kpk.FactionOf(pb.GetIdentity().GetPlainId());
		if (!f || f.Id == "")
			return false;
		// the groups written at the faction in the Bots window (id or name)
		BotsServer srv = BotsServer.Get();
		if (!srv)
			return false;
		return srv.IsFriendGroup(faction, f.Id, f.Name);
#else
		return false;
#endif
	}

	bool KpkFriend(PlayerBase pb)
	{
		return KpkFriendOf(pb, m_Faction);
	}

	void SetTarget(EntityAI t)
	{
		if (!IsValidTarget(t))
			return;
		if (m_Target == t)
			return;
		StandUp();
		m_Life = LIFE_PATROL;
		m_Target = t;
		m_State = BotBrainState.COMBAT;
		m_LastSeenPos = t.GetPosition();
		m_LeaderCheckIn = 0;
		m_SquadLeader = null;
		m_FollowMoving = false;
		m_SinceSeen = 0;
		m_Sees = CanSee(t);
		// each bot runs to its own side of the enemy, not all into one point
		// its place in the group's line: to the side (left / right) and a bit behind (all from one side)
		m_ChaseOffset = Vector(Math.RandomFloat(-4, 4), 0, Math.RandomFloat(0, 3));
		m_Searching = false;
		m_Flanking = false;
		m_FlankIn = Math.RandomFloat(6, 12);
		m_FireIn = Math.RandomFloat(0.25, 0.65);
		m_DeckFireRetryIn = 0;
		if (m_Tactic != BotTactic.HIDE && !(m_Tactic == BotTactic.MOVE && m_TacticAfter == BotTactic.HIDE))
		{
			m_Tactic = BotTactic.NONE;
			m_TacticIn = Math.RandomFloat(0.5, 2.0);
		}
		m_AimingFor = 0;
		if (!m_HighPostActive)
			m_Path.Clear();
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

	// hit: shoot back at once (a player, a bot of the other faction or a mutant)
	void OnHit(EntityAI source)
	{
		if (!source)
			return;
		EntityAI shooter = source.GetHierarchyRootPlayer();
		if (!shooter)
			shooter = source.GetHierarchyRoot();
		if (!shooter || shooter == m_Bot)
			return;
		// one of the own KPK group shot at us: for a while he is an enemy too
		PlayerBase friendShooter = PlayerBase.Cast(shooter);
		if (friendShooter && !friendShooter.Bots_GetBrain())
			EndPeace(friendShooter);            // shot at us with a hand up: no peace any more
		if (friendShooter && !friendShooter.Bots_GetBrain() && KpkFriend(friendShooter))
			MarkTraitor(friendShooter, m_Faction);
		if (!IsValidTarget(shooter))
			return;
		TakeFire();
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
		if (m_HighPostActive)
		{
			m_Target = null;
			m_Sees = false;
			m_Above = false;
			m_Searching = false;
			m_State = BotBrainState.PATROL;
			m_RaiseHold = 0;
			return;
		}
		ClearLadder();
		m_NavUp = false;
		m_Searching = false;
		m_Flanking = false;
		m_HighGround = false;
		m_HouseHold = false;
		m_Perched = false;
		m_Above = false;
		m_FollowingLeader = false;
		m_FollowMoving = false;
		m_LeaderCheckIn = 0;
		m_SquadLeader = null;
		m_ClimbPlan = false;
		m_ClimbFailed = vector.Zero;
		m_BlockedAscentUntil = 0;
		m_Tactic = BotTactic.NONE;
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
		if (creature)
		{
			// a mutant of another mod (no such bone): the middle of its body, whatever its size
			vector box[2];
			if (t.GetCollisionBox(box))
				return t.ModelToWorld((box[0] + box[1]) * 0.5);
			return t.GetPosition() + Vector(0, 0.6, 0);
		}
		return t.GetPosition() + Vector(0, 1.2, 0);
	}

	// a ray from the eyes to the chest. The bot's own helmet / hood / weapon are stepped over (the ray started
	// inside the head and hit them, so nobody was ever «seen» farther than a few metres)
	// steps close by: on the same floor only (not on the roof above, not behind a floor), and a player
	// crouching or lying is heard much closer
	protected bool Hears(PlayerBase pb, float d)
	{
		float dy = Math.AbsFloat(pb.GetPosition()[1] - m_Bot.GetPosition()[1]);
		if (dy > 2.0)
			return false;
		float range = 12;
		if (pb.IsPlayerInStance(DayZPlayerConstants.STANCEMASK_PRONE | DayZPlayerConstants.STANCEMASK_RAISEDPRONE))
			range = 3;
		else if (pb.IsPlayerInStance(DayZPlayerConstants.STANCEMASK_CROUCH | DayZPlayerConstants.STANCEMASK_RAISEDCROUCH))
			range = 6;
		if (d > range)
			return false;
		// a wall between: steps are heard only half as far
		if (d > range * 0.5 && Blocks(EyePos(), pb.GetPosition() + Vector(0, 1.0, 0)))
			return false;
		return true;
	}

	// seeing = the view ray is free AND no wall / roof / floor of a building in the way (the view ray alone
	// passes through some roofs and floors of the map's buildings)
	protected bool CanSee(EntityAI t)
	{
		if (HeadInWall())
			return false;
		if (!CanSeeView(t))
			return false;
		if (BuildingBetween(t, AimPoint(t)))
			return false;
		// a second line, to his chest / hips: through the gaps of a plank wall one ray gets through,
		// two hardly ever (no «seeing» him through a wall)
		vector second = t.GetPosition() + Vector(0, 1.0, 0);
		if (BuildingBetween(t, second))
			return false;
		return !BushBetween(t);
	}

	// a bush between (not the one the bot stands in): no seeing and no shooting through it.
	// Bushes have no solid geometry, so they are looked for along the line by their size
	float m_BushIn;
	bool m_BushSaid;
	EntityAI m_BushFor;

	protected bool BushBetween(EntityAI t)
	{
		if (t == m_BushFor && m_BushIn > GetGame().GetTime())
			return m_BushSaid;
		m_BushFor = t;
		m_BushIn = GetGame().GetTime() + 400;
		m_BushSaid = BushOnLine(EyePos(), AimPoint(t));
		return m_BushSaid;
	}

	protected bool BushOnLine(vector a, vector b)
	{
		vector ab = b - a;
		float len2 = ab[0] * ab[0] + ab[2] * ab[2];
		if (len2 < 4)
			return false;
		float len = Math.Sqrt(len2);
		float steps = Math.Ceil(len / 5);
		array<Object> objs = new array<Object>();
		for (int i = 0; i <= steps; i++)
		{
			float fi = i;
			float frac = fi / steps;
			vector at = a + ab * frac;
			objs.Clear();
			GetGame().GetObjectsAtPosition(at, 4, objs, null);
			foreach (Object o : objs)
			{
				if (!o || !o.IsBush())
					continue;
				vector mm[2];
				o.ClippingInfo(mm);
				vector c = o.ModelToWorld((mm[0] + mm[1]) * 0.5);
				float halfW = Math.Min(mm[1][0] - mm[0][0], mm[1][2] - mm[0][2]) * 0.3;
				float halfH = (mm[1][1] - mm[0][1]) * 0.5;
				if (halfW < 0.3)
					continue;
				float u = ((c[0] - a[0]) * ab[0] + (c[2] - a[2]) * ab[2]) / len2;
				u = Math.Clamp(u, 0, 1);
				vector p = a + ab * u;
				if (BotsUtil.Dist2D(p, a) < 1.5)
					continue;                    // the bush the bot stands in / right at it
				if (BotsUtil.Dist2D(p, c) > halfW)
					continue;
				if (p[1] > c[1] + halfH * 0.85 || p[1] < c[1] - halfH)
					continue;                    // over the bush / under it
				return true;
			}
		}
		return false;
	}

	// the head poked through a wall (standing pressed to it): from the chest to the eyes there is a wall
	protected bool HeadInWall()
	{
		vector chest = m_Bot.GetPosition() + Vector(0, 1.1, 0);
		vector contact;
		return SolidHit(chest, EyePos(), null, contact);
	}

	protected bool BuildingBetween(EntityAI t, vector to)
	{
		vector contact;
		return SolidHit(EyePos(), to, t, contact, true);
	}

	// the first solid thing of the geometry between two points (people, animals, loot, cars and the bot's
	// own gear do not count)
	protected bool SolidHit(vector from, vector to, EntityAI t, out vector contact, bool sight = false)
	{
		m_SolidObj = null;
		for (int tries = 0; tries < 4; tries++)
		{
			vector contactDir;
			int component;
			set<Object> hits = new set<Object>();
			if (!DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, m_Bot, false, false, ObjIntersectGeom, 0.0))
				return false;
			if (hits.Count() == 0)
				return true;                  // terrain has no object in the hit list
			bool solid = false;
			for (int i = 0; i < hits.Count(); i++)
			{
				Object o = hits.Get(i);
				if (!o)
					continue;
				if (o == t)
					continue;
				EntityAI e = EntityAI.Cast(o);
				if (e && ((t && e.GetHierarchyRoot() == t) || e.GetHierarchyRoot() == m_Bot))
					continue;
				if (o.IsMan() || DayZCreature.Cast(o) || o.IsBush() || (!sight && (o.IsInherited(ItemBase) || o.IsTransport())))
					continue;
				solid = true;
				m_SolidObj = o;
			}
			if (solid)
				return true;
			vector dir = vector.Direction(from, to).Normalized();
			if (vector.Distance(from, contact) + 0.1 >= vector.Distance(from, to))
				return false;
			from = contact + dir * 0.1;
		}
		return false;
	}

	protected bool CanSeeView(EntityAI t)
	{
		vector to = AimPoint(t);
		vector from = EyePos();
		vector dir = vector.Direction(from, to).Normalized();
		from = from + dir * 0.05;   // from the eyes (0.4 m ahead was already behind a wall the bot leans on)
		// a player in a car: the ray hits the car, that is seeing him (the glass is no cover)
		Object veh = null;
		Human hum = Human.Cast(t);
		if (hum && hum.GetCommand_Vehicle())
			veh = hum.GetCommand_Vehicle().GetTransport();
		for (int tries = 0; tries < 4; tries++)
		{
			vector contact;
			vector contactDir;
			int component;
			set<Object> hits = new set<Object>();
			bool hit = DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, m_Bot, false, false, ObjIntersectView, 0.0);
			if (!hit)
				return true;
			bool own = false;
			for (int i = 0; i < hits.Count(); i++)
			{
				Object o = hits.Get(i);
				if (!o)
					continue;
				if (o == t || (veh && o == veh))
					return true;
				EntityAI e = EntityAI.Cast(o);
				if (e && e.GetHierarchyRoot() == t)
					return true;
				if (e && e.GetHierarchyRoot() == m_Bot)
					own = true;
			}
			if (!own)
				return false;
			from = contact + dir * 0.25;
		}
		return false;
	}

	// ---------------------------------------------------------------- tactics

	protected void Tactics(float dt, vector pos)
	{
		m_TacticIn -= dt;
		m_FlankIn -= dt;
		float maxHp = m_Bot.GetMaxHealth("", "Health");
		float hp = m_Bot.GetHealth("", "Health");
		float frac = 1;
		if (maxHp > 0)
			frac = hp / maxHp;
		float foeDist = BotsUtil.Dist2D(pos, m_Target.GetPosition());

		// badly hurt: run where the enemy cannot see, sit there a while
		bool hiding = m_Tactic == BotTactic.HIDE || (m_Tactic == BotTactic.MOVE && m_TacticAfter == BotTactic.HIDE);
		if (!m_Hurt && !hiding && frac < LOW_HEALTH && m_TacticIn <= 0)
		{
			m_TacticIn = 4;
			vector hideAt;
			if (FindCover(true, hideAt))
			{
				m_Hurt = true;
				GoTo(hideAt, BotTactic.HIDE);
				return;
			}
		}

		// shot at while standing in the open: to the nearest cover at once, sprinting
		if (m_UnderFire > 0 && m_RushIn <= 0 && (m_Tactic == BotTactic.NONE || (m_Tactic == BotTactic.HOLD && m_Role != BotsRoleId.SNIPER)))
		{
			m_RushIn = 4;
			vector coverAt;
			bool gotCover = FindCover(false, coverAt);
			if (gotCover && BotsUtil.Dist2D(pos, coverAt) > 1.5 && BotsUtil.Dist2D(pos, coverAt) < 9)
			{
				GoTo(coverAt, BotTactic.COVER);
				m_Rush = true;
				return;
			}
		}
		m_RushIn -= dt;
		if ((m_NavUp || m_TowerClimb) && m_Tactic == BotTactic.NONE)
			return;
		m_HighIn -= dt;                          // on the way up to him: no other position now

		if (m_Tactic == BotTactic.MOVE)
		{
			m_MoveFor += dt;
			bool arrived = BotsUtil.Dist2D(pos, m_TacticPos) < 1.3 || (m_TacticPlanned && m_Path.Count() == 0);
			if (arrived)
			{
				Arrive(m_TacticAfter);
			}
			else if (m_MoveFor > 15)
			{
				m_Tactic = BotTactic.NONE;    // could not get there
				m_TacticIn = 5;
			}
			else if (m_TacticAfter != BotTactic.HIDE && m_Sees && foeDist < 12)
			{
				m_Tactic = BotTactic.NONE;    // the enemy is right here: fight
				m_TacticIn = 6;
			}
			return;
		}

		if (m_Tactic == BotTactic.HIDE)
		{
			m_HideFor -= dt;
			if (frac < 0.6)
				m_Bot.AddHealth("", "Health", 1.5 * dt);    // bandages himself a bit
			if (m_HideFor <= 0 || foeDist < 5)
			{
				m_Tactic = BotTactic.NONE;
				m_TacticIn = 0.5;
				if (frac >= 0.5)
					m_Hurt = false;
			}
			return;
		}

		if (m_Tactic == BotTactic.COVER)
		{
			m_PhaseFor -= dt;
			if (m_PhaseFor <= 0)
			{
				m_PeekUp = !m_PeekUp;
				if (m_PeekUp)
					m_PhaseFor = Math.RandomFloat(2.0, 4.0);
				else
					m_PhaseFor = Math.RandomFloat(1.2, 2.5);
			}
			if (m_PeekUp && !m_Sees)
				m_UnseenUp += dt;
			else
				m_UnseenUp = 0;
			// pushing: after some seconds in a cover, forward to the next one (while the others cover him)
			m_CoverFor += dt;
			bool heavyPush = m_Role == BotsRoleId.HEAVY && foeDist > 7;
			if (m_Role != BotsRoleId.SNIPER && !m_Hurt && m_CoverFor > m_PushAfter && foeDist > 12 && !m_PeekUp && (MovingMates() < 1 || heavyPush))
			{
				m_CoverFor = 0;
				m_PushAfter = Math.RandomFloat(6, 10);
				if (m_Role == BotsRoleId.HEAVY)
					m_PushAfter = Math.RandomFloat(2.5, 4.5);   // the heavy goes in first
				vector nextAt;
				if (FindAdvance(nextAt))
				{
					GoTo(nextAt, BotTactic.COVER);
					return;
				}
			}
			m_CoverCheckIn -= dt;
			bool leave = m_UnseenUp > 6 || foeDist < 6;
			if (!leave && m_CoverCheckIn <= 0)
			{
				// the enemy went round: this cover no longer hides
				m_CoverCheckIn = 2;
				if (!Blocks(FoeEye(), pos + Vector(0, 0.9, 0)))
					leave = true;
			}
			if (leave)
			{
				m_Tactic = BotTactic.NONE;
				m_TacticIn = 0.5;
			}
			return;
		}

		if (m_Tactic == BotTactic.HOLD)
		{
			if (m_Sees)
				m_HoldBlind = 0;
			else
				m_HoldBlind += dt;
			float blindMax = 12;
			if (m_Perched)
				blindMax = 100000;            // up on a high place: stays there (no walking off the edge)
			else if (m_HouseHold)
				blindMax = 40;                // in a house: waits for him a while
			if (m_HoldBlind > blindMax)
			{
				m_Tactic = BotTactic.NONE;    // nothing to see from here: another position
				m_TacticIn = 0;
				m_HouseHold = false;
				m_HighGround = false;
			}
			return;
		}

		// NONE: look for a place now and then
		if (m_TacticIn > 0 || m_ClimbPlan)
			return;
		vector place;
		if (m_Role == BotsRoleId.SNIPER)
		{
			m_TacticIn = 10;
			if (foeDist < 15)
				return;
			// first a high place: a platform / roof near him with a view of the enemy
			vector perchTop;
			vector perchFoot;
			if (!m_Perched && !m_HighGround && m_HighIn <= 0)
			{
				m_HighIn = 20;
				if (TakeHighGround())
					return;
			}
			if (!m_Perched && FindHighPerch(perchTop, perchFoot))
			{
				StartClimbPlan(perchTop, perchFoot, true);
				return;
			}
			m_Perched = false;
			if (FindSniperSpot(place))
			{
				if (BotsUtil.Dist2D(pos, place) > 4)
					GoTo(place, BotTactic.HOLD);
				else
					Arrive(BotTactic.HOLD);
			}
			return;
		}
		m_TacticIn = 5;
		if (m_Role == BotsRoleId.HEAVY)
		{
			// the heavy closes in to his shotgun's distance, cover to cover (an enemy up high: straight at him)
			m_TacticIn = 3;
			if (m_Above)
				return;
			if (foeDist > 12 && FindAdvance(place))
				GoTo(place, BotTactic.COVER);
			return;
		}
		m_Flanking = false;
		if (!m_Sees && !m_Above && m_SinceSeen > 4 && m_FlankIn <= 0 && foeDist > 12 && foeDist < 80 && Flankers() < 1)
		{
			// he sits behind his cover: one of the riflemen goes round to his side, the others keep him busy
			m_FlankIn = Math.RandomFloat(20, 30);
			if (FindFlank(place))
			{
				m_Flanking = true;
				GoTo(place, BotTactic.HOLD);
				return;
			}
		}
		if (!m_HighGround && !m_Above && m_HighIn <= 0 && foeDist > 15 && foeDist < 120)
		{
			m_HighIn = Math.RandomFloat(25, 40);
			if (Math.RandomFloat01() < 0.5 && HighGrounders() < 2 && TakeHighGround())
				return;
		}
		if (!m_Sees || foeDist < 8 || foeDist > m_Range)
			return;
		if (foeDist > 12 && MovingMates() < 1 && FindAdvance(place))
			GoTo(place, BotTactic.COVER);         // pushing: the next cover on the way to the enemy
		else if (FindCover(false, place))
			GoTo(place, BotTactic.COVER);
	}

	protected void GoTo(vector place, int after)
	{
		m_Rush = false;
		m_Tactic = BotTactic.MOVE;
		m_TacticAfter = after;
		m_TacticPos = place;
		m_TacticPlanned = false;
		m_MoveFor = 0;
		m_Path.Clear();
	}

	protected void Arrive(int tactic)
	{
		m_CoverFor = 0;
		m_Rush = false;
		m_Tactic = tactic;
		m_Path.Clear();
		m_PeekUp = false;
		m_PhaseFor = Math.RandomFloat(0.8, 1.5);
		m_UnseenUp = 0;
		m_CoverCheckIn = 2;
		m_HoldBlind = 0;
		m_HideFor = Math.RandomFloat(15, 25);
	}

	// stance through the movement command: crouched / standing, weapon raised / down. The raise input alone
	// did not raise the weapon of the bots (the log showed wantRaise=yes raised=no), so the stance is forced
	// (the vanilla melee code raises the weapon the same way)
	int m_StanceIdx = -1;
	float m_AimPoseIn;
	float m_AimPoseWait;

	// the weapon up while standing still: our own aim command (BotsAimCommand), the game's movement otherwise.
	// true while the aim command runs
	protected bool AimPose(bool want, bool crouch, float dt)
	{
		m_AimPoseWait -= dt;
		BotsAimCommand aimCmd = BotsAimCommand.Cast(m_Bot.GetCommand_Script());
		if (aimCmd && aimCmd.m_Stop)
			return false;                                  // ending: the game starts its movement again
		if (!want)
		{
			m_AimPoseIn = 0;
			if (aimCmd)
			{
				aimCmd.m_Stop = true;
				aimCmd.SetFlagFinished(true);
				m_AimPoseWait = 0.4;
				m_StanceIdx = -1;
			}
			return false;
		}
		if (aimCmd)
		{
			aimCmd.m_Crouch = crouch;
			m_Crouched = crouch;
			return true;
		}
		// start it only from the usual movement, after standing still for a moment (no flicker)
		m_AimPoseIn += dt;
		if (m_AimPoseIn < 0.3 || m_AimPoseWait > 0)
			return false;
		if (m_Bot.GetCurrentCommandID() != DayZPlayerConstants.COMMANDID_MOVE)
			return false;
		HumanCommandMove cm = m_Bot.GetCommand_Move();
		if (cm && cm.IsChangingStance())
			return false;
		BotsAimCommand started = BotsAimCommand.Cast(m_Bot.StartCommand_ScriptInst(BotsAimCommand));
		if (!started)
			return false;
		started.m_Crouch = crouch;
		m_Crouched = crouch;
		return true;
	}

	protected bool HasGun()
	{
		return Weapon_Base.Cast(m_Bot.GetHumanInventory().GetEntityInHands()) != null;
	}
	float m_StanceAgain;

	protected void ApplyStance(bool crouch, bool raise, float dt, bool prone = false)
	{
		m_Crouched = crouch || prone;
		HumanCommandMove cm = m_Bot.GetCommand_Move();
		if (!cm)
		{
			m_StanceIdx = -1;
			return;
		}
		int want = DayZPlayerConstants.STANCEIDX_ERECT;
		if (prone)
			want = DayZPlayerConstants.STANCEIDX_PRONE;
		else if (crouch && raise)
			want = DayZPlayerConstants.STANCEIDX_RAISEDCROUCH;
		else if (crouch)
			want = DayZPlayerConstants.STANCEIDX_CROUCH;
		else if (raise)
			want = DayZPlayerConstants.STANCEIDX_RAISEDERECT;
		// the game drops the raised weapon of a bot at once: as soon as it is down while it should be up,
		// the stance is forced again (a short pause so the raise animation is not restarted every frame)
		m_StanceAgain -= dt;
		bool wrong = !prone && m_Bot.IsRaised() != raise;
		if (want == m_StanceIdx && !(wrong && m_StanceAgain <= 0))
			return;
		m_StanceIdx = want;
		m_StanceAgain = 1.5;    // the raise takes a while: forcing it again earlier only restarts it
		cm.ForceStance(want);
	}

	// where the enemy looks from
	protected vector FoeEye()
	{
		Human hum = Human.Cast(m_Target);
		if (hum)
		{
			int head = hum.GetBoneIndexByName("Head");
			if (head >= 0)
				return hum.GetBonePositionWS(head);
			return m_Target.GetPosition() + Vector(0, 1.6, 0);
		}
		if (DayZCreature.Cast(m_Target))
			return m_Target.GetPosition() + Vector(0, 1.0, 0);
		return m_Target.GetPosition() + Vector(0, 1.5, 0);
	}

	// something solid (a wall, a car, a hill) between the two points; people and animals are no cover
	protected bool Blocks(vector from, vector to)
	{
		vector dir = vector.Direction(from, to).Normalized();
		vector start = from + dir * 0.5;              // out of the enemy's own head
		vector contact;
		vector contactDir;
		int component;
		set<Object> hits = new set<Object>();
		if (!DayZPhysics.RaycastRV(start, to, contact, contactDir, component, hits, null, m_Bot, false, false, ObjIntersectView, 0.0))
			return false;
		if (hits.Count() == 0)
			return true;                              // the ground
		for (int i = 0; i < hits.Count(); i++)
		{
			Object o = hits.Get(i);
			if (!o || o.IsMan() || DayZCreature.Cast(o))
				continue;
			EntityAI e = EntityAI.Cast(o);
			if (e && (e.GetHierarchyRoot() == m_Bot || e.GetHierarchyRoot() == m_Target))
				continue;
			return true;
		}
		return false;
	}

	// a place near the bot. Cover: crouched the enemy cannot see him, standing he sees the enemy.
	// hide: not seen even standing, away from the enemy
	protected bool FindCover(bool hide, out vector spot)
	{
		vector pos = m_Bot.GetPosition();
		vector foePos = m_Target.GetPosition();
		vector eye = FoeEye();
		vector away = pos - foePos;
		away[1] = 0;
		away.Normalize();
		array<float> radii = new array<float>();
		if (hide)
		{
			radii.Insert(6);
			radii.Insert(10);
			radii.Insert(15);
			radii.Insert(20);
		}
		else
		{
			radii.Insert(3);
			radii.Insert(5);
			radii.Insert(8);
			radii.Insert(12);
		}
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		bool found = false;
		float best = -1000000;
		foreach (float r : radii)
		{
			for (int k = 0; k < 12; k++)
			{
				float ang = k * 30 + Math.RandomFloat(-10, 10);
				vector dir = Vector(ang, 0, 0).AnglesToVector();
				dir[1] = 0;
				dir.Normalize();
				if (hide && vector.Dot(dir, away) < -0.2)
					continue;                         // not towards the enemy
				vector cand = pos + dir * r;
				cand[1] = GetGame().SurfaceY(cand[0], cand[2]);
				if (world)
				{
					vector onMesh;
					if (!world.SampleNavmeshPosition(cand, 1.5, s_Filter, onMesh))
						continue;
					cand = onMesh;
				}
				float fd = BotsUtil.Dist2D(cand, foePos);
				if (fd < 6)
					continue;
				if (SpotTaken(cand, 2.5))
					continue;                         // a mate is there or runs there
				if (!hide && fd > m_Range * 0.9)
					continue;
				if (!Blocks(eye, cand + Vector(0, 0.9, 0)))
					continue;                         // crouched he would be seen
				if (hide)
				{
					if (!Blocks(eye, cand + Vector(0, 1.6, 0)))
						continue;
				}
				else if (Blocks(eye, cand + Vector(0, 1.55, 0)))
				{
					continue;                         // standing he could not shoot
				}
				float score = -r;
				// a fighting cover: not back, not far to the side (they keep the line, they do not scatter)
				float back = vector.Dot(dir, away);
				if (!hide && back > 0.3)
					continue;
				if (!hide)
					score = -r - back * r;
				if (hide)
					score = fd - r * 0.3;
				if (score > best)
				{
					best = score;
					spot = cand;
					found = true;
				}
			}
			if (found && !hide)
				return true;                          // the nearest cover is the best
		}
		return found;
	}

	// the sniper: behind his camp mates (seen from the enemy), from where he still sees the enemy
	protected bool FindSniperSpot(out vector spot)
	{
		vector centre = vector.Zero;
		int mates = 0;
		BotsServer srv = BotsServer.Get();
		if (srv)
		{
			array<PlayerBase> mates_all = srv.AliveBots();
			int matesCount = 0;
			if (mates_all)
				matesCount = mates_all.Count();
			for (int mi2 = 0; mi2 < matesCount; mi2++)
			{
				PlayerBase mate = mates_all.Get(mi2);
				if (!mate || mate == m_Bot || !mate.IsAlive())
					continue;
				BotBrain mb = mate.Bots_GetBrain();
				if (!mb || mb.m_CampId != m_CampId || mb.m_Role == BotsRoleId.SNIPER)
					continue;
				centre = centre + mate.GetPosition();
				mates++;
			}
		}
		if (mates > 0)
			centre = centre * (1.0 / mates);
		else
			centre = m_Home;
		vector foePos = m_Target.GetPosition();
		vector back = centre - foePos;
		back[1] = 0;
		if (back.Length() < 1)
			back = m_Bot.GetPosition() - foePos;
		back[1] = 0;
		back.Normalize();
		vector side = Vector(-back[2], 0, back[0]);
		vector eye = FoeEye();
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		bool found = false;
		for (int t = 0; t < 8; t++)
		{
			vector cand = centre + back * Math.RandomFloat(12, 25) + side * Math.RandomFloat(-10, 10);
			cand[1] = GetGame().SurfaceY(cand[0], cand[2]);
			if (world)
			{
				vector onMesh;
				if (!world.SampleNavmeshPosition(cand, 3, s_Filter, onMesh))
					continue;
				cand = onMesh;
			}
			float fd = BotsUtil.Dist2D(cand, foePos);
			if (fd > m_Range * 0.9 || fd < 15)
				continue;
			if (!found)
			{
				spot = cand;                          // at least behind the others
				found = true;
			}
			if (!Blocks(eye, cand + Vector(0, 1.5, 0)))
			{
				spot = cand;                          // and the enemy in sight
				return true;
			}
		}
		return found;
	}

	// ---------------------------------------------------------------- walking

	protected bool NextWaypoint(vector pos, out vector wp)
	{
		while (m_PathIdx < m_Path.Count())
		{
			wp = m_Path[m_PathIdx];
			float wpDy = wp[1] - pos[1];
			float upMax = 2.0;
			if (m_NavUp)
				upMax = 0.8;                     // on the way up: a step higher than that is climbed first
			float reach = 1.0;
			if (m_NavUp)
			{
				reach = 0.55;
				if (m_HighPostActive && pos[1] - GetGame().SurfaceY(pos[0], pos[2]) < 1.5)
					reach = 1.0;
				int nextWaypoint = m_PathIdx + 1;
				if (nextWaypoint < m_Path.Count())
				{
					vector after = m_Path[nextWaypoint];
					if (after[1] > wp[1] + 0.8)
						reach = 0.45;            // reach the foot before turning towards the climb
				}
			}
			if (m_ClimbPlan && m_PathIdx == m_Path.Count() - 1)
				reach = 0.35;
			if (BotsUtil.Dist2D(pos, wp) > reach || wpDy > upMax)
				return true;                     // (right under a point up on a floor: not there yet)
			m_PathIdx++;
		}
		if (m_Path.Count() > 0)
		{
			m_Path.Clear();
			if (m_State == BotBrainState.PATROL)
				m_WaitIn = Math.RandomFloat(4, 15);   // arrived: stand a while
		}
		return false;
	}

	protected void TickWait(float dt)
	{
		if (m_HighPostActive || m_State != BotBrainState.PATROL || m_Path.Count() > 0 || m_Life != LIFE_PATROL)
			return;
		m_WaitIn -= dt;
		if (m_WaitIn > 0)
			return;
		PlanPatrol();
	}

	// a patrol point the bot can really walk to (not inside a house or behind a wall with no way round)
	protected void PlanPatrol()
	{
		m_WaitIn = Math.RandomFloat(4, 15);
		vector from = m_Bot.GetPosition();
		float dist = BotsUtil.Dist2D(from, m_Home);
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		for (int t = 0; t < 8; t++)
		{
			vector to = m_Home;
			if (dist <= m_Radius + 10 || t > 0)
			{
				float ang = Math.RandomFloat(0, Math.PI2);
				float r = Math.RandomFloat(0.2, 1.0) * m_Radius;
				to[0] = m_Home[0] + Math.Cos(ang) * r;
				to[2] = m_Home[2] + Math.Sin(ang) * r;
			}
			to[1] = GetGame().SurfaceY(to[0], to[2]);
			if (DeepWater(to))
				continue;
			if (!world)
			{
				PlanPath(to);
				return;
			}
			vector onMesh;
			if (!world.SampleNavmeshPosition(to, 2, s_Filter, onMesh))
				continue;
			if (BotsUtil.Dist2D(onMesh, from) < 4 || DeepWater(onMesh))
				continue;
			if (!PlanPathStrict(onMesh))
				continue;
			return;
		}
		m_Path.Clear();          // nowhere to go now: stands, tries again later
	}

	// like PlanPath, but only a real path over the navmesh that ends at the goal counts
	static const float MAX_WADE_DEPTH = 0.65;
	float m_WaterExitIn;
	vector m_WaterExit;
	bool m_HasWaterExit;

	protected bool DeepWater(vector at)
	{
		return GetGame().GetWaterDepth(at) > MAX_WADE_DEPTH;
	}

	protected bool WaterSafeSegment(vector from, vector to)
	{
		float steps = Math.Max(1.0, Math.Ceil(BotsUtil.Dist2D(from, to) / 1.2));
		for (int sample = 1; sample <= steps; sample++)
		{
			float fraction = sample;
			if (DeepWater(from + (to - from) * (fraction / steps)))
				return false;
		}
		return true;
	}

	protected bool WaterSafePath(array<vector> route)
	{
		for (int step = 1; step < route.Count(); step++)
		{
			if (!WaterSafeSegment(route[step - 1], route[step]))
				return false;
		}
		return true;
	}

	protected bool FindWaterExit(vector pos, float dt, out vector exitPoint)
	{
		m_WaterExitIn -= dt;
		if (m_WaterExitIn <= 0)
		{
			m_WaterExitIn = 2;
			m_HasWaterExit = false;
			for (int radius = 2; radius <= 50 && !m_HasWaterExit; radius += 3)
			{
				for (int sector = 0; sector < 12; sector++)
				{
					float angle = sector * 30;
					float reach = radius;
					vector point = pos + Vector(angle, 0, 0).AnglesToVector() * reach;
					point[1] = GetGame().SurfaceY(point[0], point[2]);
					if (DeepWater(point))
						continue;
					m_WaterExit = point;
					m_HasWaterExit = true;
					break;
				}
			}
		}
		exitPoint = m_WaterExit;
		return m_HasWaterExit;
	}

	protected bool PlanPathStrict(vector goal)
	{
		m_Path.Clear();
		m_PathIdx = 0;
		m_PathGoal = goal;
		m_ReplanIn = 1.5;
		vector from = m_Bot.GetPosition();
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		vector onMeshFrom;
		if (world.SampleNavmeshPosition(from, 3, s_Filter, onMeshFrom))
			from = onMeshFrom;
		array<vector> found = new array<vector>();
		if (!world.FindPath(from, goal, s_Filter, found) || found.Count() < 2)
			return false;
		if (BotsUtil.Dist2D(found[found.Count() - 1], goal) > 1.5 || !WaterSafePath(found))
			return false;        // the path ends short of it: the place is cut off
		foreach (vector p : found)
			m_Path.Insert(p);
		m_PathIdx = 1;
		return true;
	}

	// a path over the navmesh (round houses, fences, through doors); without one, a straight line
	protected void PlanPath(vector goal)
	{
		m_Path.Clear();
		m_PathIdx = 0;
		m_PathGoal = goal;
		m_ReplanIn = 1.5;
		vector from = m_Bot.GetPosition();
		vector to = goal;
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		if (world)
		{
			vector onMeshFrom;
			vector onMeshTo;
			if (UpOffMesh(world))
			{
				// up on a deck the navmesh does not know: a navmesh path would start on the ground below
				// (and the bot would walk off the edge). The camp's walk map knows the deck: along it (to a
				// place on it, or down to the ground the nearest way), the goal itself after it
				BotsServer deckSrv = BotsServer.Get();
				BotsNavGrid deckNav = null;
				if (deckSrv)
					deckNav = deckSrv.Nav(m_CampId);
				if (deckNav)
				{
					array<vector> deckWay = new array<vector>();
					if (deckNav.Route(from, goal, deckWay) && deckWay.Count() > 0)
					{
						foreach (vector dw : deckWay)
							m_Path.Insert(dw);
						float endGap = vector.Distance(deckWay[deckWay.Count() - 1], goal);
						if (endGap > 1.0 && DeckWalkClear(deckWay[deckWay.Count() - 1], goal))
							m_Path.Insert(goal);
						m_PathIdx = 0;
						return;
					}
				}
				if (DeckWalkClear(from, goal))
					m_Path.Insert(goal);
				else
					StartDeckDetour(from, (goal - from).VectorToAngles()[0]);
				return;
			}
			if (world.SampleNavmeshPosition(from, 3, s_Filter, onMeshFrom))
				from = onMeshFrom;
			if (world.SampleNavmeshPosition(to, 6, s_Filter, onMeshTo))
				to = onMeshTo;
			array<vector> found = new array<vector>();
			if (world.FindPath(from, to, s_Filter, found) && found.Count() > 1 && WaterSafePath(found))
			{
				foreach (vector p : found)
					m_Path.Insert(p);
				m_PathIdx = 1;
				return;
			}
		}
		if (!s_PathReported)
		{
			s_PathReported = true;
			Print("[Bots] no navmesh path from " + from + " to " + to + ": straight only if nothing is in the way");
		}
		// no way there: straight only over open ground; behind a fence / wall it stands and watches
		if (!DeepWater(to) && WaterSafeSegment(m_Bot.GetPosition(), to) && !Blocks(m_Bot.GetPosition() + Vector(0, 1.0, 0), to + Vector(0, 1.0, 0)))
			m_Path.Insert(to);
	}

	// the bot stands on a floor the navmesh does not have (the nearest navmesh is well below him)
	protected bool UpOffMesh(AIWorld world)
	{
		vector at = m_Bot.GetPosition();
		vector onMesh;
		if (!world.SampleNavmeshPosition(at, 3, s_Filter, onMesh))
			return at[1] - GetGame().SurfaceY(at[0], at[2]) > 1.5;
		float below = at[1] - onMesh[1];
		return below > 1.2;
	}

	protected float PathLength(vector from, array<vector> path, int startIdx)
	{
		float len = 0;
		vector prev = from;
		for (int i = startIdx; i < path.Count(); i++)
		{
			len += vector.Distance(prev, path[i]);
			prev = path[i];
		}
		return len;
	}

	protected void ReplanIfBetter(vector goal)
	{
		m_ReplanIn = 3;
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		if (!world)
			return;
		if (UpOffMesh(world))
			return;                          // up on a deck with no navmesh: the straight way stays
		vector from = m_Bot.GetPosition();
		vector onMeshFrom;
		if (world.SampleNavmeshPosition(from, 3, s_Filter, onMeshFrom))
			from = onMeshFrom;
		vector to = goal;
		vector onMeshTo;
		if (world.SampleNavmeshPosition(goal, 6, s_Filter, onMeshTo))
			to = onMeshTo;
		array<vector> found = new array<vector>();
		if (!world.FindPath(from, to, s_Filter, found) || found.Count() < 2)
			return;
		float newLen = PathLength(from, found, 1);
		float oldLen = PathLength(m_Bot.GetPosition(), m_Path, m_PathIdx);
		if (newLen > oldLen * 0.8)
			return;                          // the old way is about as good: keep going
		m_Path.Clear();
		foreach (vector p : found)
			m_Path.Insert(p);
		m_PathIdx = 1;
		m_PathGoal = goal;
	}

	// doors near the bot open (it walks through, or the enemy hides behind one); checked twice a second
	float m_DoorsIn;

	protected void OpenNearDoors(float dt)
	{
		m_DoorsIn -= dt;
		if (m_DoorsIn > 0)
			return;
		m_DoorsIn = 0.5;
		vector pos = m_Bot.GetPosition();
		array<Object> objs = new array<Object>();
		GetGame().GetObjectsAtPosition(pos, 6, objs, null);
		foreach (Object o : objs)
		{
			Building house = Building.Cast(o);
			if (!house)
				continue;
			int count = house.GetDoorCount();
			for (int d = 0; d < count; d++)
			{
				vector doorPos = house.GetDoorSoundPos(d);
				if (BotsUtil.Dist2D(doorPos, pos) > 1.8 || Math.AbsFloat(doorPos[1] - pos[1]) > 2.2)
					continue;
				if (house.IsDoorOpen(d) || house.IsDoorOpening(d) || house.IsDoorLocked(d))
					continue;
				house.OpenDoor(d);
				m_DoorWait = 0.8;
				return;
			}
		}
	}

	// something solid at knee or chest height right ahead
	float m_DoorWait;
	float m_ClimbWait;

	// ---------------------------------------------------------------- moving together, under fire, sieges

	vector m_ChaseOffset;
	float m_UnderFire;
	float m_RushIn;
	bool m_Rush;
	float m_ApartIn;
	vector m_ApartPush;
	float m_SiegeIn;
	float m_FlashIn = 10;
	static ref map<int, int> s_CampFlashAt;

	// shot at (hit, or a hostile shot close by): looks for cover at once
	void TakeFire()
	{
		m_UnderFire = 8;
		m_RushIn = Math.Min(m_RushIn, Math.RandomFloat(0, 0.4));
	}

	// a shot of a player near the bot: it turns to him and, close, takes cover
	void HeardShot(EntityAI shooter, float dist)
	{
		if (!shooter || !IsValidTarget(shooter))
			return;
		if (dist < 60)
			TakeFire();
		if (!m_Target && dist < Math.Max(m_Aggro * 1.5, m_Range))
			SetTarget(shooter);
	}

	// a wall / fence placed on the map later is not in the navmesh: the path goes straight through it. Then the
	// bot looks along the wall, both ways, for its end (a place to walk to, from where the way on is free)
	float m_DetourFor;

	protected bool WalkClear(vector a, vector b)
	{
		vector contact;
		if (SolidHit(a + Vector(0, 0.5, 0), b + Vector(0, 0.5, 0), null, contact))
			return false;
		if (SolidHit(a + Vector(0, 1.3, 0), b + Vector(0, 1.3, 0), null, contact))
			return false;
		return true;
	}

	// Use a short supported segment on the same deck. Ground detours cannot be used here.
	protected bool DeckWalkClear(vector from, vector to)
	{
		float distance = BotsUtil.Dist2D(from, to);
		if (distance > 12 || Math.AbsFloat(to[1] - from[1]) > 0.8 || !WalkClear(from, to))
			return false;
		float steps = Math.Max(1.0, Math.Ceil(distance / 0.65));
		for (int sample = 1; sample <= steps; sample++)
		{
			float fraction = sample;
			vector at = from + (to - from) * (fraction / steps);
			float floorY;
			if (!FloorAtWide(at[0], at[2], at[1] + 0.4, at[1] - 0.45, floorY))
				return false;
		}
		return true;
	}

	protected int DeckRoutePoint(vector pos, array<vector> route, int first)
	{
		int join = -1;
		float best = 2.5;
		for (int waypoint = first; waypoint < route.Count(); waypoint++)
		{
			vector point = route[waypoint];
			float gap = vector.Distance(pos, point);
			if (gap >= best || !DeckWalkClear(pos, point))
				continue;
			join = waypoint;
			best = gap;
		}
		return join;
	}

	bool m_ClimbStarted;
	vector m_ClimbTakeoff;
	float m_ClimbTakeoffYaw;

	protected void ResumeAfterClimb()
	{
		m_ClimbStarted = false;
		vector landing = m_Bot.GetPosition();
		if (landing[1] < m_ClimbTakeoff[1] + 0.35)
		{
			if (m_ClimbPlan && m_LiftAttempts >= 3)
				AbandonLift();
			return;
		}
		if ((m_Above && m_Target) || m_HighPostActive)
			RememberClimbEntry(landing);
		if (m_PostProvenClimb)
			m_HighPostGoal = landing;
		if (m_ClimbPlan)
			FinishClimb();
		m_ClimbWait = 0;
		m_StepFor = 0;
		m_LowIn = 0;
		m_LowStance = 0;
			 m_LowCandidate = 0;
			 m_LowConfirm = 0;
		m_AvoidFor = 0;
		m_DetourFor = 0;
		m_ThinkIn = 0;              // refresh visibility from the new level immediately
		int next = -1;
		if (m_NavUp)
			next = DeckRoutePoint(landing, m_Path, m_PathIdx);
		if (next >= 0)
		{
			m_PathIdx = next;
			m_NavUpBest = PathLength(landing, m_Path, next);
			m_NavUpStall = 0;
		}
		else if (!m_Perched)
		{
			m_Path.Clear();
			m_PathIdx = 0;
			m_NavUp = false;
			m_NavUpCool = 0;
			m_UpSearchIn = 0;
			m_ReplanIn = 0;
		}
	}

	protected bool StartDeckDetour(vector pos, float yaw)
	{
		vector forward = Vector(yaw, 0, 0).AnglesToVector();
		vector right = Vector(forward[2], 0, -forward[0]);
		for (int step = 1; step <= 3; step++)
		{
			for (int side = -1; side <= 1; side += 2)
			{
				float lateralOffset = step;
				if (side < 0)
					lateralOffset = -lateralOffset;
				vector corner = pos + right * lateralOffset - forward * 0.3;
				vector past = corner + forward * 1.6;
				if (!DeckWalkClear(pos, corner) || !DeckWalkClear(corner, past))
					continue;
				m_PathIdx = Math.Min(m_PathIdx, m_Path.Count());
				m_Path.InsertAt(past, m_PathIdx);
				m_Path.InsertAt(corner, m_PathIdx);
				if (m_NavUp)
					m_NavUpBest = PathLength(pos, m_Path, m_PathIdx);
				m_DetourFor = 4;
				m_AvoidFor = 0;
				return true;
			}
		}
		return false;
	}

	protected bool StartDetour(vector pos, float yaw)
	{
		vector dir = Vector(yaw, 0, 0).AnglesToVector();
		dir[1] = 0;
		dir.Normalize();
		vector side = Vector(dir[2], 0, -dir[0]);
		vector back = pos - dir * 0.6;           // a little off the wall, so the look along it is not inside it
		back[1] = GetGame().SurfaceY(back[0], back[2]);
		// the side nearer the goal first
		float first = 1;
		if (m_Path.Count() > 0)
		{
			vector last = m_Path[m_Path.Count() - 1];
			if (vector.Dot(last - pos, side) < 0)
				first = -1;
		}
		for (int k = 2; k <= 40; k += 2)
		{
			for (int s = 0; s < 2; s++)
			{
				float sgn = first;
				if (s == 1)
					sgn = -first;
				vector along = back + side * (sgn * k);
				along[1] = GetGame().SurfaceY(along[0], along[2]);
				if (!WaterSafeSegment(back, along) || !WalkClear(back, along))
					continue;                    // that way the wall turns / something is in the way
				vector past = along + dir * 4;
				past[1] = GetGame().SurfaceY(past[0], past[2]);
				if (!WaterSafeSegment(along, past) || !WalkClear(along, past))
					continue;                    // the wall still goes on here
				int at = m_PathIdx;
				if (at > m_Path.Count())
					at = m_Path.Count();
				m_Path.InsertAt(past, at);
				m_Path.InsertAt(along, at);
				if (m_NavUp)
					m_NavUpBest = PathLength(pos, m_Path, m_PathIdx);
				m_DetourFor = 4 + k * 0.6;
				m_AvoidFor = 0;
				return true;
			}
		}
		return false;
	}

	// the enemy is inside a house: to its door first, open it, then in (the navmesh point nearest to him is
	// often outside, by the wall: the bots stood there aiming at the wall)
	Building m_EnemyHouse;
	int m_EntryStage;        // 0 none, 1 to the door, 2 through it and inside
	int m_EntryDoor;
	vector m_EntryOut;
	vector m_EntryIn;
	float m_EntryCheckIn;
	float m_EntryFor;

	protected bool InsideBox(Object o, vector p)
	{
		vector mm[2];
		o.ClippingInfo(mm);
		vector l = o.WorldToModel(p);
		if (l[0] < mm[0][0] + 0.3 || l[0] > mm[1][0] - 0.3)
			return false;
		if (l[2] < mm[0][2] + 0.3 || l[2] > mm[1][2] - 0.3)
			return false;
		return l[1] > mm[0][1] - 0.5 && l[1] < mm[1][1];
	}

	protected Building HouseAround(vector p)
	{
		array<Object> objs = new array<Object>();
		GetGame().GetObjectsAtPosition(p, 20, objs, null);
		foreach (Object o : objs)
		{
			Building house = Building.Cast(o);
			if (!house || house.GetDoorCount() == 0)
				continue;
			if (InsideBox(house, p))
				return house;
		}
		return null;
	}

	protected bool PickEntry(Building h, vector pos)
	{
		vector mm[2];
		h.ClippingInfo(mm);
		vector centre = h.ModelToWorld((mm[0] + mm[1]) * 0.5);
		float best = 1000000;
		int bestD = -1;
		int count = h.GetDoorCount();
		for (int d = 0; d < count; d++)
		{
			if (h.IsDoorLocked(d))
				continue;
			vector dp = h.GetDoorSoundPos(d);
			float dd = BotsUtil.Dist2D(dp, pos);
			if (dd < best)
			{
				best = dd;
				bestD = d;
			}
		}
		if (bestD < 0)
			return false;
		vector door = h.GetDoorSoundPos(bestD);
		vector outDir = door - centre;
		outDir[1] = 0;
		if (outDir.Length() < 0.1)
			outDir = pos - door;
		outDir[1] = 0;
		outDir.Normalize();
		m_EntryOut = door + outDir * 1.0;
		m_EntryOut[1] = GetGame().SurfaceY(m_EntryOut[0], m_EntryOut[2]);
		m_EntryIn = door - outDir * 1.3;
		m_EntryIn[1] = door[1];
		m_EntryDoor = bestD;
		return true;
	}

	protected void UpdateEntry(float dt, vector pos)
	{
		if (m_EntryFor > 0)
			m_EntryFor -= dt;
		m_EntryCheckIn -= dt;
		if (m_EntryCheckIn <= 0)
		{
			m_EntryCheckIn = 1;
			Building h = null;
			if (!m_Sees && m_Role != BotsRoleId.SNIPER)
				h = HouseAround(m_LastSeenPos);
			if (!h)
			{
				m_EnemyHouse = null;
				m_EntryStage = 0;
			}
			else
			{
				if (h != m_EnemyHouse)
				{
					m_EnemyHouse = h;
					m_EntryStage = 0;
				}
				if (InsideBox(h, pos))
				{
					m_EntryStage = 2;
					m_EntryFor = 2;
				}
				else if (m_EntryStage == 2 && m_EntryFor <= 0)
				{
					m_EntryStage = 0;            // went past the door and not in: once more
				}
				if (m_EntryStage == 0 && PickEntry(h, pos))
				{
					m_EntryStage = 1;
					m_Path.Clear();
					m_ChaseHold = 0;
					if (!s_EntryReported)
					{
						s_EntryReported = true;
						Print("[Bots] the enemy is in a house " + h.GetType() + ": to its door " + m_EntryDoor + " at " + m_EntryOut);
					}
				}
			}
		}
		if (m_EntryStage == 1 && BotsUtil.Dist2D(pos, m_EntryOut) < 1.4)
		{
			// at the door: open it, then straight in
			if (m_EnemyHouse && !m_EnemyHouse.IsDoorOpen(m_EntryDoor) && !m_EnemyHouse.IsDoorOpening(m_EntryDoor))
			{
				m_EnemyHouse.OpenDoor(m_EntryDoor);
				m_DoorWait = 0.8;
			}
			m_EntryStage = 2;
			m_EntryFor = 7;
			m_Path.Clear();
			m_Path.Insert(m_EntryIn);
			m_Path.Insert(m_LastSeenPos);
			m_PathIdx = 0;
			m_PathGoal = m_LastSeenPos;
		}
	}

	static bool s_EntryReported;

	// chasing without getting closer (8 s): the way is cut off - hold a position for a while
	float m_ChaseHold;
	float m_ChaseCheckIn;
	float m_ChaseLastDist = -1;
	int m_ChaseNoGain;

	protected void ChaseProgress(float dt, vector pos)
	{
		if (m_DetourFor > 0 || m_EntryStage > 0)
			return;                  // walking along a wall to its end / round a house to its door: progress too
		m_ChaseCheckIn -= dt;
		if (m_ChaseCheckIn > 0)
			return;
		m_ChaseCheckIn = 4;
		float dNow = BotsUtil.Dist2D(pos, m_LastSeenPos);
		if (m_ChaseLastDist >= 0 && dNow > m_ChaseLastDist - 1.5 && dNow < 40)
			m_ChaseNoGain++;
		else
			m_ChaseNoGain = 0;
		m_ChaseLastDist = dNow;
		if (m_ChaseNoGain >= 2)
		{
			m_ChaseNoGain = 0;
			m_ChaseLastDist = -1;
			m_ChaseHold = Math.RandomFloat(10, 16);
		}
	}

	// where to run when the enemy is out of sight: his last place, a few metres to the own side of it
	protected vector ChaseGoal()
	{
		vector pos = m_Bot.GetPosition();
		if (m_EntryStage == 1)
			return m_EntryOut;
		if (BotsUtil.Dist2D(pos, m_LastSeenPos) < 12)
			return m_LastSeenPos;
		float seenUp = m_LastSeenPos[1] - GetGame().SurfaceY(m_LastSeenPos[0], m_LastSeenPos[2]);
		if (seenUp > 1.5)
			return m_LastSeenPos;           // up on a deck / roof: his own place (no line on the ground under him)
		// the line stands across the way from the camp to the enemy
		vector fwd = m_LastSeenPos - m_Home;
		fwd[1] = 0;
		if (fwd.Length() < 1)
			fwd = m_LastSeenPos - pos;
		fwd[1] = 0;
		fwd.Normalize();
		vector side = Vector(fwd[2], 0, -fwd[0]);
		vector goal = m_LastSeenPos + side * m_ChaseOffset[0] - fwd * m_ChaseOffset[2];
		goal[1] = GetGame().SurfaceY(goal[0], goal[2]);
		return goal;
	}

	// a mate stands there or goes there
	protected bool SpotTaken(vector spot, float radius)
	{
		BotsServer srv = BotsServer.Get();
		if (!srv)
			return false;
		array<PlayerBase> all = srv.AliveBots();
		if (!all)
			return false;
		for (int i = 0; i < all.Count(); i++)
		{
			PlayerBase mate = all.Get(i);
			if (!mate || mate == m_Bot || !mate.IsAlive())
				continue;
			if (BotsUtil.Dist2D(mate.GetPosition(), spot) < radius)
				return true;
			BotBrain mb = mate.Bots_GetBrain();
			if (mb && mb.m_Tactic != BotTactic.NONE && BotsUtil.Dist2D(mb.m_TacticPos, spot) < radius)
				return true;
		}
		return false;
	}

	// walking: steer away from mates closer than 2.5 m (no crowd, no running into each other)
	protected float KeepApart(vector pos, float yaw, float dt)
	{
		m_ApartIn -= dt;
		if (m_ApartIn <= 0)
		{
			m_ApartIn = 0.4;
			m_ApartPush = vector.Zero;
			BotsServer srv = BotsServer.Get();
			array<PlayerBase> all = null;
			if (srv)
				all = srv.AliveBots();
			if (all)
			{
				for (int i = 0; i < all.Count(); i++)
				{
					PlayerBase mate = all.Get(i);
					if (!mate || mate == m_Bot || !mate.IsAlive())
						continue;
					vector away = pos - mate.GetPosition();
					away[1] = 0;
					float d = away.Length();
					if (d > 2.5 || d < 0.01)
						continue;
					if (Math.AbsFloat(pos[1] - mate.GetPosition()[1]) > 1.5)
						continue;            // another floor
					if (Blocks(pos + Vector(0, 1.0, 0), mate.GetPosition() + Vector(0, 1.0, 0)))
						continue;            // a wall between: no pushing into it
					m_ApartPush = m_ApartPush + away.Normalized() * ((2.5 - d) / 2.5);
				}
			}
		}
		if (m_ApartPush.Length() < 0.05)
			return yaw;
		vector fwd = Vector(yaw, 0, 0).AnglesToVector();
		fwd[1] = 0;
		fwd.Normalize();
		vector steer = fwd + m_ApartPush * 1.2;
		steer[1] = 0;
		if (steer.Length() < 0.05)
			return yaw;
		return steer.VectorToAngles()[0];
	}

	// the enemy hides close by out of sight (a house, a booth): they hear where he is and go there
	// (through the door, which they open), and riflemen throw a flashbang in now and then
	protected void Siege(float dt)
	{
		if (m_Sees || m_SinceSeen < 2.5)
			return;
		vector pos = m_Bot.GetPosition();
		vector foePos = m_Target.GetPosition();
		float foeDist = vector.Distance(pos, foePos);
		m_SiegeIn -= dt;
		if (m_SiegeIn <= 0 && foeDist < 30 && BotsUtil.Dist2D(pos, m_LastSeenPos) < 4)
		{
			m_SiegeIn = 3;
			if (BotsUtil.Dist2D(m_LastSeenPos, foePos) > 1.5)
			{
				m_LastSeenPos = foePos;          // heard him: the steps, the door
				if (!m_NavUp && !m_ClimbPlan && m_LadderIdx < 0)
					m_Path.Clear();
			}
		}
	}

	// a flashbang: at an enemy hiding close by (a house, behind a wall), or at one who sits in a cover
	// and shoots back while this rifleman is in a cover too
	static int s_FlashLogs;

	protected void TryFlash()
	{
		if (m_Role != BotsRoleId.RIFLEMAN || m_FlashIn > 0 || !m_Target || !m_Target.IsMan())
			return;
		if (HoldsFireAt(m_Target, m_Faction))
			return;
		m_FlashIn = 2;
		vector pos = m_Bot.GetPosition();
		vector foePos = m_Target.GetPosition();
		float foeDist = vector.Distance(pos, foePos);
		if (foeDist < 6 || foeDist > 32)
			return;
		if (foePos[1] - pos[1] > 1.5)
			return;                      // up on a platform / a floor above: no throwing upwards (it falls back)
		if (m_Tactic == BotTactic.MOVE || m_Tactic == BotTactic.HIDE)
			return;
		bool hidden = !m_Sees && m_SinceSeen > 3;
		bool dug = m_Tactic == BotTactic.COVER && m_CoverFor > 3 && Math.RandomFloat01() < 0.35;
		if (!hidden && !dug)
			return;
		BotsServer srv = BotsServer.Get();
		if (!srv || srv.Global().FlashSeconds <= 0)
			return;
		// not the whole camp at once
		if (!s_CampFlashAt)
			s_CampFlashAt = new map<int, int>();
		int now = GetGame().GetTime();
		int last;
		if (s_CampFlashAt.Find(m_CampId, last) && now - last < 8000)
			return;
		// (the animation of the throw cannot be played for a bot: the rifle does not leave its hands)
		bool ok = ThrowFlash(foePos);
		if (!ok && hidden && BotsUtil.Dist2D(m_LastSeenPos, foePos) > 2)
			ok = ThrowFlash(m_LastSeenPos);
		if (s_FlashLogs < 10)
		{
			s_FlashLogs++;
			Print("[Bots] camp " + m_CampId + ": a flashbang at " + foeDist + " m, hidden=" + B(hidden) + " thrown=" + B(ok) + " (no = no free way for it)");
		}
		if (ok)
		{
			s_CampFlashAt.Set(m_CampId, now);
			m_FlashIn = srv.Global().FlashSeconds * Math.RandomFloat(0.8, 1.3);
		}
	}

	// a flashbang over a short arc to the spot, it goes off 1.8 s after the throw
	// a flashbang only when it really gets there: an arc (flat - through a window or a door, high - over a
	// fence) that hits nothing on the way; none of them free - no throw (no grenades bouncing back to the own)
	protected bool ThrowFlash(vector at)
	{
		vector from = EyePos() + Vector(0, 0.2, 0);
		vector flat = at - from;
		flat[1] = 0;
		float d = flat.Length();
		if (d < 4 || d > 26)
			return false;
		if (MateNear(at, 6))
			return false;                    // a camp mate is there
		flat.Normalize();
		from = from + flat * 0.4;
		vector vel;
		if (!ClearArc(from, at, vel))
			return false;
		Grenade_Base nade = Grenade_Base.Cast(GetGame().CreateObjectEx("FlashGrenade", from, ECE_CREATEPHYSICS));
		if (!nade)
			return false;
		nade.Unpin();
		float mass = GetGame().ConfigGetFloat("CfgVehicles FlashGrenade weight") / 1000;
		if (mass <= 0)
			mass = 0.35;
		nade.ThrowPhysically(null, vel * mass, false);
		GetGame().GetCallQueue(CALL_CATEGORY_GAMEPLAY).CallLater(nade.ActivateImmediate, 1800, false);
		Print("[Bots] camp " + m_CampId + ": a flashbang thrown " + Math.Round(d) + " m");
		return true;
	}

	protected bool ClearArc(vector from, vector at, out vector vel)
	{
		vector flat = at - from;
		flat[1] = 0;
		float d = flat.Length();
		flat.Normalize();
		float h = at[1] + 0.3 - from[1];
		float g = 9.81;
		array<float> angles = {15, 25, 35, 45, 55, 65};
		foreach (float deg : angles)
		{
			float ang = deg * Math.DEG2RAD;
			float den = 2 * Math.Cos(ang) * Math.Cos(ang) * (d * Math.Tan(ang) - h);
			if (den <= 0.1)
				continue;
			float v = Math.Sqrt(g * d * d / den);
			if (v > 22)
				continue;
			float vx = v * Math.Cos(ang);
			float vy = v * Math.Sin(ang);
			float total = d / vx;
			bool free = true;
			vector prev = from;
			for (int step = 1; step <= 14; step++)
			{
				float t = total * step / 14;
				vector next = from + flat * (vx * t) + Vector(0, vy * t - 0.5 * g * t * t, 0);
				if (vector.Distance(next, at) < 1.2)
					break;                       // there
				vector contact;
				if (SolidHit(prev, next, null, contact))
				{
					free = false;
					break;
				}
				prev = next;
			}
			if (!free)
				continue;
			vel = flat * vx + Vector(0, vy, 0);
			return true;
		}
		return false;
	}

	protected bool MateNear(vector spot, float radius)
	{
		BotsServer srv = BotsServer.Get();
		if (!srv || !srv.AliveBots())
			return false;
		array<PlayerBase> all = srv.AliveBots();
		for (int i = 0; i < all.Count(); i++)
		{
			PlayerBase mate = all.Get(i);
			if (!mate || !mate.IsAlive())
				continue;
			BotBrain mb = mate.Bots_GetBrain();
			if (mb && mb.m_Faction == m_Faction && vector.Distance(mate.GetPosition(), spot) < radius)
				return true;
		}
		return false;
	}

	// ---------------------------------------------------------------- group: what the others see, flanking, searching

	bool m_Searching;                         // at his last place and he is gone: combing round it
	float m_SearchFor;
	bool m_Flanking;                          // going round to his side
	float m_FlankIn;
	float m_IntelIn;

	// a camp mate sees him right now: his place is known to all of them (they run where he really is,
	// not where each of them last saw him). Once a second at most
	protected void ShareIntel()
	{
		m_IntelIn -= THINK_TIME;
		if (m_IntelIn > 0)
			return;
		m_IntelIn = 1;
		BotsServer srv = BotsServer.Get();
		if (!srv || !srv.AliveBots())
			return;
		array<PlayerBase> all = srv.AliveBots();
		for (int i = 0; i < all.Count(); i++)
		{
			PlayerBase mate = all.Get(i);
			if (!mate || mate == m_Bot || !mate.IsAlive())
				continue;
			BotBrain mb = mate.Bots_GetBrain();
			if (!mb || mb.m_CampId != m_CampId || mb.m_Target != m_Target || !mb.m_Sees)
				continue;
			m_LastSeenPos = mb.m_LastSeenPos;
			m_SinceSeen = Math.Min(m_SinceSeen, 2);
			m_Searching = false;
			return;
		}
	}

	// how many of the camp go round to his side right now
	protected int Flankers()
	{
		int n = 0;
		BotsServer srv = BotsServer.Get();
		if (!srv || !srv.AliveBots())
			return 0;
		array<PlayerBase> all = srv.AliveBots();
		for (int i = 0; i < all.Count(); i++)
		{
			PlayerBase mate = all.Get(i);
			if (!mate || mate == m_Bot || !mate.IsAlive())
				continue;
			BotBrain mb = mate.Bots_GetBrain();
			if (mb && mb.m_CampId == m_CampId && mb.m_Flanking)
				n++;
		}
		return n;
	}

	// a place to his side (60-100 degrees off the line from us to him), 15-35 m from him, on the navmesh,
	// with a view of where he was; six tries at most
	protected bool FindFlank(out vector spot)
	{
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		if (!world)
			return false;
		vector pos = m_Bot.GetPosition();
		vector foeAt = m_LastSeenPos;
		vector back = pos - foeAt;
		back[1] = 0;
		float r = Math.Clamp(back.Length(), 15, 35);
		float baseAng = Math.Atan2(back[2], back[0]);
		float sideSign = 1;
		if (m_ChaseOffset[0] < 0)
			sideSign = -1;
		vector foeEye = foeAt + Vector(0, 1.5, 0);
		for (int k = 0; k < 6; k++)
		{
			int step = k;
			if (step >= 3)
				step = step - 3;
			float deg = 60 + step * 20;
			if (k == 3)
				sideSign = -sideSign;              // that side is no good: the other one
			float a = baseAng + sideSign * deg * Math.DEG2RAD;
			vector cand = foeAt + Vector(Math.Cos(a) * r, 0, Math.Sin(a) * r);
			cand[1] = GetGame().SurfaceY(cand[0], cand[2]);
			vector onMesh;
			if (!world.SampleNavmeshPosition(cand, 3, s_Filter, onMesh))
				continue;
			if (MateNear(onMesh, 4))
				continue;
			vector candEye = onMesh + Vector(0, 1.5, 0);
			if (Blocks(candEye, foeEye))
				continue;
			spot = onMesh;
			return true;
		}
		return false;
	}

	// combing the place where he vanished: a point 4-12 m round it on the navmesh, then the next one
	protected void SearchStep(float dt, vector pos)
	{
		if (!m_Searching)
		{
			m_Searching = true;
			m_SearchFor = 0;
			m_Path.Clear();
		}
		m_SearchFor -= dt;
		if (m_SearchFor > 7 || (m_SearchFor > 0 && m_Path.Count() > 0))
			return;                              // (a new point once a second at most)
		m_SearchFor = 8;
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		float a = Math.RandomFloat(0, Math.PI2);
		bool onDeck = world && UpOffMesh(world);
		float d = Math.RandomFloat(3, 8);
		if (onDeck)
			d = Math.RandomFloat(1.5, 4);
		vector cand = m_LastSeenPos + Vector(Math.Cos(a) * d, 0, Math.Sin(a) * d);
		cand[1] = GetGame().SurfaceY(cand[0], cand[2]);
		if (onDeck)
		{
			// up on a deck: a point of the deck itself (the navmesh would give the ground under it)
			float deckY;
			if (!FloorAtWide(cand[0], cand[2], pos[1] + 1.0, pos[1] - 1.0, deckY))
				return;                          // no deck there: another point next time
			cand[1] = deckY;
			PlanPath(cand);
			return;
		}
		vector onMesh;
		if (world && world.SampleNavmeshPosition(cand, 3, s_Filter, onMesh))
			cand = onMesh;
		PlanPath(cand);
	}

	// ---------------------------------------------------------------- high ground: towers and houses

	bool m_HighPostActive;
	vector m_HighPostGoal;
	vector m_HighPostFailed;
	float m_HighPostRetry;
	bool m_PostProvenClimb;
	static ref map<int, ref array<ref BotsClimbEntry>> s_PostEntries = new map<int, ref array<ref BotsClimbEntry>>();
	vector m_HighPostEntrance;
	ref array<vector> m_FailedHighPostEntrances = new array<vector>();
	int m_FailedEntranceUntil;

	// A post is independent of the current target and survives entering or leaving combat.
	void StartHighPost()
	{
		if (m_Role != BotsRoleId.SNIPER && m_Role != BotsRoleId.RIFLEMAN)
			return;
		m_HighPostRetry = 0;
		m_WaitIn = 0;
		if (!DeepWater(m_Bot.GetPosition()))
			MaintainHighPost(0, m_Bot.GetPosition());
	}

	protected bool MaintainHighPost(float dt, vector pos)
	{
		m_HighPostRetry -= dt;
		if (m_PostRecoveryFor > 0)
		{
			m_PostRecoveryFor -= dt;
			if (m_PostRecoveryFor > 0 && m_Path.Count() > 0 && BotsUtil.Dist2D(pos, m_PostRecoveryGoal) > 0.5)
				return true;
			m_PostRecoveryFor = 0;
			m_HighPostActive = false;
			m_HighPostRetry = 0;
			m_Path.Clear();
			m_PostMotionFor = 0;
		}
		if (m_HighPostActive)
		{
			if (m_PostProvenClimb)
			{
				if (m_ClimbPlan)
					return true;
				m_PostProvenClimb = false;
				if (Math.AbsFloat(pos[1] - m_HighPostGoal[1]) > 0.8)
				{
					RememberFailedPostEntrance();
					m_HighPostActive = false;
					m_HighPostRetry = 0;
				}
			}
			if (m_HighPostActive && m_Perched)
			{
				if (Math.AbsFloat(pos[1] - m_HighPostGoal[1]) < 1.1 && BotsUtil.Dist2D(pos, m_HighPostGoal) < 3)
				{
					if (m_HighPostRetry <= 0)
					{
						m_HighPostRetry = 5;
						if (FindMappedHighPost(pos, false, true) || (PostTaken(m_HighPostGoal) && FindMappedHighPost(pos, true)))
							m_Perched = false;
					}
					return true;
				}
				m_Perched = false; // slipped off the platform
			}
			if (!m_HighPostActive)
			{
				m_Path.Clear();
				m_NavUp = false;
			}
			else if (m_LadderIdx >= 0)
			{
				if (BotsUtil.Dist2D(pos, m_LadderBottom) < 1.2 && Math.AbsFloat(pos[1] - m_LadderBottom[1]) < 0.8)
				{
					m_NavUp = false;
					return true;
				}
				if (m_NavUp && m_Path.Count() > 0)
					return true;
				if (m_NavUpCool <= 0 && BuildHighPostRoute(m_LadderBottom))
					return true;
				m_LadderFailed = m_Ladder;
				ClearLadder();
			}
			else if (vector.Distance(pos, m_HighPostGoal) < 1.2 && Math.AbsFloat(pos[1] - m_HighPostGoal[1]) < 0.65)
			{
				m_NavUp = false;
				m_Perched = true;
				m_Path.Clear();
				Print("[Bots] camp " + m_CampId + ": role " + m_Role + " reached high post " + m_HighPostGoal);
				return true;
			}
			else if (m_NavUp && m_Path.Count() > 0)
				return true;
			else if (m_NavUpCool <= 0 && FindMappedHighPost(pos))
				return true;

			m_HighPostFailed = m_HighPostGoal;
			m_HighPostActive = false;
			m_NavUp = false;
			m_Path.Clear();
			m_HighPostRetry = 1.5;
		}
		if (m_HighPostRetry > 0)
			return false;
		m_HighPostRetry = 1.5;
		m_Perched = false;
		m_PostScanReady = false;
		m_PostMotionFor = 0;
		m_PostProvenClimb = false;
		if (ChooseProvenPostEntry(pos))
		{
			m_HighPostActive = true;
		}
		else if (m_Role != BotsRoleId.SNIPER && FindMappedHighPost(pos))
		{
			ClearLadder();
			m_HighPostActive = true;
		}
		else if (FindTower(true))
		{
			m_TowerClimb = true;
			m_HighPostGoal = m_LadderTop;
			if (m_NavUpCool <= 0 && BuildHighPostRoute(m_LadderBottom))
				m_HighPostActive = true;
			else
			{
				m_LadderFailed = m_Ladder;
				ClearLadder();
			}
		}
		if (!m_HighPostActive && FindMappedHighPost(pos))
		{
			ClearLadder();
			m_HighPostActive = true;
		}
		if (m_HighPostActive)
		{
			if (!m_PostProvenClimb)
				m_ClimbPlan = false;
			m_Tactic = BotTactic.NONE;
			m_FollowingLeader = false;
			m_Searching = false;
			m_Life = LIFE_PATROL;
			StandUp();
			Print("[Bots] camp " + m_CampId + ": role " + m_Role + " moving to high post " + m_HighPostGoal);
		}
		return m_HighPostActive;
	}

	bool m_PostScanReady;
	float m_PostScanBase;
	float m_PostScanYaw;
	float m_PostScanIn;
	int m_PostScanSector;
	float m_PostMotionFor;
	float m_PostMotionCheck;
	vector m_PostMotionPos;
	bool m_PostMotionReady;
	float m_PostRecoveryFor;
	vector m_PostRecoveryGoal;

	protected float ScanHighPost(float dt)
	{
		if (!m_PostScanReady)
		{
			m_PostScanReady = true;
			m_PostScanBase = m_Bot.GetOrientation()[0];
			m_PostScanYaw = m_PostScanBase;
			m_PostScanSector = 0;
			m_PostScanIn = Math.RandomFloat(2.5, 4.5);
		}
		if (Math.AbsFloat(BotsUtil.AngleDiff(m_PostScanYaw, m_Bot.GetOrientation()[0])) < 7)
			m_PostScanIn -= dt;
		if (m_PostScanIn <= 0)
		{
			array<float> sectors = {0, 55, 110, 55, 0, -55, -110, -55};
			m_PostScanSector++;
			if (m_PostScanSector >= sectors.Count())
			{
				m_PostScanSector = 0;
				m_PostScanBase += 90;
			}
			m_PostScanYaw = m_PostScanBase + sectors[m_PostScanSector];
			m_PostScanIn = Math.RandomFloat(2.5, 4.5);
		}
		return m_PostScanYaw;
	}

	protected bool CheckHighPostMotion(float dt, vector pos, bool walking, float speed, float yaw)
	{
		bool standingAtLift = m_ClimbPlan && BotsUtil.Dist2D(pos, m_ClimbFoot) < 0.5;
		if (m_PostRecoveryFor > 0 || !walking || m_AtStep || standingAtLift || (m_LadderIdx >= 0 && !m_NavUp))
		{
			m_PostMotionReady = false;
			m_PostMotionFor = 0;
			return false;
		}
		if (!m_PostMotionReady)
		{
			m_PostMotionReady = true;
			m_PostMotionPos = pos;
			m_PostMotionCheck = 0;
		}
		m_PostMotionCheck += dt;
		if (m_PostMotionCheck < 0.5)
			return false;
		if (BotsUtil.Dist2D(pos, m_PostMotionPos) < 0.12 && Math.AbsFloat(pos[1] - m_PostMotionPos[1]) < 0.15)
			m_PostMotionFor += m_PostMotionCheck;
		else
			m_PostMotionFor = 0;
		m_PostMotionPos = pos;
		m_PostMotionCheck = 0;
		float limit = 2.5;
		if (speed == 0)
			limit = 4;
		if (m_PostMotionFor < limit)
			return false;
		m_PostMotionFor = 0;
		m_PostMotionReady = false;
		StartPostRecovery(pos, yaw);
		return true;
	}

	protected void StartPostRecovery(vector pos, float yaw)
	{
		RememberFailedPostEntrance();
		m_HighPostFailed = m_HighPostGoal;
		m_NavUp = false;
		m_ClimbPlan = false;
		m_PostProvenClimb = false;
		ClearLadder();
		m_Path.Clear();
		m_PathIdx = 0;
		m_AvoidFor = 0;
		m_DetourFor = 0;
		m_NeedReplan = false;
		m_LowIn = 0;
		m_LowCandidate = 0;
		m_LowConfirm = 0;
		bool elevated = pos[1] - GetGame().SurfaceY(pos[0], pos[2]) > 1.5;
		array<float> directions = {180, 90, -90, 135, -135, 45, -45, 0};
		vector bestPoint;
		float bestScore = -10000;
		bool found = false;
		foreach (float angle : directions)
		{
			float distance = 2.0;
			if (!elevated)
				distance = 3.5;
			vector point = pos + Vector(yaw + angle, 0, 0).AnglesToVector() * distance;
			if (elevated)
			{
				float floorY;
				if (!FloorAtWide(point[0], point[2], pos[1] + 0.45, pos[1] - 0.45, floorY))
					continue;
				point[1] = floorY;
				if (!DeckWalkClear(pos, point))
					continue;
			}
			else
			{
				point[1] = GetGame().SurfaceY(point[0], point[2]);
				vector hitPoint;
				if (Math.AbsFloat(point[1] - pos[1]) > 0.8 || SolidHit(pos + Vector(0, 0.45, 0), point + Vector(0, 0.45, 0), null, hitPoint))
					continue;
			}
			if (!WaterSafeSegment(pos, point))
				continue;
			float score = Math.AbsFloat(angle) * 0.02;
			if (!elevated && OpenPostEntrance(point))
				score += 5;
			if (vector.Distance(point, m_PostRecoveryGoal) < 1.0)
				score -= 4;
			if (score <= bestScore)
				continue;
			bestScore = score;
			bestPoint = point;
			found = true;
		}
		if (found)
		{
			m_PostRecoveryGoal = bestPoint;
			m_PostRecoveryFor = 5;
			m_Path.Insert(bestPoint);
			m_PathGoal = bestPoint;
			m_ReplanIn = 5;
			Print("[Bots] camp " + m_CampId + " role " + m_Role + ": stepping away from blocked post approach " + pos + " to " + bestPoint);
			return;
		}
		m_HighPostActive = false;
		m_HighPostRetry = 0;
		Print("[Bots] camp " + m_CampId + " role " + m_Role + ": blocked post approach, choosing another route");
	}

	protected bool BuildHighPostRoute(vector goal)
	{
		vector current = m_Bot.GetPosition();
		if (vector.Distance(current, goal) < 1.0 && Math.AbsFloat(current[1] - goal[1]) < 0.6)
		{
			m_NavUp = false;
			m_Path.Clear();
			return true;
		}
		BotsServer srv = BotsServer.Get();
		BotsNavGrid nav = null;
		if (srv)
			nav = srv.Nav(m_CampId);
		bool found = false;
		if (nav && nav.Ready)
			found = MapWay(nav, goal);
		if (!found && goal[1] - GetGame().SurfaceY(goal[0], goal[2]) < 1.0 && current[1] - GetGame().SurfaceY(current[0], current[2]) < 1.0)
		{
			PlanPath(goal);
			found = m_Path.Count() > 0 && vector.Distance(m_Path[m_Path.Count() - 1], goal) < 1.5;
		}
		if (!found || m_Path.Count() == 0 || !WaterSafePath(m_Path))
			return false;
		m_NavUp = true;
		m_NavUpBest = PathLength(current, m_Path, m_PathIdx);
		m_NavUpStall = 0;
		m_AvoidFor = 0;
		return true;
	}

	protected bool PostTaken(vector goal)
	{
		BotsServer srv = BotsServer.Get();
		if (!srv || !srv.AliveBots())
			return false;
		array<PlayerBase> squad = srv.AliveBots();
		for (int member = 0; member < squad.Count(); member++)
		{
			PlayerBase mate = squad.Get(member);
			if (!mate || mate == m_Bot || !mate.IsAlive())
				continue;
			BotBrain brain = mate.Bots_GetBrain();
			if (brain && brain.m_CampId == m_CampId && brain.m_HighPostActive && vector.Distance(goal, brain.m_HighPostGoal) < 1.6)
				return true;
		}
		return false;
	}

	protected bool PostLadderBusy()
	{
		BotsServer srv = BotsServer.Get();
		if (!srv || !srv.AliveBots())
			return false;
		array<PlayerBase> squad = srv.AliveBots();
		for (int member = 0; member < squad.Count(); member++)
		{
			PlayerBase mate = squad.Get(member);
			if (!mate || mate == m_Bot || !mate.IsAlive() || !mate.GetCommand_Ladder())
				continue;
			BotBrain brain = mate.Bots_GetBrain();
			if (brain && brain.m_Ladder == m_Ladder && brain.m_LadderIdx == m_LadderIdx)
				return true;
		}
		return false;
	}

	protected array<ref BotsClimbEntry> ProvenPostEntries()
	{
		array<ref BotsClimbEntry> entries;
		if (s_PostEntries.Find(m_CampId, entries) && entries)
			return entries;
		entries = new array<ref BotsClimbEntry>();
		s_PostEntries.Set(m_CampId, entries);
		string path = "$profile:Bots/climbs/camp_" + m_CampId + ".txt";
		if (!FileExist(path))
			return entries;
		FileHandle file = OpenFile(path, FileMode.READ);
		if (!file)
			return entries;
		string line;
		array<string> parts = new array<string>();
		while (FGets(file, line) > 0 && entries.Count() < 32)
		{
			parts.Clear();
			line.Split(" ", parts);
			if (parts.Count() < 6)
				continue;
			BotsClimbEntry entry = new BotsClimbEntry();
			entry.Foot = Vector(parts[0].ToFloat(), parts[1].ToFloat(), parts[2].ToFloat());
			entry.Landing = Vector(parts[3].ToFloat(), parts[4].ToFloat(), parts[5].ToFloat());
			entry.Yaw = (entry.Landing - entry.Foot).VectorToAngles()[0];
			if (parts.Count() >= 7)
				entry.Yaw = parts[6].ToFloat();
			entries.Insert(entry);
		}
		CloseFile(file);
		return entries;
	}

	protected void SaveProvenPostEntry(BotsClimbEntry entry)
	{
		array<ref BotsClimbEntry> entries = ProvenPostEntries();
		for (int i = 0; i < entries.Count(); i++)
		{
			BotsClimbEntry other = entries[i];
			if (other && vector.Distance(other.Foot, entry.Foot) < 0.4 && vector.Distance(other.Landing, entry.Landing) < 0.5)
			{
				entries.Remove(i);
				break;
			}
		}
		entries.Insert(entry);
		if (entries.Count() > 32)
			entries.Remove(0);
		if (!FileExist("$profile:Bots/climbs"))
			MakeDirectory("$profile:Bots/climbs");
		FileHandle file = OpenFile("$profile:Bots/climbs/camp_" + m_CampId + ".txt", FileMode.WRITE);
		if (!file)
			return;
		foreach (BotsClimbEntry saved : entries)
		{
			if (!saved)
				continue;
			FPrintln(file, "" + saved.Foot[0] + " " + saved.Foot[1] + " " + saved.Foot[2] + " " + saved.Landing[0] + " " + saved.Landing[1] + " " + saved.Landing[2] + " " + saved.Yaw);
		}
		CloseFile(file);
	}

	protected bool ProvenEntranceBusy(vector foot)
	{
		BotsServer srv = BotsServer.Get();
		if (!srv || !srv.AliveBots())
			return false;
		array<PlayerBase> squad = srv.AliveBots();
		foreach (PlayerBase mate : squad)
		{
			if (!mate || mate == m_Bot || !mate.IsAlive())
				continue;
			BotBrain brain = mate.Bots_GetBrain();
			if (brain && brain.m_CampId == m_CampId && brain.m_PostProvenClimb && brain.m_ClimbPlan && vector.Distance(foot, brain.m_ClimbFoot) < 2)
				return true;
		}
		return false;
	}

	protected bool ChooseProvenPostEntry(vector pos)
	{
		if (pos[1] - GetGame().SurfaceY(pos[0], pos[2]) > 1.2)
			return false;
		array<ref BotsClimbEntry> entries = ProvenPostEntries();
		float best = 100000;
		BotsClimbEntry chosen;
		array<vector> chosenPath = new array<vector>();
		foreach (BotsClimbEntry entry : entries)
		{
			if (!entry || FailedPostEntrance(entry.Foot) || ProvenEntranceBusy(entry.Foot))
				continue;
			if (BotsUtil.Dist2D(m_Home, entry.Foot) > m_Radius + 15 || BotsUtil.Dist2D(pos, entry.Foot) > 60 || Math.AbsFloat(pos[1] - entry.Foot[1]) > 1.2)
				continue;
			float gain = entry.Landing[1] - entry.Foot[1];
			if (gain < 0.9 || gain > 2.75 || DeepWater(entry.Foot) || DeepWater(entry.Landing))
				continue;
			float floorY;
			if (!FloorAtWide(entry.Landing[0], entry.Landing[2], entry.Landing[1] + 0.4, entry.Landing[1] - 0.4, floorY))
				continue;
			array<vector> approach = new array<vector>();
			if (!HighPostEntryPath(pos, entry.Foot, approach))
				continue;
			float score = PathLength(pos, approach, 0) + gain * 2;
			if (PostTaken(entry.Landing))
				score += 5;
			if (score >= best)
				continue;
			best = score;
			chosen = entry;
			chosenPath.Clear();
			foreach (vector point : approach)
				chosenPath.Insert(point);
		}
		if (!chosen)
			return false;
		ClearLadder();
		m_NavUp = false;
		StartClimbPlan(chosen.Landing, chosen.Foot, false);
		m_LearnedClimb = true;
		m_LearnedClimbYaw = chosen.Yaw;
		m_HighPostGoal = chosen.Landing;
		m_HighPostEntrance = chosen.Foot;
		m_PostProvenClimb = true;
		foreach (vector step : chosenPath)
			m_Path.Insert(step);
		m_PathIdx = 0;
		m_PathGoal = chosen.Foot;
		Print("[Bots] camp " + m_CampId + " role " + m_Role + ": using a confirmed climb entrance " + chosen.Foot);
		return true;
	}

	// A mapped takeoff beneath another floor cannot turn into a climb from below.
	protected bool OpenPostEntrance(vector at)
	{
		vector from = at + Vector(0, 0.3, 0);
		vector to = at + Vector(0, 3.0, 0);
		vector contact;
		vector normal;
		int component;
		set<Object> hits = new set<Object>();
		if (!DayZPhysics.RaycastRV(from, to, contact, normal, component, hits, null, m_Bot, false, false, ObjIntersectGeom, 0.0))
			return true;
		for (int hit = 0; hit < hits.Count(); hit++)
		{
			Object roof = hits.Get(hit);
			if (!roof || roof.IsMan() || DayZCreature.Cast(roof) || roof.IsTree() || roof.IsBush() || roof.IsInherited(ItemBase) || roof.IsTransport())
				continue;
			return false;
		}
		return true;
	}

	protected bool FailedPostEntrance(vector entry)
	{
		if (GetGame().GetTime() >= m_FailedEntranceUntil)
		{
			m_FailedHighPostEntrances.Clear();
			return false;
		}
		foreach (vector failed : m_FailedHighPostEntrances)
		{
			if (vector.Distance(entry, failed) < 1.5)
				return true;
		}
		return false;
	}

	protected void RememberFailedPostEntrance()
	{
		if (m_HighPostEntrance == vector.Zero || FailedPostEntrance(m_HighPostEntrance))
			return;
		if (m_FailedHighPostEntrances.Count() >= 8)
			m_FailedHighPostEntrances.Remove(0);
		m_FailedHighPostEntrances.Insert(m_HighPostEntrance);
		m_FailedEntranceUntil = GetGame().GetTime() + 60000;
	}

	protected bool HighPostEntryPath(vector from, vector entry, array<vector> approach)
	{
		approach.Clear();
		if (DeepWater(entry))
			return false;
		if (vector.Distance(from, entry) < 1.0 && WaterSafeSegment(from, entry) && WalkClear(from, entry))
		{
			approach.Insert(entry);
			return true;
		}
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		if (world)
		{
			vector onFrom;
			vector onEntry;
			if (world.SampleNavmeshPosition(from, 2, s_Filter, onFrom) && world.SampleNavmeshPosition(entry, 1.5, s_Filter, onEntry))
			{
				array<vector> found = new array<vector>();
				if (WaterSafeSegment(from, onFrom) && world.FindPath(onFrom, onEntry, s_Filter, found) && found.Count() > 0 && WaterSafePath(found))
				{
					vector last = found[found.Count() - 1];
					if (vector.Distance(last, entry) < 1.6 && WaterSafeSegment(last, entry) && WalkClear(last, entry))
					{
						foreach (vector p : found)
							approach.Insert(p);
						if (vector.Distance(last, entry) > 0.15)
							approach.Insert(entry);
						return true;
					}
				}
			}
		}
		if (BotsUtil.Dist2D(from, entry) <= 12 && Math.AbsFloat(from[1] - entry[1]) < 0.8 && WaterSafeSegment(from, entry) && WalkClear(from, entry))
		{
			approach.Insert(entry);
			return true;
		}
		return false;
	}

	protected void HighPostReachability(BotsNavGrid nav, vector pos, array<int> parents, array<int> steps, array<ref array<vector>> approaches)
	{
		int total = nav.m_Y.Count();
		parents.Resize(total);
		steps.Resize(total);
		approaches.Resize(total);
		array<bool> allowed = new array<bool>();
		allowed.Resize(total);
		for (int node = 0; node < total; node++)
		{
			parents[node] = -2;
			steps[node] = -1;
			vector nodePos = nav.NodePos(node);
			allowed[node] = !DeepWater(nodePos);
			if (GetGame().GetTime() < m_BlockedAscentUntil && vector.Distance(nodePos, m_BlockedAscent) < 0.8)
				allowed[node] = false;
		}
		array<int> queue = new array<int>();
		int currentNode = nav.NodeAt(pos);
		if (nav.IsFloor(currentNode) && pos[1] - GetGame().SurfaceY(pos[0], pos[2]) > 0.6)
		{
			for (int floorCandidateIdx = 0; floorCandidateIdx < total; floorCandidateIdx++)
			{
				if (!nav.IsFloor(floorCandidateIdx) || !allowed[floorCandidateIdx])
					continue;
				vector startFloor = nav.NodePos(floorCandidateIdx);
				if (vector.Distance(pos, startFloor) > 2.0 || Math.AbsFloat(startFloor[1] - pos[1]) > 0.65)
					continue;
				if (vector.Distance(pos, startFloor) >= 0.55 && !DeckWalkClear(pos, startFloor))
					continue;
				parents[floorCandidateIdx] = -1;
				steps[floorCandidateIdx] = Math.Round(vector.Distance(pos, startFloor));
				queue.Insert(floorCandidateIdx);
			}
		}
		else
		{
			array<float> distances = new array<float>();
			distances.Resize(total);
			for (int entry = 0; entry < total; entry++)
			{
				distances[entry] = 100000;
				if (nav.m_Ground[entry] && allowed[entry] && nav.m_Adj[entry].Count() > 0 && !FailedPostEntrance(nav.NodePos(entry)))
					{
					float rise = 3.0;
					foreach (int entryLink : nav.m_Adj[entry])
					{
						int floorNode = entryLink;
						if (entryLink < 0)
							floorNode = -entryLink - 1;
						if (!nav.IsFloor(floorNode))
							continue;
						float entryRise = Math.AbsFloat(nav.NodePos(floorNode)[1] - nav.NodePos(entry)[1]);
						if (entryRise < rise)
							rise = entryRise;
					}
					distances[entry] = BotsUtil.Dist2D(pos, nav.NodePos(entry)) + rise * 8;
				}
			}
			for (int attempt = 0; attempt < 48 && queue.Count() < 8; attempt++)
			{
				int entrance = -1;
				float closest = 100000;
				for (int index = 0; index < total; index++)
				{
					if (distances[index] < closest)
					{
						closest = distances[index];
						entrance = index;
					}
				}
				if (entrance < 0 || closest > 60)
					break;
				distances[entrance] = 100000;
				vector entryPoint = nav.NodePos(entrance);
				bool nearExisting = false;
				foreach (int root : queue)
				{
					if (vector.Distance(entryPoint, nav.NodePos(root)) < 2)
						nearExisting = true;
				}
				if (nearExisting)
					continue;
				array<vector> approach = new array<vector>();
				if (ProvenEntranceBusy(entryPoint) || !OpenPostEntrance(entryPoint) || !HighPostEntryPath(pos, entryPoint, approach))
					continue;
				approaches[entrance] = approach;
				parents[entrance] = -1;
				steps[entrance] = Math.Round(PathLength(pos, approach, 0));
				queue.Insert(entrance);
			}
		}
		array<ref array<int>> buckets = new array<ref array<int>>();
		foreach (int seed : queue)
			HighPostBucket(buckets, steps[seed], seed);
		for (int cost = 0; cost < buckets.Count(); cost++)
		{
			array<int> bucket = buckets[cost];
			if (!bucket)
				continue;
			for (int cursor = 0; cursor < bucket.Count(); cursor++)
			{
				int here = bucket[cursor];
				if (steps[here] != cost)
					continue;
				foreach (int link : nav.m_Adj[here])
				{
					int neighbour = link;
					int linkCost = 1;
					if (link < 0)
					{
						neighbour = -link - 1;
						linkCost = 4;
					}
					if (neighbour < 0 || neighbour >= total || !allowed[neighbour])
						continue;
					if (link < 0)
						linkCost += Math.Round(Math.AbsFloat(nav.NodePos(neighbour)[1] - nav.NodePos(here)[1]) * 2);
					int nextCost = cost + linkCost;
					if (steps[neighbour] >= 0 && steps[neighbour] <= nextCost)
						continue;
					if (!WaterSafeSegment(nav.NodePos(here), nav.NodePos(neighbour)))
						continue;
					parents[neighbour] = here;
					steps[neighbour] = nextCost;
					HighPostBucket(buckets, nextCost, neighbour);
				}
			}
		}
	}

	protected void HighPostBucket(array<ref array<int>> buckets, int cost, int node)
	{
		while (buckets.Count() <= cost)
			buckets.Insert(null);
		if (!buckets[cost])
			buckets[cost] = new array<int>();
		buckets[cost].Insert(node);
	}

	protected bool UseHighPostRoute(BotsNavGrid nav, vector current, int goalNode, array<int> parents, array<ref array<vector>> approaches)
	{
		if (goalNode < 0 || goalNode >= parents.Count() || parents[goalNode] == -2)
			return false;
		array<int> chain = new array<int>();
		int at = goalNode;
		while (at >= 0)
		{
			chain.Insert(at);
			at = parents[at];
		}
		int root = chain[chain.Count() - 1];
		m_HighPostEntrance = nav.NodePos(root);
		m_Path.Clear();
		if (approaches[root])
		{
			foreach (vector groundPoint : approaches[root])
				m_Path.Insert(groundPoint);
		}
		for (int i = chain.Count() - 1; i >= 0; i--)
		{
			vector point = nav.NodePos(chain[i]);
			if (m_Path.Count() == 0 || vector.Distance(m_Path[m_Path.Count() - 1], point) > 0.15)
				m_Path.Insert(point);
		}
		if (m_Path.Count() == 0)
			return false;
		m_PathGoal = nav.NodePos(goalNode);
		m_PathIdx = 0;
		m_NavUp = true;
		m_NavUpBest = PathLength(current, m_Path, m_PathIdx);
		m_NavUpStall = 0;
		m_AvoidFor = 0;
		m_ReplanIn = 3;
		Print("[Bots] camp " + m_CampId + " role " + m_Role + ": high post route from entrance " + nav.NodePos(root) + ", " + m_Path.Count() + " points");
		return true;
	}

	protected bool FindMappedHighPost(vector pos, bool localOnly = false, bool higherOnly = false)
	{
		BotsServer srv = BotsServer.Get();
		if (!srv)
			return false;
		BotsNavGrid nav = srv.Nav(m_CampId);
		if (!nav || !nav.Ready)
		{
			if (GetGame().GetTime() >= m_NextHighPostLog)
			{
				m_NextHighPostLog = GetGame().GetTime() + 15000;
				Print("[Bots] camp " + m_CampId + " role " + m_Role + ": waiting for the high post navigation map");
			}
			return false;
		}
		array<int> parents = new array<int>();
		array<int> steps = new array<int>();
		array<ref array<vector>> approaches = new array<ref array<vector>>();
		HighPostReachability(nav, pos, parents, steps, approaches);
		array<float> scores = new array<float>();
		scores.Resize(nav.m_Y.Count());
		int candidates = 0;
		for (int node = 0; node < nav.m_Y.Count(); node++)
		{
			scores[node] = -100000;
			if (!nav.IsFloor(node) || parents[node] == -2)
				continue;
			vector candidate = nav.NodePos(node);
			float distance = BotsUtil.Dist2D(pos, candidate);
			if (distance > 60 || vector.Distance(candidate, m_HighPostFailed) < 2 || (localOnly && (distance > 6 || Math.AbsFloat(candidate[1] - pos[1]) > 0.8)))
				continue;
			float height = candidate[1] - GetGame().SurfaceY(candidate[0], candidate[2]);
			if (height < 1.2 || DeepWater(candidate) || candidate[1] > pos[1] + 4.0)
				continue;
			if (higherOnly && candidate[1] < pos[1] + 1.0)
				continue;
			float campDistance = BotsUtil.Dist2D(m_Home, candidate);
			if (campDistance > m_Radius + 15 || (m_Role != BotsRoleId.SNIPER && campDistance > 35))
				continue;
			scores[node] = height * 3 - distance * 0.35 - campDistance * 0.65 - steps[node] * 0.65;
			candidates++;
		}
		int unsupported = 0;
		int unrouted = 0;
		for (int attempt = 0; attempt < 40; attempt++)
		{
			int bestNode = -1;
			float bestScore = -100000;
			for (int index = 0; index < scores.Count(); index++)
			{
				if (scores[index] > bestScore)
				{
					bestScore = scores[index];
					bestNode = index;
				}
			}
			if (bestNode < 0)
				break;
			scores[bestNode] = -100000;
			vector goal = nav.NodePos(bestNode);
			if (PostTaken(goal))
				continue;
			float support;
			if (!FloorAt(goal[0], goal[2], goal[1] + 0.35, goal[1] - 0.35, support))
			{
				unsupported++;
				continue;
			}
			int supportedSides = 0;
			if (FloorAt(goal[0] + 0.35, goal[2], goal[1] + 0.35, goal[1] - 0.35, support))
				supportedSides++;
			if (FloorAt(goal[0] - 0.35, goal[2], goal[1] + 0.35, goal[1] - 0.35, support))
				supportedSides++;
			if (FloorAt(goal[0], goal[2] + 0.35, goal[1] + 0.35, goal[1] - 0.35, support))
				supportedSides++;
			if (FloorAt(goal[0], goal[2] - 0.35, goal[1] + 0.35, goal[1] - 0.35, support))
				supportedSides++;
			if (supportedSides < 2)
			{
				unsupported++;
				continue;
			}
			if (!UseHighPostRoute(nav, pos, bestNode, parents, approaches))
			{
				unrouted++;
				continue;
			}
			m_HighPostGoal = goal;
			return true;
		}
		if (!localOnly && GetGame().GetTime() >= m_NextHighPostLog)
		{
			m_NextHighPostLog = GetGame().GetTime() + 15000;
			Print("[Bots] camp " + m_CampId + " role " + m_Role + ": high post search, candidates " + candidates + ", unsupported " + unsupported + ", no route " + unrouted);
		}
		return false;
	}

	int m_NextHighPostLog;
	bool m_TowerClimb;                        // on the way up a tower's ladder (a position, not a way to him)
	bool m_HighGround;                        // gone for a tower / a house (the sniper and two riflemen at most)
	bool m_HouseHold;                         // holding a doorway / room of a house
	float m_HighIn;

	// a tower or a house near: the sniper always looks for one, riflemen now and then (two of the camp at most)
	protected bool TakeHighGround()
	{
		if (FindTower())
		{
			m_TowerClimb = true;
			m_HighGround = true;
			m_Tactic = BotTactic.NONE;
			m_Path.Clear();
			Print("[Bots] camp " + m_CampId + " role " + m_Role + ": up the tower " + m_Ladder.GetType() + " for a position");
			return true;
		}
		vector spot;
		if (FindHouseSpot(spot))
		{
			m_HighGround = true;
			m_HouseHold = true;
			GoTo(spot, BotTactic.HOLD);
			Print("[Bots] camp " + m_CampId + " role " + m_Role + ": into a house for a position, " + spot);
			return true;
		}
		return false;
	}

	// a ladder at least 3 m high within 60 m, its top with a view of the enemy, nobody at its foot
	protected bool FindTower(bool highPost = false)
	{
		vector me = m_Bot.GetPosition();
		vector eye = vector.Zero;
		if (m_Target)
			eye = FoeEye();
		array<Object> objs = new array<Object>();
		GetGame().GetObjectsAtPosition(me, 60, objs, null);
		float best = 1000000;
		bool found = false;
		foreach (Object o : objs)
		{
			Building b = Building.Cast(o);
			if (!b || b == m_LadderFailed)
				continue;
			int n = b.GetLaddersCount();
			for (int i = 0; i < n; i++)
			{
				vector top = LadderPoint(b, b.GetLadderPosTop(i));
				vector bottom = LadderPoint(b, b.GetLadderPosBottom(i));
				float tall = top[1] - bottom[1];
				if (tall < 3 || (!highPost && bottom[1] > me[1] + 2))
					continue;
				vector topEye = top + Vector(0, 1.5, 0);
				if (!highPost && m_Target && Blocks(topEye, eye))
					continue;                    // no view of him from up there
				if (!highPost && MateNear(bottom, 3))
					continue;
				float d = vector.Distance(me, bottom);
				if (highPost)
				{
					float campDistance = BotsUtil.Dist2D(m_Home, bottom);
					if (campDistance > m_Radius + 15 || (m_Role != BotsRoleId.SNIPER && campDistance > 35))
						continue;
					d += campDistance * 0.75;
					d -= Math.Min(20, top[1] - GetGame().SurfaceY(top[0], top[2])) * 2;
					string towerType = b.GetType();
					towerType.ToLower();
					if (towerType.Contains("tower") || towerType.Contains("deerstand"))
						d -= 35;
				}
				if (d >= best)
					continue;
				best = d;
				found = true;
				m_Ladder = b;
				m_LadderIdx = i;
				m_LadderTop = top;
				m_LadderBottom = bottom;
			}
		}
		return found;
	}

	// a house with an open door within 40 m (not his own house): just inside its nearest door
	protected bool FindHouseSpot(out vector spot)
	{
		vector me = m_Bot.GetPosition();
		array<Object> objs = new array<Object>();
		GetGame().GetObjectsAtPosition(me, 40, objs, null);
		float best = 1000000;
		Building pick = null;
		foreach (Object o : objs)
		{
			Building b = Building.Cast(o);
			if (!b || b.GetDoorCount() == 0 || b == m_EnemyHouse)
				continue;
			if (InsideBox(b, m_LastSeenPos))
				continue;
			float d = vector.Distance(me, b.GetPosition());
			if (d >= best || MateNear(b.GetPosition(), 4))
				continue;
			best = d;
			pick = b;
		}
		if (!pick || !PickEntry(pick, me))
			return false;
		spot = m_EntryIn;
		return true;
	}

	// riflemen of the camp gone for a tower / a house now
	protected int HighGrounders()
	{
		int n = 0;
		BotsServer srv = BotsServer.Get();
		if (!srv || !srv.AliveBots())
			return 0;
		array<PlayerBase> all = srv.AliveBots();
		for (int i = 0; i < all.Count(); i++)
		{
			PlayerBase mate = all.Get(i);
			if (!mate || mate == m_Bot || !mate.IsAlive())
				continue;
			BotBrain mb = mate.Bots_GetBrain();
			if (mb && mb.m_CampId == m_CampId && mb.m_HighGround && mb.m_Role == BotsRoleId.RIFLEMAN)
				n++;
		}
		return n;
	}

	// ---------------------------------------------------------------- pushing as a group

	float m_CoverFor;
	float m_PushAfter = 7;
	float m_GroupIn;
	float m_GroupAhead;

	// camp mates running somewhere right now (only a couple move at once, the rest cover them)
	protected int MovingMates()
	{
		BotsServer srv = BotsServer.Get();
		if (!srv || !srv.AliveBots())
			return 0;
		array<PlayerBase> all = srv.AliveBots();
		int n = 0;
		for (int i = 0; i < all.Count(); i++)
		{
			PlayerBase mate = all.Get(i);
			if (!mate || mate == m_Bot || !mate.IsAlive())
				continue;
			BotBrain mb = mate.Bots_GetBrain();
			if (mb && mb.m_CampId == m_CampId && mb.m_Tactic == BotTactic.MOVE)
				n++;
		}
		return n;
	}

	// how many metres closer to the enemy this bot is than its fighting mates on average
	protected float AheadOfGroup(vector pos)
	{
		if (m_GroupIn > GetGame().GetTickTime())
			return m_GroupAhead;
		m_GroupIn = GetGame().GetTickTime() + 1;
		m_GroupAhead = 0;
		BotsServer srv = BotsServer.Get();
		if (!srv || !srv.AliveBots() || !m_Target)
			return 0;
		array<PlayerBase> all = srv.AliveBots();
		vector foePos = m_Target.GetPosition();
		float sum = 0;
		int n = 0;
		for (int i = 0; i < all.Count(); i++)
		{
			PlayerBase mate = all.Get(i);
			if (!mate || mate == m_Bot || !mate.IsAlive())
				continue;
			BotBrain mb = mate.Bots_GetBrain();
			if (!mb || mb.m_CampId != m_CampId || mb.m_Target != m_Target || mb.m_Role == BotsRoleId.SNIPER)
				continue;
			sum += BotsUtil.Dist2D(mate.GetPosition(), foePos);
			n++;
		}
		if (n == 0)
			return 0;
		m_GroupAhead = sum / n - BotsUtil.Dist2D(pos, foePos);
		return m_GroupAhead;
	}

	// the next cover forward: closer to the enemy by at least 4 m, hidden crouched, shooting standing
	protected bool FindAdvance(out vector spot)
	{
		vector pos = m_Bot.GetPosition();
		vector foePos = m_Target.GetPosition();
		vector eye = FoeEye();
		float foeDist = BotsUtil.Dist2D(pos, foePos);
		vector toFoe = foePos - pos;
		toFoe[1] = 0;
		toFoe.Normalize();
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		bool found = false;
		float best = -1000000;
		array<float> radii = {5, 8, 11};
		foreach (float r : radii)
		{
			for (int k = 0; k < 14; k++)
			{
				float ang = k * 25.7 + Math.RandomFloat(-8, 8);
				vector dir = Vector(ang, 0, 0).AnglesToVector();
				dir[1] = 0;
				dir.Normalize();
				if (vector.Dot(dir, toFoe) < 0.35)
					continue;                         // forward only
				vector cand = pos + dir * r;
				cand[1] = GetGame().SurfaceY(cand[0], cand[2]);
				if (world)
				{
					vector onMesh;
					if (!world.SampleNavmeshPosition(cand, 1.5, s_Filter, onMesh))
						continue;
					cand = onMesh;
				}
				float fd = BotsUtil.Dist2D(cand, foePos);
				if (fd < 8 || fd > foeDist - 4)
					continue;
				if (SpotTaken(cand, 2.5))
					continue;
				if (!Blocks(eye, cand + Vector(0, 0.9, 0)))
					continue;                         // no cover there
				if (Blocks(eye, cand + Vector(0, 1.55, 0)))
					continue;                         // no shot from there
				float score = -fd - r * 0.5;
				if (score > best)
				{
					best = score;
					spot = cand;
					found = true;
				}
			}
		}
		return found;
	}

	// ---------------------------------------------------------------- throwing a flashbang (with the animation)

	int m_ThrowStage;
	float m_ThrowFor;
	vector m_ThrowAt;
	EntityAI m_ThrowGun;
	Grenade_Base m_ThrowNade;

	// rifle to the back, a flashbang to the hand, the throw of the game, the rifle back.
	// No free slot on the back: the old throw without the animation
	protected bool StartThrow(vector at)
	{
		if (m_Bot.GetCurrentCommandID() != DayZPlayerConstants.COMMANDID_MOVE && !BotsAimCommand.Cast(m_Bot.GetCommand_Script()))
			return false;
		EntityAI gun = m_Bot.GetHumanInventory().GetEntityInHands();
		if (!gun || !m_Bot.GetCommandModifier_Weapons())
			return false;
		BotsAimCommand aimCmd = BotsAimCommand.Cast(m_Bot.GetCommand_Script());
		if (aimCmd)
		{
			aimCmd.m_Stop = true;
			aimCmd.SetFlagFinished(true);
		}
		if (!m_Bot.ServerTakeEntityToInventory(FindInventoryLocationType.ATTACHMENT, gun))
			return ThrowFlash(at);
		m_ThrowGun = gun;
		m_ThrowAt = at;
		m_ThrowStage = 1;
		m_ThrowFor = 0;
		m_ThrowNade = null;
		return true;
	}

	protected void ThrowStep(float dt, HumanInputController hic)
	{
		m_ThrowFor += dt;
		hic.OverrideRaise(HumanInputControllerOverrideType.ENABLED, false);
		hic.OverrideMovementSpeed(HumanInputControllerOverrideType.ENABLED, 0);
		vector toAt = m_ThrowAt - m_Bot.GetPosition();
		Aim(hic, dt, true, toAt.VectorToAngles()[0], false, 0);
		HumanCommandWeapons hcw = m_Bot.GetCommandModifier_Weapons();
		EntityAI inHands = m_Bot.GetHumanInventory().GetEntityInHands();

		if (m_ThrowStage == 1)
		{
			// the rifle went to the back: the grenade to the hand, the pin out
			if (m_ThrowFor > 2.5)
			{
				// the rifle would not go to the back (or the hands stay busy): thrown without the animation
				ThrowLog("the hands stay busy (" + DescribeHands(inHands) + ", cmd " + m_Bot.GetCurrentCommandID() + "): thrown without the animation");
				ThrowFlash(m_ThrowAt);
				EndThrow();
				return;
			}
			if (m_ThrowFor < 0.4 || m_Bot.GetCurrentCommandID() != DayZPlayerConstants.COMMANDID_MOVE)
				return;
			if (inHands)
				return;
			m_ThrowNade = Grenade_Base.Cast(m_Bot.GetHumanInventory().CreateInHands("FlashGrenade"));
			if (!m_ThrowNade)
			{
				ThrowLog("no flashbang in the hand: thrown without the animation");
				ThrowFlash(m_ThrowAt);
				EndThrow();
				return;
			}
			m_ThrowNade.Unpin();
			m_ThrowStage = 2;
			m_ThrowFor = 0;
			return;
		}
		if (m_ThrowStage == 2)
		{
			// the throwing stance, turned to the spot
			if (m_ThrowFor < 0.5)
				return;
			if (hcw)
				hcw.SetThrowingMode(true);
			if (m_ThrowFor < 1.0 || Math.AbsFloat(m_AimErrYaw) > 15)
			{
				if (m_ThrowFor < 3)
					return;
			}
			if (hcw)
				hcw.ThrowItem(1);
			m_ThrowStage = 3;
			m_ThrowFor = 0;
			return;
		}
		if (m_ThrowStage == 3)
		{
			// the hand lets go (the animation event), or late anyway
			bool leave = hcw && hcw.WasItemLeaveHandsEvent();
			if (!leave && m_ThrowFor < 1.5)
				return;
			if (m_ThrowNade && inHands == m_ThrowNade)
			{
				int hand = m_Bot.GetBoneIndexByName("RightHand_Dummy");
				vector start = EyePos() + Vector(0, 0.2, 0);
				if (hand >= 0)
					start = m_Bot.GetBonePositionWS(hand);
				m_Bot.ServerDropEntity(m_ThrowNade);
				GetGame().GetCallQueue(CALL_CATEGORY_GAMEPLAY).CallLater(Launch, 30, false, m_ThrowNade, start, m_ThrowAt);
				Print("[Bots] camp " + m_CampId + ": a flashbang thrown " + Math.Round(vector.Distance(start, m_ThrowAt)) + " m");
			}
			else
			{
				ThrowLog("the flashbang left the hands by itself (" + DescribeHands(inHands) + "): thrown without the animation");
				if (!m_ThrowNade || m_ThrowNade.GetHierarchyRoot() == m_Bot)
					ThrowFlash(m_ThrowAt);
			}
			m_ThrowStage = 4;
			m_ThrowFor = 0;
			return;
		}
		if (m_ThrowStage == 4)
		{
			// the rest of the throw, then the rifle back to the hands
			if (m_ThrowFor < 0.7)
				return;
			if (hcw && hcw.IsThrowingMode())
				hcw.SetThrowingMode(false);
			EndThrow();
		}
	}

	static int s_ThrowLogs;

	protected void ThrowLog(string text)
	{
		if (s_ThrowLogs >= 10)
			return;
		s_ThrowLogs++;
		Print("[Bots] camp " + m_CampId + ": flashbang: " + text);
	}

	protected string DescribeHands(EntityAI e)
	{
		if (!e)
			return "empty hands";
		return e.GetType();
	}

	protected void EndThrow()
	{
		HumanCommandWeapons hcw = m_Bot.GetCommandModifier_Weapons();
		if (hcw && hcw.IsThrowingMode())
			hcw.SetThrowingMode(false);
		EntityAI inHands = m_Bot.GetHumanInventory().GetEntityInHands();
		if (inHands && inHands == m_ThrowNade)
			m_Bot.ServerDropEntity(inHands);       // something went wrong: the flashbang falls (and goes off)
		if (m_ThrowGun && m_ThrowGun.GetHierarchyRoot() == m_Bot)
			m_Bot.ServerTakeEntityToHands(m_ThrowGun);
		m_ThrowStage = 0;
		m_ThrowGun = null;
		m_ThrowNade = null;
		m_StanceIdx = -1;
		m_RaiseHold = 0;
	}

	// the flashbang flies from the hand over an arc to the spot
	protected void Launch(Grenade_Base nade, vector from, vector at)
	{
		if (!nade)
			return;
		vector vel;
		if (!ArcVelocity(from, at, vel))
			vel = (at - from).Normalized() * 8 + Vector(0, 4, 0);
		nade.SetPosition(from);
		float mass = GetGame().ConfigGetFloat("CfgVehicles FlashGrenade weight") / 1000;
		if (mass <= 0)
			mass = 0.35;
		nade.ThrowPhysically(null, vel * mass, false);
	}

	protected bool ArcVelocity(vector from, vector at, out vector vel)
	{
		vector flat = at - from;
		flat[1] = 0;
		float d = flat.Length();
		if (d < 1)
			return false;
		flat.Normalize();
		float h = at[1] + 0.3 - from[1];
		float ang = 35 * Math.DEG2RAD;
		float den = 2 * Math.Cos(ang) * Math.Cos(ang) * (d * Math.Tan(ang) - h);
		if (den <= 0.1)
		{
			ang = 55 * Math.DEG2RAD;
			den = 2 * Math.Cos(ang) * Math.Cos(ang) * (d * Math.Tan(ang) - h);
			if (den <= 0.1)
				return false;
		}
		float v = Math.Sqrt(9.81 * d * d / den);
		if (v > 25)
			return false;
		vel = flat * (v * Math.Cos(ang)) + Vector(0, v * Math.Sin(ang), 0);
		return true;
	}

	// a closed door right ahead (not locked): open it, like a player does
	protected bool OpenDoorAhead(float yaw)
	{
		vector dir = Vector(yaw, 0, 0).AnglesToVector();
		dir[1] = 0;
		dir.Normalize();
		vector from = m_Bot.GetPosition() + Vector(0, 1.2, 0) + dir * 0.2;
		vector to = from + dir * 1.8;
		vector contact;
		vector contactDir;
		int component;
		set<Object> hits = new set<Object>();
		if (!DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, m_Bot, false, false, ObjIntersectView, 0.0))
			return false;
		for (int i = 0; i < hits.Count(); i++)
		{
			Building house = Building.Cast(hits.Get(i));
			if (!house)
				continue;
			int door = house.GetDoorIndex(component);
			if (door < 0 || house.IsDoorOpen(door) || house.IsDoorOpening(door) || house.IsDoorLocked(door))
				return false;
			house.OpenDoor(door);
			return true;
		}
		return false;
	}

	// a fence / low wall / box ahead: vault over it or climb on it (up to 2.75 m), like a player does
	protected bool TryClimb(float yaw)
	{
		if (m_ClimbWait > 0)
			return false;
		// only facing the obstacle (the test looks straight ahead): turning first, the test as soon as
		// he faces it (no 2 s wait for a test that could not work)
		float off = BotsUtil.AngleDiff(yaw, m_Bot.GetOrientation()[0]);
		float climbAlignment = 30;
		if (m_AtStep || m_ClimbPlan)
			climbAlignment = 12;
		if (Math.AbsFloat(off) > climbAlignment)
			return false;
		m_ClimbWait = 2;
		if (m_AtStep || m_ClimbPlan)
			m_ClimbWait = 0.5;
		HumanCommandMove climbMove = m_Bot.GetCommand_Move();
		if (climbMove && climbMove.IsChangingStance())
			return false;
		m_ClimbTests++;
		if (m_Bot.GetCurrentCommandID() != DayZPlayerConstants.COMMANDID_MOVE || m_Bot.IsSwimming())
		{
			ClimbNote("not walking (cmd " + m_Bot.GetCurrentCommandID() + " swim " + B(m_Bot.IsSwimming()) + ")");
			return false;
		}

		SHumanCommandClimbSettings hcls = m_Bot.GetDayZPlayerType().CommandClimbSettingsW();
		hcls.m_fFwMaxDistance = 2.0;
		hcls.m_fBackwardsCheckDist = 0;
		SHumanCommandClimbResult climbRes = new SHumanCommandClimbResult();
		HumanCommandClimb.DoPerformClimbTest(m_Bot, climbRes, 0);
		if (!climbRes.m_bIsClimb && !climbRes.m_bIsClimbOver)
		{
			ClimbNote("game test: nothing to climb ahead (h " + climbRes.m_fClimbHeight + ")");
			return false;
		}
		int climbType = -1;
		if (climbRes.m_fClimbHeight < 1.1)
			climbType = 0;
		else if (climbRes.m_fClimbHeight < 1.7)
			climbType = 1;
		else if (climbRes.m_fClimbHeight < 2.75)
			climbType = 2;
		if (climbType < 0)
		{
			ClimbNote("too high (" + climbRes.m_fClimbHeight + " m)");
			return false;
		}
		ClimbNote("CLIMB type " + climbType + " h " + climbRes.m_fClimbHeight);
		m_ClimbTakeoff = m_Bot.GetPosition();
		m_ClimbTakeoffYaw = m_Bot.GetOrientation()[0];
		m_Bot.StartCommand_Climb(climbRes, climbType);
		m_ClimbStarted = true;
		m_NavUpStall = 0;
		m_Bot.StopHandEvent();
		m_StanceIdx = -1;
		return true;
	}

	float m_WpSlope;

	int m_ClimbTests;
	string m_ClimbLast = "-";
	bool m_AtStep;
	bool m_UpBit;
	float m_StepFor;

	// what the last climb test said (in the diag line; printed while the enemy is up high)
	protected void ClimbNote(string text)
	{
		m_ClimbLast = text;
		if (m_Above || m_HighPostActive)
			Print("[Bots] camp " + m_CampId + " role " + m_Role + " climb test " + m_ClimbTests + " at " + m_Bot.GetPosition() + ": " + text);
	}

	protected bool Blocked(float yaw)
	{
		vector dir = Vector(yaw, 0, 0).AnglesToVector();
		dir[1] = 0;
		dir.Normalize();
		vector base = m_Bot.GetPosition();
		for (int h = 0; h < 2; h++)
		{
			float height = 0.5;
			if (h == 1)
				height = 1.2;
			// on stairs the rays go up / down along the steps (else every step is «a wall»)
			vector from = base + Vector(0, height + m_WpSlope * 0.3, 0) + dir * 0.3;
			vector to = from + dir * 1.4 + Vector(0, m_WpSlope * 1.4, 0);
			vector contact;
			vector contactDir;
			int component;
			set<Object> hits = new set<Object>();
			if (!DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, m_Bot, false, false, ObjIntersectGeom, 0.0))
				continue;
			bool solid = true;
			for (int i = 0; i < hits.Count(); i++)
			{
				Object o = hits.Get(i);
				// people and animals move away, own gear does not count
				if (o && (o.IsMan() || DayZCreature.Cast(o)))
					solid = false;
				EntityAI e = EntityAI.Cast(o);
				if (e && e.GetHierarchyRoot() == m_Bot)
					solid = false;
			}
			if (solid)
				return true;
		}
		return false;
	}

	// walk round: the nearest free direction to either side
	protected void StartAvoid(float yaw)
	{
		array<float> tries = {40, 75, 110, 150};
		float side = 1;
		if (Math.RandomInt(0, 2) == 1)
			side = -1;
		foreach (float add : tries)
		{
			for (int s = 0; s < 2; s++)
			{
				float test = yaw + add * side;
				if (s == 1)
					test = yaw - add * side;
				if (!Blocked(test))
				{
					m_AvoidYaw = test;
					m_AvoidFor = 1.2;
					return;
				}
			}
		}
		m_AvoidYaw = yaw + 180;
		m_AvoidFor = 1.5;
	}

	// ---------------------------------------------------------------- low ways, ladders, an enemy up high

	float m_LowIn;
	int m_LowStance;                          // 1 = ducked, 2 = crawling
	int m_LowCandidate;
	int m_LowConfirm;

	// the way ahead: 0 = free (or a wall), 1 = only ducked (blocked at the head, free at the waist),
	// 2 = only crawling (blocked at the waist too, free just above the ground). A wall blocks every height
	protected int LowAhead(float yaw)
	{
		vector dir = Vector(yaw, 0, 0).AnglesToVector();
		dir[1] = 0;
		dir.Normalize();
		vector last = m_Bot.GetPosition();
		int low = LowCeilingAt(last);
		for (int sample = 0; sample < 4; sample++)
		{
			vector at = last + dir * 0.4;
			float floorY;
			if (!FloorAt(at[0], at[2], last[1] + 0.48, last[1] - 0.45, floorY))
				break;
			at[1] = floorY;
			vector delta = at - last;
			float segmentLength = delta.Length();
			if (segmentLength < 0.01 || SolidRay(last + Vector(0, 0.28, 0), delta.Normalized(), segmentLength))
				break;
			int sampleLow = LowCeilingAt(at);
			if (sampleLow > low)
				low = sampleLow;
			last = at;
		}
		return low;
	}

	// Only a solid overhead surface reduces standing clearance. Ground slopes,
	// vegetation, the side of a wall, and other characters do not require crawling.
	protected int LowCeilingAt(vector at)
	{
		vector from = at + Vector(0, 0.25, 0);
		vector to = at + Vector(0, 1.75, 0);
		vector contact;
		vector normal;
		int component;
		set<Object> hits = new set<Object>();
		if (!DayZPhysics.RaycastRV(from, to, contact, normal, component, hits, null, m_Bot, false, false, ObjIntersectGeom, 0.0))
			return 0;
		if (Math.AbsFloat(normal[1]) < 0.25)
			return 0;
		bool solid = false;
		for (int hit = 0; hit < hits.Count(); hit++)
		{
			Object obstacle = hits.Get(hit);
			if (!obstacle || obstacle.IsTree() || obstacle.IsBush() || obstacle.IsMan() || DayZCreature.Cast(obstacle))
				continue;
			if (obstacle.IsInherited(ItemBase) || obstacle.IsTransport())
				continue;
			solid = true;
			break;
		}
		if (!solid)
			return 0;
		float clearance = contact[1] - at[1];
		if (clearance < 0.5)
			return 0;
		if (clearance < 1.05)
			return 2;
		return 1;
	}

	protected bool SolidRay(vector from, vector dir, float len)
	{
		vector contact;
		vector contactDir;
		int component;
		set<Object> hits = new set<Object>();
		if (!DayZPhysics.RaycastRV(from, from + dir * len, contact, contactDir, component, hits, null, m_Bot, false, false, ObjIntersectGeom, 0.0))
			return false;
		if (hits.Count() == 0)
			return true;                          // the ground itself
		for (int i = 0; i < hits.Count(); i++)
		{
			Object o = hits.Get(i);
			if (!o || o.IsMan() || DayZCreature.Cast(o))
				continue;
			EntityAI e = EntityAI.Cast(o);
			if (e && e.GetHierarchyRoot() == m_Bot)
				continue;
			return true;
		}
		return false;
	}

	bool m_Above;                             // the target stands high above (a platform, a roof)
	float m_UpSearchIn;
	Building m_Ladder;
	int m_LadderIdx = -1;
	vector m_LadderBottom;
	vector m_LadderTop;
	float m_LadderFor;
	float m_LadderApproachFor;
	int m_LadderTries;
	Building m_LadderFailed;                  // a ladder that did not work: not again for this fight

	bool m_NavUp;                             // going up to him along a navmesh path (stairs, ramp)
	float m_NavUpBest;
	float m_NavUpStall;
	float m_NavUpCool;
	static bool s_NavUpReported;

	int m_NextNoAscentLog;
	int m_AscentSurvey;

	protected void ClearLadder()
	{
		m_Ladder = null;
		m_LadderIdx = -1;
		m_LadderTries = 0;
		m_LadderApproachFor = 0;
		m_TowerClimb = false;
	}

	// a real walkable way up to him: the navmesh has a floor where he stands (not just the ground under
	// him) and a path leads there. One path search, every 4 s at most (PlanWayUp)
	protected bool FindNavWayUp()
	{
		if (m_NavUpCool > 0)
			return false;
		if (m_NavUpCool > 0)
			return false;
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		if (!world)
			return false;
		vector tp = m_LastSeenPos;
		vector top;
		if (!world.SampleNavmeshPosition(tp, 1.5, s_Filter, top))
			return false;
		float topDy = top[1] - tp[1];
		if (Math.AbsFloat(topDy) > 1.0)
			return false;                        // only the ground under him
		vector from = m_Bot.GetPosition();
		vector onFrom;
		if (world.SampleNavmeshPosition(from, 3, s_Filter, onFrom))
			from = onFrom;
		array<vector> found = new array<vector>();
		if (!world.FindPath(from, top, s_Filter, found) || found.Count() < 2)
			return false;
		vector last = found[found.Count() - 1];
		float lastDy = last[1] - tp[1];
		if (Math.AbsFloat(lastDy) > 1.2 || BotsUtil.Dist2D(last, tp) > 3 || AscentRouteHitsBlock(found, 1))
			return false;
		m_Path.Clear();
		foreach (vector p : found)
			m_Path.Insert(p);
		m_PathIdx = 1;
		m_PathGoal = tp;
		m_ReplanIn = 3;
		return true;
	}

	// no navmesh up there (planks, a ramp, stairs of a self-built platform): the floor round him felt
	// with rays, cell by cell (1 m), along every surface a man can walk (at most 0.75 m up / down a step,
	// no wall between), until one of them reaches the ground: that line of cells is the way up.
	// One scan for all bots of a place, kept 30 s
	static vector s_RampAt;
	static int s_RampTime = -100000;
	static ref array<vector> s_RampWay;

	protected bool FindRampWayUp()
	{
		if (m_NavUpCool > 0)
			return false;
		vector tp = m_LastSeenPos;
		// No built route reaches this position: survey the floor around it.
		int now = GetGame().GetTime();
		bool stale = !s_RampWay || vector.Distance(tp, s_RampAt) > 3 || Math.AbsFloat(tp[1] - s_RampAt[1]) > 0.8 || now - s_RampTime > 30000;
		if (stale && now - s_RampTime > 5000)
		{
			// (one scan in 5 s at most for the whole server: it is some hundreds of rays)
			s_RampAt = tp;
			s_RampTime = now;
			s_RampWay = new array<vector>();
			ScanRamp(tp, m_Bot.GetPosition()[1], s_RampWay);
		}
		if (!s_RampWay || s_RampWay.Count() < 2 || vector.Distance(tp, s_RampAt) > 3 || Math.AbsFloat(tp[1] - s_RampAt[1]) > 0.8 || now - s_RampTime > 30000)
			return false;
		vector current = m_Bot.GetPosition();
		if (current[1] - GetGame().SurfaceY(current[0], current[2]) > 1.5)
		{
			int join = DeckRoutePoint(current, s_RampWay, 0);
			if (join < 0 || AscentRouteHitsBlock(s_RampWay, join))
				return false;
			m_Path.Clear();
			m_PathIdx = 0;
			for (int remaining = join; remaining < s_RampWay.Count(); remaining++)
				m_Path.Insert(s_RampWay[remaining]);
			m_PathGoal = tp;
			m_ReplanIn = 3;
			return true;
		}
		if (AscentRouteHitsBlock(s_RampWay, 0))
			return false;
		vector foot = s_RampWay[0];
		PlanPath(foot);
		// The navmesh may stop short of the actual takeoff point.
		if (m_Path.Count() == 0 || vector.Distance(m_Path[m_Path.Count() - 1], foot) > 0.15)
			m_Path.Insert(foot);
		for (int i = 1; i < s_RampWay.Count(); i++)
			m_Path.Insert(s_RampWay[i]);
		m_PathGoal = tp;
		m_ReplanIn = 3;
		return true;
	}

	// downward ways first (a ramp is followed down to its foot before the rest of a big floor is felt);
	// the way ends where the floor is at the bot's own level or on the ground (a ramp into the water too)
	// a way to «goal» along the camp's walk map: from the ground the navmesh to its entry, then the map's
	// points (steps and climbs); from a deck straight along the map
	protected bool FindCampWayUp()
	{
		if (m_NavUpCool > 0)
			return false;
		BotsServer server = BotsServer.Get();
		if (!server)
			return false;
		BotsNavGrid nav = server.Nav(m_CampId);
		if (!nav)
			return false;
		return MapWay(nav, m_LastSeenPos);
	}

	protected bool MapWay(BotsNavGrid nav, vector goal)
	{
		array<vector> way = new array<vector>();
		vector me = m_Bot.GetPosition();
		vector avoid = vector.Zero;
		if (GetGame().GetTime() < m_BlockedAscentUntil)
			avoid = m_BlockedAscent;
		if (!nav.Route(me, goal, way, avoid) || way.Count() == 0 || !WaterSafePath(way))
			return false;
		bool onFloor = nav.IsFloor(nav.NodeAt(me));
		if (onFloor)
		{
			m_Path.Clear();
			m_PathIdx = 0;
		}
		else
		{
			PlanPath(way[0]);
			if (m_Path.Count() == 0 || vector.Distance(m_Path[m_Path.Count() - 1], way[0]) > 0.15)
			{
				m_Path.Insert(way[0]);
			}
		}
		for (int i = 1; i < way.Count(); i++)
			m_Path.Insert(way[i]);
		if (onFloor)
			m_Path.InsertAt(way[0], 0);
		m_PathGoal = goal;
		m_ReplanIn = 3;
		return true;
	}

	protected void ScanRamp(vector start, float lowY, array<vector> way)
	{
		array<int> open = new array<int>();
		open.Insert(0);
		array<vector> cells = new array<vector>();
		array<int> parent = new array<int>();
		array<int> gx = new array<int>();
		array<int> gz = new array<int>();
		map<int, bool> seen = new map<int, bool>();
		cells.Insert(start);
		parent.Insert(-1);
		gx.Insert(0);
		gz.Insert(0);
		seen.Set(50 * 200 + 50, true);
		array<int> dx = {1, -1, 0, 0};
		array<int> dz = {0, 0, 1, -1};
		int head = 0;
		while (open.Count() > 0 && cells.Count() < 1000)
		{
			head = open[0];
			open.RemoveOrdered(0);
			vector cur = cells[head];
			for (int n = 0; n < 4; n++)
			{
				int nx = gx[head] + dx[n];
				int nz = gz[head] + dz[n];
				if (nx < -40 || nx > 40 || nz < -40 || nz > 40)
					continue;
				int key = (nx + 50) * 200 + nz + 50;
				if (seen.Contains(key))
					continue;
				float x = start[0] + nx;
				float z = start[2] + nz;
				float fy;
				// Include ledges up to the vanilla high-climb limit.
				if (!FloorAtWide(x, z, cur[1] + 1.0, cur[1] - 2.7, fy))
					continue;
				float rise = fy - cur[1];
				if (rise > 0.9)
					continue;
				vector feet = Vector(x, fy + 0.1, z);
				if (SolidRay(feet, Vector(0, 1, 0), 1.6))
					continue;                    // no room to stand (a beam under the deck, seen through a gap)
				vector stepDir = Vector(dx[n], 0, dz[n]);
				vector chest = cur + Vector(0, 1.1, 0);
				if (SolidRay(chest, stepDir, 1.0))
					continue;                    // a wall / railing between
				seen.Set(key, true);
				cells.Insert(Vector(x, fy, z));
				parent.Insert(head);
				gx.Insert(nx);
				gz.Insert(nz);
				int added = cells.Count() - 1;
				if (rise < -0.15)
					open.InsertAt(added, 0);         // going down: on along it first
				else
					open.Insert(added);
				float overGround = fy - GetGame().SurfaceY(x, z);
				float overLow = fy - lowY;
				if (overGround > 0.35 && overLow > 0.6)
					continue;
				// down on the ground: the way from here up to him
				int at = cells.Count() - 1;
				while (at >= 0)
				{
					way.Insert(cells[at]);
					at = parent[at];
				}
				Print("[Bots] way up found by rays: " + way.Count() + " steps, foot " + way[0] + ", to " + start);
				return;
			}
		}
		Print("[Bots] no walkable way up by rays round " + start + " (" + cells.Count() + " floor cells)");
	}

	vector m_BlockedAscent;
	int m_BlockedAscentUntil;

	protected bool AscentRouteHitsBlock(array<vector> route, int first)
	{
		if (GetGame().GetTime() >= m_BlockedAscentUntil)
			return false;
		for (int routeIndex = first; routeIndex < route.Count() - 1; routeIndex++)
		{
			if (vector.Distance(route[routeIndex], m_BlockedAscent) < 1.2)
				return true;
		}
		return false;
	}

	// Choose another ascent when the bot stops making progress along this one.
	protected void NavUpStep(float dt, vector pos)
	{
		if (m_Path.Count() == 0)
		{
			m_NavUp = false;
			m_UpSearchIn = 0;
			return;
		}
		// progress along the way (not straight distance to him: the foot of a ramp can be farther off
		// than where the bot stands, and walking there is progress)
		float left = PathLength(pos, m_Path, m_PathIdx);
		float progress = 0.5;
		if (m_LowStance > 0 || m_HighPostActive)
			progress = 0.2;
		if (left < m_NavUpBest - progress)
		{
			m_NavUpBest = left;
			m_NavUpStall = 0;
		}
		else
		{
			m_NavUpStall += dt;
		}
		float stallLimit = 4.5;
		if (m_LowStance > 0 || m_HighPostActive)
			stallLimit = 8;
		if (m_NavUpStall > stallLimit)
		{
			if (m_PathIdx < m_Path.Count())
			{
				m_BlockedAscent = m_Path[m_PathIdx];
				if (m_HighPostActive)
				{
					Print("[Bots] camp " + m_CampId + " role " + m_Role + ": high post blocked at " + pos + ", next " + m_BlockedAscent + ", waypoint " + m_PathIdx + "/" + m_Path.Count() + ", low " + m_LowStance);
					if (pos[1] - GetGame().SurfaceY(pos[0], pos[2]) < 1.5)
						RememberFailedPostEntrance();
				}
				m_BlockedAscentUntil = GetGame().GetTime() + 18000;
			}
			m_NavUp = false;
			m_NavUpCool = 2;
			if (m_Role == BotsRoleId.HEAVY)
				m_NavUpCool = 1;
			Print("[Bots] camp " + m_CampId + " role " + m_Role + ": the way up stalled (stall " + Math.Round(m_NavUpStall) + " s, path " + m_Path.Count() + ")");
			m_UpSearchIn = 0;                    // try a different ascent
			m_Path.Clear();
		}
	}

	bool m_FollowingLeader;
	bool m_FollowMoving;
	float m_LeaderCheckIn;
	PlayerBase m_SquadLeader;
	float m_LaneCheckIn;
	bool m_LaneOccupied;

	// Check the narrow lane in front of the bot before moving onto a stair or landing.
	protected bool MateInLane(vector pos, vector forward, float dt)
	{
		m_LaneCheckIn -= dt;
		if (m_LaneCheckIn > 0)
			return m_LaneOccupied;
		m_LaneCheckIn = 0.2;
		m_LaneOccupied = false;
		BotsServer srv = BotsServer.Get();
		if (!srv)
			return false;
		array<PlayerBase> squad = srv.AliveBots();
		if (!squad)
			return false;
		for (int laneIndex = 0; laneIndex < squad.Count(); laneIndex++)
		{
			PlayerBase mate = squad.Get(laneIndex);
			if (!mate || mate == m_Bot || !mate.IsAlive())
				continue;
			BotBrain brain = mate.Bots_GetBrain();
			if (!brain || brain.m_CampId != m_CampId)
				continue;
			vector gap = mate.GetPosition() - pos;
			if (Math.AbsFloat(gap[1]) > 0.9)
				continue;
			gap[1] = 0;
			float ahead = vector.Dot(gap, forward);
			if (ahead < 0.1 || ahead > 1.25)
				continue;
			vector lateralGap = gap - forward * ahead;
			if (lateralGap.Length() < 0.5)
			{
				m_LaneOccupied = true;
				break;
			}
		}
		return m_LaneOccupied;
	}

	// Prefer a heavy. Otherwise use distance to the known target so the front bot leads.
	protected PlayerBase SquadLeader(vector pos)
	{
		BotsServer srv = BotsServer.Get();
		if (!srv)
			return null;
		array<PlayerBase> squad = srv.AliveBots();
		if (!squad)
			return null;
		PlayerBase leader = m_Bot;
		bool heavy = m_Role == BotsRoleId.HEAVY;
		float best = vector.Distance(pos, m_LastSeenPos);
		for (int member = 0; member < squad.Count(); member++)
		{
			PlayerBase mate = squad.Get(member);
			if (!mate || mate == m_Bot)
				continue;
			if (!mate.IsAlive() || vector.Distance(pos, mate.GetPosition()) > 30)
				continue;
			BotBrain brain = mate.Bots_GetBrain();
			if (!brain || brain.m_CampId != m_CampId || brain.m_Target != m_Target)
				continue;
			if (brain.m_HighPostActive)
				continue;
			if (m_Above && brain.m_Role != BotsRoleId.HEAVY && !brain.m_NavUp && !brain.m_ClimbPlan && brain.m_LadderIdx < 0)
				continue;
			bool mateHeavy = brain.m_Role == BotsRoleId.HEAVY;
			float distance = vector.Distance(mate.GetPosition(), brain.m_LastSeenPos);
			if ((mateHeavy && !heavy) || (mateHeavy == heavy && distance < best))
			{
				leader = mate;
				heavy = mateHeavy;
				best = distance;
			}
		}
		if (leader == m_Bot)
			return null;
		return leader;
	}

	// Look for a route to the elevated target, including when it is visible nearby.
	protected void PlanWayUp()
	{
		if (m_NavUp || m_LadderIdx >= 0 || m_ClimbPlan || m_UpSearchIn > 0 || !m_Target)
			return;
		m_UpSearchIn = 4;
		if (m_Role == BotsRoleId.HEAVY)
			m_UpSearchIn = 1;
		if (UseKnownClimbEntry())
		{
			m_Tactic = BotTactic.NONE;
			m_AvoidFor = 0;
			return;
		}
		if (FindCampWayUp() || FindNavWayUp() || FindRampWayUp())
		{
			m_NavUp = true;
			m_NavUpStall = 0;
			m_NavUpBest = PathLength(m_Bot.GetPosition(), m_Path, m_PathIdx);
			m_AvoidFor = 0;
			m_ChaseHold = 0;
			if (m_Tactic != BotTactic.HIDE)
				m_Tactic = BotTactic.NONE;
			if (!s_NavUpReported)
			{
				s_NavUpReported = true;
				Print("[Bots] camp " + m_CampId + ": a walkable way up to the enemy found (" + m_Path.Count() + " points)");
			}
			return;
		}
		if (FindLadder())
		{
			m_Path.Clear();
			m_ChaseHold = 0;
			if (m_Tactic != BotTactic.HIDE)
				m_Tactic = BotTactic.NONE;
			return;
		}
		// no real ladder: up over the edge of his platform (where a player climbs / jumps up too)
		vector top;
		vector foot;
		if (FindEdge(m_LastSeenPos, top, foot))
		{
			StartClimbPlan(top, foot, false);
			if (m_Tactic != BotTactic.HIDE)
				m_Tactic = BotTactic.NONE;
			return;
		}
		if (m_NavUpCool > 0)
		{
			m_UpSearchIn = m_NavUpCool;
			return;
		}
		if (SurveyAscent())
			return;
		int now = GetGame().GetTime();
		if (now >= m_NextNoAscentLog)
		{
			m_NextNoAscentLog = now + 8000;
			Print("[Bots] camp " + m_CampId + " role " + m_Role + ": holding while looking for an ascent to " + m_LastSeenPos);
		}
	}

	protected bool SurveyAscent()
	{
		vector current = m_Bot.GetPosition();
		if (current[1] - GetGame().SurfaceY(current[0], current[2]) > 1.5)
			return false;
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		if (!world)
			return false;
		// Move around the structure on reachable ground when no entrance was found.
		// A new viewpoint allows the next ascent search to discover another entrance.
		for (int attempt = 0; attempt < 8; attempt++)
		{
			int sector = m_AscentSurvey % 8;
			m_AscentSurvey++;
			float angle = sector * 45;
			vector point = m_LastSeenPos + Vector(angle, 0, 0).AnglesToVector() * 8;
			point[1] = GetGame().SurfaceY(point[0], point[2]);
			vector onMesh;
			if (!world.SampleNavmeshPosition(point, 1.5, s_Filter, onMesh))
				continue;
			if (BotsUtil.Dist2D(current, onMesh) < 2 || Math.AbsFloat(onMesh[1] - point[1]) > 0.8 || DeepWater(onMesh))
				continue;
			array<vector> surveyPath = new array<vector>();
			if (!world.FindPath(current, onMesh, s_Filter, surveyPath) || surveyPath.Count() < 2 || !WaterSafePath(surveyPath))
				continue;
			if (vector.Distance(surveyPath[surveyPath.Count() - 1], onMesh) > 1.5)
				continue;
			m_Path.Clear();
			foreach (vector surveyPoint : surveyPath)
				m_Path.Insert(surveyPoint);
			m_PathIdx = 1;
			m_PathGoal = onMesh;
			m_NavUp = true;
			m_NavUpBest = PathLength(current, m_Path, m_PathIdx);
			m_NavUpStall = 0;
			m_Tactic = BotTactic.NONE;
			m_AvoidFor = 0;
			Print("[Bots] camp " + m_CampId + " role " + m_Role + ": looking for another ascent from " + onMesh);
			return true;
		}
		return false;
	}

	protected bool FindLadder()
	{
		vector tp = m_LastSeenPos;
		vector me = m_Bot.GetPosition();
		array<Object> objs = new array<Object>();
		GetGame().GetObjectsAtPosition(tp, 30, objs, null);
		float best = 90;
		bool found = false;
		foreach (Object o : objs)
		{
			Building b = Building.Cast(o);
			if (!b || b == m_LadderFailed)
				continue;
			int n = b.GetLaddersCount();
			for (int i = 0; i < n; i++)
			{
				vector top = LadderPoint(b, b.GetLadderPosTop(i));
				vector bottom = LadderPoint(b, b.GetLadderPosBottom(i));
				if (top[1] < tp[1] - 2.5 || top[1] > tp[1] + 2.5)
					continue;                    // leads to another floor
				if (BotsUtil.Dist2D(top, tp) > 20 || bottom[1] > me[1] + 2)
					continue;
				float d = vector.Distance(me, bottom);
				if (d >= best)
					continue;
				best = d;
				found = true;
				m_Ladder = b;
				m_LadderIdx = i;
				m_LadderTop = top;
				m_LadderBottom = bottom;
			}
		}
		if (found)
			Print("[Bots] camp " + m_CampId + ": up the ladder of " + m_Ladder.GetType() + " to the enemy (" + Math.Round(best) + " m to it)");
		return found;
	}

	// the engine gives the ends of a ladder in the building's own space (or in the world's, by version)
	protected vector LadderPoint(Building b, vector p)
	{
		if (p.Length() < 100 && b.GetPosition().Length() > 200)
			return b.ModelToWorld(p);
		return p;
	}

	// at the foot of the ladder: onto it (from the usual movement only, a few tries)
	protected void TryLadder()
	{
		if (!m_Ladder || m_Bot.GetCurrentCommandID() != DayZPlayerConstants.COMMANDID_MOVE)
			return;
		HumanCommandMove cm = m_Bot.GetCommand_Move();
		if (cm && cm.IsChangingStance())
			return;
		m_LadderTries++;
		if (m_LadderTries > 40)
		{
			Print("[Bots] camp " + m_CampId + ": could not get onto the ladder of " + m_Ladder.GetType());
			m_LadderFailed = m_Ladder;
			ClearLadder();
			return;
		}
		if (m_LadderTries % 10 != 1)
			return;                              // a try about every few frames
		m_Bot.SetClimbingLadderType("wood");
		m_Bot.StartCommand_Ladder(m_Ladder, m_LadderIdx);
		m_LadderFor = 0;
		m_StanceIdx = -1;
	}

	// on the ladder: up (the forward input climbs), off at the top
	protected void LadderStep(float dt, HumanInputController hic)
	{
		HumanCommandLadder cl = m_Bot.GetCommand_Ladder();
		m_LadderFor += dt;
		float climb = 2;
		float angle = 0;
		if (m_LadderFor > 18)
			angle = 180;                         // no way off up there: down again
		hic.OverrideRaise(HumanInputControllerOverrideType.ENABLED, false);
		hic.OverrideMovementSpeed(HumanInputControllerOverrideType.ENABLED, climb);
		hic.OverrideMovementAngle(HumanInputControllerOverrideType.ENABLED, angle);
		if (!cl || !cl.CanExit())
			return;
		bool atTop = m_LadderIdx >= 0 && m_Bot.GetPosition()[1] > m_LadderTop[1] - 0.8;
		bool atBottom = m_LadderFor > 18 && m_Bot.GetPosition()[1] < m_LadderBottom[1] + 0.8;
		if (atTop || atBottom || m_LadderIdx < 0)
		{
			cl.Exit();
			if (atTop && m_TowerClimb)
			{
				m_Perched = true;                // up the tower: holds it
				if (m_HighPostActive)
					m_HighPostGoal = m_Bot.GetPosition();
				Arrive(BotTactic.HOLD);
			}
			if (atBottom)
				m_LadderFailed = m_Ladder;
			ClearLadder();
			m_Path.Clear();
			m_ChaseHold = 0;
		}
	}

	// ---------------------------------------------------------------- camp life: the fire at night, a roof in rain

	static const int LIFE_PATROL = 0;
	static const int LIFE_FIRE = 1;           // at night round the camp fire
	static const int LIFE_SHELTER = 2;        // rain / an emission: under a roof
	int m_Life;
	float m_LifeIn;
	float m_LifeCheckIn;
	vector m_LifeSpot;
	vector m_FirePos;
	int m_Seat = -1;                          // the place round the fire (one of 12)
	bool m_Sitting;
	bool m_SitFailed;

	// what the camp does now (checked every few seconds): shelter first, then the fire, else the patrol
	protected void LifeThink(float dt, vector pos)
	{
		m_LifeIn -= dt;
		m_LifeCheckIn -= dt;
		if (m_LifeCheckIn > 0)
			return;
		m_LifeCheckIn = 5 + Math.RandomFloat(0, 1);
		if (m_Seat < 0)
			m_Seat = Math.RandomInt(0, 12);
		int want = LIFE_PATROL;
		vector spot;
		BotsServer srv = BotsServer.Get();
		if (BotsServer.WantShelter() && FindShelter(spot))
		{
			want = LIFE_SHELTER;
		}
		else if (m_Role != BotsRoleId.SNIPER && srv && srv.CampFire(m_CampId, m_FirePos))
		{
			// the sniper keeps watch; the others sit round the fire
			want = LIFE_FIRE;
			float ang = m_Seat * Math.PI2 / 12;
			spot = m_FirePos + Vector(Math.Cos(ang) * 2.8, 0, Math.Sin(ang) * 2.8);
			spot[1] = GetGame().SurfaceY(spot[0], spot[2]);
		}
		if (want == m_Life && (want == LIFE_PATROL || BotsUtil.Dist2D(spot, m_LifeSpot) < 2))
			return;
		StandUp();
		m_Life = want;
		m_LifeSpot = spot;
		m_LifeIn = 0;
		m_Path.Clear();
		if (want == LIFE_PATROL)
			m_WaitIn = Math.RandomFloat(1, 4);
	}

	protected void SitDown()
	{
		if (m_Sitting)
			return;
		EmoteManager em = m_Bot.GetEmoteManager();
		if (!em || m_Bot.GetCurrentCommandID() != DayZPlayerConstants.COMMANDID_MOVE)
			return;
		if (m_Bot.IsRaised())
			return;                          // the weapon goes down first
		m_Sitting = em.PlayEmote(EmoteConstants.ID_EMOTE_SITA);
		if (!m_Sitting)
			m_SitFailed = true;
	}

	protected void StandUp()
	{
		if (!m_Sitting)
			return;
		m_Sitting = false;
		EmoteManager em = m_Bot.GetEmoteManager();
		if (em)
			em.Bots_StopEmote();
	}

	// the indoor places near the camp (one search a minute serves the whole camp): the middle of a building
	// on the navmesh with a roof above, the bot's own one by its seat
	static ref map<int, ref array<vector>> s_Shelters;
	static ref map<int, float> s_ShelterAt;

	protected bool FindShelter(out vector spot)
	{
		if (!s_Shelters)
		{
			s_Shelters = new map<int, ref array<vector>>();
			s_ShelterAt = new map<int, float>();
		}
		float now = GetGame().GetTickTime();
		array<vector> list;
		float at;
		if (!s_Shelters.Find(m_CampId, list) || !s_ShelterAt.Find(m_CampId, at) || now - at > 60)
		{
			list = ScanShelters();
			s_Shelters.Set(m_CampId, list);
			s_ShelterAt.Set(m_CampId, now);
		}
		if (list.Count() == 0)
			return false;
		vector c = list[m_Seat % list.Count()];
		spot = c + Vector(Math.RandomFloat(-1.2, 1.2), 0, Math.RandomFloat(-1.2, 1.2));
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		vector onMesh;
		if (world && world.SampleNavmeshPosition(spot, 1.5, s_Filter, onMesh))
			spot = onMesh;
		else
			spot = c;
		return true;
	}

	protected array<vector> ScanShelters()
	{
		array<vector> found = new array<vector>();
		array<Object> objs = new array<Object>();
		GetGame().GetObjectsAtPosition(m_Home, m_Radius + 60, objs, null);
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		int checkedHouses = 0;
		foreach (Object o : objs)
		{
			Building b = Building.Cast(o);
			if (!b || !b.IsBuilding())
				continue;
			checkedHouses++;
			if (checkedHouses > 30 || found.Count() >= 6)
				break;
			vector c = b.GetPosition();
			vector onMesh;
			if (!world || !world.SampleNavmeshPosition(c, 4, s_Filter, onMesh))
				continue;
			// a roof right above (not just a wall next to it)
			if (!SolidRay(onMesh + Vector(0, 1.0, 0), Vector(0, 1, 0), 15))
				continue;
			found.Insert(onMesh);
		}
		return found;
	}

	// ---- up over the edge of a platform / roof that has no real ladder

	bool m_ClimbPlan;
	bool m_ClimbForSniper;                    // a sniper going up to a high place on his own
	bool m_LearnedClimb;
	float m_LearnedClimbYaw;
	int m_LiftAttempts;
	static ref map<int, ref BotsClimbEntry> s_ClimbEntries = new map<int, ref BotsClimbEntry>();
	vector m_ClimbTop;                        // on the platform, at its edge
	vector m_ClimbFoot;                       // on the ground below that edge
	vector m_ClimbFailed;
	float m_ClimbGoFor;
	bool m_Perched;                           // up on a high place (the sniper holds it longer)

	// the edges found lately (one search serves the whole camp for a few seconds)
	static vector s_EdgeFor;
	static float s_EdgeAt = -100;
	static ref array<vector> s_EdgeTops;
	static ref array<vector> s_EdgeFeet;

	protected void RememberClimbEntry(vector landing)
	{
		float gain = landing[1] - m_ClimbTakeoff[1];
		if (gain < 0.9 || gain > 2.9)
			return;
		if (m_ClimbTakeoff[1] - GetGame().SurfaceY(m_ClimbTakeoff[0], m_ClimbTakeoff[2]) > 1.2)
			return;
		float landingFloor;
		if (!FloorAtWide(landing[0], landing[2], landing[1] + 0.25, landing[1] - 0.35, landingFloor))
			return;
		BotsClimbEntry entry = new BotsClimbEntry();
		entry.Foot = m_ClimbTakeoff;
		entry.Landing = landing;
		entry.Yaw = m_ClimbTakeoffYaw;
		entry.Expires = GetGame().GetTime() + 180000;
		s_ClimbEntries.Set(m_CampId, entry);
		SaveProvenPostEntry(entry);
		Print("[Bots] camp " + m_CampId + " confirmed climb landing " + landing + " from " + entry.Foot);
	}

	protected bool UseKnownClimbEntry()
	{
		BotsClimbEntry entry;
		if (!s_ClimbEntries.Find(m_CampId, entry) || !entry)
			return false;
		if (GetGame().GetTime() > entry.Expires)
			return false;
		vector current = m_Bot.GetPosition();
		if (Math.AbsFloat(current[1] - entry.Foot[1]) > 1.2 || BotsUtil.Dist2D(current, entry.Foot) > 30)
			return false;
		if (Math.AbsFloat(m_LastSeenPos[1] - entry.Landing[1]) > 2.7 || BotsUtil.Dist2D(m_LastSeenPos, entry.Landing) > 14)
			return false;
		if (vector.Distance(entry.Landing, m_ClimbFailed) < 1.5)
			return false;
		StartClimbPlan(entry.Landing, entry.Foot, false);
		m_LearnedClimb = true;
		m_LearnedClimbYaw = entry.Yaw;
		return true;
	}

	protected void StartClimbPlan(vector top, vector foot, bool sniper)
	{
		m_ClimbPlan = true;
		m_ClimbForSniper = sniper;
		m_ClimbTop = top;
		m_ClimbFoot = foot;
		m_ClimbGoFor = 0;
		m_LiftAttempts = 0;
		m_LearnedClimb = false;
		m_ReplanIn = 0;
		m_ChaseHold = 0;
		m_Path.Clear();
	}

	// the floor (a platform, a roof, the ground) at x/z between two heights; ignores people and animals
	protected bool FloorAt(float x, float z, float yTop, float yBottom, out float y)
	{
		vector from = Vector(x, yTop, z);
		vector to = Vector(x, yBottom, z);
		vector contact;
		vector contactDir;
		int component;
		set<Object> hits = new set<Object>();
		if (!DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, m_Bot, false, false, ObjIntersectGeom, 0.0))
			return false;
		for (int i = 0; i < hits.Count(); i++)
		{
			Object o = hits.Get(i);
			if (o && (o.IsMan() || DayZCreature.Cast(o)))
				return false;            // a person stands there (no floor reading): next place
		}
		y = contact[1];
		return true;
	}

	// the floor of a deck with gaps between its planks: five rays (the middle and 0.35 m round it),
	// the highest floor any of them hits (a ray through a gap does not make a hole)
	protected bool FloorAtWide(float x, float z, float yTop, float yBottom, out float y)
	{
		bool found = false;
		float best = -100000;
		for (int i = 0; i < 5; i++)
		{
			float ox = 0;
			float oz = 0;
			if (i == 1)
				ox = 0.35;
			else if (i == 2)
				ox = -0.35;
			else if (i == 3)
				oz = 0.35;
			else if (i == 4)
				oz = -0.35;
			float h;
			if (!FloorAt(x + ox, z + oz, yTop, yBottom, h))
				continue;
			if (h > best)
				best = h;
			found = true;
		}
		y = best;
		return found;
	}

	// a place at the edge of the floor the point «at» is on: on the floor (top), with open ground 1 m out
	// below it (foot), the drop 1-5 m, nothing (a railing, a wall) between, room to stand up there.
	// The foot nearest to the bot that no mate is using
	protected bool FindEdge(vector at, out vector top, out vector foot)
	{
		float now = GetGame().GetTickTime();
		if (!s_EdgeTops || vector.Distance(s_EdgeFor, at) > 3 || now - s_EdgeAt > 6)
		{
			s_EdgeFor = at;
			s_EdgeAt = now;
			s_EdgeTops = new array<vector>();
			s_EdgeFeet = new array<vector>();
			ScanEdges(at);
		}
		vector me = m_Bot.GetPosition();
		float best = 120;
		bool found = false;
		for (int i = 0; i < s_EdgeTops.Count(); i++)
		{
			vector t = s_EdgeTops[i];
			vector f = s_EdgeFeet[i];
			if (vector.Distance(t, m_ClimbFailed) < 1.5 || (m_Role != BotsRoleId.HEAVY && SpotTaken(f, 1.2)))
				continue;
			float d = BotsUtil.Dist2D(me, f);
			if (d >= best)
				continue;
			best = d;
			top = t;
			foot = f;
			found = true;
		}
		return found;
	}

	protected void ScanEdges(vector at)
	{
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		array<float> radii = {1.5, 3, 4.5, 6, 8};
		foreach (float r : radii)
		{
			for (int k = 0; k < 12; k++)
			{
				float ang = k * Math.PI2 / 12;
				vector dir = Vector(Math.Cos(ang), 0, Math.Sin(ang));
				vector t = at + dir * r;
				float ty;
				if (!FloorAt(t[0], t[2], at[1] + 1.2, at[1] - 0.8, ty))
					continue;            // no floor of his level here
				vector outer = t + dir * 1.0;
				float oy;
				if (FloorAt(outer[0], outer[2], at[1] + 1.2, at[1] - 0.8, oy))
					continue;            // still the platform
				float gy;
				if (!FloorAt(outer[0], outer[2], ty - 0.6, ty - 6, gy))
					continue;
				float h = ty - gy;
				if (h < 0.8 || h > 2.7)
					continue;            // the game's climb goes up to 2.75 m (no flying up higher)
				t[1] = ty;
				// nothing between the foot and the top at the top's level, and room to stand up there
				if (SolidRay(Vector(outer[0], ty + 0.5, outer[2]), -dir, 1.0))
					continue;
				if (SolidRay(t + Vector(0, 0.2, 0), Vector(0, 1, 0), 1.5))
					continue;
				vector f = Vector(outer[0], gy, outer[2]);
				if (world)
				{
					vector onMesh;
					if (!world.SampleNavmeshPosition(f, 1.5, s_Filter, onMesh))
						continue;
					f = onMesh;
				}
				s_EdgeTops.Insert(t);
				s_EdgeFeet.Insert(f);
				if (s_EdgeTops.Count() >= 12)
					return;
			}
		}
	}

	// at the foot of the edge: the game's own climb (vault / climb up), only where a player could do it too
	protected void StartLift(float yaw)
	{
		if (m_Bot.GetCurrentCommandID() != DayZPlayerConstants.COMMANDID_MOVE)
			return;
		if (m_ClimbWait > 0)
			return;
		int testsBefore = m_ClimbTests;
		bool started = TryClimb(yaw);
		if (m_ClimbTests == testsBefore)
			return;
		m_LiftAttempts++;
		if (!started && m_LiftAttempts >= 3)
			AbandonLift();
	}

	protected void AbandonLift()
	{
		m_ClimbFailed = m_ClimbTop;
		m_ClimbPlan = false;
		m_Path.Clear();
		m_UpSearchIn = 0;
	}

	protected void FinishClimb()
	{
		m_ClimbPlan = false;
		m_Path.Clear();
		m_ChaseHold = 0;
		m_StanceIdx = -1;
		if (m_ClimbForSniper)
		{
			// a step in from the edge (not standing on the very edge), then holds the place
			m_Perched = true;
			vector inward = m_ClimbTop - m_ClimbFoot;
			inward[1] = 0;
			inward.Normalize();
			vector inner = m_ClimbTop + inward * 1.2;
			inner[1] = m_ClimbTop[1];
			GoTo(inner, BotTactic.HOLD);
		}
		m_ClimbForSniper = false;
	}

	// the sniper: a high place (a platform, a roof) near him from where the enemy can be seen. Points around,
	// a ray from high above down: a floor 2.5 m or more over the ground is a high place, then its edge
	protected bool FindHighPerch(out vector top, out vector foot)
	{
		vector me = m_Bot.GetPosition();
		vector eye = FoeEye();
		for (int t = 0; t < 10; t++)
		{
			float ang = Math.RandomFloat(0, Math.PI2);
			float r = Math.RandomFloat(4, 35);
			float x = me[0] + Math.Cos(ang) * r;
			float z = me[2] + Math.Sin(ang) * r;
			float ground = GetGame().SurfaceY(x, z);
			float fy;
			if (!FloorAt(x, z, ground + 14, ground + 2.5, fy))
				continue;
			vector floorPt = Vector(x, fy, z);
			if (Blocks(eye, floorPt + Vector(0, 1.5, 0)))
				continue;                // no view of the enemy from up there
			if (FindEdge(floorPt, top, foot))
				return true;
		}
		return false;
	}

	// stuck at a wall again and again: another goal (a patrol point elsewhere, another spot near the enemy)
	protected void GiveUpGoal()
	{
		m_Path.Clear();
		m_NeedReplan = false;
		if (m_State == BotBrainState.PATROL)
		{
			PlanPatrol();
			return;
		}
		m_ChaseOffset = Vector(Math.RandomFloat(-4, 4), 0, Math.RandomFloat(0, 3));
		if (m_Tactic == BotTactic.MOVE)
		{
			m_Tactic = BotTactic.NONE;
			m_TacticIn = 1;
		}
	}

	protected void CheckStuck(float dt, float speed, float yaw, bool stalledAtEdge)
	{
		TickWait(dt);
		if (m_AtStep || (m_NavUp && !stalledAtEdge))
			return;                              // the climb route has its own progress check
		m_StuckCheckIn -= dt;
		if (m_StuckCheckIn > 0)
			return;
		m_StuckCheckIn = 1.5;
		vector pos = m_Bot.GetPosition();
		if ((speed > 0 || stalledAtEdge) && BotsUtil.Dist2D(pos, m_StuckPos) < 0.4)
		{
			m_StuckCount++;
			if (m_StuckCount >= 2)
			{
				m_StuckCount = 0;
				if (stalledAtEdge || pos[1] - GetGame().SurfaceY(pos[0], pos[2]) > 1.5)
				{
					m_DetourFor = 0;
					if (!StartDeckDetour(pos, yaw) && !m_NavUp)
						m_NeedReplan = true;
					return;
				}
				m_StuckTimes++;
				if (m_StuckTimes >= 3)
				{
					GiveUpGoal();       // that place cannot be reached: another one
					m_StuckTimes = 0;
				}
				if (!StartDetour(m_Bot.GetPosition(), yaw))
				{
					StartAvoid(yaw);
					m_NeedReplan = m_Path.Count() > 0;
				}
			}
		}
		else
		{
			m_StuckCount = 0;
			if (speed > 0)
				m_StuckTimes = 0;
		}
		m_StuckPos = pos;
	}

	// ---------------------------------------------------------------- aiming

	protected void Aim(HumanInputController hic, float dt, bool turn, float wantYaw, bool pitch, float wantPitch, bool slowTurn = false)
	{
		float aimYaw = -hic.GetHeadingAngle() * Math.RAD2DEG;
		float turnSpeed = TURN_SPEED;
		if (slowTurn)
			turnSpeed = 48;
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
			float maxStep = turnSpeed * dt;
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
			float maxStepY = turnSpeed * 0.5 * dt;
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
		if (SureTarget())
		{
			m_Offset = vector.Zero;      // mutants / infected: every shot at the middle of the body
			return;
		}
		float dist = 50;
		if (m_Target)
			dist = vector.Distance(m_Bot.GetPosition(), m_Target.GetPosition());
		float spread = (1.0 - m_Accuracy) * 0.03 * dist + 0.1;
		m_Offset = Vector(Math.RandomFloat(-spread, spread), Math.RandomFloat(-spread, spread) * 0.7, Math.RandomFloat(-spread, spread));
	}

	// The game does not let a bot hold its weapon raised, and a shot through the weapon goes along the barrel
	// (into the ground) and is silent for the players. So the bot shoots on its own: a bullet ray from the
	// eyes to the aim point (with the spread of its accuracy), the damage of the real cartridge on what it hits,
	// and the players near hear the shot of the weapon and see the muzzle flash.
	int m_MagLeft = -1;
	float m_FriendInWay;
	// the weapon the rounds were counted for: another one in the hands (an admin gave it) is counted anew
	Weapon_Base m_MagWeapon;
	int m_Capacity = 30;          // rounds in a full gun: magazine, inner magazine + chamber, or one per barrel
	bool m_Loose;                 // no detachable magazine: loaded round by round (double barrel, bolt, pump)
	bool m_Auto = true;           // the weapon has a full-auto / burst mode (only then a burst is fast)

	// a friend keeps standing on the line of fire: 3-5 m to the side
	protected void StepAside()
	{
		vector pos = m_Bot.GetPosition();
		vector fwd = vector.Direction(pos, m_LastSeenPos);
		fwd[1] = 0;
		fwd.Normalize();
		vector side = Vector(fwd[2], 0, -fwd[0]);
		if (Math.RandomFloat01() < 0.5)
			side = side * -1;
		AIWorld world = GetGame().GetWorld().GetAIWorld();
		for (int k = 0; k < 2; k++)
		{
			vector cand = pos + side * Math.RandomFloat(3, 5);
			cand[1] = GetGame().SurfaceY(cand[0], cand[2]);
			bool ok = true;
			if (world)
			{
				vector onMesh;
				ok = world.SampleNavmeshPosition(cand, 1.5, s_Filter, onMesh);
				if (ok)
					cand = onMesh;
			}
			if (ok)
			{
				GoTo(cand, BotTactic.HOLD);
				return;
			}
			side = side * -1;
		}
	}

	protected void Shoot(bool fireFromAscent)
	{
		Weapon_Base wpn = Weapon_Base.Cast(m_Bot.GetHumanInventory().GetEntityInHands());
		if (!wpn || m_ReloadIn >= 0 || !m_Target)
			return;
		if (HoldsFireAt(m_Target, m_Faction))
			return;                  // a hand up: aims at him, does not shoot
		// only with the weapon up and the body turned to the target (no shots over the shoulder / with the back)
		if (!m_Bot.IsRaised())
			return;
		vector toFoe = ShotPoint() - m_Bot.GetPosition();
		if (Math.AbsFloat(BotsUtil.AngleDiff(toFoe.VectorToAngles()[0], m_Bot.GetOrientation()[0])) > 15)
			return;
		bool aimed = Math.AbsFloat(m_AimErrYaw) < 6;
		if (!aimed && m_AimingFor < 1.5)
			return;
		if (m_FireIn > 0)
			return;
		if (m_MagWeapon != wpn)
			CountWeapon(wpn);
		if (m_MagLeft <= 0)
		{
			StartReload();
			return;
		}
		if (m_Suppressing && !m_Sees)
		{
			if (!m_SuppressClear)
			{
				m_FireIn = 0.3;
				return;
			}
		}
		else if (!CanSee(m_Target))
		{
			m_Sees = false;          // a wall in the way now: no shot
			m_FireIn = 0.3;
			return;
		}
		if (!FireShot(wpn))
		{
			// a friend is in the way: wait a bit, look for another place to shoot from
			NewOffset();
			m_FireIn = 0.5;
			m_FriendInWay += 0.5;
			if (m_FriendInWay >= 1.5 && fireFromAscent)
			{
				m_FriendInWay = 0;
				m_DeckFireRetryIn = 1.3;     // let the ascent continue if the firing lane stays blocked
			}
			else if (m_FriendInWay >= 1.5 && !m_FollowingLeader && m_Tactic != BotTactic.MOVE && m_Tactic != BotTactic.HIDE)
			{
				m_FriendInWay = 0;
				StepAside();
			}
			return;
		}
		m_FriendInWay = 0;
		m_MagLeft--;
		NewOffset();
		if (m_MagLeft <= 0)
		{
			// the last round is out: reloading now (a double barrel after its two shots)
			m_BurstLeft = 0;
			StartReload();
			return;
		}

		// how fast the next shot can come: a double barrel / bolt / pump has to be worked between shots
		float cycle = 0;
		if (m_Loose && m_Capacity <= 2)
			cycle = Math.RandomFloat(0.35, 0.7);     // the second barrel
		else if (m_Loose)
			cycle = Math.RandomFloat(0.9, 1.5);      // the bolt / the pump
		else if (!m_Auto)
			cycle = Math.RandomFloat(0.25, 0.45);    // semi-auto: trigger pull after trigger pull

		if (m_Role == BotsRoleId.SNIPER)
		{
			m_FireIn = Math.Max(cycle, Math.RandomFloat(2.5, 4.5));
			return;
		}
		if (m_Role == BotsRoleId.HEAVY || m_Loose)
		{
			m_FireIn = Math.Max(cycle, Math.RandomFloat(0.4, 0.8));   // shot after shot, no bursts
			m_BurstLeft = 0;
			return;
		}
		if (m_BurstLeft <= 0)
			m_BurstLeft = Math.RandomIntInclusive(2, 5);
		m_BurstLeft--;
		if (m_BurstLeft > 0)
			m_FireIn = Math.Max(cycle, 0.12);
		else
			m_FireIn = Math.Max(cycle, Math.RandomFloat(0.8, 1.8));
	}

	// a new weapon in the hands: how many rounds it holds, how it is loaded and fired; it starts full
	protected void CountWeapon(Weapon_Base wpn)
	{
		m_MagWeapon = wpn;
		m_Capacity = MagSize(wpn);
		m_MagLeft = m_Capacity;
		string modes = "";
		array<string> modeList = new array<string>();
		GetGame().ConfigGetTextArray("CfgWeapons " + wpn.GetType() + " modes", modeList);
		foreach (string md : modeList)
			modes += md + " ";
		modes.ToLower();
		m_Auto = modes.Contains("fullauto") || modes.Contains("burst");
	}

	// the rounds of a full gun. A detachable magazine: its size. None (a double barrel, a bolt-action, a pump):
	// one round in every chamber plus the inner magazine of each barrel, so a double barrel holds 2
	protected int MagSize(Weapon_Base wpn)
	{
		m_Loose = false;
		Magazine mag = wpn.GetMagazine(wpn.GetCurrentMuzzle());
		if (mag && mag.GetAmmoMax() > 0)
			return mag.GetAmmoMax();
		array<string> mags = new array<string>();
		GetGame().ConfigGetTextArray("CfgWeapons " + wpn.GetType() + " magazines", mags);
		if (mags.Count() == 0)
		{
			m_Loose = true;
			int total = 0;
			int muzzles = Math.Max(1, wpn.GetMuzzleCount());
			for (int m = 0; m < muzzles; m++)
				total += 1 + Math.Max(0, wpn.GetInternalMagazineMaxCartridgeCount(m));
			return total;
		}
		// takes magazines but none went in: the size of the magazine written in the role
		if (m_Ammo != "")
		{
			int count = GetGame().ConfigGetInt("CfgMagazines " + m_Ammo + " count");
			if (count > 0)
				return count;
		}
		if (m_Role == BotsRoleId.SNIPER)
			return 10;
		return 30;
	}

	// a magazine is swapped in a few seconds; loose rounds go in one by one (two shells of a double barrel
	// take about as long as a magazine, the five rounds of a bolt-action longer)
	protected void StartReload()
	{
		if (m_ReloadIn >= 0)
			return;
		if (!m_Loose)
			m_ReloadIn = Math.RandomFloat(2.5, 4);
		else if (m_Capacity <= 2)
			m_ReloadIn = Math.RandomFloat(2.8, 3.8);
		else
			m_ReloadIn = 1.2 + m_Capacity * Math.RandomFloat(0.45, 0.6);
	}

	// the cartridge (CfgAmmo) of the weapon: its damage is what the bullet does
	protected string AmmoOf(Weapon_Base wpn)
	{
		int mi = wpn.GetCurrentMuzzle();
		float dmg;
		string ammo;
		if (wpn.GetCartridgeInfo(mi, dmg, ammo) && ammo != "")
			return ammo;
		Magazine mag = wpn.GetMagazine(mi);
		if (mag)
		{
			ammo = GetGame().ConfigGetTextOut("CfgMagazines " + mag.GetType() + " ammo");
			if (ammo != "")
				return ammo;
		}
		if (m_Ammo != "")
		{
			ammo = GetGame().ConfigGetTextOut("CfgMagazines " + m_Ammo + " ammo");
			if (ammo != "")
				return ammo;
		}
		return "Bullet_762x39";
	}

	// a bot of the same faction stands on the line of fire: no shot (otherwise they shoot each other)
	protected bool IsFriend(EntityAI e)
	{
		AnimalBase dog = AnimalBase.Cast(e);
		if (dog && dog.Bots_GetDog())
			return dog.Bots_GetDog().m_Faction == m_Faction;
		ZombieBase guard = ZombieBase.Cast(e);
		if (guard && guard.m_BotsFaction >= 0)
			return guard.m_BotsFaction == m_Faction;
		PlayerBase pb = PlayerBase.Cast(e);
		if (!pb || pb == m_Bot)
			return false;
		BotBrain other = pb.Bots_GetBrain();
		return other && other.m_Faction == m_Faction;
	}

	// false = no shot this time (a friend is in the way)
	protected bool FireShot(Weapon_Base wpn)
	{
		string ammo = AmmoOf(wpn);

		// the bullet
		vector from = EyePos();
		vector aimAt = ShotPoint() + m_Offset;
		vector dir = vector.Direction(from, aimAt).Normalized();
		from = from + dir * 0.05;
		vector to = from + dir * (m_Range + 30);
		vector contact;
		vector contactDir;
		int component;
		EntityAI victim = null;
		bool impact = false;          // where the bullet lands (a wall, the ground): dust and the hit sound
		vector impactAt;
		vector impactNormal;
		Object impactObj = null;
		vector tracerEnd = to;        // where the tracer flies to
		// a window: the bot sees the enemy through it (the view goes through glass), so the bullet
		// goes through the house's glass too (a wall would also block the view)
		for (int pass = 0; pass < 4; pass++)
		{
			set<Object> hits = new set<Object>();
			if (!DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, m_Bot, false, false, ObjIntersectFire, 0.0))
				break;
			Object first = null;
			for (int i = 0; i < hits.Count(); i++)
			{
				Object o = hits.Get(i);
				if (!o)
					continue;
				EntityAI hitEnt = EntityAI.Cast(o);
				if (hitEnt && hitEnt.GetHierarchyRoot() == m_Bot)
					continue;                              // own gear
				first = o;
				break;
			}
			if (!first)
			{
				if (hits.Count() == 0)
				{
					impact = true;                         // the ground
					tracerEnd = contact;
					impactAt = contact;
					impactNormal = contactDir;
					break;
				}
				from = contact + dir * 0.1;                // only own gear: on past it
				continue;
			}
			if (!first.IsMan() && !DayZCreature.Cast(first) && vector.Distance(contact, from) < vector.Distance(aimAt, from) - 0.5)
			{
				if (!ThinAt(contact, dir))
					return false;                          // a wall: no shot through it
				from = contact + dir * 0.15;               // through the glass
				continue;
			}
			EntityAI firstEnt = EntityAI.Cast(first);
			if (firstEnt)
				victim = firstEnt.GetHierarchyRoot();
			tracerEnd = contact;
			if (!first.IsMan() && !DayZCreature.Cast(first))
			{
				impact = true;
				impactAt = contact;
				impactNormal = contactDir;
				impactObj = first;
			}
			break;                                         // the first thing on the way stops the bullet
		}
		if (victim && victim.IsAlive() && IsFriend(victim))
			return false;
		// a mutant / infected: the shot always hits it when the way is free (the ray often passes through the
		// thin or missing fire geometry of mutants from other mods, so no bullet ever counted)
		if (SureTarget() && !(m_Suppressing && !m_Sees) && victim != m_Target)
		{
			victim = m_Target;
			contact = AimPoint(m_Target);
			tracerEnd = contact;
			impact = false;
		}

		// the sound and the flash for the players
		ScriptRPC rpc = new ScriptRPC();
		rpc.Write(ammo);
		rpc.Write(impact);
		if (impact)
		{
			if (impactNormal.Length() < 0.1)
				impactNormal = -dir;
			rpc.Write(impactAt);
			rpc.Write(impactNormal.Normalized());
			rpc.Write(dir);
			rpc.Write(ImpactSurface(impactObj, impactAt));
		}
		rpc.Write(tracerEnd);
		rpc.Send(m_Bot, BOTS_SHOT_RPC, false, null);

		if (!victim || !victim.IsAlive() || victim == m_Bot)
			return true;                                   // a wall, a tree...
		if (!victim.IsMan() && !DayZCreature.Cast(victim))
			return true;
		bool creatureHit = DayZCreature.Cast(victim) != null;
		float coef = 0.4;
		if (creatureHit)
			coef = 3;
		BotsServer dmgSrv = BotsServer.Get();
		if (dmgSrv)
		{
			if (creatureHit)
				coef = dmgSrv.Global().MutantDamage / 100.0;
			else
				coef = dmgSrv.Global().BulletDamage / 100.0;
		}
		if (coef <= 0)
			return true;
		int pellets = 1;
		string ammoLow = ammo;
		ammoLow.ToLower();
		if (ammoLow.Contains("pellet"))
		{
			// buckshot: up close most of the pellets hit, far off only a few
			float shotDist = vector.Distance(from, contact);
			float part = Math.Clamp(1 - (shotDist - 6) / 35, 0.12, 1);
			pellets = Math.Max(1, Math.Round(8 * part));
		}
		if (creatureHit)
		{
			HurtCreature(victim, wpn, ammo, contact, pellets, coef);
			return true;
		}
		for (int pl = 0; pl < pellets; pl++)
			victim.ProcessDirectDamage(DamageType.FIRE_ARM, wpn, HitZone(), ammo, victim.WorldToModel(contact), coef);
		return true;
	}

	// the target is a creature (a mutant, an animal, an infected): shots at it never miss
	protected bool SureTarget()
	{
		return m_Target && DayZCreature.Cast(m_Target) != null;
	}

	// the damage of the cartridge on a creature. Mutants of other mods often have damage zones of their own
	// (a bullet into «Torso» did nothing) or take little from a shot that is not a player's: whatever the
	// game did not take off, is taken off the creature's health directly
	protected void HurtCreature(EntityAI victim, Weapon_Base wpn, string ammo, vector contact, int pellets, float coef)
	{
		float before = victim.GetHealth("", "");
		string zone = "";                       // "" = the whole body (the zones of mutants are unknown)
		if (DayZInfected.Cast(victim))
			zone = HitZone();
		vector at = victim.WorldToModel(contact);
		for (int pl = 0; pl < pellets; pl++)
			victim.ProcessDirectDamage(DamageType.FIRE_ARM, wpn, zone, ammo, at, coef);
		if (!victim || !victim.IsAlive())
			return;
		float perRound = GetGame().ConfigGetFloat("CfgAmmo " + ammo + " DamageApplied Health damage");
		if (perRound <= 0)
			perRound = 60;
		float want = perRound * pellets * coef;
		float done = before - victim.GetHealth("", "");
		if (done < want * 0.5)
			victim.AddHealth("", "", -(want - done));
	}


	// the heavy's suppressing fire: where the enemy vanished, while the way there is free of walls and bushes
	bool m_Suppressing;
	bool m_SuppressClear;
	float m_SuppressCycle;
	float m_SuppressCheckIn;

	protected vector ShotPoint()
	{
		if (m_Suppressing && !m_Sees)
			return m_LastSeenPos + Vector(0, 1.1, 0);
		return AimPoint(m_Target);
	}

	protected bool WantsSuppress(float dt, vector pos)
	{
		m_Suppressing = false;
		if (m_Role != BotsRoleId.HEAVY || m_Sees || m_Above || m_SinceSeen > 9 || !m_Target)
			return false;
		float supDist = vector.Distance(pos, m_LastSeenPos);
		if (supDist < 3 || supDist > m_Range)
			return false;
		if (HoldsFireAt(m_Target, m_Faction))
			return false;
		m_SuppressCycle += dt;
		if (m_SuppressCycle > 4)
			m_SuppressCycle = 0;
		if (m_SuppressCycle > 2.4)
			return false;                // the steps forward between the bursts of fire
		m_SuppressCheckIn -= dt;
		if (m_SuppressCheckIn <= 0)
		{
			m_SuppressCheckIn = 0.5;
			vector supTo = m_LastSeenPos + Vector(0, 1.1, 0);
			vector supContact;
			m_SuppressClear = !SolidHit(EyePos(), supTo, m_Target, supContact) && !BushOnLine(EyePos(), supTo);
		}
		if (!m_SuppressClear)
			return false;
		m_Suppressing = true;
		return true;
	}

	// what the bullet hit, by the names the game's hit effects use
	static string ImpactSurface(Object o, vector at)
	{
		if (!o)
		{
			string ground;
			GetGame().SurfaceGetType(at[0], at[2], ground);
			ground.ToLower();
			if (ground.Contains("concrete") || ground.Contains("asphalt") || ground.Contains("tarmac"))
				return "Hit_Concrete";
			if (ground.Contains("gravel") || ground.Contains("stone") || ground.Contains("rock"))
				return "Hit_Gravel";
			if (ground.Contains("grass"))
				return "Hit_Grass";
			if (ground.Contains("sand"))
				return "Hit_Sand";
			if (ground.Contains("snow"))
				return "Hit_Snow";
			return "Hit_Dirt";
		}
		if (o.IsTree())
			return "Hit_Wood";
		if (o.IsBush())
			return "Hit_Foliage";
		if (o.IsTransport())
			return "Hit_Metal";
		string name = o.GetType() + " " + o.GetShapeName();
		name.ToLower();
		if (name.Contains("glass") || name.Contains("window"))
			return "Hit_Glass";
		if (name.Contains("wood") || name.Contains("plank") || name.Contains("shed") || name.Contains("barn") || name.Contains("hut") || name.Contains("crate") || name.Contains("pallet") || name.Contains("lumber"))
			return "Hit_Wood";
		if (name.Contains("metal") || name.Contains("container") || name.Contains("tank") || name.Contains("garage") || name.Contains("hangar") || name.Contains("wreck") || name.Contains("pipe") || name.Contains("mil_fence") || name.Contains("net") || name.Contains("tin") || name.Contains("rail"))
			return "Hit_Metal";
		if (name.Contains("brick"))
			return "Hit_Mud_Brick";
		if (name.Contains("sandbag") || name.Contains("hbarrier") || name.Contains("hesco"))
			return "Hit_Sand";
		return "Hit_Concrete";
	}

	// glass (a few centimetres), not a wall
	protected bool ThinAt(vector contact, vector dir)
	{
		vector back;
		if (!SolidHit(contact + dir * 0.25, contact - dir * 0.02, null, back))
			return false;
		if (vector.Distance(back, contact) > 0.06)
			return false;
		return GlassLike(m_SolidObj, contact);   // a thin sheet of metal / a plank is still a wall
	}

	Object m_SolidObj;                        // what the last SolidHit ran into

	// thin and see-through: a window of a brick / concrete house (a shed, a hut, a deck of planks,
	// sheet metal are walls even where they are thin)
	protected bool GlassLike(Object o, vector at)
	{
		if (!o)
			return false;
		string surf = ImpactSurface(o, at);
		if (surf == "Hit_Glass")
			return true;
		if (surf != "Hit_Concrete" && surf != "Hit_Mud_Brick")
			return false;
		// only the windows of real houses (an unknown object, e.g. a platform of a map, is no glass)
		string name = o.GetType();
		name.ToLower();
		array<string> houses = {"house", "city_", "village", "office", "shop", "school", "hospital", "apartment", "flat", "hotel", "church", "police", "station", "barrack", "tenement", "kbase", "pub"};
		foreach (string h : houses)
		{
			if (name.Contains(h))
				return true;
		}
		return false;
	}

	// where the bullet lands on the body: mostly the chest, sometimes the head (more often for a good shot)
	protected string HitZone()
	{
		float r = Math.RandomFloat01();
		float head = 0.02 + m_Accuracy * 0.04;
		if (r < head)
			return "Head";
		if (r < 0.65)
			return "Torso";
		if (r < 0.75)
			return "LeftArm";
		if (r < 0.85)
			return "RightArm";
		if (r < 0.93)
			return "LeftLeg";
		return "RightLeg";
	}

	protected void ReportBlocked(Weapon_Base wpn)
	{
		if (m_FireReported || s_Reports >= 6)
			return;
		m_FireReported = true;
		s_Reports++;
		string why = "raised=" + B(m_Bot.IsRaised()) + " raiseDone=" + B(m_Bot.IsWeaponRaiseCompleted()) + " lifted=" + B(m_Bot.IsLiftWeapon());
		why += " inventoryBusy=" + B(m_Bot.GetDayZPlayerInventory().IsProcessing()) + " fighting=" + B(m_Bot.IsFighting()) + " cooldown=" + B(wpn.IsCoolDown());
		Print("[Bots] a bot (" + wpn.GetType() + ") cannot fire the vanilla way: " + why);
	}

	protected string B(bool v)
	{
		if (v)
			return "yes";
		return "no";
	}

	// they never run dry: an empty gun is filled again after the reload time (it goes on also while the bot
	// moves or is not shooting)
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
		CountWeapon(wpn);
	}

};
