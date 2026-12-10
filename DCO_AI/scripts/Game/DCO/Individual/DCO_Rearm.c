class DCO_RearmState
{
	float m_fNextSearch_ms;
	float m_fStationsBlockedUntil_ms;
	float m_fNoSrcLogAt_ms = -1000000;
	int m_iInitSpare = -1;
	typename m_InitWell;
	ref map<IEntity, float> m_mFailedUntil;

	void MarkFailed(IEntity src, float now)
	{
		if (!src)
			return;
		if (!m_mFailedUntil)
			m_mFailedUntil = new map<IEntity, float>();
		m_mFailedUntil.Set(src, now + 300000.0);
	}

	bool IsBlocked(IEntity src, float now)
	{
		if (!src || !m_mFailedUntil)
			return false;
		float until;
		if (!m_mFailedUntil.Find(src, until))
			return false;
		if (now < until)
			return true;
		m_mFailedUntil.Remove(src);
		return false;
	}
}

class DCO_Rearm
{
	protected static ref array<IEntity> s_aCorpses;
	protected static ref array<IEntity> s_aStations;
	protected static ref map<IEntity, float> s_mCorpseBookedUntil;

	static void RegisterCorpse(IEntity e)
	{
		if (!e || !Replication.IsServer())
			return;
		if (!s_aCorpses)
			s_aCorpses = {};
		if (s_aCorpses.Contains(e))
			return;
		DCO_Perf.Count("rearm:corpse_registered");
		if (s_aCorpses.Count() >= 96)
			s_aCorpses.Remove(0);
		s_aCorpses.Insert(e);
	}

	static array<IEntity> Corpses()
	{
		return s_aCorpses;
	}

	static void RegisterStation(IEntity e)
	{
		if (!e)
			return;
		if (!s_aStations)
			s_aStations = {};
		if (!s_aStations.Contains(e))
			s_aStations.Insert(e);
	}

	static float StationDist(vector pos, float maxDist)
	{
		if (!s_aStations)
			return -1;
		float best = -1;
		foreach (IEntity s : s_aStations)
		{
			if (!s)
				continue;
			float d = vector.DistanceXZ(s.GetOrigin(), pos);
			if (d <= maxDist && (best < 0 || d < best))
				best = d;
		}
		return best;
	}

	static void UnregisterStation(IEntity e)
	{
		if (s_aStations)
			s_aStations.RemoveItem(e);
	}

	static int SpareMags(SCR_AICombatComponent combat, IEntity ent, out typename well)
	{
		if (!combat || !ent)
			return -1;
		BaseWeaponManagerComponent wm = BaseWeaponManagerComponent.Cast(ent.FindComponent(BaseWeaponManagerComponent));
		if (!wm || !wm.GetCurrent())
			return -1;
		array<BaseMuzzleComponent> muzzles = {};
		wm.GetCurrent().GetMuzzlesList(muzzles);
		if (muzzles.IsEmpty() || !muzzles[0] || !muzzles[0].GetMagazineWell())
			return -1;
		well = muzzles[0].GetMagazineWell().Type();
		return combat.GetMagazineCount(well, false);
	}

	static bool MagRoom(IEntity me, out ResourceName prefab)
	{
		prefab = "";
		if (!me)
			return false;
		BaseWeaponManagerComponent wm = BaseWeaponManagerComponent.Cast(me.FindComponent(BaseWeaponManagerComponent));
		if (!wm || !wm.GetCurrent())
			return false;
		array<BaseMuzzleComponent> muzzles = {};
		wm.GetCurrent().GetMuzzlesList(muzzles);
		if (muzzles.IsEmpty() || !muzzles[0])
			return false;
		prefab = muzzles[0].GetDefaultMagazineOrProjectileName();
		if (SCR_StringHelper.IsEmptyOrWhiteSpace(prefab))
			return false;
		SCR_InventoryStorageManagerComponent inv = SCR_InventoryStorageManagerComponent.Cast(me.FindComponent(SCR_InventoryStorageManagerComponent));
		return inv && inv.FindStorageForResource(prefab, EStoragePurpose.PURPOSE_DEPOSIT) != null;
	}

	static void Tick(SCR_AIUtilityComponent u, SCR_AICombatComponent combat, DCO_RearmState st, float now)
	{
		ChimeraCharacter me = ChimeraCharacter.Cast(u.m_OwnerEntity);
		if (!me || me.IsInVehicle() || !DCO_GlobalAIComponent.BehaviorOnFor(me, DCO_EBehavior.REARM))
			return;
		if (DCO_WeaponPickup.CivilianBlocked(u, me, "rearm"))
			return;
		if (u.FindActionOfType(DCO_AIRearmBehavior))
			return;

		typename well;
		int spare = SpareMags(combat, me, well);
		if (spare < 0)
			DCO_Perf.Count("rearm:no_weapon_well");
		if (spare >= 0 && (st.m_iInitSpare < 0 || well != st.m_InitWell))
		{
			st.m_iInitSpare = spare;
			st.m_InitWell = well;
		}
		if (spare == 2 && now >= st.m_fNextSearch_ms && (DCO_Opp.Flags(u) & 32))
		{
			st.m_fNextSearch_ms = now + 15000.0;
			TryOppLoot(u, me, combat, well, spare, now, st);
			return;
		}
		int thr = Math.Round(st.m_iInitSpare / 3.0);
		if (thr < 1)
			thr = 1;
		if (spare < 0 || spare > thr || now < st.m_fNextSearch_ms)
			return;
		bool threatened = u.m_ThreatSystem && u.m_ThreatSystem.GetState() == EAIThreatState.THREATENED;
		if (spare > 1 && (threatened || GroupInContact(u)))
		{
			DCO_Perf.Count("rearm:early_skip_contact");
			return;
		}
		if (spare > 0 && spare >= st.m_iInitSpare && DCO_Stress.T(u, "rearm.rel_init", 1.0) > 0.5)
		{
			st.m_fNextSearch_ms = now + 15000.0;
			DCO_Perf.Count("rearm:skip_loadout_full");
			return;
		}
		st.m_fNextSearch_ms = now + 15000.0;

		if (spare > 0 && Tasked(u))
		{
			DCO_Perf.Count("rearm:skip_tasked");
			return;
		}

		ResourceName roomPrefab;
		if (!MagRoom(me, roomPrefab))
		{
			st.m_fNextSearch_ms = now + 120000.0;
			DCO_Perf.Count("rearm:skip_no_room");
			int magsAll;
			int magsEmpty = EmptyMags(me, well, magsAll);
			DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("rearm_no_room who=%1 spare=%2 prefab=%3 init=%4 mags=%5 empty=%6", DCO_Log.IdUnit(me), spare, roomPrefab, st.m_iInitSpare, magsAll, magsEmpty));
			return;
		}

