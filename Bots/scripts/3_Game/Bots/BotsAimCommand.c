// A bot standing (or crouching) still with the weapon up, aiming. The usual movement command of the game
// does not keep the weapon of a bot raised (the server log shows it down all the time), so while the bot
// stands and shoots it runs this command: the animation gets "raised, not moving" directly, and the body
// turns where the bot aims. As soon as the bot has to move, the command ends and the game goes back to
// its usual movement. (The class is in 3_Game: a command class from 4_World crashes the game on exit.)
class BotsAimCommand extends HumanCommandScript
{
	Human m_Human;
	bool m_Crouch;
	bool m_Stop;

	protected int m_VarSpeed = -1;
	protected int m_VarStance = -1;
	protected int m_VarRaised = -1;

	void BotsAimCommand(Human pHuman)
	{
		m_Human = pHuman;
	}

	override void OnActivate()
	{
		HumanAnimInterface hai = m_Human.GetAnimInterface();
		if (hai)
		{
			m_VarSpeed = hai.BindVariableFloat("MovementSpeed");
			m_VarStance = hai.BindVariableInt("Stance");
			m_VarRaised = hai.BindVariableBool("Raised");
		}
		WriteGraph();
	}

	override void OnDeactivate()
	{
	}

	protected void WriteGraph()
	{
		if (m_VarSpeed >= 0)
			PreAnim_SetFloat(m_VarSpeed, 0);
		if (m_VarStance >= 0)
		{
			if (m_Crouch)
				PreAnim_SetInt(m_VarStance, DayZPlayerConstants.STANCEIDX_CROUCH);
			else
				PreAnim_SetInt(m_VarStance, DayZPlayerConstants.STANCEIDX_ERECT);
		}
		if (m_VarRaised >= 0)
			PreAnim_SetBool(m_VarRaised, true);
	}

	override void PreAnimUpdate(float pDt)
	{
		WriteGraph();
		// the body follows the aim (the bot turns its aim like a player turns the mouse)
		HumanInputController hic = m_Human.GetInputController();
		if (hic)
			SetHeading(hic.GetHeadingAngle(), 0.15, 6.0);
	}

	override void PrePhysUpdate(float pDt)
	{
	}

	override bool PostPhysUpdate(float pDt)
	{
		return !m_Stop;
	}

	override int GetCurrentStance()
	{
		if (m_Crouch)
			return DayZPlayerConstants.STANCEIDX_RAISEDCROUCH;
		return DayZPlayerConstants.STANCEIDX_RAISEDERECT;
	}

	override int GetCurrentMovement()
	{
		return DayZPlayerConstants.MOVEMENT_IDLE;
	}
}
