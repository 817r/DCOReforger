modded class AICommander_BaseComponent
{
	protected vector m_vDCOCp;
	protected vector m_vDCOCpOfficer;
	protected float m_fDCOCpAt = -100000;
	protected float m_fDCOCpEvalAt = -100000;
	protected bool m_bDCOCpBack;

	void DCO_PhysCmdTick(float now)
	{
		if (!m_bDCOPhysCmd)
		{
			DCO_PhysCmdRelease();
			m_bDCOCmdDead = false;
			m_fDCOCmdDeadAt = -1;
			return;
		}
		if (m_DCOCmdGroup && m_DCOCmdGroup.GetOwner() && DCO_Util.IsAlive(m_DCOCmdLeader))
		{
			DCO_PhysCmdActive(now);
			return;
		}

		float delay = DCO_Ctx.TuneForCmd(this, "cmd.replace_delay_s", 180.0);
		if (!m_bDCOCmdDead)
		{
			m_bDCOCmdDead = true;
			string ev = "cmd_commander_missing";
			string msg = "%1 has no commander.";
			if (m_fDCOCmdDeadAt >= 0)
			{
				ev = "cmd_commander_killed";
				msg = "The commander of %1 was killed.";
				m_fDCOCmdDeadAt = now;
				if (m_vDCOCpOfficer != vector.Zero && DCO_Ctx.TuneForCmd(this, "cmd.cp_presence", 1.0) > 0)
					DCO_PhysCmdMorale(m_vDCOCpOfficer, 300.0, true);
			}
			if (!m_bDCOPhysCmdAuto)
				msg = msg + " Turn on Command Group on one of its squads to appoint a new one.";
			DCO_Perf.Count("cmd:" + ev);
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("%1 cmd=%2 auto=%3 replace_delay_s=%4 groups=%5", ev, m_sCommanderUID, DCO_Util.B01(m_bDCOPhysCmdAuto), Math.Round(delay), m_aOwnedGroup.Count()));
			DCO_PlayerComms.SendToGameMasters("DCO", string.Format(msg, m_sCommanderUID));
		}
		DCO_PhysCmdRelease();
		if (!m_bDCOPhysCmdAuto || (m_fDCOCmdDeadAt >= 0 && now - m_fDCOCmdDeadAt < delay))
			return;

		string src;
		vector hub = GetHubFor(GetOwner().GetOrigin(), src);
		DCO_GroupUtilityComponent best;
		float bestSq = float.MAX;
		foreach (DCO_GroupUtilityComponent g : m_aOwnedGroup)
		{
			if (!g || !g.GetOwner() || g.IsPlayerGroup() || g.IsMortar() || g.IsDedicatedTransport() || g.IsInTransport() || g.GetUnitCount() <= 0 || DCO_PreemptionUtility.IsHardProtected(g))
				continue;
			float sq = vector.DistanceSqXZ(g.GetOwner().GetOrigin(), hub);
			if (sq < bestSq)
			{
				bestSq = sq;
				best = g;
			}
		}
		if (best)
			DCO_PhysCmdSet(best, "auto");
	}

	protected void DCO_PhysCmdRelease()
	{
		DCO_PhysCmdEscortRelease("no_officer");
		DCO_GroupUtilityComponent old = m_DCOCmdGroup;
		m_DCOCmdGroup = null;
		m_DCOCmdLeader = null;
		if (!old)
			return;
		old.m_bDCOCommandGroup = false;
		if (old.GetOwner() && old.GetMyCommander() == this && old.GetUnitCount() > 0)
			RegisterGroup(old);
	}

	bool DCO_PhysCmdSet(DCO_GroupUtilityComponent g, string by)
	{
		if (!Replication.IsServer())
			return false;
		float now = DCO_Util.NowS();
		if (!g)
		{
			DCO_PhysCmdRelease();
			m_bDCOCmdDead = true;
			m_fDCOCmdDeadAt = now;
			DCO_Perf.Count("cmd:cmd_commander_removed");
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd_commander_removed cmd=%1 by=%2", m_sCommanderUID, by));
			return true;
		}
		AIGroup ag = AIGroup.Cast(g.GetOwner());
		IEntity leader;
		if (ag)
			leader = ag.GetLeaderEntity();
		if (g.GetMyCommander() != this || g.IsPlayerGroup() || !DCO_Util.IsAlive(leader))
		{
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.WARN, DCO_Log.IdCmd(this), string.Format("cmd_commander_appoint_failed cmd=%1 grp=%2 by=%3 why=not_own_squad_or_no_living_leader", m_sCommanderUID, DCO_Log.IdGroup(ag), by));
			return false;
		}
		if (g != m_DCOCmdGroup)
			DCO_PhysCmdRelease();
		ReleasePreemptedGroup(g, now);
		m_Ops.ConsolidateDrop(g);
		m_Patrol.ForgetGroup(g);
		m_Frontline.ForgetGroup(g);
		m_aOwnedGroup.RemoveItem(g);
		g.m_bDCOCommandGroup = true;
		m_DCOCmdGroup = g;
		m_DCOCmdLeader = leader;
		m_bDCOCmdDead = false;
		m_fDCOCmdDeadAt = 0;
		string src;
		vector hub = DCO_Util.Surface(GetHubFor(GetOwner().GetOrigin(), src));
		SCR_AIWaypoint wp = SpawnDefendWP(hub);
		if (wp)
			g.MoveTo(wp, now);
		m_vDCOCp = hub;
		m_vDCOCpOfficer = vector.Zero;
		m_fDCOCpAt = -100000;
		m_bDCOCpBack = false;
		DCO_Perf.Count("cmd:cmd_commander_appointed");
		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd_commander_appointed cmd=%1 grp=%2 leader=%3 units=%4 by=%5 hub=%6 hub_src=%7 dist_hub=%8", m_sCommanderUID, DCO_Log.IdGroup(ag), DCO_Log.IdUnit(leader), g.GetUnitCount(), by, DCO_Util.XZ(hub), src, Math.Round(vector.DistanceXZ(g.GetOwner().GetOrigin(), hub))));
		DCO_PlayerComms.SendToGameMasters("DCO", string.Format("%1 has a new commander.", m_sCommanderUID));
		return true;
	}

	protected void DCO_PhysCmdActive(float now)
	{
		vector at = m_DCOCmdLeader.GetOrigin();
		m_vDCOCpOfficer = at;
		if (DCO_Ctx.TuneForCmd(this, "cmd.cp_presence", 1.0) > 0)
			DCO_PhysCmdMorale(at, DCO_Ctx.TuneForCmd(this, "cmd.cp_aura_m", 200.0), false);

		string src;
		vector hub = DCO_Util.Surface(GetHubFor(GetOwner().GetOrigin(), src));
		if (m_vDCOCp == vector.Zero)
			m_vDCOCp = hub;
		DCO_PhysCmdEscort(now);
		float tdist;
		float tenemy;
		DCO_DefShortfall.ThreatNear(this, at, now, tdist, tenemy);
		bool contact = m_DCOCmdGroup.IsInContact();
		float danger = DCO_Ctx.TuneForCmd(this, "cmd.cp_danger_m", 250.0);
		if (danger > 0 && (tdist <= danger || contact))
		{
			if (m_bDCOCpBack && now - m_fDCOCpAt < 60.0)
				return;
			vector back = hub - at;
			back[1] = 0;
			float bl = back.Length();
			if (bl < 30.0)
				return;
			float step = DCO_Ctx.TuneForCmd(this, "cmd.cp_fallback_m", 400.0);
			vector to = hub;
			if (bl > step)
				to = DCO_Util.Surface(at + back * (step / bl));
			m_bDCOCpBack = true;
			DCO_PhysCmdGo(to, now, "withdraw", tdist, contact);
			return;
		}

		if (now - m_fDCOCpAt < DCO_Ctx.TuneForCmd(this, "cmd.cp_dwell_s", 300.0) || now - m_fDCOCpEvalAt < 60.0)
			return;
		m_fDCOCpEvalAt = now;
		vector want = hub;
		CMD_AICommanderObjectiveComponent mainObj = m_OpPlanner.Main();
		if (mainObj && mainObj.GetOwner() && DCO_Ctx.TuneForCmd(this, "cmd.cp_follow", 1.0) > 0)
		{
			vector line = mainObj.GetOwner().GetOrigin() - hub;
			line[1] = 0;
			float ll = line.Length();
			float standoff = DCO_Ctx.TuneForCmd(this, "cmd.cp_standoff_m", 500.0);
			if (ll > standoff + 50.0)
				want = PickCoveredStagingPoint(mainObj.GetOwner().GetOrigin(), line * (1.0 / ll), standoff, ll);
		}
		if (vector.DistanceXZ(want, m_vDCOCp) < DCO_Ctx.TuneForCmd(this, "cmd.cp_move_m", 150.0))
			return;
		m_bDCOCpBack = false;
		DCO_PhysCmdGo(want, now, "follow", tdist, contact);
	}

	protected void DCO_PhysCmdGo(vector to, float now, string why, float threatM, bool contact)
	{
		DCO_GroupUtilityComponent g = m_DCOCmdGroup;
		vector from = g.GetOwner().GetOrigin();
		g.CompleteAllWaypoints();
		bool routed = SpawnMoveRoute(g, from, to, now);
		SCR_AIWaypoint wp = SpawnDefendWP(to);
		if (wp)
			g.MoveTo(wp, now);
		vector old = m_vDCOCp;
		m_vDCOCp = to;
		m_fDCOCpAt = now;
		for (int ei = 0; ei < m_aDCOEscort.Count(); ei++)
		{
			if (m_aDCOEscort[ei] && m_aDCOEscort[ei].GetOwner())
				DCO_PhysCmdEscortGo(m_aDCOEscort[ei], to, ei, now);
		}
		DCO_Perf.Count("cmd:cp_" + why);
		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd_cp_move cmd=%1 why=%2 from=%3 to=%4 move_m=%5 threat_m=%6 contact=%7 routed=%8 escorts=%9", m_sCommanderUID, why, DCO_Util.XZ(old), DCO_Util.XZ(to), Math.Round(vector.DistanceXZ(from, to)), Math.Round(threatM), DCO_Util.B01(contact), DCO_Util.B01(routed), m_aDCOEscort.Count()));
		if (why == "withdraw")
			DCO_PlayerComms.SendToGameMasters("DCO", string.Format("The commander of %1 is falling back.", m_sCommanderUID));
	}

	protected void DCO_PhysCmdEscortGo(DCO_GroupUtilityComponent e, vector post, int idx, float now)
	{
		float ang = (idx * 120.0 + 60.0) * Math.DEG2RAD;
		vector to = DCO_Util.Surface(post + Vector(Math.Sin(ang), 0, Math.Cos(ang)) * 35.0);
		e.CompleteAllWaypoints();
		SpawnMoveRoute(e, e.GetOwner().GetOrigin(), to, now);
		SCR_AIWaypoint wp = SpawnDefendWP(to);
		if (wp)
			e.MoveTo(wp, now);
	}

	protected void DCO_PhysCmdEscortDrop(int i, string why)
	{
		DCO_GroupUtilityComponent e = m_aDCOEscort[i];
		m_aDCOEscort.Remove(i);
		string name = "-";
		if (e && e.GetOwner())
		{
			name = DCO_Log.IdGroup(AIGroup.Cast(e.GetOwner()));
			if (e.GetMyCommander() == this && e.GetUnitCount() > 0)
				RegisterGroup(e);
		}
		DCO_Perf.Count("cmd:escort_drop_" + why);
		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd_escort_drop cmd=%1 grp=%2 why=%3 left=%4", m_sCommanderUID, name, why, m_aDCOEscort.Count()));
	}

	protected void DCO_PhysCmdEscortRelease(string why)
	{
		for (int i = m_aDCOEscort.Count() - 1; i >= 0; i--)
			DCO_PhysCmdEscortDrop(i, why);
	}

	protected void DCO_PhysCmdEscort(float now)
	{
		int want = Math.Round(DCO_Ctx.TuneForCmd(this, "cmd.cp_escort", 1.0));
		for (int i = m_aDCOEscort.Count() - 1; i >= 0; i--)
		{
			DCO_GroupUtilityComponent e = m_aDCOEscort[i];
			if (!e || !e.GetOwner() || e.GetUnitCount() <= 0)
				DCO_PhysCmdEscortDrop(i, "gone");
			else if (m_aDCOEscort.Count() > want)
				DCO_PhysCmdEscortDrop(i, "setting");
		}
		if (m_aDCOEscort.Count() >= want)
			return;
		float minMen = DCO_Ctx.TuneForCmd(this, "tac.min_attack_men", 3.0);
		DCO_GroupUtilityComponent best;
		float bestScore = -float.MAX;
		float bestSkill;
		int usable;
		foreach (DCO_GroupUtilityComponent g : m_aOwnedGroup)
		{
			if (!g || !g.GetOwner() || g.IsPlayerGroup() || g.IsMortar() || g.IsDedicatedTransport() || g.IsInTransport() || g.GetUnitCount() < minMen || DCO_PreemptionUtility.IsHardProtected(g))
				continue;
			usable++;
			DCO_EGroupTask t = g.GetTask();
			if (t == DCO_EGroupTask.ATTACK || t == DCO_EGroupTask.FLANK || t == DCO_EGroupTask.SUPPORT_BY_FIRE)
				continue;
			float skill;
			int men;
			array<AIAgent> ags = {};
			AIGroup sg = AIGroup.Cast(g.GetOwner());
			if (sg)
				sg.GetAgents(ags);
			foreach (AIAgent sa : ags)
			{
				SCR_ChimeraAIAgent sca = SCR_ChimeraAIAgent.Cast(sa);
				if (!sca || !sca.m_UtilityComponent)
					continue;
				skill += DCO_AIConfigComponent.SkillOf(sca.m_UtilityComponent);
				men++;
			}
			if (men > 0)
				skill = skill / men;
			float score = skill * 100.0 + g.GetUnitCount() - vector.DistanceXZ(g.GetOwner().GetOrigin(), m_vDCOCp) * 0.0001;
			if (score > bestScore)
			{
				bestScore = score;
				bestSkill = skill;
				best = g;
			}
		}
		if (!best || usable < 2)
			return;
		bool wasReserve = best.m_bDCOReserve;
		ReleasePreemptedGroup(best, now);
		m_Ops.ConsolidateDrop(best);
		m_Patrol.ForgetGroup(best);
		m_Frontline.ForgetGroup(best);
		m_aOwnedGroup.RemoveItem(best);
		m_aDCOEscort.Insert(best);
		DCO_PhysCmdEscortGo(best, m_vDCOCp, m_aDCOEscort.Count() - 1, now);
		DCO_Perf.Count("cmd:escort_add");
		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd_escort_add cmd=%1 grp=%2 units=%3 reserve=%4 dist_post=%5 escorts=%6/%7 skill=%8", m_sCommanderUID, DCO_Log.IdGroup(AIGroup.Cast(best.GetOwner())), best.GetUnitCount(), DCO_Util.B01(wasReserve), Math.Round(vector.DistanceXZ(best.GetOwner().GetOrigin(), m_vDCOCp)), m_aDCOEscort.Count(), want, bestSkill.ToString(-1, 1)));
	}

	protected void DCO_PhysCmdMorale(vector at, float radius, bool shock)
	{
		float relief = 0.05 * DCO_Leadership.OfEntity(m_DCOCmdLeader);
		if (!shock && relief <= 0)
			return;
		int n;
		foreach (DCO_GroupUtilityComponent og : m_aOwnedGroup)
		{
			if (!og || !og.GetOwner() || vector.DistanceXZ(og.GetOwner().GetOrigin(), at) > radius)
				continue;
			AIGroup ag = AIGroup.Cast(og.GetOwner());
			if (!ag)
				continue;
			array<AIAgent> agents = {};
			ag.GetAgents(agents);
			foreach (AIAgent a : agents)
			{
				SCR_ChimeraAIAgent ca = SCR_ChimeraAIAgent.Cast(a);
				if (!ca || !ca.m_UtilityComponent || !ca.m_UtilityComponent.GetMoraleSystem())
					continue;
				if (shock)
					ca.m_UtilityComponent.GetMoraleSystem().AddStress(0.4, "officer_killed");
				else
					ca.m_UtilityComponent.GetMoraleSystem().AddRelief(relief, "officer_near");
				n++;
			}
		}
		if (shock)
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd_officer_shock cmd=%1 soldiers=%2 radius=%3", m_sCommanderUID, n, Math.Round(radius)));
	}
}
