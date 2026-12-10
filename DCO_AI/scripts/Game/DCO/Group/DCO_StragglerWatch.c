class DCO_StragglerEntry
{
	float m_fFarSince_ms;
	float m_fBestDist;
	float m_fBestTime_ms;
	int m_iRetries;
	bool m_bStuck;
	bool m_bStuckLogged;
	vector m_vAnchor;
	float m_fStillSince_ms;
	float m_fNextPull_ms;
	SCR_AIMoveIndividuallyBehavior m_Regroup;
	int m_iUnstuck;
	float m_fUnstuckAt_ms;
	bool m_bUnstuckSkipLogged;
}

class DCO_StragglerWatch
{
	protected static float REGROUP_PRIORITY() { return SCR_AIActionBase.PRIORITY_BEHAVIOR_ATTACK_SELECTED + 1; }

	protected ref map<AIAgent, ref DCO_StragglerEntry> m_mEntries = new map<AIAgent, ref DCO_StragglerEntry>();
	protected float m_fNext_ms;
	protected float m_fFarAnySince_ms = -1;
	protected float m_fHoldSince_ms = -1;
	protected float m_fHoldCooldown_ms;

	bool IsStuck(AIAgent agent)
	{
		DCO_StragglerEntry e = m_mEntries.Get(agent);
		return e && e.m_bStuck;
	}