		if (spare == 0 && !threatened && TryShare(u, me, well, now))
			return;

		float maxDist = 35.0;
		if (spare == 0)
			maxDist = 60.0;
		if (threatened || Leashed(u))
			maxDist = 15.0;
		float soloDist = maxDist;
		if (maxDist > 15.0 && SquadLow(u))
			maxDist = 120.0;
		float vehMax = 60.0;
		if (threatened || Leashed(u))
			vehMax = 15.0;
		IEntity gveh = GroupVehicle(u);

		bool station;
		IEntity src = Pick(me, well, maxDist, station, now, st, gveh, vehMax);
		if (!src && threatened && !Leashed(u))
		{
			IEntity far = Pick(me, well, 25.0, station, now, st, null, 0);
			if (far && SourceAwayFromThreat(u, me, combat, far, now))
			{
				src = far;
				DCO_Perf.Count("rearm:threat_side_ok");
			}
			else if (far)
				DCO_Perf.Count("rearm:threat_side_reject");
		}
		if (spare > 1 && src)
			DCO_Perf.Count("rearm:start_early");
		if (!src)
		{
			DCO_Perf.Count("rearm:no_source");
			if (now - st.m_fNoSrcLogAt_ms >= 120000.0)
			{
				st.m_fNoSrcLogAt_ms = now;
				DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("rearm_no_source who=%1 spare=%2 init=%3 max_dist=%4 corpses=%5 stations=%6 rej=%7", DCO_Log.IdUnit(me), spare, st.m_iInitSpare, maxDist, CountOf(s_aCorpses), CountOf(s_aStations), s_sLastRej));
			}
			return;
		}

		float srcDist = vector.DistanceXZ(me.GetOrigin(), src.GetOrigin());
		if (maxDist > soloDist && srcDist > soloDist)
		{
			DCO_Perf.Count("rearm:squad_range");
			DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("rearm_squad who=%1 dist=%2 solo_max=%3 spare=%4", DCO_Log.IdUnit(me), Math.Round(srcDist), soloDist, spare));
		}

		if (!station && !Vehicle.Cast(src))
			Book(src, now + 95000.0);
		DCO_AIRearmBehavior rb = new DCO_AIRearmBehavior(u, null, src, station, well, spare);
		rb.DCO_SetState(st);
		u.AddAction(rb);
		if (station)
			TryBearer(u, me, src, well, roomPrefab);
	}

	static int EmptyMags(IEntity me, typename well, out int all)
	{
		all = 0;
		SCR_InventoryStorageManagerComponent inv = SCR_InventoryStorageManagerComponent.Cast(me.FindComponent(SCR_InventoryStorageManagerComponent));
		if (!inv)
			return 0;
		array<IEntity> items = {};
		array<typename> comps = {};
		comps.Insert(MagazineComponent);
		inv.FindItemsWithComponents(items, comps);
		all = items.Count();
		int empty;
		foreach (IEntity it : items)
		{
			MagazineComponent mag = MagazineComponent.Cast(it.FindComponent(MagazineComponent));
			if (mag && mag.GetMagazineWell() && mag.GetMagazineWell().Type() == well && mag.GetAmmoCount() <= 0)
				empty++;
		}
		return empty;
	}

	protected static bool SquadLow(SCR_AIUtilityComponent u)
	{
		AIAgent agent = u.GetAIAgent();
		if (!agent || !agent.GetParentGroup())
			return false;
		DCO_GroupUtilityComponent g = DCO_GroupUtilityComponent.Cast(agent.GetParentGroup().FindComponent(DCO_GroupUtilityComponent));
		return g && g.m_bDCOLowAmmo && !g.HasState(DCO_EGroupState.IN_CONTACT);
	}

	protected static void TryBearer(SCR_AIUtilityComponent u, ChimeraCharacter me, IEntity station, typename well, ResourceName prefab)
	{
		BaseWeaponManagerComponent wm = BaseWeaponManagerComponent.Cast(me.FindComponent(BaseWeaponManagerComponent));
		if (!wm || !wm.GetCurrentWeapon() || wm.GetCurrentWeapon().GetWeaponType() != EWeaponType.WT_MACHINEGUN)
			return;
		AIAgent agent = u.GetAIAgent();
		if (!agent || !agent.GetParentGroup() || GroupInContact(u) || Tasked(u))
			return;
		array<AIAgent> agents = {};
		agent.GetParentGroup().GetAgents(agents);
		AIAgent leader = agent.GetParentGroup().GetLeaderAgent();
		foreach (AIAgent a : agents)
		{
			if (!a || a == agent || a == leader)
				continue;
			ChimeraCharacter e = ChimeraCharacter.Cast(a.GetControlledEntity());
			if (!e || !DCO_Util.IsAlive(e) || e.IsInVehicle() || vector.DistanceXZ(e.GetOrigin(), me.GetOrigin()) > 20.0)
				continue;
			SCR_AIUtilityComponent eu = SCR_AIUtilityComponent.Cast(a.FindComponent(SCR_AIUtilityComponent));
			if (!eu || eu.FindActionOfType(DCO_AIRearmBehavior) || !DCO_GlobalAIComponent.BehaviorOnFor(e, DCO_EBehavior.REARM))
				continue;
			if (eu.m_ThreatSystem && eu.m_ThreatSystem.GetState() == EAIThreatState.THREATENED)
				continue;
			SCR_InventoryStorageManagerComponent inv = SCR_InventoryStorageManagerComponent.Cast(e.FindComponent(SCR_InventoryStorageManagerComponent));
			if (!inv || DCO_WeaponPickup.MagsFor(e, well) > 0 || !inv.FindStorageForResource(prefab, EStoragePurpose.PURPOSE_DEPOSIT))
				continue;
			DCO_AIRearmBehavior rb = new DCO_AIRearmBehavior(eu, null, station, true, well, 1);
			rb.DCO_SetCarry(prefab);
			eu.AddAction(rb);
			DCO_Perf.Count("rearm:carry_start");
			DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(e), string.Format("rearm_carry_start who=%1 for=%2 prefab=%3 dist=%4", DCO_Log.IdUnit(e), DCO_Log.IdUnit(me), prefab, Math.Round(vector.DistanceXZ(e.GetOrigin(), station.GetOrigin()))));
			return;
		}
	}

	protected static ref map<IEntity, float> s_mShareUntil;

	protected static bool ShareBlocked(IEntity donor, float now)
	{
		if (!s_mShareUntil)
			return false;
		float until;
		if (!s_mShareUntil.Find(donor, until))
			return false;
		if (now < until)
			return true;
		s_mShareUntil.Remove(donor);
		return false;
	}

	protected static bool GroupInContact(SCR_AIUtilityComponent u)
	{
		AIAgent agent = u.GetAIAgent();
		if (!agent || !agent.GetParentGroup())
			return false;
		DCO_GroupUtilityComponent g = DCO_GroupUtilityComponent.Cast(agent.GetParentGroup().FindComponent(DCO_GroupUtilityComponent));
		return g && g.HasState(DCO_EGroupState.IN_CONTACT);
	}

	protected static IEntity GroupVehicle(SCR_AIUtilityComponent u)
	{
		AIAgent agent = u.GetAIAgent();
		if (!agent || !agent.GetParentGroup())
			return null;
		DCO_GroupUtilityComponent g = DCO_GroupUtilityComponent.Cast(agent.GetParentGroup().FindComponent(DCO_GroupUtilityComponent));
		if (!g)
			return null;
		return g.GetGroupVehicle();
	}

	static bool MoveOneMag(IEntity from, IEntity to, typename well, out int rounds)
	{
		rounds = 0;
		SCR_InventoryStorageManagerComponent src = SCR_InventoryStorageManagerComponent.Cast(from.FindComponent(SCR_InventoryStorageManagerComponent));
		SCR_InventoryStorageManagerComponent dst = SCR_InventoryStorageManagerComponent.Cast(to.FindComponent(SCR_InventoryStorageManagerComponent));
		if (!src || !dst)
			return false;
		array<IEntity> items = {};
		array<typename> comps = {};
		comps.Insert(MagazineComponent);
		src.FindItemsWithComponents(items, comps);
		foreach (IEntity it : items)
		{
			MagazineComponent mag = MagazineComponent.Cast(it.FindComponent(MagazineComponent));
			if (!mag || !mag.GetMagazineWell() || mag.GetMagazineWell().Type() != well)
				continue;
			int r = mag.GetAmmoCount();
			if (r <= 0)
				continue;
			if (it.GetParent() && it.GetParent().FindComponent(BaseWeaponComponent) && !ChimeraCharacter.Cast(it.GetParent()))
				continue;
			BaseInventoryStorageComponent storage = dst.FindStorageForItem(it, EStoragePurpose.PURPOSE_DEPOSIT);
			if ((storage && dst.TryMoveItemToStorage(it, storage)) || dst.TryInsertItem(it, EStoragePurpose.PURPOSE_DEPOSIT))
			{
				rounds = r;
				return true;
			}
		}
		return false;
	}

	protected static IEntity FindDonor(SCR_AIUtilityComponent u, IEntity me, typename well, float radius, float now, out int donorSpare)
	{
		donorSpare = 0;
		AIAgent agent = u.GetAIAgent();
		if (!agent || !agent.GetParentGroup())
			return null;
		array<AIAgent> agents = {};
		agent.GetParentGroup().GetAgents(agents);
		IEntity donor;
		foreach (AIAgent a : agents)
		{
			if (!a || a == agent)
				continue;
			IEntity e = a.GetControlledEntity();
			if (!e || !DCO_Util.IsAlive(e) || vector.DistanceXZ(e.GetOrigin(), me.GetOrigin()) > radius)
				continue;
			SCR_AICombatComponent dc = SCR_AICombatComponent.Cast(e.FindComponent(SCR_AICombatComponent));
			typename dw;
			int ds = SpareMags(dc, e, dw);
			if (dw != well)
			{
				int carried = DCO_WeaponPickup.MagsFor(e, well);
				if (carried > 0 && !ShareBlocked(e, now))
				{
					donorSpare = carried;
					return e;
				}
				continue;
			}
			if (ds < 3 || ds <= donorSpare || ShareBlocked(e, now))
				continue;
			donor = e;
			donorSpare = ds;
		}
		return donor;
	}

	static bool DonorNear(SCR_AIUtilityComponent u, typename well, float radius)
	{
		if (!u || !u.m_OwnerEntity)
			return false;
		int spare;
		return FindDonor(u, u.m_OwnerEntity, well, radius, GetGame().GetWorld().GetWorldTime(), spare) != null;
	}

	static bool SourceNear(IEntity me, float radius)
	{
		if (!me)
			return false;
		vector p = me.GetOrigin();
		if (StationDist(p, radius) >= 0)
			return true;
		if (!s_aCorpses)
			return false;
		foreach (IEntity c : s_aCorpses)
		{
			if (c && vector.DistanceXZ(c.GetOrigin(), p) <= radius)
				return true;
		}
		return false;
	}

	protected static bool TryShare(SCR_AIUtilityComponent u, ChimeraCharacter me, typename well, float now)
	{
		int donorSpare;
		IEntity donor = FindDonor(u, me, well, 10.0, now, donorSpare);
		if (!donor)
		{
			DCO_Perf.Count("rearm:share_no_donor");
			return false;
		}
		int rounds;
		if (!MoveOneMag(donor, me, well, rounds))
		{
			DCO_Perf.Count("rearm:share_fail");
			string why = "no_mag";
			ResourceName shPrefab;
			if (!MagRoom(me, shPrefab))
				why = "no_room";
			DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("ammo_share_fail from=%1 to=%2 well=%3 donor_spare=%4 why=%5", DCO_Log.IdUnit(donor), DCO_Log.IdUnit(me), well.ToString(), donorSpare, why));
			return false;
		}
		if (!s_mShareUntil)
			s_mShareUntil = new map<IEntity, float>();
		s_mShareUntil.Set(donor, now + 60000.0);
		DCO_Perf.Count("rearm:share");
		DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("ammo_share from=%1 to=%2 well=%3 rounds=%4 donor_left=%5", DCO_Log.IdUnit(donor), DCO_Log.IdUnit(me), well.ToString(), rounds, donorSpare - 1));
		return true;
	}

	protected static bool SourceAwayFromThreat(SCR_AIUtilityComponent u, ChimeraCharacter me, SCR_AICombatComponent combat, IEntity src, float now)
	{
		vector tpos = vector.Zero;
		bool have = false;
		BaseTarget cur;
		if (combat)
			cur = combat.GetCurrentTarget();
		if (cur)
		{
			tpos = cur.GetLastSeenPosition();
			have = true;
		}
		else
		{
			AIAgent agent = u.GetAIAgent();
			float fr;
			int fn;
			if (agent && agent.GetParentGroup() && DCO_FireEstimate.Get(agent.GetParentGroup(), now, 20000.0, tpos, fr, fn))
				have = true;
		}
		if (!have)
			return false;
		vector toSrc = src.GetOrigin() - me.GetOrigin();
		vector toThr = tpos - me.GetOrigin();
		toSrc[1] = 0;
		toThr[1] = 0;
		if (toSrc.Length() < 1.0 || toThr.Length() < 1.0)
			return false;
		float dot = vector.Dot(toSrc.Normalized(), toThr.Normalized());
		bool ok = dot < -0.3;
		DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("rearm_side who=%1 src_d=%2 dot=%3 ok=%4", DCO_Log.IdUnit(me), Math.Round(toSrc.Length()), dot.ToString(-1, 2), DCO_Util.B01(ok)));
		return ok;
	}

	protected static void TryOppLoot(SCR_AIUtilityComponent u, ChimeraCharacter me, SCR_AICombatComponent combat, typename well, int spare, float now, DCO_RearmState st)
	{
		if (u.m_ThreatSystem && u.m_ThreatSystem.GetState() == EAIThreatState.THREATENED)
		{
			DCO_Perf.Count("rearm:opp_loot_skip_threatened");
			return;
		}
		string gate = DCO_Opp.Gate(u, true);
		if (gate != "")
		{
			DCO_Perf.Count("rearm:opp_loot_skip_" + gate);
			return;
		}
		bool station;
		IEntity src = Pick(me, well, 10.0, station, now, st, null, 0);
		if (!src || station)
			return;
		if (!DCO_Opp.LootSafe(u, src))
		{
			DCO_Perf.Count("rearm:opp_loot_skip_exposed");
			return;
		}
		Book(src, now + 95000.0);
		DCO_AIRearmBehavior rb = new DCO_AIRearmBehavior(u, null, src, false, well, spare);
		rb.DCO_SetState(st);
		u.AddAction(rb);
		DCO_Perf.Count("rearm:opp_loot");
		DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("opp_loot unit=%1 spare=%2 corpse_d=%3",
			DCO_Log.IdUnit(me), spare, Math.Round(vector.Distance(me.GetOrigin(), src.GetOrigin()))));
	}

	static void Book(IEntity src, float until_ms)
	{
		if (!s_mCorpseBookedUntil)
			s_mCorpseBookedUntil = new map<IEntity, float>();
		s_mCorpseBookedUntil.Set(src, until_ms);
	}

	static void Unbook(IEntity src)
	{
		if (s_mCorpseBookedUntil && src)
			s_mCorpseBookedUntil.Remove(src);
	}

	protected static bool Booked(IEntity src, float now)
	{
		if (!s_mCorpseBookedUntil)
			return false;
		float until;
		if (!s_mCorpseBookedUntil.Find(src, until))
			return false;
		if (until < now)
		{
			s_mCorpseBookedUntil.Remove(src);
			return false;
		}
		return true;
	}

	protected static bool Leashed(SCR_AIUtilityComponent u)
	{
		AIAgent agent = u.GetAIAgent();
		if (!agent || !agent.GetParentGroup())
			return false;
		DCO_GroupUtilityComponent g = DCO_GroupUtilityComponent.Cast(agent.GetParentGroup().FindComponent(DCO_GroupUtilityComponent));
		return g && (g.GetTask() == DCO_EGroupTask.DEFEND || g.GetTask() == DCO_EGroupTask.GARRISON);
	}

	protected static bool Tasked(SCR_AIUtilityComponent u)
	{
		AIAgent agent = u.GetAIAgent();
		if (!agent || !agent.GetParentGroup())
			return false;
		DCO_GroupUtilityComponent g = DCO_GroupUtilityComponent.Cast(agent.GetParentGroup().FindComponent(DCO_GroupUtilityComponent));
		if (!g)
			return false;
		DCO_EGroupTask t = g.GetTask();
		return t == DCO_EGroupTask.ATTACK || t == DCO_EGroupTask.FLANK || t == DCO_EGroupTask.SUPPORT_BY_FIRE || t == DCO_EGroupTask.RECON || t == DCO_EGroupTask.REINFORCE;
	}

	protected static Faction FactionOf(IEntity e)
	{
		FactionAffiliationComponent fac = FactionAffiliationComponent.Cast(e.FindComponent(FactionAffiliationComponent));
		if (!fac)
			return null;
		return fac.GetAffiliatedFaction();
	}

	static bool HasMags(IEntity e, typename well)
	{
		if (!e)
			return false;
		SCR_InventoryStorageManagerComponent inv = SCR_InventoryStorageManagerComponent.Cast(e.FindComponent(SCR_InventoryStorageManagerComponent));
		if (!inv)
			return false;
		array<IEntity> items = {};
		array<typename> comps = {};
		comps.Insert(MagazineComponent);
		inv.FindItemsWithComponents(items, comps);
		foreach (IEntity it : items)
		{
			MagazineComponent mag = MagazineComponent.Cast(it.FindComponent(MagazineComponent));
			if (mag && mag.GetMagazineWell() && mag.GetMagazineWell().Type() == well && mag.GetAmmoCount() > 0)
				return true;
		}
		return false;
	}

	protected static string s_sLastRej;

	protected static int CountOf(array<IEntity> a)
	{
		if (!a)
			return 0;
		return a.Count();
	}

	protected static IEntity Pick(IEntity me, typename well, float maxDist, out bool station, float now, DCO_RearmState st, IEntity veh, float vehMax)
	{
		vector mp = me.GetOrigin();
		float maxSq = maxDist * maxDist;
		int rFar;
		int rBooked;
		int rFaction;
		int rNoMags;
		IEntity best;
		float bestScore = float.MAX;

		bool stationsOk = !st || now >= st.m_fStationsBlockedUntil_ms;
		if (!stationsOk)
			DCO_Perf.Count("rearm:skip_stations_blocked");
		if (s_aStations && stationsOk)
		{
			for (int i = s_aStations.Count() - 1; i >= 0; i--)
			{
				IEntity s = s_aStations[i];
				if (!s)
				{
					s_aStations.Remove(i);
					continue;
				}
				float dSq = vector.DistanceSqXZ(mp, s.GetOrigin());
				if (dSq > maxSq)
					continue;
				if (st && st.IsBlocked(s, now))
				{
					DCO_Perf.Count("rearm:skip_blocked");
					continue;
				}
				float score = dSq * 0.64;
				if (score < bestScore)
				{
					bestScore = score;
					best = s;
					station = true;
				}
			}
		}

		if (s_aCorpses)
		{
			Faction mine = FactionOf(me);
			bool enemyOk = DCO_GlobalAIComponent.BehaviorOnFor(me, DCO_EBehavior.REARM_ENEMY_SOURCES);
			for (int j = s_aCorpses.Count() - 1; j >= 0; j--)
			{
				IEntity c = s_aCorpses[j];
				if (!c)
				{
					s_aCorpses.Remove(j);
					continue;
				}
				float cSq = vector.DistanceSqXZ(mp, c.GetOrigin());
				if (cSq > maxSq || cSq >= bestScore)
				{
					rFar++;
					continue;
				}
				if (Booked(c, now) || (st && st.IsBlocked(c, now)))
				{
					rBooked++;
					continue;
				}
				Faction f = FactionOf(c);
				if (!enemyOk && mine && f && !mine.IsFactionFriendly(f))
				{
					rFaction++;
					continue;
				}
				if (!HasMags(c, well))
				{
					rNoMags++;
					continue;
				}
				bestScore = cSq;
				best = c;
				station = false;
			}
		}
		if (veh && vehMax > 0 && !(st && st.IsBlocked(veh, now)))
		{
			float vSq = vector.DistanceSqXZ(mp, veh.GetOrigin());
			if (vSq <= vehMax * vehMax && vSq < bestScore && HasMags(veh, well))
			{
				bestScore = vSq;
				best = veh;
				station = false;
				DCO_Perf.Count("rearm:pick_vehicle");
			}
		}
		s_sLastRej = string.Format("far:%1|booked:%2|faction:%3|nomags:%4", rFar, rBooked, rFaction, rNoMags);
		return best;
	}
}

