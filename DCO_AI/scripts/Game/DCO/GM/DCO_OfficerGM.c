[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_CMD_CpFollowAttribute : DCO_TuneBoolAttribute
{
	override protected string Key() { return "cmd.cp_follow"; }
	override protected bool Def() { return true; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_CMD_CpStandoffAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "cmd.cp_standoff_m"; }
	override protected float Def() { return 500.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_CMD_CpDangerAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "cmd.cp_danger_m"; }
	override protected float Def() { return 250.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_CMD_CpPresenceAttribute : DCO_TuneBoolAttribute
{
	override protected string Key() { return "cmd.cp_presence"; }
	override protected bool Def() { return true; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_CMD_CpEscortAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "cmd.cp_escort"; }
	override protected float Def() { return 1.0; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_THR_HuntCmdAttribute : DCO_TuneBoolAttribute
{
	override protected string Key() { return "thr.hunt_cmd"; }
	override protected bool Def() { return true; }
}

[BaseContainerProps(), SCR_BaseEditorAttributeCustomTitle()]
class DCO_T_THR_CmdSpotMAttribute : DCO_TuneFloatAttribute
{
	override protected string Key() { return "thr.cmd_spot_m"; }
	override protected float Def() { return 200.0; }
}