	void Update(float now_ms, AIGroup group, bool garrison)
	{
		if (now_ms < m_fNext_ms)
			return;
		m_fNext_ms = now_ms + 3000.0;

		DCO_GlobalAIComponent cfg = DCO_GlobalAIComponent.GetFor(group);
		if (garrison || (cfg && !cfg.GetStragglerEnabled()) || !CanWatch(group))
		{
			m_mEntries.Clear();
			return;
		}

		float far_ms = 15000;
		float stuck_ms = 30000;
		bool log;
		if (cfg)
		{
			far_ms = cfg.GetStragglerTime() * 1000;
			stuck_ms = cfg.GetStragglerStuckTime() * 1000;
			log = cfg.GetStragglerLog();
		}

		float cohesion = 50.0;
		DCO_GroupConfigComponent gcfg = DCO_GroupConfigComponent.Cast(group.FindComponent(DCO_GroupConfigComponent));
		if (gcfg)
			cohesion = gcfg.GetCohesionDistance();

		IEntity leader = group.GetLeaderEntity();
		AIAgent leaderAgent = group.GetLeaderAgent();
		vector leaderPos = leader.GetOrigin();
		float moveCohesion = cohesion;
		DCO_GroupUtilityComponent dgu = DCO_GroupUtilityComponent.Cast(group.FindComponent(DCO_GroupUtilityComponent));
		bool grpContact = dgu && dgu.HasState(DCO_EGroupState.IN_CONTACT);
		bool skipFighting = DCO_Ctx.TuneFor(group, "strag.skip_fighting", 1.0) > 0;
		float repeat_ms = DCO_Ctx.TuneFor(group, "strag.repeat_s", 45.0) * 1000.0;
		if (dgu)
		{
			float span = DCO_Formation.FormationSpan(dgu.DCO_GetFormation(), group.GetAgentsCount());
			if (span * 1.3 > moveCohesion)
			{
				moveCohesion = span * 1.3;
				DCO_Perf.Count("straggler:span_limit");
			}
		}
		SCR_AIGroupUtilityComponent sgu = SCR_AIGroupUtilityComponent.Cast(group.FindComponent(SCR_AIGroupUtilityComponent));
		bool grpBusy = false;
		if (sgu)
		{
			AIActionBase gact = sgu.GetCurrentAction();
			grpBusy = gact && gact.ClassName().Contains("Cluster");
		}

		bool anyFar;
		float farDist;
		string farUnit;
		array<AIAgent> agents = {};
		group.GetAgents(agents);
		for (int i = m_mEntries.Count() - 1; i >= 0; i--)
		{
			if (!agents.Contains(m_mEntries.GetKey(i)))
				m_mEntries.RemoveElement(i);
		}

		foreach (AIAgent agent : agents)
		{
			if (agent == leaderAgent)
				continue;

			ChimeraCharacter c = ChimeraCharacter.Cast(agent.GetControlledEntity());
			SCR_AIUtilityComponent util = SCR_AIUtilityComponent.Cast(agent.FindComponent(SCR_AIUtilityComponent));
			if (!c || !util || !IsFree(c, util))
			{
				m_mEntries.Remove(agent);
				continue;
			}

			vector myPos = c.GetOrigin();
			float dist = vector.Distance(myPos, leaderPos);
			float limit = moveCohesion;
			if (grpContact)
			{
				bool urban;
				limit = DCO_Util.CombatCohesionDist(group, c, leader, urban);
			}
			if (!grpContact && dist > limit * 1.5 && dist > farDist)
			{
				anyFar = true;
				farDist = dist;
				farUnit = DCO_Log.IdUnit(c);
			}
			if (dist <= limit)
			{
				m_mEntries.Remove(agent);
				continue;
			}

			DCO_StragglerEntry e = m_mEntries.Get(agent);
			if (!e)
			{
				e = new DCO_StragglerEntry();
				e.m_fFarSince_ms = now_ms;
				e.m_fBestDist = dist;
				e.m_fBestTime_ms = now_ms;
				e.m_vAnchor = myPos;
				e.m_fStillSince_ms = now_ms;
				m_mEntries.Insert(agent, e);
				continue;
			}

			if (vector.Distance(myPos, e.m_vAnchor) >= 3.0)
			{
				e.m_vAnchor = myPos;
				e.m_fStillSince_ms = now_ms;
				if (e.m_bStuck)
				{
					e.m_bStuck = false;
					e.m_bStuckLogged = false;
					e.m_iRetries = 0;
					e.m_fBestDist = dist;
					e.m_fBestTime_ms = now_ms;
					DCO_Perf.Count("straggler:unstuck");
				}
			}

			if (dist < e.m_fBestDist - 3.0)
			{
				e.m_fBestDist = dist;
				e.m_fBestTime_ms = now_ms;
			}

			if (e.m_bStuck)
			{
				if (!TryUnstuck(group, agent, c, util, e, leader, leaderPos, dist, limit, now_ms, grpContact))
					TrySplit(group, agent, c, util, e, dist, now_ms, grpContact, grpBusy);
				continue;
			}

			if (now_ms - e.m_fFarSince_ms < far_ms)
				continue;

			if (util.m_ThreatSystem && util.m_ThreatSystem.GetState() == EAIThreatState.THREATENED)
				continue;

			if (grpContact && skipFighting && ((util.m_CombatComponent && util.m_CombatComponent.GetCurrentTarget()) || (util.m_CombatMoveState && util.m_CombatMoveState.IsInValidCover())))
			{
				e.m_fBestTime_ms = now_ms;
				DCO_Perf.Count("straggler:skip_fighting");
				continue;
			}

			bool regrouping = e.m_Regroup && e.m_Regroup.GetActionState() != EAIActionState.COMPLETED
				&& e.m_Regroup.GetActionState() != EAIActionState.FAILED;

			if (now_ms - e.m_fBestTime_ms > stuck_ms)
			{
				if (regrouping)
					e.m_Regroup.Fail();
				if (e.m_iRetries >= 1)
				{
					e.m_bStuck = true;
					if (!TryUnstuck(group, agent, c, util, e, leader, leaderPos, dist, limit, now_ms, grpContact))
						TrySplit(group, agent, c, util, e, dist, now_ms, grpContact, grpBusy);
					continue;
				}

				e.m_iRetries++;
				e.m_fBestTime_ms = now_ms;
				e.m_fNextPull_ms = now_ms + repeat_ms;
				ActionLog(group, c, dist, "regroup_alt", now_ms - e.m_fFarSince_ms, DCO_ELogLevel.INFO, "");
				PushRegroup(util, e, AltPoint(leaderPos, c.GetOrigin()), null, limit);
				continue;
			}

			if (regrouping)
				continue;

			if (now_ms < e.m_fNextPull_ms)
			{
				DCO_Perf.Count("straggler:repeat_wait");
				continue;
			}
			e.m_fNextPull_ms = now_ms + repeat_ms;

			if (log)
				LogStraggler(c, util, dist, group);

			ActionLog(group, c, dist, "regroup", now_ms - e.m_fFarSince_ms, DCO_ELogLevel.INFO, "");
			FailStale(util);
			PushRegroup(util, e, leaderPos, leader, limit);
		}
		CohesionHold(now_ms, group, leader, leaderAgent, anyFar, farDist, farUnit, grpContact);
	}