class DCO_TakeBehavior : SCR_AIBehaviorBase
{
	int DCO_DoTake()
	{
		return 0;
	}

	float DCO_CurrentPrio()
	{
		return 0;
	}

	float DCO_Yielded(float p, IEntity src)
	{
		if (p <= 0 || !m_Utility || !m_Utility.m_OwnerEntity)
			return p;
		float td;
		if (!DCO_ContactYield.Should(m_Utility, ClassName(), td))
			return p;
		if (src && td > 50.0 && vector.DistanceXZ(m_Utility.m_OwnerEntity.GetOrigin(), src.GetOrigin()) <= 10.0)
		{
			DCO_Perf.Count("yield:take_finish_first");
			return p;
		}
		return Math.Min(p, 69.0);
	}
}

class DCO_RearmMoveBehavior : SCR_AIMoveIndividuallyBehavior
{
	protected DCO_TakeBehavior m_DCOParent;
	protected vector m_vDCOTarget;

	void DCO_RearmMoveBehavior(SCR_AIUtilityComponent utility, SCR_AIActivityBase groupActivity, vector pos, float priority = PRIORITY_BEHAVIOR_MOVE_INDIVIDUALLY, float priorityLevel = PRIORITY_LEVEL_NORMAL, IEntity ent = null, float radius = 1.0)
	{
		m_vDCOTarget = pos;
	}

