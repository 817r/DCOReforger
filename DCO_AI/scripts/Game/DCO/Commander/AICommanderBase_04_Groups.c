modded class AICommander_BaseComponent
{
	int GetLogiPriority(DCO_ELogiJob kind)
	{
		switch (kind)
		{
			case DCO_ELogiJob.MEDEVAC:		return m_iLogiPrioMedevac;
			case DCO_ELogiJob.EXTRACT:		return m_iLogiPrioExtract;
			case DCO_ELogiJob.REINFORCE:	return m_iLogiPrioReinforce;
			case DCO_ELogiJob.DEPLOY:		return m_iLogiPrioDeploy;
			case DCO_ELogiJob.REDEPLOY:		return m_iLogiPrioRedeploy;
		}
		return m_iLogiPrioResupply;
	}

	IEntity m_DCOBase;
	bool m_bDCOBaseDone;

	vector GetHubFor(vector pos, out string source)
	{
		AICommander_ManagerComponent mgr = AICommander_ManagerComponent.GetInstance();
		float best = float.MAX;
		vector hub;
		foreach (DCO_LogisticsHubComponent h : DCO_LogisticsHubComponent.GetHubs())
		{
			if (!h)
				continue;
			vector hp = h.GetOwner().GetOrigin();
			FactionKey fk = h.GetFactionKey();
			if (fk != string.Empty && fk != m_sFactionKey)
				continue;
			if (fk == string.Empty && mgr && NearestCommander(mgr, hp) != this)
				continue;

			float d = vector.DistanceSq(pos, hp);
			if (d < best)
			{
				best = d;
				hub = hp;
			}
		}
		if (best < float.MAX)
		{
			source = "GM";
			return hub;
		}
		if (m_DCOBase)
		{
			source = "base";
			return m_DCOBase.GetOrigin();
		}

		if (mgr)
		{
			CMD_AICommanderObjectiveComponent pick, deepest;
			float pickFront = float.MAX;
			float deepestFront = -1;
			foreach (CMD_AICommanderObjectiveComponent own : mgr.m_aObjective)
			{
				if (!own || !own.IsCapturedBy(m_sFactionKey, m_sCommanderUID) || IsObjectiveContested(own))
					continue;

				float front = float.MAX;
				foreach (CMD_AICommanderObjectiveComponent other : mgr.m_aObjective)
				{
					if (other && !other.IsCapturedBy(m_sFactionKey, m_sCommanderUID))
						front = Math.Min(front, vector.Distance(own.GetOwner().GetOrigin(), other.GetOwner().GetOrigin()));
				}

				if (front >= m_fLogiHubRearDist && front < pickFront)
				{
					pickFront = front;
					pick = own;
				}
				if (front > deepestFront)
				{
					deepestFront = front;
					deepest = own;
				}
			}
			if (!pick)
				pick = deepest;
			if (pick)
			{
				source = "auto " + pick.GetLogName();
				return pick.GetOwner().GetOrigin();
			}
		}

		source = "commander";
		return GetOwner().GetOrigin();
	}

	protected static AICommander_BaseComponent NearestCommander(AICommander_ManagerComponent mgr, vector pos)
	{
		AICommander_BaseComponent best;
		float bestD = float.MAX;
		foreach (AICommander_BaseComponent c : mgr.m_aCommander)
		{
			if (!c)
				continue;
			float d = vector.DistanceSq(pos, c.GetOwner().GetOrigin());
			if (d < bestD)
			{
				bestD = d;
				best = c;
			}
		}
		return best;
	}

	void DetachFromObjective(DCO_GroupUtilityComponent grp)
	{
		CMD_AICommanderObjectiveComponent obj = grp.GetGroupObjective();
		DCO_EGroupTask task = grp.GetTask();
		if (obj)
		{
			if (task == DCO_EGroupTask.DEFEND)
			{
				array<ref DCO_SectorGarrison> sectors = obj.GetSectorGarrison(m_sFactionKey);
				if (sectors)
				{
					foreach (DCO_SectorGarrison sec : sectors)
					{
						if (sec && sec.m_Group == grp)
							sec.m_Group = null;
					}
				}
			}
			else if (TaskCountsSlot(task) && obj.GetCurrentAssignedGroupCount(m_sFactionKey) > 0)
			{
				obj.SetObjectiveGroup(m_sFactionKey, -1);
			}
		}
		grp.SetTask(DCO_EGroupTask.NONE, "AICommanderBase:1708");
		grp.SetGroupObjective(null);
	}

	float GetMoraleAttackThreshold()
	{
		return m_fMoraleAttackThreshold + Math.Lerp(-m_fMoraleThresholdSpread, m_fMoraleThresholdSpread, m_fResilience);
	}

	bool IsMoraleFitForAttack(DCO_GroupUtilityComponent grp)
	{
		return grp.GetGroupMorale() <= GetMoraleAttackThreshold();
	}

	int GetReinforcementStock()
	{
		if (!m_bStockInit)
		{
			m_bStockInit = true;
			m_iStockLeft = m_iReinforcementStock;
			DCO_GlobalAIComponent cfg = DCO_GlobalAIComponent.GetForFaction(m_sFactionKey);
			if (cfg && cfg.GetCommanderStockDefault() >= 0)
				m_iStockLeft = cfg.GetCommanderStockDefault();
		}
		return m_iStockLeft;
	}

	void SetReinforcementStock(int value)
	{
		m_bStockInit = true;
		m_iStockLeft = Math.Max(value, -1);
		m_iStockStart = m_iStockLeft;
	}

	bool ConsumeStock(int soldiers)
	{
		int stock = GetReinforcementStock();
		if (m_iStockStart == -2)
			m_iStockStart = stock;
		if (stock < 0)
			return true;
		if (stock < soldiers)
			return false;
		m_iStockLeft = stock - soldiers;
		return true;
	}

	void RefundStock(int soldiers)
	{
		int stock = GetReinforcementStock();
		if (stock >= 0)
			m_iStockLeft = stock + soldiers;
	}

	int GetStockStart()
	{
		if (m_iStockStart == -2)
			return GetReinforcementStock();
		return m_iStockStart;
	}

	int GetPointsStock()
	{
		return m_iPointsStock;
	}

	void SetPointsStock(int value)
	{
		m_iPointsStock = Math.Max(value, -1);
		m_iPointsStart = m_iPointsStock;
	}

	int GetPointsStart()
	{
		if (m_iPointsStart == -2)
			return m_iPointsStock;
		return m_iPointsStart;
	}

	bool ConsumePoints(int points)
	{
		if (m_iPointsStart == -2)
			m_iPointsStart = m_iPointsStock;
		if (m_iPointsStock < 0)
			return true;
		if (m_iPointsStock < points)
			return false;
		m_iPointsStock -= points;
		return true;
	}

	void RefundPoints(int points)
	{
		if (m_iPointsStock >= 0)
			m_iPointsStock += points;
	}

	int GetAllGroups(notnull out array<DCO_GroupUtilityComponent> outGroups)
	{
		outGroups.Clear();
		foreach (DCO_GroupUtilityComponent g : m_aOwnedGroup)
		{
			if (g)
				outGroups.Insert(g);
		}

		if (artySupport)
		{
			array<DCO_GroupUtilityComponent> arty = {};
			artySupport.GetRegisteredUnits(arty);
			foreach (DCO_GroupUtilityComponent a : arty)
			{
				if (!outGroups.Contains(a))
					outGroups.Insert(a);
			}
		}
		return outGroups.Count();
	}

	int GetTotalManpower()
	{
		int total = 0;
		foreach (DCO_GroupUtilityComponent grp : m_aOwnedGroup)
		{
			if (!grp)
				continue;
			total += grp.GetUnitCount();
		}
		if (m_PlayerTasking)
			total += m_PlayerTasking.GetCountedManpower();
		return total;
	}

	int GetReserveManpower()
	{
		int reserve = 0;
		foreach (DCO_GroupUtilityComponent grp : m_aOwnedGroup)
		{
			if (!grp)
				continue;

			if (grp.GetTask() == DCO_EGroupTask.NONE || grp.GetTask() == DCO_EGroupTask.PATROL)
				reserve += grp.GetUnitCount();
		}
		return reserve;
	}

	int DCO_DefenderMen()
	{
		if (DCO_Ctx.TuneForCmd(this, "tac.reserve_counts_defenders", 1.0) <= 0)
			return 0;
		int men;
		foreach (DCO_GroupUtilityComponent g : m_aOwnedGroup)
		{
			if (!g || g.IsPlayerGroup() || g.IsMortar() || g.IsDedicatedTransport())
				continue;
			DCO_EGroupTask t = g.GetTask();
			if (t == DCO_EGroupTask.DEFEND || t == DCO_EGroupTask.GARRISON)
				men += g.GetUnitCount();
		}
		return men;
	}

	float GetReserveFloor()
	{
		if (m_bAllIn)
			return 0;
		float floor;
		foreach (DCO_GroupUtilityComponent g : m_aDCOReserve)
		{
			if (g)
				floor += g.GetUnitCount();
		}
		return floor;
	}

	protected bool DCO_ReserveCandidate(DCO_GroupUtilityComponent g, float minMen)
	{
		if (!g || !g.GetOwner() || g.m_bDCOReserve || g.m_bDCOCommandGroup || g.IsPlayerGroup() || g.IsMortar() || g.IsDedicatedTransport())
			return false;
		return g.GetUnitCount() >= minMen;
	}

	void DCO_ReserveTick(float now)
	{
		if (!m_bDCOReserveMigrated)
		{
			m_bDCOReserveMigrated = true;
			if (m_fReservePercent != 20 && m_iReserveSquads == 2)
			{
				m_iReserveSquads = Math.Clamp(Math.Round(m_fReservePercent / 10.0), 0, 10);
				DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("reserve_policy_migrated cmd=%1 percent=%2 squads=%3", m_sCommanderUID, m_fReservePercent, m_iReserveSquads));
			}
		}
		int want = m_iReserveSquads;
		if (m_bAllIn)
			want = 0;
		want = Math.Max(want - m_aDCOEscort.Count(), 0);
		float minMen = DCO_Ctx.TuneForCmd(this, "tac.min_attack_men", 3.0);
		for (int i = m_aDCOReserve.Count() - 1; i >= 0; i--)
		{
			DCO_GroupUtilityComponent r = m_aDCOReserve[i];
			bool gone = !r || !r.GetOwner() || r.GetUnitCount() <= 0 || !m_aOwnedGroup.Contains(r);
			if (!gone && m_aDCOReserve.Count() <= want)
				continue;
			string dropWhy = "over_policy";
			if (gone)
				dropWhy = "gone";
			string dropName = "-";
			if (r)
			{
				r.m_bDCOReserve = false;
				if (r.GetOwner())
					dropName = DCO_Log.IdGroup(AIGroup.Cast(r.GetOwner()));
			}
			m_aDCOReserve.Remove(i);
			DCO_Perf.Count("reserve:drop_" + dropWhy);
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd_reserve_drop cmd=%1 grp=%2 why=%3 reserve=%4/%5", m_sCommanderUID, dropName, dropWhy, m_aDCOReserve.Count(), want));
		}
		vector home = GetOwner().GetOrigin();
		while (m_aDCOReserve.Count() < want)
		{
			DCO_GroupUtilityComponent best;
			float bestD = float.MAX;
			foreach (DCO_GroupUtilityComponent g : m_aOwnedGroup)
			{
				if (!DCO_ReserveCandidate(g, minMen) || !DCO_GroupJobs.Allows(g, DCO_EGroupJob.RESERVE))
					continue;
				DCO_EGroupTask t = g.GetTask();
				if (t == DCO_EGroupTask.ATTACK || t == DCO_EGroupTask.FLANK || t == DCO_EGroupTask.SUPPORT_BY_FIRE)
					continue;
				float d = vector.DistanceXZ(g.GetOwner().GetOrigin(), home);
				if (d < bestD)
				{
					bestD = d;
					best = g;
				}
			}
			if (!best)
				break;
			best.m_bDCOReserve = true;
			m_aDCOReserve.Insert(best);
			DCO_Perf.Count("reserve:add");
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd_reserve_add cmd=%1 grp=%2 units=%3 task=%4 dist_home=%5 reserve=%6/%7", m_sCommanderUID, DCO_Log.IdGroup(AIGroup.Cast(best.GetOwner())), best.GetUnitCount(), typename.EnumToString(DCO_EGroupTask, best.GetTask()), Math.Round(bestD), m_aDCOReserve.Count(), want));
		}
		int others;
		foreach (DCO_GroupUtilityComponent og : m_aOwnedGroup)
		{
			if (DCO_ReserveCandidate(og, minMen))
				others++;
		}
		m_bDCOReserveOnly = others == 0 && !m_aDCOReserve.IsEmpty();
	}

	bool DCO_PlanGuard(DCO_GroupUtilityComponent g, string path, CMD_AICommanderObjectiveComponent forObj = null)
	{
		if (!g || !m_Tactics || !DCO_TacticsCompat.OwnsGroup(m_Tactics, g))
			return false;
		CMD_AICommanderObjectiveComponent planObj = g.GetGroupObjective();
		if (forObj && planObj == forObj)
			return false;
		DCO_Perf.Count("plan_guard:" + path);
		if (DCO_Log.On(DCO_ELogChannel.CMD, DCO_ELogLevel.DEBUG))
		{
			string objName = "-";
			if (planObj)
				objName = planObj.GetLogName();
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.DEBUG, DCO_Log.IdCmd(this), "plan_guard_skip grp=" + g.GetOwner().GetName() + " path=" + path + " plan_obj=" + objName + " task=" + typename.EnumToString(DCO_EGroupTask, g.GetTask()));
		}
		return true;
	}

	bool DCO_MedicTeamBlocked(DCO_GroupUtilityComponent g, int task, string path)
	{
		if (!g || !g.IsMedicTeam())
			return false;
		if (task != DCO_EGroupTask.RECON && task != DCO_EGroupTask.ATTACK && task != DCO_EGroupTask.FLANK && task != DCO_EGroupTask.SUPPORT_BY_FIRE
			&& task != DCO_EGroupTask.PATROL && task != DCO_EGroupTask.DEFEND && task != DCO_EGroupTask.GARRISON && task != DCO_EGroupTask.REINFORCE)
			return false;
		DCO_Perf.Count("idle_pick:skip_medic");
		float nowS = DCO_Util.NowS();
		if (m_mDCOMedicLogAt.Get(g) > nowS)
			return true;
		m_mDCOMedicLogAt.Set(g, nowS + 60.0);
		if (DCO_Log.On(DCO_ELogChannel.CMD, DCO_ELogLevel.DEBUG))
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.DEBUG, DCO_Log.IdCmd(this), "idle_pick_skip grp=" + g.GetOwner().GetName() + " reason=medic_team task=" + typename.EnumToString(DCO_EGroupTask, task) + " path=" + path);
		return true;
	}

	bool DCO_ReserveBlocksAttack(DCO_GroupUtilityComponent g, string path)
	{
		if (!g || !g.m_bDCOReserve || m_bAllIn || m_bDCOReserveOnly)
			return false;
		DCO_Perf.Count("reserve:guard_" + path);
		if (g.GetOwner() && DCO_GroupJobs.LogDue(DCO_Log.IdGroup(SCR_AIGroup.Cast(g.GetOwner())) + "|rsv_guard|" + path, 60.0))
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("reserve_guard cmd=%1 grp=%2 path=%3 task=%4 -- reserve squad kept out of an attack order", m_sCommanderUID, DCO_Log.IdGroup(SCR_AIGroup.Cast(g.GetOwner())), path, typename.EnumToString(DCO_EGroupTask, g.GetTask())));
		return true;
	}

	void DCO_MarkLeftovers()
	{
		int n;
		foreach (DCO_GroupUtilityComponent g : m_aOwnedGroup)
		{
			if (!g)
				continue;
			DCO_EGroupTask t = g.GetTask();
			bool left = !g.m_bDCOReserve && !g.GetGroupObjective() && (t == DCO_EGroupTask.NONE || t == DCO_EGroupTask.PATROL);
			if (left && m_Tactics && DCO_TacticsCompat.OwnsGroup(m_Tactics, g))
				left = false;
			g.m_bDCODefOk = left;
			if (left)
				n++;
		}
		if (n > 0)
			DCO_Perf.CountN("reserve:leftover", n);
	}

	bool DCO_CanDefend(DCO_GroupUtilityComponent g)
	{
		if (!g || m_bAllIn || m_eCommanderMode == CMD_ECommanderMode.DEFENSIVE || g.m_bDCOReserve || g.m_bDCODefOk)
			return true;
		DCO_EGroupTask t = g.GetTask();
		if (t == DCO_EGroupTask.DEFEND || t == DCO_EGroupTask.GARRISON || t == DCO_EGroupTask.REINFORCE)
			return true;
		DCO_Perf.Count("def_pick:skip_attack_first");
		if (g.GetOwner() && DCO_GroupJobs.LogDue(DCO_Log.IdGroup(SCR_AIGroup.Cast(g.GetOwner())) + "|atk_first", 120.0))
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("def_pick_skip cmd=%1 grp=%2 why=attack_first task=%3 -- not a reserve squad and not left over by the last attack pass", m_sCommanderUID, DCO_Log.IdGroup(SCR_AIGroup.Cast(g.GetOwner())), typename.EnumToString(DCO_EGroupTask, t)));
		return false;
	}

	protected bool DCO_ReserveWaived(DCO_GroupUtilityComponent grp, float reserveAfter)
	{
		if (m_eCommanderMode == CMD_ECommanderMode.DEFENSIVE || DCO_Ctx.TuneForCmd(this, "tac.reserve_waive", 1.0) <= 0 || !m_bDCOReserveOnly)
			return false;
		DCO_Perf.Count("commit:reserve_floor_waived");
		if (DCO_GroupJobs.LogDue(DCO_Log.IdGroup(SCR_AIGroup.Cast(grp.GetOwner())) + "|rsv_waive", 60.0))
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("reserve_waived cmd=%1 grp=%2 units=%3 reserve_squads=%4 why=no_other_squad", m_sCommanderUID, DCO_Log.IdGroup(SCR_AIGroup.Cast(grp.GetOwner())), grp.GetUnitCount(), m_aDCOReserve.Count()));
		return true;
	}

	bool CanCommitGroup(DCO_GroupUtilityComponent grp, bool attack = false)
	{
		if (grp && grp.IsSimOff())
		{
			DCO_Perf.Count("commit_skip:sim_off");
			return false;
		}
		if (DCO_PlanGuard(grp, "commit"))
			return false;

		if (DCO_MedicTeamBlocked(grp, DCO_EGroupTask.ATTACK, "commit"))
			return false;

		if (m_bAllIn || m_iReserveSquads <= 0)
			return grp != null;

		if (!grp)
			return false;

		if (!attack || !grp.m_bDCOReserve)
			return true;

		DCO_Perf.Count("commit_skip:reserve_squad");
		return DCO_ReserveWaived(grp, 0);
	}

	bool RegisterGroup(DCO_GroupUtilityComponent grp)
	{
		if (!grp)
			return false;

		if (grp.IsMortar())
		{
			if (!artySupport)
				return false;
			artySupport.RegisterArtilleryGroup(grp);
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("group_owned_skip cmd=%1 grp=%2 reason=mortar_to_artillery -- mortar crew is held by artillery support, not in the owned group list", m_sCommanderUID, grp.GetOwner().GetName()));
			return true;
		}

		if (!m_aOwnedGroup.Contains(grp))
			m_aOwnedGroup.Insert(grp);

		return true;
	}

	bool RegisterVehicle(IEntity grp)
	{
		if (!m_aVehicle.Contains(grp))
			m_aVehicle.Insert(grp);

		return true;
	}

	bool IsGroupHere(DCO_GroupUtilityComponent grp)
	{
		return m_aOwnedGroup.Contains(grp);
	}

	bool UnregisterGroup(DCO_GroupUtilityComponent grp)
	{
		if (m_aOwnedGroup.Contains(grp))
		{
			m_aOwnedGroup.RemoveItem(grp);
			DCO_WakeThink("squad_lost");
		}

		if (m_mLastPreemptTime.Contains(grp))
			m_mLastPreemptTime.Remove(grp);

		m_Patrol.ForgetGroup(grp);

		return true;
	}

	bool AssignGroup(DCO_GroupUtilityComponent grp)
	{
		if (!Replication.IsServer() || !grp)
			return false;

		grp.EnsureDormantInit();

		if (grp.IsPlayerGroup())
		{
			DCO_Perf.Count("cmd:skip_player_led");
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("group_skip cmd=%1 grp=%2 reason=player_led", m_sCommanderUID, grp.GetOwner().GetName()));
			return false;
		}

		if (grp.GetFactionKey().IsEmpty() || grp.GetFactionKey() != m_sFactionKey)
			return false;

		AICommander_BaseComponent current = grp.GetMyCommander();
		if (current == this)
			return true;

		if (current)
			current.ReleaseGroup(grp);

		grp.ActivateForCommander(this);
		RegisterGroup(grp);

		DCO_TransportTeamComponent selfTeam = DCO_TransportTeamComponent.Cast(grp.GetOwner().FindComponent(DCO_TransportTeamComponent));
		if (selfTeam && grp.IsDedicatedTransport())
			RegisterTransportTeam(selfTeam);

		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd=%1 AssignGroup: %2", m_sCommanderUID, grp.GetOwner().GetName()));
		return true;
	}

	void ReleaseGroup(DCO_GroupUtilityComponent grp, bool gone = false)
	{
		if (!Replication.IsServer() || !grp)
			return;

		if (!GetGame() || !GetGame().GetWorld())
			return;

		float worldTime = DCO_Util.NowS();
		DCO_EGroupTask task = grp.GetTask();
		CMD_AICommanderObjectiveComponent obj = grp.GetGroupObjective();

		if (obj)
		{
			if (task == DCO_EGroupTask.DEFEND)
			{
				array<ref DCO_SectorGarrison> sectors = obj.GetSectorGarrison(m_sFactionKey);
				if (sectors)
				{
					foreach (DCO_SectorGarrison sec : sectors)
					{
						if (sec && sec.m_Group == grp)
							sec.m_Group = null;
					}
				}
			}
			else if (TaskCountsSlot(task))
			{
				if (obj.GetCurrentAssignedGroupCount(m_sFactionKey) > 0)
					obj.SetObjectiveGroup(m_sFactionKey, -1);
			}
		}

		UnregisterGroup(grp);

		if (artySupport)
			artySupport.UnregisterArtilleryGroup(grp);

		m_Patrol.ForgetGroup(grp);
		m_Frontline.ForgetGroup(grp);

				foreach (DCO_TransportTeamComponent team : m_aTransportTeams)
		{
			if (team && team.HasPassenger(grp))
				team.OnPassengerReleased(grp, worldTime);
		}
		m_Logistics.OnGroupReleased(grp);

		DCO_TransportTeamComponent selfTeam = DCO_TransportTeamComponent.Cast(grp.GetOwner().FindComponent(DCO_TransportTeamComponent));
		if (selfTeam)
		{
			if (!gone)
				selfTeam.ReleaseFromCommander(worldTime);
			m_aTransportTeams.RemoveItem(selfTeam);
		}

		foreach (IEntity veh : m_aVehicle)
		{
			if (!veh)
				continue;

			DCO_TransportMissionComponent mission = DCO_TransportMissionComponent.Cast(veh.FindComponent(DCO_TransportMissionComponent));
			if (mission && mission.GetPassengerGroup() == grp && mission.IsActiveVehicle())
				mission.AbortMission(worldTime);
		}

		if (gone)
		{
			string lostObj = "-";
			if (obj)
				lostObj = obj.GetLogName();
			int lostMen = grp.DCO_GetPeakStrength();
			if (obj && m_Ops && lostMen > 0 && grp.GetUnitCount() <= 0 && !obj.IsCapturedBy(m_sFactionKey) && task != DCO_EGroupTask.NONE && task != DCO_EGroupTask.DEFEND && task != DCO_EGroupTask.GARRISON)
			{
				DCO_ObjectiveIntel lossIntel = m_Ops.GetIntel(obj);
				float estBefore = lossIntel.m_fDefenders;
				if (lossIntel.m_fDefenders < lostMen)
					lossIntel.m_fDefenders = lostMen;
				lossIntel.m_fConfidence = Math.Max(lossIntel.m_fConfidence, 0.5);
				lossIntel.m_bEverSeen = true;
				lossIntel.m_fUpdated = worldTime;
				DCO_Perf.Count("intel:loss");
				DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("intel_loss cmd=%1 obj=%2 grp=%3 men=%4 est_before=%5 est=%6 conf=%7", m_sCommanderUID, lostObj, DCO_Log.IdGroup(AIGroup.Cast(grp.GetOwner())), lostMen, estBefore.ToString(-1, 1), lossIntel.m_fDefenders.ToString(-1, 1), lossIntel.m_fConfidence.ToString(-1, 2)));
			}
			DCO_Perf.Count("cmd:squad_lost");
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("squad_lost cmd=%1 grp=%2 task=%3 obj=%4 why=deleted owned_left=%5", m_sCommanderUID, DCO_Log.IdGroup(AIGroup.Cast(grp.GetOwner())),typename.EnumToString(DCO_EGroupTask, task), lostObj, m_aOwnedGroup.Count()));
			return;
		}

		grp.ReleaseFromCommander();

		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd=%1 ReleaseGroup: %2", m_sCommanderUID, grp.GetOwner().GetName()));
	}

	protected string m_sDCORosterSig;

	void DCO_RosterTick()
	{
		int pruned;
		int men;
		string list;
		for (int i = m_aOwnedGroup.Count() - 1; i >= 0; i--)
		{
			DCO_GroupUtilityComponent g = m_aOwnedGroup[i];
			if (!g || !g.GetOwner())
			{
				m_aOwnedGroup.Remove(i);
				pruned++;
				continue;
			}
			int n = g.GetUnitCount();
			men += n;
			if (list.Length() < 700)
				list = DCO_Log.IdGroup(AIGroup.Cast(g.GetOwner())) + "(" + n.ToString() + ") " + list;
		}
		if (pruned > 0)
		{
			DCO_Perf.Count("cmd:owned_pruned");
			DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.WARN, DCO_Log.IdCmd(this), string.Format("owned_pruned cmd=%1 removed=%2 left=%3 (empty entries: squads deleted without a squad_lost report)", m_sCommanderUID, pruned, m_aOwnedGroup.Count()));
		}
		if (list == m_sDCORosterSig)
			return;
		m_sDCORosterSig = list;
		DCO_Perf.Count("cmd:roster");
		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd_roster cmd=%1 squads=%2 men=%3 list=%4", m_sCommanderUID, m_aOwnedGroup.Count(), men, list));
	}

	bool AssignVehicle(IEntity veh)
	{
		if (!Replication.IsServer() || !veh)
			return false;

		DCO_TransportMissionComponent mission = DCO_TransportMissionComponent.Cast(veh.FindComponent(DCO_TransportMissionComponent));
		if (!mission)
			return false;

		FactionKey vehFk = DCO_Util.FactionKeyOf(veh, true);

		if (vehFk != m_sFactionKey)
			return false;

		AICommander_BaseComponent current = mission.GetCommanderOwner();
		if (current == this)
			return true;

		if (current)
			current.ReleaseVehicle(veh);

		RegisterVehicle(veh);
		mission.ActivateForCommander(this);

		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd=%1 AssignVehicle: %2", m_sCommanderUID, veh.GetName()));
		return true;
	}

	void ReleaseVehicle(IEntity veh)
	{
		if (!Replication.IsServer() || !veh)
			return;

		if (!GetGame() || !GetGame().GetWorld())
			return;

		if (m_aVehicle.Contains(veh))
			m_aVehicle.RemoveItem(veh);

		DCO_TransportMissionComponent mission = DCO_TransportMissionComponent.Cast(veh.FindComponent(DCO_TransportMissionComponent));
		if (mission)
			mission.ReleaseFromCommander(DCO_Util.NowS());

		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("cmd=%1 ReleaseVehicle: %2", m_sCommanderUID, veh.GetName()));
	}

	protected void ReleaseEverything()
	{
		array<DCO_GroupUtilityComponent> groups = {};
		foreach (DCO_GroupUtilityComponent g : m_aOwnedGroup)
		{
			if (g)
				groups.Insert(g);
		}

		if (artySupport)
		{
			array<DCO_GroupUtilityComponent> artyUnits = {};
			artySupport.GetRegisteredUnits(artyUnits);
			foreach (DCO_GroupUtilityComponent a : artyUnits)
			{
				if (!groups.Contains(a))
					groups.Insert(a);
			}
		}

		foreach (DCO_GroupUtilityComponent grp : groups)
		{
			if (grp && grp.GetMyCommander() == this)
				ReleaseGroup(grp);
		}

		float worldTime = DCO_Util.NowS();
		foreach (DCO_TransportTeamComponent team : m_aTransportTeams)
		{
			if (team)
				team.ReleaseFromCommander(worldTime);
		}
		m_aTransportTeams.Clear();

		array<IEntity> vehicles = {};
		foreach (IEntity v : m_aVehicle)
		{
			if (v)
				vehicles.Insert(v);
		}

		foreach (IEntity veh : vehicles)
			ReleaseVehicle(veh);
	}

	bool RenameCommanderFromGM(string newUID)
	{
		AICommander_ManagerComponent mgr = AICommander_ManagerComponent.GetInstance();
		if (!mgr || !mgr.RenameCommander(this, newUID))
			return false;

		foreach (DCO_GroupUtilityComponent grp : m_aOwnedGroup)
		{
			if (grp)
				grp.SetDedicatedCommanderUID(newUID);
		}

		if (artySupport)
		{
			array<DCO_GroupUtilityComponent> artyUnits = {};
			artySupport.GetRegisteredUnits(artyUnits);
			foreach (DCO_GroupUtilityComponent arty : artyUnits)
			{
				if (arty)
					arty.SetDedicatedCommanderUID(newUID);
			}
		}

		return true;
	}

	void PromoteToArtillery(DCO_GroupUtilityComponent grp)
	{
		if (!grp || !artySupport)
			return;

		m_aOwnedGroup.RemoveItem(grp);
		grp.CompleteAllWaypoints();
		grp.SetTask(DCO_EGroupTask.NONE, "AICommanderBase:2529");
		artySupport.RegisterArtilleryGroup(grp);
		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("arty_unit_registered grp=%1 cmd=%2", grp.GetOwner(), m_sCommanderUID));
		DCO_Perf.Count("arty_register");
		DCO_Log.Write(DCO_ELogChannel.ARTY, DCO_ELogLevel.INFO, "-", string.Format("arty_register grp=%1 cmd=%2 tubes=%3 range=%4 units=%5", grp.GetOwner().GetName(), m_sCommanderUID, DCO_MortarTubes(grp), artySupport.DCO_RangeText(), artySupport.DCO_UnitCount()));
	}

	bool DCO_IsArtyRegistered(DCO_GroupUtilityComponent grp)
	{
		return artySupport && artySupport.DCO_HasUnit(grp);
	}

	protected int DCO_MortarTubes(DCO_GroupUtilityComponent grp)
	{
		SCR_AIGroupUtilityComponent gu = grp.GetGroupUtilityComponent();
		if (!gu || !gu.m_VehicleMgr)
			return 0;
		array<ref SCR_AIGroupVehicle> vehicles = {};
		gu.m_VehicleMgr.GetAllVehicles(vehicles);
		int n = 0;
		foreach (SCR_AIGroupVehicle v : vehicles)
		{
			if (v && v.GetVehicleUsageComponent() && v.GetVehicleUsageComponent().GetVehicleType() == EAIVehicleType.STATIC_ARTILLERY)
				n++;
		}
		return n;
	}

	void DemoteFromArtillery(DCO_GroupUtilityComponent grp, string reason)
	{
		if (!grp)
			return;

		if (artySupport)
			artySupport.UnregisterArtilleryGroup(grp);
		grp.CompleteAllWaypoints();
		grp.SetTask(DCO_EGroupTask.NONE, "AICommanderBase:2565");
		RegisterGroup(grp);
		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("arty_unit_demoted grp=%1 cmd=%2 reason=%3", grp.GetOwner(), m_sCommanderUID, reason));
	}

	void SetCommanderFactionKey(FactionKey fk)
	{
		if (!Replication.IsServer() || fk == m_sFactionKey)
			return;

		ReleaseEverything();
		m_sFactionKey = fk;

		AICommander_ManagerComponent mgr = AICommander_ManagerComponent.GetInstance();
		if (mgr)
			mgr.OnCommanderFactionChanged(this);
	}

	void SetCommanderUID(string uid)
	{
		if (!Replication.IsServer())
			return;

		m_sCommanderUID = uid;
		Replication.BumpMe();
	}

	void SwitchToDefensive(float worldTime)
	{
		m_eCommanderMode            = CMD_ECommanderMode.DEFENSIVE;
		m_fDefensiveTriggerCooldown = worldTime;
	}

	void SwitchToOffensive()
	{
		m_eCommanderMode = CMD_ECommanderMode.OFFENSIVE;
	}

	void SwitchToBalanced()
	{
		m_eCommanderMode = CMD_ECommanderMode.BALANCED;
	}

	void ForceDefensiveMode(float worldTime)   { SwitchToDefensive(worldTime); }

	void ForceOffensiveMode()                  { SwitchToOffensive(); }

	protected bool IsGroupBusy(DCO_GroupUtilityComponent grp)
	{
		if (grp.IsInTransport() || grp.GetSupportPlayerGroup() >= 0 || grp.DCO_IsHeld())
			return true;

		DCO_EGroupTask t = grp.GetTask();
		if (grp.GetGroupObjective() && t != DCO_EGroupTask.NONE && t != DCO_EGroupTask.PATROL)
			return true;

		return m_Frontline.IsReconGroup(grp);
	}

	int DCO_GroupsOnObj(CMD_AICommanderObjectiveComponent obj)
	{
		int n;
		foreach (DCO_GroupUtilityComponent g : m_aOwnedGroup)
		{
			if (!g || g.GetGroupObjective() != obj)
				continue;
			DCO_EGroupTask t = g.GetTask();
			if (t == DCO_EGroupTask.ATTACK || t == DCO_EGroupTask.FLANK || t == DCO_EGroupTask.SUPPORT_BY_FIRE)
				n++;
		}
		return n;
	}

	static int DefaultCapabilitiesForTask(DCO_EGroupTask task)
	{
		switch (task)
		{
			case DCO_EGroupTask.RECON:           return DCO_EAIGroupCapabilities.COVERT | DCO_EAIGroupCapabilities.LONG_RANGE;
			case DCO_EGroupTask.ATTACK:          return DCO_EAIGroupCapabilities.CLOSE_RANGE | DCO_EAIGroupCapabilities.LEADING;
			case DCO_EGroupTask.FLANK:           return DCO_EAIGroupCapabilities.CLOSE_RANGE | DCO_EAIGroupCapabilities.COVERT;
			case DCO_EGroupTask.SUPPORT_BY_FIRE: return DCO_EAIGroupCapabilities.SUPPRESSING | DCO_EAIGroupCapabilities.LONG_RANGE;
			case DCO_EGroupTask.REINFORCE:       return DCO_EAIGroupCapabilities.SUPPRESSING | DCO_EAIGroupCapabilities.MEDIUM_RANGE;
			case DCO_EGroupTask.DEFEND:          return DCO_EAIGroupCapabilities.SUPPRESSING | DCO_EAIGroupCapabilities.MEDIUM_RANGE;
		}
		return 0;
	}

	static int CountCapabilityMatches(DCO_GroupUtilityComponent grp, int wanted)
	{
		if (wanted == 0)
			return 0;

		DCO_GroupConfigComponent cfg = DCO_GroupConfigComponent.Cast(grp.GetOwner().FindComponent(DCO_GroupConfigComponent));
		if (!cfg)
			return 0;

		int caps = cfg.GetCapabilities();
		if (caps == 0)
			caps = grp.DCO_ProfileCaps();
		int matched = caps & wanted;
		int count = 0;
		while (matched)
		{
			count += matched & 1;
			matched = matched >> 1;
		}
		return count;
	}

	string DCO_ReconExclude(DCO_GroupUtilityComponent grp)
	{
		if (!grp || !grp.GetOwner())
			return "invalid";
		if (grp.IsDedicatedTransport())
			return "transport";
		if (grp.IsBreakingContact())
			return "breaking_contact";
		if (m_Logistics && m_Logistics.HasJobFor(grp))
			return "logistics";
		if (grp.IsMortar())
			return "mortar";
		if (grp.IsMedicTeam())
			return "medic";
		IEntity veh = grp.GetGroupVehicle();
		if (veh && !DCO_VehicleCombat.HasTurret(veh))
			return "unarmed_vehicle";
		int heavy = grp.DCO_HeavyTeam();
		if (heavy > 0 && !DCO_GroupJobs.Dedicated(grp, DCO_EGroupJob.RECON, 7))
		{
			if (heavy == 1)
				return "mg_team";
			return "at_team";
		}
		return "";
	}

	string DCO_ReconKind(DCO_GroupUtilityComponent grp)
	{
		if (!grp)
			return "none";
		if (CountCapabilityMatches(grp, DCO_EAIGroupCapabilities.COVERT | DCO_EAIGroupCapabilities.LONG_RANGE) > 0)
			return "recon_cap";
		IEntity veh = grp.GetGroupVehicle();
		if (veh)
		{
			if (DCO_VehicleCombat.HasTurret(veh) && !grp.IsArmor())
				return "armed_vehicle";
			return "vehicle";
		}
		int n = grp.GetUnitCount();
		if (n >= m_iLightInfMin && n <= m_iLightInfMax)
			return "light_inf";
		return "squad";
	}

	void DCO_ReconSkip(DCO_GroupUtilityComponent grp, string reason)
	{
		DCO_Perf.Count("recon_skip:" + reason);
		float now = DCO_Util.NowS();
		float at;
		if (m_mDCOReconSkipAt.Find(grp, at) && now - at < 60.0)
			return;
		m_mDCOReconSkipAt.Set(grp, now);
		DCO_Log.Write(DCO_ELogChannel.CMD, DCO_ELogLevel.INFO, DCO_Log.IdCmd(this), string.Format("recon_skip cmd=%1 grp=%2 reason=%3", m_sCommanderUID, grp.GetOwner().GetName(), reason));
	}

	int DCO_ThreatReconCount()
	{
		int n = 0;
		foreach (DCO_GroupUtilityComponent g : m_aOwnedGroup)
		{
			if (!g || g.GetTask() != DCO_EGroupTask.RECON || g.GetGroupObjective())
				continue;
			if (m_Frontline && m_Frontline.IsReconGroup(g))
				continue;
			n++;
		}
		return n;
	}

	bool DCO_NearEnemyObjective(vector pos, float radius)
	{
		foreach (CMD_AICommanderObjectiveComponent o : GetObjectiveList())
		{
			if (!o || !o.GetOwner())
				continue;
			FactionKey owner = o.GetOwnerFaction();
			if (owner.IsEmpty() || owner == m_sFactionKey)
				continue;
			if (vector.DistanceXZ(o.GetOwner().GetOrigin(), pos) <= radius + o.GetRadius())
				return true;
		}
		return false;
	}

	void RegisterTransportTeam(DCO_TransportTeamComponent team)
	{
		if (!team || m_aTransportTeams.Contains(team))
			return;

		if (m_DCOBase)
			team.SetRallyPoint(m_DCOBase.GetOrigin());
		else
			team.SetRallyPoint(GetOwner().GetOrigin());
		team.SetCommander(this);
		m_aTransportTeams.Insert(team);
	}

	void UnregisterTransportTeam(DCO_TransportTeamComponent team)
	{
		m_aTransportTeams.RemoveItem(team);
	}
}