	protected void CohesionHold(float now_ms, AIGroup group, IEntity leader, AIAgent leaderAgent, bool anyFar, float farDist, string farUnit, bool grpContact)
	{
		if (!anyFar || grpContact)
		{
			m_fFarAnySince_ms = -1;
			if (m_fHoldSince_ms >= 0)
			{
				DCO_Perf.Count("cohesion:hold_end");
				DCO_Log.Write(DCO_ELogChannel.SQUAD, DCO_ELogLevel.INFO, DCO_Log.IdGroup(group), string.Format("cohesion_hold grp=%1 phase=end wait_s=%2", DCO_Log.IdGroup(group), Math.Round((now_ms - m_fHoldSince_ms) / 1000.0)));
				m_fHoldSince_ms = -1;
			}
			return;
		}
		if (m_fFarAnySince_ms < 0)
			m_fFarAnySince_ms = now_ms;
		if (now_ms - m_fFarAnySince_ms < 10000.0 || now_ms < m_fHoldCooldown_ms || !group.GetCurrentWaypoint())
			return;
		ChimeraCharacter lc = ChimeraCharacter.Cast(leader);
		SCR_ChimeraAIAgent la = SCR_ChimeraAIAgent.Cast(leaderAgent);
		if (!lc || lc.IsInVehicle() || !la || !la.m_UtilityComponent)
			return;
		if (m_fHoldSince_ms < 0)
		{
			m_fHoldSince_ms = now_ms;
			DCO_Perf.Count("cohesion:hold_start");
			DCO_Log.Write(DCO_ELogChannel.SQUAD, DCO_ELogLevel.INFO, DCO_Log.IdGroup(group), string.Format("cohesion_hold grp=%1 phase=start unit=%2 dist=%3", DCO_Log.IdGroup(group), farUnit, Math.Round(farDist)));
		}
		if (now_ms - m_fHoldSince_ms > 45000.0)
		{
			m_fHoldCooldown_ms = now_ms + 60000.0;
			DCO_Perf.Count("cohesion:hold_giveup");
			DCO_Log.Write(DCO_ELogChannel.SQUAD, DCO_ELogLevel.INFO, DCO_Log.IdGroup(group), string.Format("cohesion_hold grp=%1 phase=giveup unit=%2 dist=%3 wait_s=45", DCO_Log.IdGroup(group), farUnit, Math.Round(farDist)));
			m_fHoldSince_ms = -1;
			m_fFarAnySince_ms = -1;
			return;
		}
		vector lp = leader.GetOrigin();
		vector face = lp + leader.GetTransformAxis(2) * 10.0;
		DCO_Specialist.CombatMove(la.m_UtilityComponent, lp, face, false, ECharacterStance.CROUCH, 4.0);
		DCO_Perf.Count("cohesion:hold_tick");
	}

	protected void ActionLog(AIGroup group, ChimeraCharacter c, float dist, string action, float far_ms, DCO_ELogLevel level, string extra)
	{
		DCO_Perf.Count("straggler:" + action);
		if (!DCO_Log.On(DCO_ELogChannel.SQUAD, level))
			return;
		DCO_Log.Write(DCO_ELogChannel.SQUAD, level, DCO_Log.IdGroup(group), string.Format("straggler grp=%1 unit=%2 dist=%3 action=%4 far_s=%5 wp=%6",
			DCO_Log.IdGroup(group), DCO_Log.IdUnit(c), Math.Round(dist), action, Math.Round(far_ms / 1000.0), group.GetCurrentWaypoint() != null) + extra);
	}

	protected static float NearestPlayerDist(vector pos)
	{
		float best = float.MAX;
		PlayerManager pm = GetGame().GetPlayerManager();
		if (!pm)
			return best;
		array<int> ids = {};
		pm.GetPlayers(ids);
		foreach (int id : ids)
		{
			IEntity pe = pm.GetPlayerControlledEntity(id);
			if (!pe)
				continue;
			float d = vector.Distance(pe.GetOrigin(), pos);
			if (d < best)
				best = d;
		}
		return best;
	}