	void DCO_SetParent(DCO_TakeBehavior parent)
	{
		m_DCOParent = parent;
	}

	override float CustomEvaluate()
	{
		EAIActionState st = GetActionState();
		if (st == EAIActionState.COMPLETED || st == EAIActionState.FAILED)
			return 0;
		if (!m_DCOParent)
			return 0;
		float p = m_DCOParent.DCO_CurrentPrio();
		if (p <= 0)
			return 0;
		if (m_Utility && m_Utility.m_OwnerEntity && vector.DistanceXZ(m_Utility.m_OwnerEntity.GetOrigin(), m_vDCOTarget) <= DCO_Stress.T(m_Utility, "rearm.reach_m", 2.5))
		{
			DCO_Perf.Count("rearm:move_reach_done");
			Complete();
			return 0;
		}
		return p + 0.1;
	}
}

class DCO_AIRearmBehavior : DCO_TakeBehavior
{
	protected IEntity m_DCOSource;
	protected bool m_bDCOStation;
	protected typename m_DCOWell;
	protected float m_fDCOStart_ms;
	protected float m_fDCOPrio = 62.0;
	protected bool m_bDCOPaused;
	protected bool m_bDCOLogged;
	protected string m_sDCOResult = "";
	protected int m_iDCOTaken;
	protected int m_iDCORounds;
	protected int m_iDCOSpare;
	protected ref DCO_RearmMoveBehavior m_DCOMove;
	protected DCO_RearmState m_DCOState;
	protected int m_iDCORemoves;
	protected int m_iDCOMagsFound = -1;
	protected int m_iDCOWrongWell;
	protected int m_iDCOEmpty;
	protected int m_iDCONoStorage;
	protected int m_iDCOMoveRefused;
	protected vector m_vDCOStallPos;
	protected float m_fDCOStallAt_ms;
	protected bool m_bDCOStallReach;
	protected bool m_bDCOCarry;
	protected ResourceName m_sDCOCarry;

	void DCO_SetCarry(ResourceName prefab)
	{
		m_bDCOCarry = true;
		m_sDCOCarry = prefab;
	}

	protected bool DCO_MoveDone()
	{
		if (!m_DCOMove)
			return true;
		EAIActionState ms = m_DCOMove.GetActionState();
		return ms == EAIActionState.COMPLETED || ms == EAIActionState.FAILED;
	}

	void DCO_SetState(DCO_RearmState st)
	{
		m_DCOState = st;
	}

	void DCO_AIRearmBehavior(SCR_AIUtilityComponent utility, SCR_AIActivityBase groupActivity, IEntity source, bool station, typename well, int spare)
	{
		m_sBehaviorTree = "AI/BehaviorTrees/Chimera/Soldier/DCO_Rearm.bt";
		SetPriority(62.0);
		SetIsUniqueInActionQueue(true);
		m_DCOSource = source;
		m_bDCOStation = station;
		m_DCOWell = well;
		m_iDCOSpare = spare;
		m_fDCOStart_ms = GetGame().GetWorld().GetWorldTime();
		if (!utility || !source)
			return;

		m_fDCOPrio = DCO_EvalPrio(spare, vector.DistanceXZ(utility.GetOrigin(), source.GetOrigin()), DCO_Threatened(utility));
		m_DCOMove = new DCO_RearmMoveBehavior(utility, null, source.GetOrigin(), m_fDCOPrio + 0.1, PRIORITY_LEVEL_NORMAL, null, 1.0);
		m_DCOMove.DCO_SetParent(this);
		utility.AddAction(m_DCOMove);

		DCO_Perf.Count("rearm:start");
		IEntity me = utility.m_OwnerEntity;
		string threat = "-";
		if (utility.m_ThreatSystem)
			threat = typename.EnumToString(EAIThreatState, utility.m_ThreatSystem.GetState());
		string ent = "-";
		EntityPrefabData pd = source.GetPrefabData();
		if (pd)
			ent = FilePath.StripExtension(FilePath.StripPath(pd.GetPrefabName()));
		int init = -1;
		if (utility.m_CombatComponent)
			init = utility.m_CombatComponent.DCO_RearmInit(well);
		DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("rearm_start who=%1 src=%2 dist=%3 spare=%4 prio=%5 threat=%6 ent=%7 ent_pos=%8 dy=%9",
			DCO_Log.IdUnit(me), DCO_SrcName(), Math.Round(vector.DistanceXZ(utility.GetOrigin(), source.GetOrigin())), spare, m_fDCOPrio, threat, ent, DCO_Util.XZ(source.GetOrigin()), Math.Round(utility.GetOrigin()[1] - source.GetOrigin()[1])) + " init=" + init.ToString());
	}

	protected string DCO_SrcName()
	{
		if (m_bDCOStation)
			return "station";
		if (Vehicle.Cast(m_DCOSource))
			return "vehicle";
		return "corpse";
	}

	protected static bool DCO_Threatened(SCR_AIUtilityComponent u)
	{
		return u && u.m_ThreatSystem && u.m_ThreatSystem.GetState() == EAIThreatState.THREATENED;
	}

	protected static float DCO_EvalPrio(int spare, float dist, bool threatened)
	{
		if (threatened && dist > 15.0)
			return 0;
		if (spare <= 0)
		{
			if (dist <= 15.0)
				return 118.0;
			return 94.0;
		}
		return 62.0;
	}

	override float DCO_CurrentPrio()
	{
		return DCO_Yielded(m_fDCOPrio, m_DCOSource);
	}

	override int GetCause()
	{
		return SCR_EAIBehaviorCause.SELF_AID;
	}

	override float CustomEvaluate()
	{
		EAIActionState st = GetActionState();
		if (st == EAIActionState.COMPLETED || st == EAIActionState.FAILED)
			return 0;
		IEntity me = m_Utility.m_OwnerEntity;
		if (!m_DCOSource || !me)
		{
			DCO_Finish("source_gone", false);
			return 0;
		}
		float now = GetGame().GetWorld().GetWorldTime();
		if (now - m_fDCOStart_ms > 90000.0)
		{
			DCO_Finish("timeout", false);
			return 0;
		}
		typename w;
		int spare = DCO_Rearm.SpareMags(m_Utility.m_CombatComponent, me, w);
		if (!m_bDCOCarry && spare >= 3)
		{
			DCO_Finish("enough", true);
			return 0;
		}
		if (!m_bDCOCarry && DCO_EndRel())
		{
			int init = m_Utility.m_CombatComponent.DCO_RearmInit(w);
			if (init > 0 && spare >= init)
			{
				DCO_Perf.Count("rearm:enough_loadout");
				DCO_Finish("enough", true);
				return 0;
			}
		}
		if (!m_bDCOStation && !DCO_Rearm.HasMags(m_DCOSource, m_DCOWell))
		{
			DCO_Finish("source_gone", false);
			return 0;
		}
		float d = vector.DistanceXZ(me.GetOrigin(), m_DCOSource.GetOrigin());
		m_fDCOPrio = DCO_EvalPrio(spare, d, DCO_Threatened(m_Utility));
		bool moving = m_DCOMove && m_DCOMove.GetActionState() == EAIActionState.RUNNING;
		if (!moving || vector.DistanceXZ(me.GetOrigin(), m_vDCOStallPos) > 1.0)
		{
			m_vDCOStallPos = me.GetOrigin();
			m_fDCOStallAt_ms = now;
		}
		else if (now - m_fDCOStallAt_ms > 15000.0)
		{
			bool reach = m_bDCOStation && d <= 10.0;
			string act = "unreachable";
			if (reach)
				act = "reach";
			DCO_Perf.Count("rearm:stall_" + act);
			DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("rearm_stall who=%1 src=%2 d=%3 dy=%4 held_s=%5 action=%6", DCO_Log.IdUnit(me), DCO_SrcName(), d.ToString(-1, 1), Math.Round(me.GetOrigin()[1] - m_DCOSource.GetOrigin()[1]), Math.Round((now - m_fDCOStallAt_ms) * 0.001), act));
			if (!reach)
			{
				DCO_Finish("unreachable", false);
				return 0;
			}
			m_bDCOStallReach = true;
			m_DCOMove.Complete();
		}
		if (!m_bDCOStallReach && m_fDCOPrio > 0 && d > 3.0 && DCO_MoveDone())
		{
			if (m_iDCORemoves >= 3)
			{
				DCO_Finish("unreachable", false);
				return 0;
			}
			m_iDCORemoves++;
			m_DCOMove = new DCO_RearmMoveBehavior(m_Utility, null, m_DCOSource.GetOrigin(), m_fDCOPrio + 0.1, PRIORITY_LEVEL_NORMAL, null, 1.0);
			m_DCOMove.DCO_SetParent(this);
			m_Utility.AddAction(m_DCOMove);
			DCO_Perf.Count("rearm:remove");
			if (DCO_Log.On(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO))
				DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("rearm_remove who=%1 dist=%2 n=%3 reason=move_ended_short", DCO_Log.IdUnit(me), Math.Round(d), m_iDCORemoves));
			return 0;
		}
		bool paused = m_fDCOPrio <= 0;
		if (paused != m_bDCOPaused)
		{
			m_bDCOPaused = paused;
			if (paused)
				DCO_Perf.Count("rearm:pause");
			if (DCO_Log.On(DCO_ELogChannel.UNIT, DCO_ELogLevel.DEBUG))
				DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.DEBUG, DCO_Log.IdUnit(me), string.Format("rearm_pause who=%1 paused=%2 reason=threatened dist=%3", DCO_Log.IdUnit(me), DCO_Util.B01(paused), Math.Round(d)));
		}
		return DCO_Yielded(m_fDCOPrio, m_DCOSource);
	}

	override int DCO_DoTake()
	{
		IEntity me = m_Utility.m_OwnerEntity;
		if (!me || !m_DCOSource)
			return 0;
		float reach = 3.0;
		if (m_bDCOStallReach)
			reach = 10.0;
		if (vector.DistanceXZ(me.GetOrigin(), m_DCOSource.GetOrigin()) > reach)
		{
			if (m_iDCOTaken > 0)
				DCO_Perf.Count("rearm:keep_taken");
			else
				m_sDCOResult = "unreachable";
			return 0;
		}
		SCR_InventoryStorageManagerComponent myInv = SCR_InventoryStorageManagerComponent.Cast(me.FindComponent(SCR_InventoryStorageManagerComponent));
		if (!myInv)
		{
			m_sDCOResult = "no_inventory";
			return 0;
		}

		if (m_bDCOCarry)
		{
			int carried;
			while (carried < 2)
			{
				BaseInventoryStorageComponent cs = myInv.FindStorageForResource(m_sDCOCarry, EStoragePurpose.PURPOSE_DEPOSIT);
				if (!cs || !DCO_LogiSupply.PayMag(me, m_sDCOCarry, m_DCOSource) || !myInv.TrySpawnPrefabToStorage(m_sDCOCarry, cs, -1, EStoragePurpose.PURPOSE_DEPOSIT))
					break;
				carried++;
			}
			DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("rearm_carry who=%1 prefab=%2 spawned=%3", DCO_Log.IdUnit(me), m_sDCOCarry, carried));
			m_iDCOTaken = carried;
			m_iDCORounds = -1;
			m_sDCOResult = "no_carry";
			if (carried > 0)
				m_sDCOResult = "taken";
			return carried;
		}

		if (m_bDCOStation)
		{
			typename wb;
			int before = DCO_Rearm.SpareMags(m_Utility.m_CombatComponent, me, wb);
			int spawned;
			bool noRoomSt;
			ResourceName magPrefab;
			if (!DCO_Rearm.MagRoom(me, magPrefab))
				noRoomSt = true;
			while (!noRoomSt && before + spawned < 3)
			{
				BaseInventoryStorageComponent stStorage = myInv.FindStorageForResource(magPrefab, EStoragePurpose.PURPOSE_DEPOSIT);
				if (!stStorage)
				{
					noRoomSt = true;
					break;
				}
				if (!DCO_LogiSupply.PayMag(me, magPrefab, m_DCOSource))
				{
					m_sDCOResult = "no_supplies";
					break;
				}
				if (!myInv.TrySpawnPrefabToStorage(magPrefab, stStorage, -1, EStoragePurpose.PURPOSE_DEPOSIT))
					break;
				spawned++;
				DCO_Perf.Count("rearm:station_spawn");
			}
			int after = DCO_Rearm.SpareMags(m_Utility.m_CombatComponent, me, wb);
			m_iDCORounds = -1;
			int gain = after - before;
			if (gain < spawned)
				gain = spawned;
			if (spawned > 0 || (noRoomSt && m_iDCOTaken <= 0))
				DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("rearm_station who=%1 prefab=%2 before=%3 spawned=%4 after=%5 no_room=%6", DCO_Log.IdUnit(me), magPrefab, before, spawned, after, DCO_Util.B01(noRoomSt)));
			if (gain <= 0)
			{
				if (m_iDCOTaken > 0)
				{
					DCO_Perf.Count("rearm:keep_taken");
					if (DCO_EndRel())
						DCO_Finish("taken", true);
				}
				else if (noRoomSt)
				{
					DCO_Perf.Count("rearm:end_full");
					m_sDCOResult = "no_space";
				}
				else
					m_sDCOResult = "no_gain";
				return 0;
			}
			m_iDCOTaken += gain;
			m_sDCOResult = "taken";
			return gain;
		}

		SCR_InventoryStorageManagerComponent src = SCR_InventoryStorageManagerComponent.Cast(m_DCOSource.FindComponent(SCR_InventoryStorageManagerComponent));
		if (!src)
		{
			m_sDCOResult = "source_gone";
			return 0;
		}
		array<IEntity> items = {};
		array<typename> comps = {};
		comps.Insert(MagazineComponent);
		src.FindItemsWithComponents(items, comps);
		m_iDCOMagsFound = items.Count();
		int got;
		int noRoom;
		foreach (IEntity it : items)
		{
			if (m_iDCOTaken >= 3)
				break;
			MagazineComponent mag = MagazineComponent.Cast(it.FindComponent(MagazineComponent));
			if (!mag || !mag.GetMagazineWell() || mag.GetMagazineWell().Type() != m_DCOWell)
			{
				m_iDCOWrongWell++;
				continue;
			}
			int rounds = mag.GetAmmoCount();
			if (rounds <= 0)
			{
				m_iDCOEmpty++;
				continue;
			}
			bool moved;
			BaseInventoryStorageComponent storage = myInv.FindStorageForItem(it, EStoragePurpose.PURPOSE_DEPOSIT);
			if (!storage)
			{
				m_iDCONoStorage++;
				noRoom++;
			}
			if (storage && myInv.TryMoveItemToStorage(it, storage))
			{
				moved = true;
				DCO_Perf.Count("rearm:move_storage");
			}
			else if (myInv.TryInsertItem(it, EStoragePurpose.PURPOSE_DEPOSIT))
			{
				moved = true;
				DCO_Perf.Count("rearm:move_insert");
			}
			if (!moved)
			{
				DCO_Perf.Count("rearm:move_failed");
				m_iDCOMoveRefused++;
				if (m_iDCOMoveRefused <= 3)
				{
					string parentName = "-";
					InventoryItemComponent iic = InventoryItemComponent.Cast(it.FindComponent(InventoryItemComponent));
					if (iic && iic.GetParentSlot() && iic.GetParentSlot().GetStorage())
						parentName = iic.GetParentSlot().GetStorage().ClassName();
					string itemName = it.ClassName();
					if (it.GetPrefabData())
						itemName = it.GetPrefabData().GetPrefabName();
					DCO_Log.Write(DCO_ELogChannel.UNIT, DCO_ELogLevel.INFO, DCO_Log.IdUnit(me), string.Format("rearm_take_fail who=%1 item=%2 storage_found=%3 src_parent=%4 rounds=%5", DCO_Log.IdUnit(me), itemName, DCO_Util.B01(storage != null), parentName, rounds));
				}
				continue;
			}
			m_iDCOTaken++;
			got++;
			m_iDCORounds += rounds;
		}
		if (m_iDCOTaken > 0)
			m_sDCOResult = "taken";
		else
			m_sDCOResult = "move_failed";
		if (got == 0 && noRoom > 0 && DCO_EndRel())
		{
			if (m_iDCOTaken <= 0)
				m_sDCOResult = "no_space";
			DCO_Perf.Count("rearm:end_full");
			DCO_Finish(m_sDCOResult, m_iDCOTaken > 0);
		}
		return m_iDCOTaken;
	}

	protected bool DCO_EndRel()
	{
		return DCO_Stress.T(m_Utility, "rearm.end_rel", 1.0) > 0.5;
	}

	protected void DCO_Finish(string result, bool ok)
	{
		if (m_sDCOResult.IsEmpty())
			m_sDCOResult = result;
		if (ok)
			Complete();
		else
			Fail();
	}

	protected void DCO_LogEnd(string fallback)
	{
		if (m_bDCOLogged)
			return;
		m_bDCOLogged = true;
		if (!m_bDCOStation)
			DCO_Rearm.Unbook(m_DCOSource);
		string result = m_sDCOResult;
		if (result.IsEmpty())
			result = fallback;
		if (result == "taken")
			DCO_Perf.Count("rearm:taken_" + DCO_SrcName());
		else
			DCO_Perf.Count("rearm:fail_" + result);
		bool blocked = result == "no_gain" || result == "unreachable" || result == "timeout" || result == "move_failed";
		if (blocked && m_DCOState)
			m_DCOState.MarkFailed(m_DCOSource, GetGame().GetWorld().GetWorldTime());
		if (m_DCOState && m_bDCOStation)
		{
			float block_ms = 180000.0;
			if (result == "no_gain")
				block_ms = 300000.0;
			m_DCOState.m_fStationsBlockedUntil_ms = GetGame().GetWorld().GetWorldTime() + block_ms;
		}
		IEntity me;
		if (m_Utility)
			me = m_Utility.m_OwnerEntity;
		DCO_ELogLevel level = DCO_ELogLevel.INFO;
		if (result == "move_failed" || result == "no_inventory" || result == "no_gain")
			level = DCO_ELogLevel.WARN;
		DCO_Log.Write(DCO_ELogChannel.UNIT, level, DCO_Log.IdUnit(me), string.Format("rearm_end who=%1 result=%2 src=%3 n=%4 rounds=%5 ms=%6 src_blocked_s=%7",
			DCO_Log.IdUnit(me), result, DCO_SrcName(), m_iDCOTaken, m_iDCORounds, Math.Round(GetGame().GetWorld().GetWorldTime() - m_fDCOStart_ms), 300 * DCO_Util.B01(blocked)) + DCO_EndDiag(me));
	}

	protected string DCO_EndDiag(IEntity me)
	{
		string cur = "-";
		if (m_Utility && m_Utility.GetCurrentAction())
			cur = m_Utility.GetCurrentAction().ClassName();
		float d = -1;
		if (me && m_DCOSource)
			d = vector.DistanceXZ(me.GetOrigin(), m_DCOSource.GetOrigin());
		string moveState = "none";
		if (m_DCOMove)
			moveState = typename.EnumToString(EAIActionState, m_DCOMove.GetActionState());
		return string.Format(" cur=%1 d=%2 removes=%3 move_state=%4 mags_found=%5 wrong_well=%6 empty=%7 no_storage=%8 move_refused=%9", cur, Math.Round(d), m_iDCORemoves, moveState, m_iDCOMagsFound, m_iDCOWrongWell, m_iDCOEmpty, m_iDCONoStorage, m_iDCOMoveRefused);
	}

	override void OnActionCompleted()
	{
		super.OnActionCompleted();
		if (DCO_Util.Teardown("rearm_completed"))
			return;
		DCO_LogEnd("taken");
		if (m_DCOMove)
			m_DCOMove.Complete();
	}

	override void OnActionFailed()
	{
		super.OnActionFailed();
		if (DCO_Util.Teardown("rearm_failed"))
			return;
		DCO_LogEnd("cancel");
		if (m_DCOMove)
			m_DCOMove.Fail();
	}

	override string GetActionDebugInfo()
	{
		float d = -1;
		if (m_Utility && m_DCOSource)
			d = vector.DistanceXZ(m_Utility.GetOrigin(), m_DCOSource.GetOrigin());
		return string.Format("DCO rearm src=%1 dist=%2 spare=%3 prio=%4", DCO_SrcName(), Math.Round(d), m_iDCOSpare, m_fDCOPrio);
	}
}

class DCO_AIRearmTake : SCR_AIActionTask
{
	override ENodeResult EOnTaskSimulate(AIAgent owner, float dt)
	{
		DCO_TakeBehavior b = DCO_TakeBehavior.Cast(GetExecutedAction());
		if (!b)
			return ENodeResult.FAIL;
		if (b.DCO_DoTake() > 0)
			return ENodeResult.SUCCESS;
		return ENodeResult.FAIL;
	}

	static override bool VisibleInPalette() { return true; }
	static override string GetOnHoverDescription() { return "DCO rearm: takes magazines from the booked corpse (real items, rounds kept) or resupplies at the station."; }
}

modded class SCR_ArsenalComponent
{
	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		DCO_Rearm.RegisterStation(owner);
	}

	override protected void OnDelete(IEntity owner)
	{
		DCO_Rearm.UnregisterStation(owner);
		super.OnDelete(owner);
	}
}

modded class SCR_BaseSupportStationComponent
{
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_ResupplySupportStationComponent.Cast(this))
			DCO_Rearm.RegisterStation(owner);
	}

	override void OnDelete(IEntity owner)
	{
		DCO_Rearm.UnregisterStation(owner);
		super.OnDelete(owner);
	}
}