	protected void UnstuckSkip(AIGroup group, ChimeraCharacter c, DCO_StragglerEntry e, float dist, float now_ms, string why)
	{
		DCO_Perf.Count("straggler:unstuck_skip_" + why);
		if (e.m_bUnstuckSkipLogged)
			return;
		e.m_bUnstuckSkipLogged = true;
		ActionLog(group, c, dist, "unstuck_skip", now_ms - e.m_fFarSince_ms, DCO_ELogLevel.INFO, " why=" + why + " step=" + e.m_iUnstuck.ToString());
	}

	protected bool TryUnstuck(AIGroup group, AIAgent agent, ChimeraCharacter c, SCR_AIUtilityComponent util, DCO_StragglerEntry e, IEntity leader, vector leaderPos, float dist, float cohesion, float now_ms, bool grpContact)
	{
		if (!Replication.IsServer() || DCO_Ctx.TuneFor(group, "strag.unstuck", 1.0) <= 0 || e.m_iUnstuck >= 2)
			return false;
		float wait_ms = DCO_Ctx.TuneFor(group, "strag.unstuck_s", 45.0) * 1000.0;
		if (now_ms - e.m_fStillSince_ms < wait_ms || (e.m_iUnstuck > 0 && now_ms - e.m_fUnstuckAt_ms < wait_ms))
			return true;
		bool memberContact = util.m_ThreatSystem && util.m_ThreatSystem.GetState() == EAIThreatState.THREATENED;
		if (grpContact || memberContact)
		{
			UnstuckSkip(group, c, e, dist, now_ms, "contact");
			return false;
		}
		vector myPos = c.GetOrigin();
		vector base = myPos;
		float radius = 6.0;
		string step = "unstuck_nudge";
		if (e.m_iUnstuck == 0)
		{
			vector dir = leaderPos - myPos;
			dir[1] = 0;
			if (dir.LengthSq() > 1.0)
			{
				dir.Normalize();
				base = myPos + dir * 4.0;
			}
		}
		else
		{
			step = "unstuck_rejoin";
			radius = 8.0;
			base = leaderPos;
			float bestD = float.MAX;
			array<AIAgent> mates = {};
			group.GetAgents(mates);
			foreach (AIAgent m : mates)
			{
				if (!m || m == agent || !m.GetControlledEntity())
					continue;
				float md = vector.Distance(m.GetControlledEntity().GetOrigin(), myPos);
				if (md < bestD)
				{
					bestD = md;
					base = m.GetControlledEntity().GetOrigin();
				}
			}
		}
		float playerM = DCO_Ctx.TuneFor(group, "strag.tp_player_m", 150.0);
		if (NearestPlayerDist(myPos) < playerM || NearestPlayerDist(base) < playerM)
		{
			UnstuckSkip(group, c, e, dist, now_ms, "player_near");
			return false;
		}
		AIWorld aiWorld = GetGame().GetAIWorld();
		NavmeshWorldComponent nav;
		if (aiWorld)
			nav = aiWorld.GetNavmeshWorldComponent("Soldiers");
		vector p;
		if (!nav || !nav.IsTileLoaded(base) || !nav.GetReachablePoint(base, radius, p))
		{
			UnstuckSkip(group, c, e, dist, now_ms, "no_point");
			return false;
		}
		vector mat[4];
		c.GetWorldTransform(mat);
		mat[3] = p;
		c.Teleport(mat);
		e.m_iUnstuck++;
		e.m_fUnstuckAt_ms = now_ms;
		e.m_bUnstuckSkipLogged = false;
		e.m_vAnchor = p;
		e.m_fStillSince_ms = now_ms;
		e.m_bStuck = false;
		e.m_bStuckLogged = false;
		e.m_iRetries = 0;
		e.m_fBestDist = vector.Distance(p, leaderPos);
		e.m_fBestTime_ms = now_ms;
		e.m_fNextPull_ms = now_ms;
		DCO_Perf.Count("straggler:" + step);
		ActionLog(group, c, dist, step, now_ms - e.m_fFarSince_ms, DCO_ELogLevel.INFO, string.Format(" moved_m=%1 to=%2 new_dist=%3", Math.Round(vector.Distance(myPos, p)), DCO_Util.XZ(p), Math.Round(e.m_fBestDist)));
		FailStale(util);
		PushRegroup(util, e, leaderPos, leader, cohesion);
		return true;
	}

	protected void TrySplit(AIGroup group, AIAgent agent, ChimeraCharacter c, SCR_AIUtilityComponent util, DCO_StragglerEntry e, float dist, float now_ms, bool grpContact, bool grpBusy)
	{
		float still_ms = now_ms - e.m_fStillSince_ms;
		bool memberContact = util.m_ThreatSystem && util.m_ThreatSystem.GetState() == EAIThreatState.THREATENED;
		if (!memberContact && util.m_CombatComponent && util.m_CombatComponent.GetCurrentTarget())
			memberContact = true;
		string block;
		SCR_AIGroup sg = SCR_AIGroup.Cast(group);
		if (!sg || !group.GetCurrentWaypoint())
			block = "no_wp";
		else if (dist < 150.0)
			block = "near";
		else if (grpContact || memberContact)
			block = "contact";
		else if (grpBusy)
			block = "busy";
		else if (still_ms < 60000.0)
			block = "still_short";
		string extra = string.Format(" still_s=%1", Math.Round(still_ms / 1000.0));
		if (!block.IsEmpty())
		{
			if (!e.m_bStuckLogged)
			{
				e.m_bStuckLogged = true;
				ActionLog(group, c, dist, "stuck_hold", now_ms - e.m_fFarSince_ms, DCO_ELogLevel.INFO, extra + " block=" + block);
			}
			return;
		}
		AICommander_BaseComponent cmd;
		DCO_GroupUtilityComponent gu = DCO_GroupUtilityComponent.Cast(group.FindComponent(DCO_GroupUtilityComponent));
		if (gu)
			cmd = gu.GetMyCommander();
		array<AIAgent> one = {agent};
		SCR_AIGroup ng = DCO_Logistics.SplitIntoNewGroup(sg, one, cmd);
		if (!ng)
		{
			e.m_fStillSince_ms = now_ms;
			ActionLog(group, c, dist, "split_failed", now_ms - e.m_fFarSince_ms, DCO_ELogLevel.INFO, extra);
			return;
		}
		m_mEntries.Remove(agent);
		DCO_GroupUtilityComponent ngu = DCO_GroupUtilityComponent.Cast(ng.FindComponent(DCO_GroupUtilityComponent));
		if (ngu)
			ngu.DCO_SetImmobile(c.GetOrigin());
		ActionLog(group, c, dist, "split", now_ms - e.m_fFarSince_ms, DCO_ELogLevel.INFO, extra + " immobile=1");
	}

	protected bool CanWatch(AIGroup group)
	{
		ChimeraCharacter leader = ChimeraCharacter.Cast(group.GetLeaderEntity());
		if (!leader || leader.IsInVehicle() || SCR_CharacterHelper.IsPlayer(leader) || DCO_Util.IsPlayerGroup(SCR_AIGroup.Cast(group)))
			return false;

		if (!DCO_Util.IsAlive(leader))
			return false;

		return !SCR_DefendWaypoint.Cast(group.GetCurrentWaypoint());
	}

	protected bool IsFree(ChimeraCharacter c, SCR_AIUtilityComponent util)
	{
		if (c.IsInVehicle())
			return false;

		if (!DCO_Util.IsAlive(c))
			return false;

		if (util.m_CombatComponent)
		{
			DCO_SpecState spec = util.m_CombatComponent.DCO_GetSpec();
			if (spec && spec.m_iSortie != 0)
			{
				DCO_Perf.Count("straggler:skip_sortie");
				return false;
			}
		}

		return !util.m_DCOConfig || util.m_DCOConfig.GetLeashType() == DCO_ELeashType.NONE;
	}

	protected void FailStale(SCR_AIUtilityComponent util)
	{
		SCR_AIBehaviorBase b = util.GetCurrentBehavior();
		if (!b)
			return;

		if (SCR_AIAttackBehavior.Cast(b) || SCR_AIMoveFromDangerBehavior.Cast(b) || SCR_AIAvoidCharacterBehavior.Cast(b)
			|| SCR_AIRetreatFromTargetBehavior.Cast(b) || SCR_AIRetreatWhileLookAtBehavior.Cast(b)
			|| SCR_AIHealBehavior.Cast(b) || SCR_AIHealWaitBehavior.Cast(b) || SCR_AIMedicHealBehavior.Cast(b)
			|| SCR_AIVehicleBehavior.Cast(b) || SCR_AIThrowGrenadeToBehavior.Cast(b) || SCR_AISuppressBehavior.Cast(b)
			|| SCR_AIMoveInFormationBehavior.Cast(b) || SCR_AIIdleBehavior.Cast(b) || SCR_AIMoveIndividuallyBehavior.Cast(b)
			|| SCR_AIDefendBehavior.Cast(b) || SCR_AIStaticArtilleryBehavior.Cast(b))
			return;

		b.Fail();
	}

	protected void PushRegroup(SCR_AIUtilityComponent util, DCO_StragglerEntry e, vector pos, IEntity leader, float cohesion)
	{
		if (util.m_CombatMoveState)
			util.m_CombatMoveState.m_bInCover = false;

		float prio = REGROUP_PRIORITY();
		if (util.m_CombatComponent && util.m_CombatComponent.GetCurrentTarget())
		{
			prio = SCR_AIActionBase.PRIORITY_BEHAVIOR_ATTACK_SELECTED - 1;
			DCO_Perf.Count("straggler:regroup_below_attack");
			if (DCO_Log.On(DCO_ELogChannel.SQUAD, DCO_ELogLevel.DEBUG))
				DCO_Log.Write(DCO_ELogChannel.SQUAD, DCO_ELogLevel.DEBUG, DCO_Log.IdUnit(util.m_OwnerEntity), string.Format("straggler_regroup_prio unit=%1 prio=%2 reason=has_target", DCO_Log.IdUnit(util.m_OwnerEntity), prio));
		}
		SCR_AIMoveIndividuallyBehavior regroup = new DCO_MoveIndividuallyBehavior(util, null, pos, prio, ent: leader, radius: cohesion * 0.5);
		util.AddAction(regroup);
		e.m_Regroup = regroup;

		AICharacterMovementComponent move = AICharacterMovementComponent.Cast(util.GetAIAgent().GetMovementComponent());
		if (move)
			move.SetMovementTypeWanted(EMovementType.RUN);
	}

	protected vector AltPoint(vector leaderPos, vector myPos)
	{
		vector dir = leaderPos - myPos;
		dir[1] = 0;
		dir.Normalize();
		vector side = Vector(-dir[2], 0, dir[0]);
		if (Math.RandomInt(0, 2) == 0)
			side = -side;

		vector p = leaderPos + side * 15.0;
		p = DCO_Util.Surface(p);
		return p;
	}

	protected void LogStraggler(ChimeraCharacter c, SCR_AIUtilityComponent util, float dist, AIGroup group)
	{
		string behavior = "none";
		if (util.GetCurrentBehavior())
			behavior = util.GetCurrentBehavior().GetActionDebugInfo();

		string threat = "?";
		if (util.m_ThreatSystem)
			threat = typename.EnumToString(EAIThreatState, util.m_ThreatSystem.GetState());

		string combatMode = "?";
		SCR_AIGroup scrGroup = SCR_AIGroup.Cast(group);
		if (scrGroup && scrGroup.GetGroupUtilityComponent())
			combatMode = typename.EnumToString(EAIGroupCombatMode, scrGroup.GetGroupUtilityComponent().GetCombatModeActual());

		bool inCover = util.m_CombatMoveState && util.m_CombatMoveState.m_bInCover;

		DCO_Log.Write(DCO_ELogChannel.SQUAD, DCO_ELogLevel.INFO, "-", string.Format("%1 grp=%2 dist=%3 behavior=%4 threat=%5 combat=%6 inCover=%7 wp=%8",
			c, group, Math.Round(dist), behavior, threat, combatMode, inCover, group.GetCurrentWaypoint()));
	}
}
